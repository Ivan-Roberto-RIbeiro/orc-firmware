/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "sensor_hub.h"
#include "board_audio.h"
#include "orc_controls.h"
#ifdef CONFIG_ORC_SEMG_SIMULATION
#include "semg_sim.h"
#else
#include "semg_adc.h"
#endif
#include <math.h>
#include <string.h>

#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(sensor_hub, CONFIG_LOG_DEFAULT_LEVEL);

static const struct device* bmi270_dev;
/* Bind to the explicit overlay alias, not an arbitrary compatible device. */
static const struct i2c_dt_spec bmi270_bus = I2C_DT_SPEC_GET(DT_ALIAS(imu_dev));

static atomic_t is_streaming;
static atomic_t stream_generation;
/* Control never waits for I2S/codec/BLE I/O while holding this mutex. */
K_MUTEX_DEFINE(control_lock);
static uint16_t settings_revision;
/* Runtime per-sensor configuration (UART test mode), written under control_lock.
 * PGA, digital mic gain and sEMG gain are read back from their drivers (buttons). */
static struct orc_sensor_config sensor_config = {
  .mic_rate_hz = 2000,
  .mic_bits = 8,
  .semg_rate_hz = 1500,
  .semg_bits = 12,
  .semg_gain = IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG) ? 1 : 32,
  .imu_rate_hz = 50,
  .accel_range_g = 8,
  .gyro_range_dps = 1000,
};

BUILD_ASSERT(SENSOR_HUB_SAMPLES_PER_PACKET % BOARD_AUDIO_BLOCK_SAMPLES == 0);

/* Slab covers 2 s ECO / 1 s Precision; it cannot absorb sustained overload. */
K_MSGQ_DEFINE(semg_blocks, sizeof(struct sensor_semg_block), 16, 4);
static struct k_spinlock imu_lock;
static struct {
  uint32_t sampled_ms;
  int16_t pitch, roll, yaw;
  bool valid;
} imu_state;
K_TIMER_DEFINE(imu_timer, NULL, NULL);

/* Requested BMI270 setup (imu_lock); the IMU thread applies it between readings, so
 * the driver is never reconfigured concurrently with sensor_sample_fetch(). */
struct imu_setup {
  uint8_t rate_hz;
  uint8_t accel_g;
  uint16_t gyro_dps;
};
static struct imu_setup imu_requested = { .rate_hz = 50, .accel_g = 8, .gyro_dps = 1000 };

/* Accel ODR = polling rate; gyro ODR = 2x with OSR2 (~0.4 x ODR bandwidth, no aliasing
 * at the polling rate). Ranges only change scaling inside the driver (SI units out). */
static int imu_apply(const struct imu_setup* s)
{
  struct sensor_value attr = { .val1 = s->rate_hz, .val2 = 0 };
  int ret = sensor_attr_set(bmi270_dev, SENSOR_CHAN_ACCEL_XYZ, SENSOR_ATTR_SAMPLING_FREQUENCY, &attr);
  if (!ret) {
    attr.val1 = s->accel_g;
    ret = sensor_attr_set(bmi270_dev, SENSOR_CHAN_ACCEL_XYZ, SENSOR_ATTR_FULL_SCALE, &attr);
  }
  if (!ret) {
    attr.val1 = s->gyro_dps;
    ret = sensor_attr_set(bmi270_dev, SENSOR_CHAN_GYRO_XYZ, SENSOR_ATTR_FULL_SCALE, &attr);
  }
  if (!ret) {
    attr.val1 = 2 * s->rate_hz;
    ret = sensor_attr_set(bmi270_dev, SENSOR_CHAN_GYRO_XYZ, SENSOR_ATTR_SAMPLING_FREQUENCY, &attr);
  }
  if (!ret) {
    attr.val1 = 2;
    ret = sensor_attr_set(bmi270_dev, SENSOR_CHAN_GYRO_XYZ, SENSOR_ATTR_OVERSAMPLING, &attr);
  }
  return ret;
}

/* UART test-mode diagnostics; never consulted by the sample path. */
static struct k_spinlock diag_lock;
static bool imu_running;
static struct {
  uint16_t imu_valid, imu_invalid;
  uint16_t audio_blocks, audio_gaps, slab_drops;
  uint16_t mic_peak;
  uint64_t mic_sum_sq;
  uint32_t mic_samples;
} diag;

static inline uint16_t diag_inc(uint16_t value)
{
  return value == UINT16_MAX ? value : (uint16_t)(value + 1U);
}

