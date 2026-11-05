/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "ble_telemetry.h"
#include "lz4.h"
#include "orc_controls.h"
#include "sensor_hub.h"

#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(ble_telemetry, CONFIG_LOG_DEFAULT_LEVEL);

#define BLE_TELEMETRY_THREAD_STACK_SIZE 20480
/* Host RX (8) and long workqueue (10) must preempt the application sender. */
#define BLE_TELEMETRY_THREAD_PRIORITY 11
BUILD_ASSERT(BLE_TELEMETRY_THREAD_PRIORITY < CONFIG_NUM_PREEMPT_PRIORITIES);
BUILD_ASSERT(BLE_TELEMETRY_THREAD_PRIORITY > CONFIG_BT_RX_PRIO);
BUILD_ASSERT(BLE_TELEMETRY_THREAD_PRIORITY > CONFIG_BT_LONG_WQ_PRIO);

/* Referencia de memoria do slab de pacotes do sensor_hub */
extern struct k_mem_slab sensor_packet_slab;

/* Optional indicator for missing IMU data. */
#if DT_NODE_EXISTS(DT_ALIAS(error_led))
static const struct gpio_dt_spec error_led_dev = GPIO_DT_SPEC_GET(DT_ALIAS(error_led), gpios);
#define HAS_ERROR_LED 1
#else
#define HAS_ERROR_LED 0
#endif

static struct bt_conn* current_conn = NULL;
static bool notify_enabled = false;
static struct k_spinlock conn_lock;

/* Retain the connection across a possibly blocking send and disconnect. */
static struct bt_conn* telemetry_conn_get(void)
{
  k_spinlock_key_t key = k_spin_lock(&conn_lock);
  struct bt_conn* conn = current_conn && notify_enabled ? bt_conn_ref(current_conn) : NULL;
  k_spin_unlock(&conn_lock, key);
  return conn;
}

/* =========================================================================
 * Callbacks do Servico GATT
 * ========================================================================= */
static void telemetry_ccc_cfg_changed(const struct bt_gatt_attr* attr, uint16_t value)
{
  ARG_UNUSED(attr);
  bool enabled = (value == BT_GATT_CCC_NOTIFY);
  k_spinlock_key_t key = k_spin_lock(&conn_lock);
  notify_enabled = enabled;
  k_spin_unlock(&conn_lock, key);
  if (!enabled)
    sensor_hub_stop();
  LOG_INF("Notificacoes de telemetria: %s", enabled ? "ATIVADAS" : "DESATIVADAS");
}

static ssize_t write_control_handler(struct bt_conn* conn, const struct bt_gatt_attr* attr, const void* buf,
    uint16_t len, uint16_t offset, uint8_t flags)
{
  ARG_UNUSED(attr);
  if (offset)
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
  ARG_UNUSED(flags);

  if (len == 0) {
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
  }

  const uint8_t* data = buf;
  uint8_t command = data[0];
  if (len != (command == BLE_CTRL_CMD_SET_PROFILE ? 2U : 1U))
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);

  switch (command) {
  case BLE_CTRL_CMD_START_TEST: {
    LOG_INF("Comando BLE recebido: [0x01 - INICIAR TESTE]");
    struct sensor_hub_status status;
    sensor_hub_status_get(&status);
    uint16_t required_mtu = status.profile->max_payload + 3U;
    if (bt_gatt_get_mtu(conn) < required_mtu) {
      LOG_ERR("START %s recusado: MTU=%u, necessario >=%u", status.profile->name, bt_gatt_get_mtu(conn), required_mtu);
      return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
    }
    k_spinlock_key_t key = k_spin_lock(&conn_lock);
    bool subscribed = notify_enabled;
    k_spin_unlock(&conn_lock, key);
    if (!subscribed)
      return BT_GATT_ERR(BT_ATT_ERR_CCC_IMPROPER_CONF);
    struct bt_conn_info info;
    if (bt_conn_get_info(conn, &info) == 0) {
      LOG_INF("BLE START: MTU=%u intervalo=%u us PHY_TX=%u DLE_TX=%u", bt_gatt_get_mtu(conn), info.le.interval_us,
          info.le.phy ? info.le.phy->tx_phy : 0, info.le.data_len ? info.le.data_len->tx_max_len : 0);
    }
    if (sensor_hub_start())
      return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    break;
  }

  case BLE_CTRL_CMD_STOP_TEST:
    LOG_INF("Comando BLE recebido: [0x02 - PARAR TESTE]");
    sensor_hub_stop();
    break;

  case BLE_CTRL_CMD_SET_PROFILE: {
    int ret = sensor_hub_set_profile((enum orc_profile_id)data[1]);
    if (ret) {
      LOG_WRN("Perfil %u recusado: %d (STOP antes da troca)", data[1], ret);
      if (ret == -EBUSY)
        return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
      if (ret == -ENOTSUP)
        return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
      return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }
    break;
  }

  default:
    LOG_WRN("Comando BLE desconhecido: 0x%02X", command);
    return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
  }

  return len;
}

