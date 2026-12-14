/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 *
 * ORC UART test mode: self-describing wire v6 sensor packets (20 ms, bit-packed
 * mic and sEMG blocks, each LZ4-compressed when that is smaller) inside CRC32
 * frames on uart0 (J-Link VCOM0). Control/features/settings mirror the GATT
 * characteristics; CONFIG sets per-sensor gains, rates and bit widths; a DIAG
 * frame reports each sensor and sEMG wire for the workstation status panel.
 */

#include "uart_link.h"
#include "board_audio.h"
#include "lz4.h"
#include "orc_controls.h"
#include "sensor_hub.h"
#ifndef CONFIG_ORC_SEMG_SIMULATION
#include "semg_adc.h"
#endif

#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/ring_buffer.h>

LOG_MODULE_REGISTER(uart_link, CONFIG_LOG_DEFAULT_LEVEL);

#if !DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(orc_uart))
#error "app.overlay: alias orc-uart deve apontar para uma UART habilitada (uart0 = VCOM0 do J-Link)"
#endif

static const struct device* const uart_dev = DEVICE_DT_GET(DT_ALIAS(orc_uart));

#define FRAME_HEADER_SIZE 9U /* magic 4 + kind 1 + request 2 + length 2 */
#define FRAME_CRC_SIZE 4U
#define FRAME_MAX_PAYLOAD 320U
#define FRAME_MAX_HOST_PAYLOAD 32U
#define FRAME_MAX_SIZE (FRAME_HEADER_SIZE + FRAME_MAX_PAYLOAD + FRAME_CRC_SIZE)
BUILD_ASSERT(TELEMETRY_MAX_PAYLOAD <= FRAME_MAX_PAYLOAD);
BUILD_ASSERT(2U + UART_LINK_DIAG_SIZE <= FRAME_MAX_PAYLOAD);

/* Same consumer priority as the BLE sender it replaces (SensorHub = 12). */
#define UART_TX_PRIORITY 11
#define UART_CTRL_PRIORITY 11
#define UART_TX_STACK_SIZE 4096
#define UART_CTRL_STACK_SIZE 3072
#define UART_RX_RING_SIZE 512U
#define UART_RX_PARSE_SIZE 512U
/* TX ring bytes that telemetry may never use: responses (PONG etc.) and DIAG always fit,
 * so a telemetry backlog cannot make the host miss an answer. */
#define UART_TX_CONTROL_RESERVE 1024U
BUILD_ASSERT(CONFIG_ORC_UART_LINK_TX_BUFFER_SIZE > UART_TX_CONTROL_RESERVE + FRAME_MAX_SIZE);

extern struct k_mem_slab sensor_packet_slab;

RING_BUF_DECLARE(tx_ring, CONFIG_ORC_UART_LINK_TX_BUFFER_SIZE);
RING_BUF_DECLARE(rx_ring, UART_RX_RING_SIZE);
static struct k_spinlock tx_lock;
static struct k_spinlock rx_lock;
static K_SEM_DEFINE(rx_sem, 0, 1);

static atomic_t tx_frames, tx_dropped, rx_frames, rx_errors;
/* DIAG v2 split of rx_errors, cumulative since reset. rx_bytes counts every byte the UARTE
 * delivered, so the host can compare it with the bytes it wrote: fewer bytes with no overrun
 * means they were lost before the nRF (J-Link interface MCU or USB). */
static atomic_t rx_overrun, rx_line_other, rx_crc_errors, rx_format_errors, rx_ring_overflow, rx_bytes;
static atomic_t host_alive;
static atomic_t last_host_ms;

/* =========================================================================
 * Framing and interrupt-driven UART I/O
 * ========================================================================= */