static void imu_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  k_spinlock_key_t setup_key = k_spin_lock(&imu_lock);
  struct imu_setup applied = imu_requested;
  k_spin_unlock(&imu_lock, setup_key);
  uint32_t period_ms = 1000U / applied.rate_hz;
  k_timer_start(&imu_timer, K_NO_WAIT, K_MSEC(period_ms));
  int64_t next_report = 0;
  uint32_t valid_readings = 0, invalid_readings = 0;
  uint32_t last_sample_ms = 0;
  while (1) {
    k_timer_status_sync(&imu_timer);
    setup_key = k_spin_lock(&imu_lock);
    struct imu_setup wanted = imu_requested;
    k_spin_unlock(&imu_lock, setup_key);
    if (wanted.rate_hz != applied.rate_hz || wanted.accel_g != applied.accel_g
        || wanted.gyro_dps != applied.gyro_dps) {
      int setup_ret = imu_apply(&wanted);
      LOG_INF("BMI270 reconfigurado: %u Hz, accel +/-%u g, gyro +/-%u dps: %d", wanted.rate_hz, wanted.accel_g,
          wanted.gyro_dps, setup_ret);
      applied = wanted; /* No retry loop on failure; the next request retries. */
      period_ms = 1000U / applied.rate_hz;
      k_msleep(50); /* gyro startup after ODR change */
      k_timer_start(&imu_timer, K_MSEC(period_ms), K_MSEC(period_ms));
      last_sample_ms = 0;
      continue;
    }
    uint32_t sample_ms = k_uptime_get_32();
    float dt_s = last_sample_ms ? (float)(sample_ms - last_sample_ms) * 0.001f : (float)period_ms * 0.001f;
    last_sample_ms = sample_ms;
    struct sensor_value accel[3], gyro[3];
    bool valid = sensor_sample_fetch(bmi270_dev) == 0
        && sensor_channel_get(bmi270_dev, SENSOR_CHAN_ACCEL_XYZ, accel) == 0
        && sensor_channel_get(bmi270_dev, SENSOR_CHAN_GYRO_XYZ, gyro) == 0;
    int16_t pitch = 0, roll = 0, yaw = 0;
    float ax = 0, ay = 0, az = 0;
    float gx = 0, gy = 0, gz = 0;
    if (valid) {
      ax = sensor_value_to_double(&accel[0]);
      ay = sensor_value_to_double(&accel[1]);
      az = sensor_value_to_double(&accel[2]);
      gx = sensor_value_to_double(&gyro[0]);
      gy = sensor_value_to_double(&gyro[1]);
      gz = sensor_value_to_double(&gyro[2]);
      valid = isfinite(ax) && isfinite(ay) && isfinite(az) && isfinite(gx) && isfinite(gy) && isfinite(gz)
          && ax * ax + ay * ay + az * az > 0.01f;
    }
    orc_controls_imu(ax, ay, az, gx, gy, gz, dt_s, valid, &pitch, &roll, &yaw);
    k_spinlock_key_t key = k_spin_lock(&imu_lock);
    imu_state.sampled_ms = sample_ms;
    imu_state.pitch = pitch;
    imu_state.roll = roll;
    imu_state.yaw = yaw;
    imu_state.valid = valid;
    k_spin_unlock(&imu_lock, key);
    key = k_spin_lock(&diag_lock);
    if (valid)
      diag.imu_valid = diag_inc(diag.imu_valid);
    else
      diag.imu_invalid = diag_inc(diag.imu_invalid);
    k_spin_unlock(&diag_lock, key);
    if (valid)
      ++valid_readings;
    else
      ++invalid_readings;
    int64_t now = k_uptime_get();
    if (now >= next_report) {
      LOG_INF("IMU real %u Hz (6 eixos): validas=%u invalidas=%u pitch=%d roll=%d yaw=%d", applied.rate_hz,
          valid_readings, invalid_readings, pitch, roll, yaw);
      valid_readings = invalid_readings = 0;
      next_report = now + 5000;
    }
  }
}
static K_THREAD_STACK_DEFINE(imu_stack, 2048);
static struct k_thread imu_thread_data;

uint32_t sensor_hub_generation_get(void)
{
  return (uint32_t)atomic_get(&stream_generation);
}

int sensor_hub_submit_semg_block(const struct sensor_semg_block* block)
{
  if (!block)
    return -EINVAL;
  /* Never mix a physical ADC source with synthetic acquisition. */
  if (IS_ENABLED(CONFIG_ORC_SEMG_SIMULATION))
    return -EBUSY;
  if (!sensor_hub_is_running())
    return -EAGAIN;
  if (block->generation != sensor_hub_generation_get())
    return -ESTALE;
  const struct orc_profile* profile = orc_profile_get((enum orc_profile_id)(block->generation & ORC_PROFILE_MASK));
  if (!profile || block->sample_count != profile->semg_samples)
    return -EINVAL;
  return k_msgq_put(&semg_blocks, block, K_NO_WAIT) == 0 ? 0 : -ENOBUFS;
}