static ssize_t read_control_handler(
    struct bt_conn* conn, const struct bt_gatt_attr* attr, void* buf, uint16_t len, uint16_t offset)
{
  struct sensor_hub_status status;
  sensor_hub_status_get(&status);
  const struct orc_profile* profile = status.profile;
  /* One 20-byte response also fits a default ATT MTU of 23. */
  uint8_t value[20] = { 1, orc_profile_supported_mask(), (uint8_t)profile->id, status.streaming ? 1 : 0,
    profile->wire_version, profile->block_ms };
  sys_put_le16(profile->mic_rate_hz, value + 6);
  sys_put_le16(profile->semg_rate_hz, value + 8);
  value[10] = 8;
  value[11] = profile->semg_bits;
  value[12] = ORC_MIC_SAMPLES;
  value[13] = profile->semg_samples;
  sys_put_le16(50, value + 14);
  sys_put_le16(profile->max_payload, value + 16);
  sys_put_le16((uint16_t)status.generation, value + 18);
  return bt_gatt_attr_read(conn, attr, buf, len, offset, value, sizeof(value));
}

static ssize_t read_features_handler(
    struct bt_conn* conn, const struct bt_gatt_attr* attr, void* buf, uint16_t len, uint16_t offset)
{
  uint8_t value[ORC_CONTROLS_STATUS_SIZE];
  orc_controls_status(value);
  return bt_gatt_attr_read(conn, attr, buf, len, offset, value, sizeof(value));
}

static ssize_t read_settings_handler(
    struct bt_conn* conn, const struct bt_gatt_attr* attr, void* buf, uint16_t len, uint16_t offset)
{
  uint8_t value[SENSOR_SETTINGS_SIZE];
  sensor_hub_settings_get(value);
  return bt_gatt_attr_read(conn, attr, buf, len, offset, value, sizeof(value));
}

static ssize_t write_settings_handler(struct bt_conn* conn, const struct bt_gatt_attr* attr, const void* buf,
    uint16_t len, uint16_t offset, uint8_t flags)
{
  ARG_UNUSED(conn);
  ARG_UNUSED(attr);
  if (offset)
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
  if (flags & BT_GATT_WRITE_FLAG_PREPARE)
    return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
  if (len != 8)
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
  const uint8_t* data = buf;
  if (data[0] != 1 || data[7] != 0)
    return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
  int err = sensor_hub_settings_set(data[1], sys_get_le16(data + 2), sys_get_le16(data + 4), data[6]);
  if (err == -EBUSY)
    return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
  if (err == -EINVAL)
    return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
  return err ? BT_GATT_ERR(BT_ATT_ERR_UNLIKELY) : len;
}

/* =========================================================================
 * Declaracao da Tabela GATT
 * ========================================================================= */