static void uart_isr(const struct device* dev, void* user_data)
{
  ARG_UNUSED(user_data);
  while (uart_irq_update(dev) && uart_irq_is_pending(dev)) {
    /* Overrun/framing/parity/break: bytes were lost on the line. The parser resyncs on
     * the next magic; counting here lets DIAG separate line errors from CRC errors. */
    /* ERRORSRC is sticky until read here (the driver only clears the ERROR event), so an
     * overrun is seen even when it happened while this ISR was held off. OVERRUN means the
     * 1-byte RX DMA was re-armed too late: ISR latency on the DK, not the J-Link. */
    int line_error = uart_err_check(dev);
    if (line_error > 0) {
      atomic_inc(&rx_errors);
      if (line_error & UART_ERROR_OVERRUN)
        atomic_inc(&rx_overrun);
      if (line_error & ~UART_ERROR_OVERRUN)
        atomic_inc(&rx_line_other);
    }
    if (uart_irq_rx_ready(dev)) {
      uint8_t buf[32];
      int n = uart_fifo_read(dev, buf, sizeof(buf));
      if (n > 0) {
        atomic_add(&rx_bytes, n);
        k_spinlock_key_t key = k_spin_lock(&rx_lock);
        uint32_t put = ring_buf_put(&rx_ring, buf, (uint32_t)n);
        k_spin_unlock(&rx_lock, key);
        if (put < (uint32_t)n) {
          atomic_inc(&rx_errors);
          atomic_inc(&rx_ring_overflow);
        }
        k_sem_give(&rx_sem);
      }
    }
    if (uart_irq_tx_ready(dev)) {
      k_spinlock_key_t key = k_spin_lock(&tx_lock);
      uint8_t* data;
      uint32_t size = ring_buf_get_claim(&tx_ring, &data, 64U);
      if (size == 0U) {
        ring_buf_get_finish(&tx_ring, 0U);
        uart_irq_tx_disable(dev);
      } else {
        int sent = uart_fifo_fill(dev, data, (int)size);
        ring_buf_get_finish(&tx_ring, sent > 0 ? (uint32_t)sent : 0U);
      }
      k_spin_unlock(&tx_lock, key);
    }
  }
}

/* Queue one complete frame or nothing: the receiver never sees a split frame. */
static int send_frame_reserve(
    uint8_t kind, uint16_t request, const uint8_t* payload, size_t length, uint32_t reserve)
{
  if (length > FRAME_MAX_PAYLOAD)
    return -EMSGSIZE;
  uint8_t frame[FRAME_MAX_SIZE];
  memcpy(frame, UART_LINK_MAGIC, 4);
  frame[4] = kind;
  sys_put_le16(request, frame + 5);
  sys_put_le16((uint16_t)length, frame + 7);
  if (length)
    memcpy(frame + FRAME_HEADER_SIZE, payload, length);
  sys_put_le32(crc32_ieee(frame, FRAME_HEADER_SIZE + length), frame + FRAME_HEADER_SIZE + length);
  uint32_t total = FRAME_HEADER_SIZE + length + FRAME_CRC_SIZE;

  k_spinlock_key_t key = k_spin_lock(&tx_lock);
  if (ring_buf_space_get(&tx_ring) < total + reserve) {
    k_spin_unlock(&tx_lock, key);
    atomic_inc(&tx_dropped);
    return -ENOBUFS;
  }
  ring_buf_put(&tx_ring, frame, total);
  k_spin_unlock(&tx_lock, key);
  uart_irq_tx_enable(uart_dev);
  atomic_inc(&tx_frames);
  return 0;
}

/* Responses and DIAG: may use the whole ring, including the control reserve. */
static int send_frame(uint8_t kind, uint16_t request, const uint8_t* payload, size_t length)
{
  return send_frame_reserve(kind, request, payload, length, 0U);
}

/* =========================================================================
 * Request handlers (mirror the GATT characteristics of ble_telemetry.c)
 * ========================================================================= */
static void control_read(uint8_t value[20])
{
  struct sensor_hub_status status;
  sensor_hub_status_get(&status);
  const struct orc_profile* profile = status.profile;
  memset(value, 0, 20);
  value[0] = 1;
  value[1] = orc_profile_supported_mask();
  value[2] = (uint8_t)profile->id;
  value[3] = status.streaming ? 1 : 0;
  struct orc_sensor_config config;
  sensor_hub_config_get(&config);
  value[4] = profile->wire_version;
  value[5] = profile->block_ms;
  sys_put_le16(profile->mic_rate_hz, value + 6);
  sys_put_le16(profile->semg_rate_hz, value + 8);
  value[10] = profile->mic_bits;
  value[11] = profile->semg_bits;
  value[12] = profile->mic_samples;
  value[13] = profile->semg_samples;
  sys_put_le16(config.imu_rate_hz, value + 14);
  sys_put_le16(profile->max_payload, value + 16);
  sys_put_le16((uint16_t)status.generation, value + 18);
}