/* 50 x ~400 B = 1 s of 20 ms packets (packets now carry up to 80 PCM16 mic samples). */
#define SENSOR_PACKET_BLOCK_COUNT 50
K_MEM_SLAB_DEFINE(sensor_packet_slab, sizeof(struct sensor_packet_t), SENSOR_PACKET_BLOCK_COUNT, 4);
K_FIFO_DEFINE(sensor_data_fifo);

static void purge_pending_packets(void)
{
  /* FIFO removal is atomic against the sender. A locally held old block is
   * rejected by its generation before notify; never free another owner's block.
   */
  struct sensor_packet_t* packet;
  while ((packet = k_fifo_get(&sensor_data_fifo, K_NO_WAIT)) != NULL)
    k_mem_slab_free(&sensor_packet_slab, packet);
  k_msgq_purge(&semg_blocks);
}

static uint32_t next_generation(enum orc_profile_id id)
{
  /* Unsigned wrap is defined; bit 0 binds profile and epoch in one atomic word. */
  return ((sensor_hub_generation_get() + 2U) & ~ORC_PROFILE_MASK) | (uint32_t)id;
}

void sensor_hub_status_get(struct sensor_hub_status* status)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  status->generation = sensor_hub_generation_get();
  status->profile = orc_profile_get((enum orc_profile_id)(status->generation & ORC_PROFILE_MASK));
  status->streaming = sensor_hub_is_running();
  k_mutex_unlock(&control_lock);
}

/* The LINE IN block ends up to one 2 ms chunk plus the DMA offset after the microphone block. */
#define SEMG_WAIT_MS (IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG) ? 10 : 4)
#define SENSOR_HUB_STACK_SIZE 2048
/* Let Bluetooth RX (8) and its long workqueue (10) run before the producer. */
#define SENSOR_HUB_PRIORITY 12
BUILD_ASSERT(SENSOR_HUB_PRIORITY < CONFIG_NUM_PREEMPT_PRIORITIES);
#ifdef CONFIG_BT /* Test mode (CONFIG_ORC_UART_LINK) builds without Bluetooth. */
BUILD_ASSERT(SENSOR_HUB_PRIORITY > CONFIG_BT_RX_PRIO);
BUILD_ASSERT(SENSOR_HUB_PRIORITY > CONFIG_BT_LONG_WQ_PRIO);
#endif

static K_THREAD_STACK_DEFINE(sensor_hub_stack, SENSOR_HUB_STACK_SIZE);
static struct k_thread sensor_hub_thread_data;
void sensor_hub_thread(void* p1, void* p2, void* p3);