BT_GATT_SERVICE_DEFINE(tiresias_svc, BT_GATT_PRIMARY_SERVICE(BT_UUID_TIRESIAS_SERVICE),

    /* ECO v4 <=162 bytes; Precision v5 <=172 bytes. Existing handles retained. */
    BT_GATT_CHARACTERISTIC(BT_UUID_TIRESIAS_TELEMETRY, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE, NULL, NULL, NULL),
    BT_GATT_CCC(telemetry_ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    /* Control read reports capabilities/state; writes select profile/start/stop. */
    BT_GATT_CHARACTERISTIC(BT_UUID_TIRESIAS_CTRL,
        BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
        BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_control_handler, write_control_handler, NULL),
    /* Optional state works while paused; leave v4/v5 sample packets unchanged. */
    BT_GATT_CHARACTERISTIC(
        BT_UUID_TIRESIAS_FEATURES, BT_GATT_CHRC_READ, BT_GATT_PERM_READ, read_features_handler, NULL, NULL),
    BT_GATT_CHARACTERISTIC(BT_UUID_TIRESIAS_SETTINGS, BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
        BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, read_settings_handler, write_settings_handler, NULL));

/* =========================================================================
 * Callbacks de Conexao e Gerenciamento BLE
 * ========================================================================= */
static void optimize_link(struct k_work* work)
{
  ARG_UNUSED(work);
  k_spinlock_key_t key = k_spin_lock(&conn_lock);
  struct bt_conn* conn = current_conn ? bt_conn_ref(current_conn) : NULL;
  k_spin_unlock(&conn_lock, key);
  if (!conn)
    return;
  int phy = bt_conn_le_phy_update(conn, BT_CONN_LE_PHY_PARAM_2M);
  int dle = bt_conn_le_data_len_update(conn, BT_LE_DATA_LEN_PARAM_MAX);
  int interval = bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(6, 6, 0, 400));
  LOG_INF("BLE pedidos: PHY2M=%d DLE251=%d intervalo7.5ms=%d", phy, dle, interval);
  bt_conn_unref(conn);
}
K_WORK_DELAYABLE_DEFINE(link_work, optimize_link);

static void phy_updated(struct bt_conn* conn, struct bt_conn_le_phy_info* info)
{
  ARG_UNUSED(conn);
  LOG_INF("BLE PHY negociado TX=%u RX=%u (2 = 2M)", info->tx_phy, info->rx_phy);
}
static void data_len_updated(struct bt_conn* conn, struct bt_conn_le_data_len_info* info)
{
  ARG_UNUSED(conn);
  LOG_INF("BLE DLE negociado TX=%u RX=%u octetos", info->tx_max_len, info->rx_max_len);
}
static void params_updated(struct bt_conn* conn, uint16_t interval, uint16_t latency, uint16_t timeout)
{
  ARG_UNUSED(conn);
  ARG_UNUSED(timeout);
  LOG_INF("BLE intervalo=%u us latencia=%u", interval * 1250U, latency);
}

static void connected(struct bt_conn* conn, uint8_t err)
{
  if (err) {
    LOG_ERR("Falha na conexao BLE: %d", err);
    return;
  }

  k_spinlock_key_t key = k_spin_lock(&conn_lock);
  struct bt_conn* old = current_conn;
  current_conn = bt_conn_ref(conn);
  k_spin_unlock(&conn_lock, key);
  if (old) {
    bt_conn_unref(old);
  }
  LOG_INF("Central Bluetooth conectada!");

  k_work_reschedule(&link_work, K_SECONDS(1));
}

static void disconnected(struct bt_conn* conn, uint8_t reason)
{
  ARG_UNUSED(conn);
  k_work_cancel_delayable(&link_work);
  LOG_INF("Central desconectada (razao: 0x%02x)", reason);

  k_spinlock_key_t key = k_spin_lock(&conn_lock);
  struct bt_conn* old = current_conn;
  current_conn = NULL;
  notify_enabled = false;
  k_spin_unlock(&conn_lock, key);
  if (old) {
    bt_conn_unref(old);
  }
  sensor_hub_stop();
  /* A newly connected legacy ECO client must not inherit Precision silently. */
  int profile_ret = sensor_hub_set_profile(ORC_PROFILE_ECO);
  if (profile_ret)
    LOG_WRN("Nao foi possivel restaurar ECO: %d", profile_ret);

#if HAS_ERROR_LED
  if (gpio_is_ready_dt(&error_led_dev)) {
    gpio_pin_set_dt(&error_led_dev, 0); // Garante LED apagado
  }
#endif
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
  .connected = connected,
  .disconnected = disconnected,
  .le_phy_updated = phy_updated,
  .le_data_len_updated = data_len_updated,
  .le_param_updated = params_updated,
};