static int control_write(const uint8_t* data, uint16_t len)
{
  if (len == 0U)
    return -EINVAL;
  uint8_t command = data[0];
  if (len != (command == 0x03 ? 2U : 1U))
    return -EINVAL;
  switch (command) {
  case 0x01:
    LOG_INF("UART: [0x01 - INICIAR TESTE]");
    return sensor_hub_start();
  case 0x02:
    LOG_INF("UART: [0x02 - PARAR TESTE]");
    return sensor_hub_stop();
  case 0x03:
    return sensor_hub_set_profile((enum orc_profile_id)data[1]);
  default:
    return -ENOTSUP;
  }
}

static int settings_write(const uint8_t* data, uint16_t len)
{
  if (len != 8U)
    return -EINVAL;
  if (data[0] != 1 || data[7] != 0)
    return -EINVAL;
  return sensor_hub_settings_set(data[1], sys_get_le16(data + 2), sys_get_le16(data + 4), data[6]);
}

/* STOP only: the sensor configuration (rates, bits, gains) survives a reconnect. */
static void host_lost(const char* reason)
{
  atomic_clear(&host_alive);
  /* Only an active stream is stopped: an idle STOP would still open a new session and
   * reset the audio epoch (and a gate calibration started with button 4). */
  if (!sensor_hub_is_running())
    return;
  LOG_WRN("UART: %s; STOP", reason);
  sensor_hub_stop();
}

/* =========================================================================
 * DIAG v2 (96 bytes, little endian: v1 layout + link counters) - see docs/uart-test-mode.md
 * ========================================================================= */
static uint8_t diag_cache[UART_LINK_DIAG_SIZE];
static uint32_t diag_window_start;

static void diag_build(void)
{
  struct sensor_hub_diag hub;
  sensor_hub_diag_take(&hub);
  uint32_t now = k_uptime_get_32();
  uint32_t window = now - diag_window_start;
  diag_window_start = now;

  uint8_t features[ORC_CONTROLS_STATUS_SIZE];
  orc_controls_status(features);

  uint8_t flags = 0;
  flags |= hub.streaming ? UART_DIAG_STREAMING : 0;
  flags |= hub.profile == ORC_PROFILE_PRECISION ? UART_DIAG_PRECISION : 0;
  flags |= board_audio_is_ready() ? UART_DIAG_CODEC_READY : 0;
  flags |= hub.imu_present ? UART_DIAG_IMU_PRESENT : 0;
  flags |= hub.imu_valid ? UART_DIAG_IMU_VALID : 0;

  uint8_t* d = diag_cache;
  memset(d, 0, UART_LINK_DIAG_SIZE);
  d[0] = UART_LINK_DIAG_VERSION;
  sys_put_le32(now, d + 2);
  sys_put_le16((uint16_t)MIN(window, (uint32_t)UINT16_MAX), d + 6);
  d[8] = board_audio_get_pga_gain();
  d[9] = features[1];
  sys_put_le16(hub.audio_blocks, d + 10);
  sys_put_le16(hub.audio_gaps, d + 12);
  sys_put_le16(hub.mic_peak, d + 14);
  sys_put_le16(hub.mic_rms, d + 16);
  sys_put_le16(hub.imu_valid_count, d + 18);
  sys_put_le16(hub.imu_invalid_count, d + 20);
  sys_put_le16((uint16_t)hub.pitch, d + 22);
  sys_put_le16((uint16_t)hub.roll, d + 24);
  sys_put_le16((uint16_t)hub.yaw, d + 26);
  sys_put_le16(hub.imu_age_ms, d + 28);
#ifdef CONFIG_ORC_SEMG_SIMULATION
  flags |= UART_DIAG_SEMG_SIMULATED;
#else
  struct semg_adc_stats semg;
  semg_adc_stats_take(&semg);
  flags |= semg.ready ? UART_DIAG_SEMG_READY : 0;
  flags |= semg.running ? UART_DIAG_SEMG_RUNNING : 0;
  sys_put_le16(semg.samples, d + 30);
  sys_put_le16(semg.adc_errors, d + 32);
  sys_put_le16(semg.overflow_drops, d + 34);
  for (size_t ch = 0; ch < 2U; ++ch) {
    sys_put_le16(semg.raw_last[ch], d + 36 + ch * 6U);
    sys_put_le16(semg.raw_min[ch], d + 38 + ch * 6U);
    sys_put_le16(semg.raw_max[ch], d + 40 + ch * 6U);
  }
  sys_put_le16((uint16_t)semg.diff_last, d + 48);
  sys_put_le16(semg.diff_peak, d + 50);
  sys_put_le16(semg.diff_saturated, d + 52);
#endif
  sys_put_le16(hub.slab_drops, d + 54);
  sys_put_le32((uint32_t)atomic_get(&tx_frames), d + 56);
  sys_put_le32((uint32_t)atomic_get(&tx_dropped), d + 60);
  sys_put_le32((uint32_t)atomic_get(&rx_frames), d + 64);
  sys_put_le32((uint32_t)atomic_get(&rx_errors), d + 68);
  sys_put_le32((uint32_t)atomic_get(&rx_overrun), d + 72);
  sys_put_le32((uint32_t)atomic_get(&rx_line_other), d + 76);
  sys_put_le32((uint32_t)atomic_get(&rx_crc_errors), d + 80);
  sys_put_le32((uint32_t)atomic_get(&rx_format_errors), d + 84);
  sys_put_le32((uint32_t)atomic_get(&rx_ring_overflow), d + 88);
  sys_put_le32((uint32_t)atomic_get(&rx_bytes), d + 92);
  d[1] = flags;
}