int sensor_hub_init(void)
{
  LOG_INF("Inicializando Sensor Hub: slab=%u blocos, prioridade=%d", SENSOR_PACKET_BLOCK_COUNT, SENSOR_HUB_PRIORITY);
  LOG_INF("Perfis ORC: ECO%s; inicial=ECO; selecao apenas com stream parado",
      IS_ENABLED(CONFIG_ORC_MULTIMODE) ? " + PRECISION" : " somente");

  /* A codec failure must not hide the other sensors: the IMU and SAADC are still
   * initialized so the UART DIAG can report them. Without audio there is no capture
   * epoch, so START fails (board_audio_reset_stream) and the producer thread is skipped. */
  int audio_ret = board_audio_init();
  if (audio_ret) {
    LOG_ERR("Falha ao inicializar captura de audio: %d; IMU e SAADC seguem para diagnostico", audio_ret);
  }

  int ret;
#ifndef CONFIG_ORC_SEMG_SIMULATION
  ret = semg_adc_init();
  if (ret) {
    LOG_ERR("Falha ao inicializar sEMG: %d; stream seguira sem SENSOR_FLAG_SEMG", ret);
  }
#endif

  bmi270_dev = DEVICE_DT_GET(DT_ALIAS(imu_dev));
  LOG_INF("BMI270 real: bus=%s endereco=0x%02x; polling 50 Hz (accel 50 Hz + gyro 100 Hz/1000 dps), sem IRQ",
      bmi270_bus.bus->name, bmi270_bus.addr);
  if (!bmi270_dev || !device_is_ready(bmi270_dev)) {
    LOG_WRN("BMI270 nao inicializado. Conferir SDA/SCL, alimentacao e endereco 0x%02x.", bmi270_bus.addr);
    /* A bounded, read-only identity probe separates wiring/address failures
     * from driver/config-upload failures.
     * Never fabricate valid tilt values.
     */
    uint8_t chip_id = 0;
    int probe = i2c_is_ready_dt(&bmi270_bus) ? i2c_reg_read_byte_dt(&bmi270_bus, 0x00, &chip_id) : -ENODEV;
    LOG_WRN("BMI270 CHIP_ID (0x%02x): ret=%d id=0x%02x esperado=0x24; IMU indisponivel", bmi270_bus.addr, probe, chip_id);
    if (probe != 0 && i2c_is_ready_dt(&bmi270_bus)) {
      uint8_t alt_addr = bmi270_bus.addr ^ 0x01U;
      uint8_t alt_id = 0;
      if (i2c_reg_read_byte(bmi270_bus.bus, alt_addr, 0x00, &alt_id) == 0) {
        LOG_WRN("IMU respondeu no endereco alternativo 0x%02x (CHIP_ID=0x%02x)!", alt_addr, alt_id);
      }
    }
  } else {
    LOG_INF("IMU REAL Bosch BMI270 detectado e pronto.");

    /* Default 50 Hz: accel 50 Hz/+-8 g, gyro 100 Hz (BMI270_GYR_FILT_PERF_OPT + NOISE_PERF in
     * the Zephyr driver, OSR2 ~20.8 Hz bandwidth)/+-1000 dps; reconfigurable over UART. */
    ret = imu_apply(&imu_requested);
    if (ret) {
      LOG_ERR("BMI270: falha ao configurar 6 eixos (accel 50 Hz + gyro 100 Hz/1000 dps): %d", ret);
    } else {
      /* BMI270 gyro suspend-to-normal startup requires 45 ms before first valid sample. */
      k_msleep(50);
      k_thread_create(&imu_thread_data, imu_stack, K_THREAD_STACK_SIZEOF(imu_stack), imu_thread, NULL, NULL, NULL, 13,
          0, K_NO_WAIT);
      k_thread_name_set(&imu_thread_data, "IMU_50Hz");
      imu_running = true;
    }
  }

  if (audio_ret)
    return audio_ret;

  k_thread_create(&sensor_hub_thread_data, sensor_hub_stack, K_THREAD_STACK_SIZEOF(sensor_hub_stack),
      (k_thread_entry_t)sensor_hub_thread, NULL, NULL, NULL, SENSOR_HUB_PRIORITY, 0, K_NO_WAIT);

  k_thread_name_set(&sensor_hub_thread_data, "SensorHub_Thread");
#ifdef CONFIG_ORC_SEMG_SIMULATION
  LOG_WRN("ECO sEMG SIMULADO: 2x1500 Hz/12bit no BLE, modo=%d (%s); microfone e IMU reais",
      CONFIG_ORC_SEMG_SIMULATION_MODE, semg_sim_mode_name());
#endif
  return 0;
}