/* =========================================================================
 * Dados de Publicidade (Advertising)
 * ========================================================================= */
static const struct bt_data ad[] = {
  BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
  BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static const struct bt_data sd[] = {
  BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_TIRESIAS_SERVICE_VAL),
};

/* =========================================================================
 * Thread Consumidora de Telemetria (Baixo Consumo)
 * ========================================================================= */
static void ble_telemetry_thread_entry(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  LOG_INF("Telemetria BLE: prioridade=%d, ECO v4 50 pacotes/s; Precision v5 100 pacotes/s %s; LZ4/raw",
      BLE_TELEMETRY_THREAD_PRIORITY, IS_ENABLED(CONFIG_ORC_MULTIMODE) ? "habilitado" : "indisponivel");

  BUILD_ASSERT(TELEMETRY_MAX_PAYLOAD == 172);
  BUILD_ASSERT((IS_ENABLED(CONFIG_ORC_MULTIMODE) ? TELEMETRY_MAX_PAYLOAD : 162U) + 3 <= CONFIG_BT_L2CAP_TX_MTU);
  struct sensor_packet_t local;
  uint8_t emg_raw[SEMG_RAW_SIZE];
  /* Compression scratch can expand, but the transmitted block never does. */
  uint8_t ble_payload[TELEMETRY_HEADER_SIZE + LZ4_COMPRESSBOUND(MIC_RAW_SIZE) + LZ4_COMPRESSBOUND(SEMG_RAW_SIZE)];
  uint32_t accepted = 0, failed = 0, retried = 0;
  uint32_t max_notify_ms = 0;
  uint32_t semg_accepted = 0, imu_accepted = 0, lz4_blocks = 0, payload_bytes = 0, max_payload = 0;
  int last_error = 0;
  bool stats_active = false;
  uint32_t stats_generation = UINT32_MAX;
  int64_t last_stats = k_uptime_get();

  while (1) {
    struct sensor_packet_t* packet = k_fifo_get(&sensor_data_fifo, K_FOREVER);
    if (!packet) {
      continue;
    }

    /* Copy everything needed, then return the slab BEFORE compression/BLE. */
    memcpy(&local, packet, sizeof(local));
    k_mem_slab_free(&sensor_packet_slab, packet);
    uint32_t sequence = local.sequence_number;
    if (!sensor_hub_is_running() || local.generation != sensor_hub_generation_get())
      continue;
    const struct orc_profile* profile = orc_profile_get((enum orc_profile_id)(local.generation & ORC_PROFILE_MASK));
    if (!profile)
      continue;
#if HAS_ERROR_LED
    if (gpio_is_ready_dt(&error_led_dev)) {
      gpio_pin_set_dt(&error_led_dev, !(local.flags & SENSOR_FLAG_IMU_VALID));
    }
#endif
    struct bt_conn* conn = telemetry_conn_get();
    if (!conn) {
      stats_active = false;
      continue;
    }
    if (!stats_active || stats_generation != local.generation) {
      accepted = failed = retried = max_notify_ms = 0;
      semg_accepted = imu_accepted = lz4_blocks = payload_bytes = max_payload = 0;
      last_error = 0;
      last_stats = k_uptime_get();
      stats_active = true;
      stats_generation = local.generation;
    }
    int mic_size = LZ4_compress_default((const char*)local.mic, (char*)ble_payload + TELEMETRY_HEADER_SIZE,
        MIC_RAW_SIZE, LZ4_COMPRESSBOUND(MIC_RAW_SIZE));
    uint8_t wire_flags = local.flags;
    if (mic_size > 0 && mic_size < MIC_RAW_SIZE) {
      wire_flags |= SENSOR_FLAG_MIC_LZ4;
    } else {
      memcpy(ble_payload + TELEMETRY_HEADER_SIZE, local.mic, MIC_RAW_SIZE);
      mic_size = MIC_RAW_SIZE;
    }
    int emg_size = 0;
    bool has_emg = (local.flags & SENSOR_FLAG_SEMG) != 0;
    if (has_emg && mic_size > 0) {
#ifdef CONFIG_ORC_MULTIMODE
      if (profile->id == ORC_PROFILE_PRECISION) {
        for (size_t i = 0; i < profile->semg_samples; ++i) {
          for (size_t ch = 0; ch < SENSOR_HUB_SEMG_CHANNELS; ++ch)
            sys_put_le16((uint16_t)local.semg[i][ch], emg_raw + (i * SENSOR_HUB_SEMG_CHANNELS + ch) * 2);
        }
      } else
#endif
      {
        for (size_t i = 0; i < profile->semg_samples; ++i) {
          for (size_t ch = 0; ch < SENSOR_HUB_SEMG_CHANNELS; ++ch) {
            int32_t value = local.semg[i][ch];
            int32_t rounded = value >= 0 ? (value + 8) / 16 : -((-value + 8) / 16);
            uint16_t q = (uint16_t)CLAMP(rounded, -2048, 2047) & 0x0fffU;
            if (ch == 0) {
              emg_raw[i * 3] = (uint8_t)q;
              emg_raw[i * 3 + 1] = (uint8_t)(q >> 8);
            } else {
              emg_raw[i * 3 + 1] |= (uint8_t)((q & 0x0fU) << 4);
              emg_raw[i * 3 + 2] = (uint8_t)(q >> 4);
            }
          }
        }
      }
      emg_size = LZ4_compress_default((const char*)emg_raw, (char*)ble_payload + TELEMETRY_HEADER_SIZE + mic_size,
          profile->semg_raw_size, LZ4_COMPRESSBOUND(SEMG_RAW_SIZE));
      if (emg_size > 0 && emg_size < profile->semg_raw_size) {
        wire_flags |= SENSOR_FLAG_SEMG_LZ4;
      } else {
        memcpy(ble_payload + TELEMETRY_HEADER_SIZE + mic_size, emg_raw, profile->semg_raw_size);
        emg_size = profile->semg_raw_size;
      }
    }
    int ret = -EIO;
    size_t length = 0;
    uint16_t mtu = bt_gatt_get_mtu(conn);
    int64_t started = k_uptime_get();
    if (mic_size > 0 && (!has_emg || emg_size > 0)) {
      length = TELEMETRY_HEADER_SIZE + mic_size + emg_size;
      if (length <= profile->max_payload && mtu >= 3U && length <= mtu - 3U) {
        ble_payload[0] = 'T';
        ble_payload[1] = 'S';
        ble_payload[2] = profile->wire_version;
        bool imu_valid = (local.flags & SENSOR_FLAG_IMU_VALID) && local.imu_age_ms <= 100U;
        if (!imu_valid)
          wire_flags &= (uint8_t)~(SENSOR_FLAG_IMU_VALID | SENSOR_FLAG_IMU_NEW);
        ble_payload[3] = wire_flags;
        sys_put_le32(sequence, ble_payload + 4);
        sys_put_le32(local.captured_ms, ble_payload + 8);
        sys_put_le32(local.semg_first_sample, ble_payload + 12);
        sys_put_le16(MIC_RAW_SIZE, ble_payload + 16);
        sys_put_le16(has_emg ? profile->semg_raw_size : 0, ble_payload + 18);
        sys_put_le16(mic_size, ble_payload + 20);
        sys_put_le16(emg_size, ble_payload + 22);
        if (wire_flags & SENSOR_FLAG_IMU_YAW) {
          ble_payload[24] = (uint8_t)(int8_t)(imu_valid ? CLAMP(local.pitch, -90, 90) : 0);
          ble_payload[25] = imu_valid ? (uint8_t)local.imu_age_ms : UINT8_MAX;
          sys_put_le16((uint16_t)(int16_t)(imu_valid ? CLAMP(local.roll, -180, 180) : 0), ble_payload + 26);
          sys_put_le16((uint16_t)(int16_t)(imu_valid ? CLAMP(local.yaw, -180, 180) : 0), ble_payload + 28);
        } else {
          sys_put_le16((uint16_t)local.pitch, ble_payload + 24);
          sys_put_le16((uint16_t)local.roll, ble_payload + 26);
          sys_put_le16(local.imu_age_ms, ble_payload + 28);
        }
        sys_put_le16((uint16_t)local.generation, ble_payload + 30);
        for (unsigned int attempt = 0; attempt < 4; ++attempt) {
          if (!sensor_hub_is_running() || local.generation != sensor_hub_generation_get()) {
            ret = -ECANCELED;
            break;
          }
          ret = bt_gatt_notify(conn, &tiresias_svc.attrs[1], ble_payload, length);
          if ((ret != -ENOMEM && ret != -EAGAIN) || attempt == 3)
            break;
          ++retried;
          k_msleep(1);
        }
      } else {
        ret = -EMSGSIZE;
      }
    }
    /* Both versions mark LZ4 per block; incompressible blocks remain bounded. */
    uint32_t elapsed = (uint32_t)(k_uptime_get() - started);
    max_notify_ms = MAX(max_notify_ms, elapsed);
    bt_conn_unref(conn);
    if (ret) {
      ++failed;
      last_error = ret;
    } else {
      ++accepted; /* Accepted by the host, not proof of reception by Python. */
      semg_accepted += has_emg ? 1U : 0U;
      imu_accepted += (local.flags & SENSOR_FLAG_IMU_VALID) ? 1U : 0U;
      lz4_blocks += !!(wire_flags & SENSOR_FLAG_MIC_LZ4) + !!(wire_flags & SENSOR_FLAG_SEMG_LZ4);
      payload_bytes += (uint32_t)length;
      max_payload = MAX(max_payload, (uint32_t)length);
    }
    int64_t now = k_uptime_get();
    if (now - last_stats >= 5000) {
      LOG_INF("BLE TX em %u ms: aceitos=%u falhas=%u retries=%u max_envio_ms=%u slab=%u MTU=%u erro=%d",
          (uint32_t)(now - last_stats), accepted, failed, retried, max_notify_ms,
          k_mem_slab_num_used_get(&sensor_packet_slab), mtu, last_error);
      LOG_INF("BLE %s payload: semg=%u imu=%u lz4_blocos=%u bytes=%u max_pacote=%u", profile->name, semg_accepted,
          imu_accepted, lz4_blocks, payload_bytes, max_payload);
      accepted = failed = retried = max_notify_ms = 0;
      semg_accepted = imu_accepted = lz4_blocks = payload_bytes = max_payload = 0;
      last_error = 0;
      last_stats = now;
    }
  }
}

K_THREAD_DEFINE(ble_telemetry_thread_id, BLE_TELEMETRY_THREAD_STACK_SIZE, ble_telemetry_thread_entry, NULL, NULL, NULL,
    BLE_TELEMETRY_THREAD_PRIORITY, 0, 0);

/* =========================================================================
 * Inicializacao do BLE
 * ========================================================================= */
int ble_telemetry_init(void)
{
  int ret;

  LOG_INF("Inicializando Bluetooth LE Telemetry...");

#if HAS_ERROR_LED
  if (gpio_is_ready_dt(&error_led_dev)) {
    gpio_pin_configure_dt(&error_led_dev, GPIO_OUTPUT_INACTIVE);
    gpio_pin_set_dt(&error_led_dev, 0);
  }
#endif

  ret = bt_enable(NULL);
  if (ret) {
    LOG_ERR("bt_enable() falhou: %d", ret);
    return ret;
  }

  ret = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
  if (ret) {
    LOG_ERR("bt_le_adv_start() falhou: %d", ret);
    return ret;
  }

  LOG_INF("Advertising BLE iniciado como '%s'. Aguardando conexao...", CONFIG_BT_DEVICE_NAME);
  return 0;
}