#define SEMG_FILTER_PAYLOAD_SIZE 6U
#define SEMG_FILTER_PAYLOAD_VERSION 1U
#define SEMG_FILTER_FLAG_BANDPASS BIT(0)
#define SEMG_FILTER_FLAG_NOTCH BIT(1)

#ifndef CONFIG_ORC_SEMG_SIMULATION
static void semg_filter_encode(uint8_t* out)
{
  struct semg_filter_config config;
  semg_adc_get_filter(&config);
  out[0] = SEMG_FILTER_PAYLOAD_VERSION;
  out[1] = (config.bandpass ? SEMG_FILTER_FLAG_BANDPASS : 0) | (config.notch ? SEMG_FILTER_FLAG_NOTCH : 0);
  sys_put_le16(config.low_hz, out + 2);
  sys_put_le16(config.high_hz, out + 4);
}

static int semg_filter_write(const uint8_t* payload, uint16_t len)
{
  if (len != SEMG_FILTER_PAYLOAD_SIZE || payload[0] != SEMG_FILTER_PAYLOAD_VERSION
      || (payload[1] & ~(SEMG_FILTER_FLAG_BANDPASS | SEMG_FILTER_FLAG_NOTCH)))
    return -EINVAL;
  struct semg_filter_config config = {
    .bandpass = (payload[1] & SEMG_FILTER_FLAG_BANDPASS) != 0,
    .notch = (payload[1] & SEMG_FILTER_FLAG_NOTCH) != 0,
    .low_hz = sys_get_le16(payload + 2),
    .high_hz = sys_get_le16(payload + 4),
  };
  return semg_adc_set_filter(&config);
}

#define SEMG_GATE_PAYLOAD_SIZE 4U
#define SEMG_GATE_PAYLOAD_VERSION 1U
#define SEMG_GATE_FLAG_ENABLED BIT(0)

static void semg_gate_encode(uint8_t* out)
{
  struct semg_gate_config config;
  semg_adc_get_gate(&config);
  out[0] = SEMG_GATE_PAYLOAD_VERSION;
  out[1] = config.enabled ? SEMG_GATE_FLAG_ENABLED : 0;
  sys_put_le16(config.threshold, out + 2);
}

static int semg_gate_write(const uint8_t* payload, uint16_t len)
{
  if (len != SEMG_GATE_PAYLOAD_SIZE || payload[0] != SEMG_GATE_PAYLOAD_VERSION
      || (payload[1] & ~SEMG_GATE_FLAG_ENABLED))
    return -EINVAL;
  struct semg_gate_config config = {
    .enabled = (payload[1] & SEMG_GATE_FLAG_ENABLED) != 0,
    .threshold = sys_get_le16(payload + 2),
  };
  return semg_adc_set_gate(&config);
}
#endif