void sensor_hub_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  struct board_audio_block audio;
  uint32_t packet_counter = 0;
  uint32_t last_imu_ms = UINT32_MAX;
  uint32_t generation = sensor_hub_generation_get();
  int64_t last_warning = -1000;
  uint32_t slab_drops = 0;
  /* At 4 kHz one 20 ms packet joins two consecutive 40-sample capture blocks. */
  int16_t mic_accum[SENSOR_HUB_SAMPLES_PER_PACKET];
  uint8_t mic_have = 0;

  while (1) {
    /* I2S determines the sample rate. Drain even when BLE is stopped. */
    /* ECO FIR priming plus the first block takes about 108 ms after reset. */
    int ret = board_audio_read_capture(&audio, K_MSEC(200));
    if (ret) {
      mic_have = 0; /* never join blocks across a gap or an epoch purge */
      if (ret != -ENOMSG) {
        orc_controls_audio_gap();
        k_spinlock_key_t dkey = k_spin_lock(&diag_lock);
        diag.audio_gaps = diag_inc(diag.audio_gaps);
        k_spin_unlock(&diag_lock, dkey);
      }
      if (ret == -ENOMSG)
        continue; /* The ISR intentionally purged an old capture epoch. */
      if (atomic_get(&is_streaming) && k_uptime_get() - last_warning >= 1000) {
        LOG_WRN("Captura de audio sem bloco valido: %d", ret);
        last_warning = k_uptime_get();
      }
      if (ret == -EIO) {
        k_msleep(20);
      }
      if (ret == -EOVERFLOW) {
        ++packet_counter; /* A sequence gap signals loss to the receiver. */
      }
      continue;
    }
    /* A configuration/B4 event must not let an old-filter block enter a
     * newly started gate calibration after its generation check. */
    k_mutex_lock(&control_lock, K_FOREVER);
    uint32_t current_generation = sensor_hub_generation_get();
    if (current_generation != generation) {
      generation = current_generation;
      packet_counter = 0;
      last_imu_ms = UINT32_MAX;
      mic_have = 0;
    }
    if (audio.generation != generation) {
      k_mutex_unlock(&control_lock);
      continue;
    }
    const struct orc_profile* profile = orc_profile_get((enum orc_profile_id)(generation & ORC_PROFILE_MASK));
    if (!profile) {
      k_mutex_unlock(&control_lock);
      continue;
    }
    /* Diagnostic mic level from filtered PCM16, measured before the gate. */
    uint16_t block_peak = 0;
    uint64_t block_sum_sq = 0;
    for (size_t i = 0; i < BOARD_AUDIO_BLOCK_SAMPLES; ++i) {
      int32_t v = audio.samples[i];
      uint32_t mag = (uint32_t)(v < 0 ? -v : v);
      block_peak = (uint16_t)MAX(block_peak, MIN(mag, (uint32_t)INT16_MAX));
      block_sum_sq += (uint64_t)((int64_t)v * v);
    }
    k_spinlock_key_t dkey = k_spin_lock(&diag_lock);
    diag.audio_blocks = diag_inc(diag.audio_blocks);
    diag.mic_peak = MAX(diag.mic_peak, block_peak);
    diag.mic_sum_sq += block_sum_sq;
    diag.mic_samples += BOARD_AUDIO_BLOCK_SAMPLES;
    k_spin_unlock(&diag_lock, dkey);
    /* Capture remains active while stopped so pre-START calibration sees real PCM. */
    orc_controls_audio(audio.samples, BOARD_AUDIO_BLOCK_SAMPLES, profile->mic_rate_hz);
    k_mutex_unlock(&control_lock);
    if (!atomic_get(&is_streaming)) {
      mic_have = 0;
      continue;
    }
    if (mic_have + BOARD_AUDIO_BLOCK_SAMPLES > ARRAY_SIZE(mic_accum))
      mic_have = 0; /* Unreachable with valid profiles; never write past mic_accum. */
    memcpy(mic_accum + mic_have, audio.samples, sizeof(audio.samples));
    mic_have += BOARD_AUDIO_BLOCK_SAMPLES;
    if (mic_have < profile->mic_samples)
      continue;
    mic_have = 0;

    uint32_t sequence = packet_counter++;
    struct sensor_packet_t* packet;
    if (k_mem_slab_alloc(&sensor_packet_slab, (void**)&packet, K_NO_WAIT)) {
#ifndef CONFIG_ORC_SEMG_SIMULATION
      struct sensor_semg_block dropped_emg;
      (void)k_msgq_get(&semg_blocks, &dropped_emg, K_NO_WAIT);
#endif
      ++slab_drops;
      dkey = k_spin_lock(&diag_lock);
      diag.slab_drops = diag_inc(diag.slab_drops);
      k_spin_unlock(&diag_lock, dkey);
      if (k_uptime_get() - last_warning >= 1000) {
        LOG_WRN("Fila BLE cheia (%s): slab=%u/%u, descartes=%u blocos de %u ms", profile->name,
            k_mem_slab_num_used_get(&sensor_packet_slab), SENSOR_PACKET_BLOCK_COUNT, slab_drops, profile->block_ms);
        last_warning = k_uptime_get();
      }
      continue;
    }

    memset(packet, 0, sizeof(*packet));
    packet->sequence_number = sequence;
    packet->captured_ms = k_uptime_get_32(); /* Readout time, not a hardware timestamp. */
    packet->generation = (uint32_t)generation;
    packet->mic_samples = profile->mic_samples;
    packet->mic_bits = profile->mic_bits;
    packet->semg_samples = profile->semg_samples;
    packet->semg_bits = profile->semg_bits;
    packet->imu_rate_hz = sensor_config.imu_rate_hz;
    packet->flags = SENSOR_FLAG_AUDIO | SENSOR_FLAG_IMU_YAW;
    if (profile->id == ORC_PROFILE_PRECISION)
      packet->flags |= SENSOR_FLAG_PRECISION;
    packet->imu_age_ms = UINT16_MAX;
    k_spinlock_key_t key = k_spin_lock(&imu_lock);
    uint32_t age = packet->captured_ms - imu_state.sampled_ms;
    if (imu_state.valid && age <= 100) {
      packet->flags |= SENSOR_FLAG_IMU_VALID;
      if (imu_state.sampled_ms != last_imu_ms)
        packet->flags |= SENSOR_FLAG_IMU_NEW;
      last_imu_ms = imu_state.sampled_ms;
      packet->pitch = imu_state.pitch;
      packet->roll = imu_state.roll;
      packet->yaw = imu_state.yaw;
      packet->imu_age_ms = age;
    }
    k_spin_unlock(&imu_lock, key);
    /* PCM16 kept; the UART link quantizes to mic_bits on the wire. */
    memcpy(packet->mic, mic_accum, profile->mic_samples * sizeof(mic_accum[0]));
#ifdef CONFIG_ORC_SEMG_SIMULATION
    /* Derive phase from sequence so dropped blocks advance both signals. */
    packet->semg_first_sample = sequence * profile->semg_samples;
    semg_sim_fill_profile(profile, packet->semg_first_sample, packet->semg);
    packet->flags |= SENSOR_FLAG_SEMG;
#else
    uint32_t expected_first = sequence * profile->semg_samples;
    struct sensor_semg_block emg;
    bool waited = false;
    while (true) {
      int emg_ret = k_msgq_get(&semg_blocks, &emg, K_NO_WAIT);
      if (emg_ret != 0 && semg_adc_is_ready() && !waited) {
        waited = true;
        emg_ret = k_msgq_get(&semg_blocks, &emg, K_MSEC(SEMG_WAIT_MS));
      }
      if (emg_ret != 0)
        break;
      if (emg.generation != packet->generation || emg.sample_count != profile->semg_samples)
        continue;
      if ((int32_t)(emg.first_sample - expected_first) < 0)
        continue;
      packet->flags |= SENSOR_FLAG_SEMG;
      packet->semg_first_sample = emg.first_sample;
      memcpy(packet->semg, emg.samples, profile->semg_samples * sizeof(emg.samples[0]));
      semg_adc_on_block_consumed(waited);
      break;
    }
#endif
    if (atomic_get(&is_streaming) && generation == sensor_hub_generation_get()) {
      k_fifo_put(&sensor_data_fifo, packet);
    } else {
      k_mem_slab_free(&sensor_packet_slab, packet);
    }
  }
}