static void handle_request(uint8_t kind, uint16_t request, const uint8_t* payload, uint16_t len)
{
  uint8_t response[2 + UART_LINK_DIAG_SIZE];
  size_t response_len = 2;
  int status = 0;

  atomic_inc(&rx_frames);
  atomic_set(&last_host_ms, (atomic_val_t)k_uptime_get_32());
  if (kind != UART_CMD_DISCONNECT)
    atomic_set(&host_alive, 1);

  switch (kind) {
  case UART_CMD_HELLO:
    memcpy(response + 2, "ORC-UART", 8);
    response[10] = UART_LINK_PROTOCOL_VERSION;
    response_len += 9;
    LOG_INF("UART: host conectado (HELLO)");
    break;
  case UART_CMD_CONTROL_WRITE:
    status = control_write(payload, len);
    break;
  case UART_CMD_CONTROL_READ:
    control_read(response + 2);
    response_len += 20;
    break;
  case UART_CMD_DISCONNECT:
    host_lost("host desconectou");
    break;
  case UART_CMD_FEATURES_READ:
    orc_controls_status(response + 2);
    response_len += ORC_CONTROLS_STATUS_SIZE;
    break;
  case UART_CMD_SETTINGS_READ:
    sensor_hub_settings_get(response + 2);
    response_len += SENSOR_SETTINGS_SIZE;
    break;
  case UART_CMD_SETTINGS_WRITE:
    status = settings_write(payload, len);
    break;
  case UART_CMD_DIAG_READ:
    memcpy(response + 2, diag_cache, UART_LINK_DIAG_SIZE);
    response_len += UART_LINK_DIAG_SIZE;
    break;
  case UART_CMD_CONFIG_READ: {
    struct orc_sensor_config config;
    sensor_hub_config_get(&config);
    orc_config_encode(&config, response + 2);
    response_len += ORC_CONFIG_SIZE;
    break;
  }
  case UART_CMD_CONFIG_WRITE: {
    struct orc_sensor_config config;
    status = orc_config_decode(payload, len, &config);
    if (!status)
      status = sensor_hub_config_set(&config);
    if (!status) {
      sensor_hub_config_get(&config); /* confirmed values */
      orc_config_encode(&config, response + 2);
      response_len += ORC_CONFIG_SIZE;
    }
    break;
  }
#ifndef CONFIG_ORC_SEMG_SIMULATION
  case UART_CMD_SEMG_FILTER_WRITE:
  case UART_CMD_SEMG_FILTER_READ:
    if (kind == UART_CMD_SEMG_FILTER_WRITE)
      status = semg_filter_write(payload, len);
    if (!status) {
      semg_filter_encode(response + 2); /* confirmed values */
      response_len += SEMG_FILTER_PAYLOAD_SIZE;
    }
    break;
  case UART_CMD_SEMG_GATE_WRITE:
  case UART_CMD_SEMG_GATE_READ:
    if (kind == UART_CMD_SEMG_GATE_WRITE)
      status = semg_gate_write(payload, len);
    if (!status) {
      semg_gate_encode(response + 2); /* confirmed values */
      response_len += SEMG_GATE_PAYLOAD_SIZE;
    }
    break;
#endif
  case UART_CMD_PING:
    break;
  default:
    status = -ENOTSUP;
    break;
  }
  if (status) {
    LOG_WRN("UART: pedido 0x%02x recusado: %d", kind, status);
    response_len = 2;
  }
  sys_put_le16((uint16_t)(int16_t)status, response);
  (void)send_frame(kind | 0x80, request, response, response_len);
}

/* Linear resynchronizing parser: same rules as the workstation FrameDecoder. */
static uint8_t parse_buf[UART_RX_PARSE_SIZE];
static size_t parse_len;

static void parse_frames(void)
{
  while (parse_len >= FRAME_HEADER_SIZE) {
    size_t start = 0;
    while (start + 4U <= parse_len && memcmp(parse_buf + start, UART_LINK_MAGIC, 4) != 0)
      ++start;
    if (start + 4U > parse_len) {
      /* Keep a possible partial magic at the end. */
      size_t keep = MIN(parse_len, (size_t)3U);
      memmove(parse_buf, parse_buf + parse_len - keep, keep);
      parse_len = keep;
      return;
    }
    if (start) {
      memmove(parse_buf, parse_buf + start, parse_len - start);
      parse_len -= start;
    }
    if (parse_len < FRAME_HEADER_SIZE)
      return;
    uint16_t length = sys_get_le16(parse_buf + 7);
    if (length > FRAME_MAX_HOST_PAYLOAD) {
      atomic_inc(&rx_errors);
      atomic_inc(&rx_format_errors);
      memmove(parse_buf, parse_buf + 1, --parse_len);
      continue;
    }
    size_t total = FRAME_HEADER_SIZE + length + FRAME_CRC_SIZE;
    if (parse_len < total)
      return;
    uint32_t crc = sys_get_le32(parse_buf + FRAME_HEADER_SIZE + length);
    if (crc32_ieee(parse_buf, FRAME_HEADER_SIZE + length) != crc) {
      atomic_inc(&rx_errors);
      atomic_inc(&rx_crc_errors);
      memmove(parse_buf, parse_buf + 1, --parse_len);
      continue;
    }
    handle_request(parse_buf[4], sys_get_le16(parse_buf + 5), parse_buf + FRAME_HEADER_SIZE, length);
    memmove(parse_buf, parse_buf + total, parse_len - total);
    parse_len -= total;
  }
}