void sensor_hub_settings_get(uint8_t value[SENSOR_SETTINGS_SIZE])
{
  k_mutex_lock(&control_lock, K_FOREVER);
  uint32_t generation = sensor_hub_generation_get();
  enum orc_profile_id profile = generation & ORC_PROFILE_MASK;
  uint16_t low, high;
  board_audio_bandpass_get(profile, &low, &high);
  value[0] = 1;
  value[1] = profile;
  value[2] = orc_controls_gate_percent_get();
  value[3] = 0; /* Reserved; settings apply before new-generation audio is released. */
  sys_put_le16(low, value + 4);
  sys_put_le16(high, value + 6);
  sys_put_le16(settings_revision, value + 8);
  sys_put_le16((uint16_t)generation, value + 10);
  k_mutex_unlock(&control_lock);
}

int sensor_hub_settings_set(uint8_t profile_id, uint16_t low, uint16_t high, uint8_t percent)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  int err = 0;
  enum orc_profile_id profile = sensor_hub_generation_get() & ORC_PROFILE_MASK;
  if (sensor_hub_is_running() || orc_controls_calibrating()) {
    err = -EBUSY;
    goto done;
  }
  if (profile_id != profile || percent < 1 || percent > 100) {
    err = -EINVAL;
    goto done;
  }
  uint16_t previous_low, previous_high;
  board_audio_bandpass_get(profile, &previous_low, &previous_high);
  bool changed = low != previous_low || high != previous_high;
  uint32_t generation = changed ? next_generation(profile) : sensor_hub_generation_get();
  err = board_audio_bandpass_set(profile, low, high, generation);
  if (err)
    goto done;
  orc_controls_gate_percent_set(percent, changed);
  if (changed) {
    purge_pending_packets();
    atomic_set(&stream_generation, (atomic_val_t)generation);
  }
  ++settings_revision;
  LOG_INF("Config mic aceita: %u-%u Hz, gate=%u%%; recalibrar=%u", low, high, percent, changed);
done:
  k_mutex_unlock(&control_lock);
  return err;
}

void sensor_hub_config_get(struct orc_sensor_config* out)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  *out = sensor_config;
  out->mic_rate_hz = orc_profile_get(sensor_hub_generation_get() & ORC_PROFILE_MASK)->mic_rate_hz;
  out->line_pga_db = board_audio_get_pga_gain(); /* VOL+/VOL- also change it */
  out->mic_digital_db = board_audio_get_digital_gain();
#ifndef CONFIG_ORC_SEMG_SIMULATION
  out->semg_gain = semg_adc_get_gain();
#endif
  k_mutex_unlock(&control_lock);
}

int sensor_hub_config_set(const struct orc_sensor_config* in)
{
  int err = orc_config_validate(in);
  if (err)
    return err;
  k_mutex_lock(&control_lock, K_FOREVER);
  /* Snapshot under the same (recursive) lock as the comparison and the writes, so a
   * concurrent START or profile change cannot slip between "read current" and "apply". */
  struct orc_sensor_config cur;
  sensor_hub_config_get(&cur);
  bool structural = in->mic_rate_hz != cur.mic_rate_hz || in->mic_bits != cur.mic_bits
      || in->semg_rate_hz != cur.semg_rate_hz || in->semg_bits != cur.semg_bits || in->imu_rate_hz != cur.imu_rate_hz
      || in->accel_range_g != cur.accel_range_g || in->gyro_range_dps != cur.gyro_range_dps;
  if (structural && (sensor_hub_is_running() || orc_controls_calibrating())) {
    err = -EBUSY;
    goto done;
  }
  /* Gains: live, even while streaming (a step in amplitude, no new generation). */
  if (in->line_pga_db != cur.line_pga_db)
    err = board_audio_set_pga_gain(in->line_pga_db);
  if (!err && in->mic_digital_db != cur.mic_digital_db)
    err = board_audio_set_digital_gain(in->mic_digital_db);
  if (err)
    goto done;
#ifndef CONFIG_ORC_SEMG_SIMULATION
  semg_adc_set_gain(in->semg_gain);
#endif
  if (structural) {
    enum orc_profile_id id = in->mic_rate_hz == 4000 ? ORC_PROFILE_PRECISION : ORC_PROFILE_ECO;
    bool chain_changed = (uint32_t)id != (sensor_hub_generation_get() & ORC_PROFILE_MASK);
    uint32_t generation = next_generation(id);
    err = board_audio_reset_stream(generation);
    if (err)
      goto done;
    orc_profile_configure(in->mic_bits, in->semg_rate_hz, in->semg_bits);
    k_spinlock_key_t key = k_spin_lock(&imu_lock);
    imu_requested = (struct imu_setup) {
      .rate_hz = in->imu_rate_hz, .accel_g = in->accel_range_g, .gyro_dps = in->gyro_range_dps
    };
    k_spin_unlock(&imu_lock, key);
    if (chain_changed)
      orc_controls_reset_gate(); /* A threshold belongs to the selected FIR/rate. */
    purge_pending_packets();
    atomic_set(&stream_generation, (atomic_val_t)generation);
  }
  sensor_config = *in;
  ++settings_revision;
  LOG_INF("Config sensores: mic %u Hz/%u bit, LINE IN PGA %u dB, mic dig %+d dB | sEMG %u Hz/%u bit x%u | IMU %u Hz %u g %u dps%s",
      in->mic_rate_hz, in->mic_bits, in->line_pga_db, in->mic_digital_db, in->semg_rate_hz, in->semg_bits,
      in->semg_gain, in->imu_rate_hz, in->accel_range_g, in->gyro_range_dps, structural ? " (nova sessao)" : "");
done:
  k_mutex_unlock(&control_lock);
  return err;
}

int sensor_hub_gate_toggle(void)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  const struct orc_profile* profile = orc_profile_get(sensor_hub_generation_get() & ORC_PROFILE_MASK);
  int ret = orc_controls_gate_toggle(sensor_hub_is_running(), profile->mic_rate_hz);
  k_mutex_unlock(&control_lock);
  return ret;
}

int sensor_hub_start(void)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  if (orc_controls_calibrating()) {
    k_mutex_unlock(&control_lock);
    LOG_WRN("START recusado: aguarde os 500 ms de calibracao do gate");
    return -EBUSY;
  }
  if (sensor_hub_is_running()) {
    k_mutex_unlock(&control_lock);
    return 0;
  }
  const struct orc_profile* profile
      = orc_profile_get((enum orc_profile_id)(sensor_hub_generation_get() & ORC_PROFILE_MASK));
  uint32_t generation = next_generation(profile->id);
#ifndef CONFIG_ORC_SEMG_SIMULATION
  semg_adc_arm(generation, profile);