static void uart_ctrl_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  int64_t next_diag = k_uptime_get();
  diag_window_start = k_uptime_get_32();

  while (1) {
    int64_t now = k_uptime_get();
    int64_t wait = MAX(next_diag - now, (int64_t)0);
    (void)k_sem_take(&rx_sem, K_MSEC(wait));

    for (;;) {
      k_spinlock_key_t key = k_spin_lock(&rx_lock);
      uint32_t got = ring_buf_get(&rx_ring, parse_buf + parse_len, (uint32_t)(sizeof(parse_buf) - parse_len));
      k_spin_unlock(&rx_lock, key);
      if (got == 0U)
        break;
      parse_len += got;
      parse_frames();
      if (parse_len == sizeof(parse_buf)) {
        /* Cannot happen with <= 32-byte host payloads unless the line is garbage. */
        atomic_inc(&rx_errors);
        atomic_inc(&rx_format_errors);
        parse_len = 0;
      }
    }

    now = k_uptime_get();
    if (atomic_get(&host_alive)
        && (uint32_t)now - (uint32_t)atomic_get(&last_host_ms) > CONFIG_ORC_UART_LINK_WATCHDOG_MS)
      host_lost("sem quadros do host (watchdog)");

    if (now >= next_diag) {
      diag_build();
      (void)send_frame(UART_EVT_DIAG, 0, diag_cache, UART_LINK_DIAG_SIZE);
      next_diag = now + CONFIG_ORC_UART_LINK_DIAG_PERIOD_MS;
    }
  }
}

/* =========================================================================
 * Telemetry wire v6 (see docs/uart-test-mode.md):
 *   32-byte header (v4 yaw layout, version 6) | 8-byte layout | mic block | sEMG block
 * Layout: version=1, block_ms, mic_samples, mic_bits, semg_samples, semg_bits,
 *         semg_channels=1, imu_rate_hz. Blocks are signed N-bit values packed
 * LSB-first (little endian bit stream), each LZ4-compressed when that is smaller.
 * ========================================================================= */
#define LAYOUT_VERSION 1U
#define TELEMETRY_SCRATCH (TELEMETRY_HEADER_SIZE + ORC_LAYOUT_SIZE + LZ4_COMPRESSBOUND(MIC_RAW_SIZE) \
    + LZ4_COMPRESSBOUND(SEMG_RAW_SIZE))

/* Static LZ4 state (~16 KB) instead of a 16 KB stack frame; only UART_Tx uses it. */
static LZ4_stream_t lz4_state;
static uint32_t stat_raw_bytes, stat_wire_bytes;

/* Quantize PCM16 to bits (symmetric rounding, saturation) and pack LSB-first. */
static size_t pack_bits(const int16_t* src, size_t count, size_t stride, uint8_t bits, uint8_t* out)
{
  const int shift = 16 - bits;
  const int32_t max_v = (1 << (bits - 1)) - 1;
  const int32_t min_v = -(1 << (bits - 1));
  const uint32_t mask = (1U << bits) - 1U;
  uint32_t acc = 0;
  unsigned int filled = 0;
  size_t o = 0;
  for (size_t i = 0; i < count; ++i) {
    int32_t v = src[i * stride];
    if (shift > 0) {
      int32_t half = 1 << (shift - 1);
      v = v >= 0 ? (v + half) >> shift : -((-v + half) >> shift);
    }
    v = CLAMP(v, min_v, max_v);
    acc |= ((uint32_t)v & mask) << filled;
    filled += bits;
    while (filled >= 8U) {
      out[o++] = (uint8_t)acc;
      acc >>= 8;
      filled -= 8U;
    }
  }
  if (filled)
    out[o++] = (uint8_t)acc;
  return o;
}

/* Write raw into dst (capacity cap), LZ4-compressed if smaller. Returns wire size. */
static uint16_t put_block(const uint8_t* raw, uint16_t raw_size, uint8_t* dst, int cap, bool* compressed)
{
  int n = raw_size ? LZ4_compress_fast_extState(&lz4_state, (const char*)raw, (char*)dst, raw_size, cap, 1) : 0;
  *compressed = n > 0 && n < raw_size;
  if (!*compressed) {
    memcpy(dst, raw, raw_size);
    n = raw_size;
  }
  return (uint16_t)n;
}

/* The layout travels with each slab packet; check it against the static buffers here so a
 * corrupted or future layout can never overrun mic_raw/emg_raw in pack_bits(). */
static bool packet_layout_valid(const struct sensor_packet_t* p)
{
  return p->mic_samples <= ORC_MAX_MIC_SAMPLES && p->semg_samples <= ORC_MAX_SEMG_SAMPLES
      && p->mic_bits >= ORC_MIC_BITS_MIN && p->mic_bits <= ORC_MIC_BITS_MAX && p->semg_bits >= ORC_SEMG_BITS_MIN
      && p->semg_bits <= ORC_SEMG_BITS_MAX;
}

static size_t telemetry_encode(const struct sensor_packet_t* local, uint8_t* out)
{
  uint8_t mic_raw[MIC_RAW_SIZE];
  uint8_t emg_raw[SEMG_RAW_SIZE];
  bool has_emg = (local->flags & SENSOR_FLAG_SEMG) != 0;
  uint16_t mic_raw_size = (uint16_t)pack_bits(local->mic, local->mic_samples, 1, local->mic_bits, mic_raw);
  /* Channel 0 only: (L - R) x gain; channel 1 is always zero on this board. */
  uint16_t emg_raw_size = has_emg
      ? (uint16_t)pack_bits(&local->semg[0][0], local->semg_samples, SENSOR_HUB_SEMG_CHANNELS, local->semg_bits,
            emg_raw)
      : 0U;

  uint8_t* layout = out + TELEMETRY_HEADER_SIZE;
  layout[0] = LAYOUT_VERSION;
  layout[1] = ORC_BLOCK_MS;
  layout[2] = local->mic_samples;
  layout[3] = local->mic_bits;
  layout[4] = local->semg_samples;
  layout[5] = local->semg_bits;
  layout[6] = ORC_SEMG_WIRE_CHANNELS;
  layout[7] = local->imu_rate_hz;

  uint8_t* mic = layout + ORC_LAYOUT_SIZE;
  bool mic_lz4 = false, emg_lz4 = false;
  uint16_t mic_size = put_block(mic_raw, mic_raw_size, mic, LZ4_COMPRESSBOUND(MIC_RAW_SIZE), &mic_lz4);
  uint16_t emg_size
      = has_emg ? put_block(emg_raw, emg_raw_size, mic + mic_size, LZ4_COMPRESSBOUND(SEMG_RAW_SIZE), &emg_lz4) : 0U;
  stat_raw_bytes += mic_raw_size + emg_raw_size;
  stat_wire_bytes += mic_size + emg_size;

  uint8_t wire_flags = local->flags & (uint8_t)~(SENSOR_FLAG_MIC_LZ4 | SENSOR_FLAG_SEMG_LZ4);
  wire_flags |= (mic_lz4 ? SENSOR_FLAG_MIC_LZ4 : 0) | (emg_lz4 ? SENSOR_FLAG_SEMG_LZ4 : 0);
  bool imu_valid = (local->flags & SENSOR_FLAG_IMU_VALID) && local->imu_age_ms <= 100U;
  if (!imu_valid)
    wire_flags &= (uint8_t)~(SENSOR_FLAG_IMU_VALID | SENSOR_FLAG_IMU_NEW);

  out[0] = 'T';
  out[1] = 'S';
  out[2] = ORC_WIRE_VERSION;
  out[3] = wire_flags;
  sys_put_le32(local->sequence_number, out + 4);
  sys_put_le32(local->captured_ms, out + 8);
  sys_put_le32(local->semg_first_sample, out + 12);
  sys_put_le16(mic_raw_size, out + 16);
  sys_put_le16(emg_raw_size, out + 18);
  sys_put_le16(mic_size, out + 20);
  sys_put_le16(emg_size, out + 22);
  if (wire_flags & SENSOR_FLAG_IMU_YAW) {
    out[24] = (uint8_t)(int8_t)(imu_valid ? CLAMP(local->pitch, -90, 90) : 0);
    out[25] = imu_valid ? (uint8_t)local->imu_age_ms : UINT8_MAX;
    sys_put_le16((uint16_t)(int16_t)(imu_valid ? CLAMP(local->roll, -180, 180) : 0), out + 26);
    sys_put_le16((uint16_t)(int16_t)(imu_valid ? CLAMP(local->yaw, -180, 180) : 0), out + 28);
  } else {
    sys_put_le16((uint16_t)local->pitch, out + 24);
    sys_put_le16((uint16_t)local->roll, out + 26);
    sys_put_le16(local->imu_age_ms, out + 28);
  }
  sys_put_le16((uint16_t)local->generation, out + 30);
  return TELEMETRY_HEADER_SIZE + ORC_LAYOUT_SIZE + mic_size + emg_size;
}