#endif
  int ret = board_audio_reset_stream(generation);
  if (ret) {
#ifndef CONFIG_ORC_SEMG_SIMULATION
    semg_adc_stop();
#endif
    k_mutex_unlock(&control_lock);
    return ret;
  }
  purge_pending_packets();
  atomic_set(&stream_generation, (atomic_val_t)generation);
  atomic_set(&is_streaming, 1);
  k_mutex_unlock(&control_lock);
  LOG_INF("START %s: mic=%u Hz/%ubit sEMG(L-R)=%u Hz/%ubit IMU=%u Hz bloco=%u ms sessao=%u", profile->name,
      profile->mic_rate_hz, profile->mic_bits, profile->semg_rate_hz, profile->semg_bits, sensor_config.imu_rate_hz,
      profile->block_ms, generation);
#ifdef CONFIG_ORC_SEMG_SIMULATION
  LOG_WRN("START com sEMG SIMULADO: %s; LZ4 + BLE reais", semg_sim_mode_name());
#else
  LOG_INF("START com sEMG real (%s): %s", semg_adc_is_ready() ? "ativo" : "indisponivel",
      IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG) ? "LINE IN, TIP - RING" : "SAADC, P0.04 (A0) - P0.07 (A3)");
#endif
  return 0;
}

int sensor_hub_stop(void)
{
  k_mutex_lock(&control_lock, K_FOREVER);
  atomic_clear(&is_streaming);
#ifndef CONFIG_ORC_SEMG_SIMULATION
  semg_adc_stop();
#endif
  enum orc_profile_id id = (enum orc_profile_id)(sensor_hub_generation_get() & ORC_PROFILE_MASK);
  uint32_t generation = next_generation(id);
  board_audio_reset_stream(generation);
  atomic_set(&stream_generation, (atomic_val_t)generation);
  purge_pending_packets();
  k_mutex_unlock(&control_lock);
  return 0;
}

int sensor_hub_set_profile(enum orc_profile_id id)
{
  const struct orc_profile* profile = orc_profile_get(id);
  if (!profile)
    return -ENOTSUP;
  k_mutex_lock(&control_lock, K_FOREVER);
  if (sensor_hub_is_running()) {
    k_mutex_unlock(&control_lock);
    return -EBUSY;
  }
  if ((sensor_hub_generation_get() & ORC_PROFILE_MASK) == (uint32_t)id) {
    k_mutex_unlock(&control_lock);
    return 0;
  }
  uint32_t generation = next_generation(id);
  int ret = board_audio_reset_stream(generation);
  if (!ret) {
    orc_controls_reset_gate(); /* A threshold belongs to the selected FIR/rate. */
    purge_pending_packets();
    atomic_set(&stream_generation, (atomic_val_t)generation);
  }
  k_mutex_unlock(&control_lock);
  if (!ret) {
    uint16_t low, high;
    board_audio_bandpass_get(id, &low, &high);
    LOG_INF("Perfil selecionado: %s; stream parado; banda %u-%u Hz", profile->name, low, high);
  }
  return ret;
}

void sensor_hub_diag_take(struct sensor_hub_diag* out)
{
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  out->streaming = sensor_hub_is_running();
  out->profile = (uint8_t)(sensor_hub_generation_get() & ORC_PROFILE_MASK);
  out->imu_present = imu_running;
  out->imu_age_ms = UINT16_MAX;
  uint32_t now = k_uptime_get_32();
  k_spinlock_key_t key = k_spin_lock(&imu_lock);
  if (imu_running && imu_state.sampled_ms) {
    uint32_t age = now - imu_state.sampled_ms;
    out->imu_age_ms = (uint16_t)MIN(age, (uint32_t)(UINT16_MAX - 1U));
    out->imu_valid = imu_state.valid && age <= 100U;
    out->pitch = imu_state.pitch;
    out->roll = imu_state.roll;
    out->yaw = imu_state.yaw;
  }
  k_spin_unlock(&imu_lock, key);
  key = k_spin_lock(&diag_lock);
  out->imu_valid_count = diag.imu_valid;
  out->imu_invalid_count = diag.imu_invalid;
  out->audio_blocks = diag.audio_blocks;
  out->audio_gaps = diag.audio_gaps;
  out->slab_drops = diag.slab_drops;
  out->mic_peak = diag.mic_peak;
  uint64_t sum_sq = diag.mic_sum_sq;
  uint32_t samples = diag.mic_samples;
  memset(&diag, 0, sizeof(diag));
  k_spin_unlock(&diag_lock, key);
  out->mic_rms = samples ? (uint16_t)MIN(sqrtf((float)((double)sum_sq / samples)), (float)INT16_MAX) : 0U;
}

bool sensor_hub_is_running(void)
{
  return atomic_get(&is_streaming) != 0;
}