static void uart_tx_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  struct sensor_packet_t local;
  uint8_t payload[TELEMETRY_SCRATCH];
  uint32_t sent = 0, dropped = 0;
  int64_t last_stats = k_uptime_get();

  while (1) {
    struct sensor_packet_t* packet = k_fifo_get(&sensor_data_fifo, K_FOREVER);
    if (!packet)
      continue;
    memcpy(&local, packet, sizeof(local));
    k_mem_slab_free(&sensor_packet_slab, packet);
    if (!sensor_hub_is_running() || local.generation != sensor_hub_generation_get())
      continue;
    if (!packet_layout_valid(&local)) {
      LOG_ERR("Pacote com layout invalido descartado: mic %u x %u bit, sEMG %u x %u bit", local.mic_samples,
          local.mic_bits, local.semg_samples, local.semg_bits);
      ++dropped;
      continue;
    }
    size_t length = telemetry_encode(&local, payload);
    if (length > FRAME_MAX_PAYLOAD
        || send_frame_reserve(UART_EVT_TELEMETRY, 0, payload, length, UART_TX_CONTROL_RESERVE))
      ++dropped;
    else
      ++sent;
    int64_t now = k_uptime_get();
    if (now - last_stats >= 5000) {
      LOG_INF("UART TX v6 em %u ms: pacotes=%u descartados=%u slab=%u blocos %u B -> %u B (LZ4)",
          (uint32_t)(now - last_stats), sent, dropped, k_mem_slab_num_used_get(&sensor_packet_slab), stat_raw_bytes,
          stat_wire_bytes);
      sent = dropped = 0;
      stat_raw_bytes = stat_wire_bytes = 0;
      last_stats = now;
    }
  }
}

static K_THREAD_STACK_DEFINE(uart_tx_stack, UART_TX_STACK_SIZE);
static K_THREAD_STACK_DEFINE(uart_ctrl_stack, UART_CTRL_STACK_SIZE);
static struct k_thread uart_tx_thread_data;
static struct k_thread uart_ctrl_thread_data;

int uart_link_init(void)
{
  if (!device_is_ready(uart_dev)) {
    LOG_ERR("UART de teste (%s) nao esta pronta", uart_dev->name);
    return -ENODEV;
  }
  int ret = uart_irq_callback_user_data_set(uart_dev, uart_isr, NULL);
  if (ret) {
    LOG_ERR("UART sem API por interrupcao: %d", ret);
    return ret;
  }
  uint8_t discard;
  while (uart_fifo_read(uart_dev, &discard, 1) > 0) {
  }
  uart_irq_rx_enable(uart_dev);

  k_thread_create(&uart_ctrl_thread_data, uart_ctrl_stack, K_THREAD_STACK_SIZEOF(uart_ctrl_stack), uart_ctrl_thread,
      NULL, NULL, NULL, UART_CTRL_PRIORITY, 0, K_NO_WAIT);
  k_thread_name_set(&uart_ctrl_thread_data, "UART_Ctrl");
  k_thread_create(&uart_tx_thread_data, uart_tx_stack, K_THREAD_STACK_SIZEOF(uart_tx_stack), uart_tx_thread, NULL,
      NULL, NULL, UART_TX_PRIORITY, 0, K_NO_WAIT);
  k_thread_name_set(&uart_tx_thread_data, "UART_Tx");

  /* Baud from devicetree: uart_config_get() needs CONFIG_UART_USE_RUNTIME_CONFIGURE (off here). */
  LOG_INF("Modo teste UART v%u: %s %u baud 8N1, DIAG a cada %u ms, watchdog %u ms", UART_LINK_PROTOCOL_VERSION,
      uart_dev->name, (unsigned int)DT_PROP(DT_ALIAS(orc_uart), current_speed), CONFIG_ORC_UART_LINK_DIAG_PERIOD_MS,
      CONFIG_ORC_UART_LINK_WATCHDOG_MS);
  return 0;
}
