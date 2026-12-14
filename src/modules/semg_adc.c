/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "semg_adc.h"
#include "sensor_hub.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(semg_adc, CONFIG_LOG_DEFAULT_LEVEL);

#if !DT_NODE_EXISTS(DT_PATH(zephyr_user)) || !DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
#error "zephyr,user io-channels ausente em app.overlay para os 2 canais sEMG"
#endif

BUILD_ASSERT(DT_PROP_LEN(DT_PATH(zephyr_user), io_channels) == SENSOR_HUB_SEMG_CHANNELS,
    "zephyr,user io-channels deve conter exatamente 2 canais sEMG");
BUILD_ASSERT(DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(semg_timer)),
    "Alias semg-timer deve apontar para um timer de hardware habilitado");

#define SEMG_ADC_DT_SPEC(node_id, prop, idx) ADC_DT_SPEC_GET_BY_IDX(node_id, idx),

static const struct adc_dt_spec semg_channels[SENSOR_HUB_SEMG_CHANNELS]
    = { DT_FOREACH_PROP_ELEM(DT_PATH(zephyr_user), io_channels, SEMG_ADC_DT_SPEC) };

static const struct device* const timer_dev = DEVICE_DT_GET(DT_ALIAS(semg_timer));

#define SEMG_TIMER_CHAN_ID 0U
#define SEMG_TIMER_FREQ_HZ 16000000U
/* Precision: 16 MHz / 2500 Hz = 6400 ticks exatos (400.000 us). */
#define SEMG_PRECISION_STEP_TICKS 6400U
/* ECO: 32000 ticks / 3 amostras = [10667, 10667, 10666] -> 1500.000000 Hz exatos. */
#define SEMG_ECO_STEP_HI_TICKS 10667U
#define SEMG_ECO_STEP_LO_TICKS 10666U
/* Keep sEMG block completion 0.25 ms..2.0 ms (4000..32000 ticks @ 16 MHz) ahead of audio. */
#define SEMG_LEAD_MIN_TICKS 4000U
#define SEMG_LEAD_MAX_TICKS 32000U
/* Micro-ajuste maximo por bloco inteiro: +/-8 ticks (+/-500 ns em 20 ms = +/-25 ppm). */
#define SEMG_MAX_BLOCK_TRIM_TICKS 8

/* Preempts BLE RX (8), LZ4 sender (11), SensorHub (12) and I2C IMU (13) for <5 us jitter. */
#define SEMG_ADC_STACK_SIZE 1536
#define SEMG_ADC_PRIORITY 5
BUILD_ASSERT(SEMG_ADC_PRIORITY < CONFIG_BT_RX_PRIO);

static K_THREAD_STACK_DEFINE(semg_adc_stack, SEMG_ADC_STACK_SIZE);
static struct k_thread semg_adc_thread_data;
static K_SEM_DEFINE(semg_tick_sem, 0, 32);

static struct k_spinlock semg_lock;
static struct {
  bool ready;
  bool armed;
  bool running;
  bool is_eco;
  uint8_t sample_count;
  uint8_t eco_phase;
  uint8_t tick_in_block;
  int8_t trim_ticks;
  uint32_t generation;
  uint32_t epoch_seq;
  uint32_t next_alarm_ticks;
  uint32_t last_submit_ticks;
} state;

static int16_t raw_pair[SENSOR_HUB_SEMG_CHANNELS] __aligned(4);

/* Ganho digital de +40 dB (100x linear) sobre a diferenca L - R (A0/P0.04 menos A3/P0.07). */
#define SEMG_DIGITAL_GAIN_FACTOR 100

static inline int16_t raw12_to_pcm16(int16_t raw)
{
  /* 12-bit single-ended (0..4095 for 0..3.6 V with ADC_GAIN_1_6 + 0.6 V internal ref)
   * maps bijectively to [-32768, +32752] in Precision PCM16 and [-2048, +2047] in ECO PCM12.
   */
  int32_t clamped = CLAMP((int32_t)raw, 0, 4095);
  return (int16_t)((clamped - 2048) * 16);
}

static uint32_t next_step_ticks_locked(void)
{
  uint32_t step;
  if (state.is_eco) {
    step = (state.eco_phase == 2U) ? SEMG_ECO_STEP_LO_TICKS : SEMG_ECO_STEP_HI_TICKS;
    state.eco_phase = (state.eco_phase + 1U) % 3U;
  } else {
    step = SEMG_PRECISION_STEP_TICKS;
  }
  if (state.tick_in_block == 0U)
    step = (uint32_t)((int32_t)step + (int32_t)state.trim_ticks);
  if (++state.tick_in_block >= state.sample_count)
    state.tick_in_block = 0U;
  return step;
}

static void timer_alarm_cb(const struct device* dev, uint8_t chan_id, uint32_t ticks, void* user_data)
{
  ARG_UNUSED(ticks);
  ARG_UNUSED(user_data);

  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (!state.running) {
    k_spin_unlock(&semg_lock, key);
    return;
  }
  state.next_alarm_ticks += next_step_ticks_locked();
  struct counter_alarm_cfg alarm = {
    .callback = timer_alarm_cb,
    .ticks = state.next_alarm_ticks,
    .user_data = NULL,
    .flags = COUNTER_ALARM_CFG_ABSOLUTE | COUNTER_ALARM_CFG_EXPIRE_WHEN_LATE,
  };
  (void)counter_set_channel_alarm(dev, chan_id, &alarm);
  k_spin_unlock(&semg_lock, key);

  k_sem_give(&semg_tick_sem);
}

static void semg_adc_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);

  const uint32_t channel_mask = BIT(semg_channels[0].channel_id) | BIT(semg_channels[1].channel_id);
  const uint8_t resolution = semg_channels[0].resolution;
  struct sensor_semg_block block;
  uint32_t local_epoch = 0;
  uint32_t first_sample = 0;
  uint8_t sample_idx = 0;
  bool block_corrupted = false;

  uint32_t blocks_ok = 0;
  uint32_t adc_errors = 0;
  uint32_t overflow_drops = 0;
  int16_t last_ch1 = 0;
  int16_t last_ch2 = 0;
  int64_t next_report = k_uptime_get() + 5000;

  while (1) {
    k_sem_take(&semg_tick_sem, K_FOREVER);

    k_spinlock_key_t key = k_spin_lock(&semg_lock);
    bool running = state.running;
    uint32_t epoch = state.epoch_seq;
    uint32_t generation = state.generation;
    uint8_t sample_count = state.sample_count;
    bool is_eco = state.is_eco;
    k_spin_unlock(&semg_lock, key);

    if (!running || sample_count == 0U)
      continue;

    if (epoch != local_epoch) {
      local_epoch = epoch;
      first_sample = 0;
      sample_idx = 0;
      block_corrupted = false;
      blocks_ok = adc_errors = overflow_drops = 0;
      next_report = k_uptime_get() + 5000;
    }

    struct adc_sequence seq = {
      .channels = channel_mask,
      .buffer = raw_pair,
      .buffer_size = sizeof(raw_pair),
      .resolution = resolution,
      .oversampling = 0,
      .calibrate = false,
    };

    int ret = adc_read(semg_channels[0].dev, &seq);

    key = k_spin_lock(&semg_lock);
    bool still_valid = state.running && state.epoch_seq == local_epoch;
    k_spin_unlock(&semg_lock, key);
    if (!still_valid)
      continue;

    if (ret != 0) {
      block_corrupted = true;
      ++adc_errors;
    } else {
      /* sEMG de 3 fios: Fio L em P0.04 (AIN0/A0), Fio R em P0.07 (AIN3/A3) e GND.
       * Subtrai (L - R) e amplifica digitalmente em 100x (+40 dB) com saturacao CLAMP.
       */
      int16_t sample_l = raw12_to_pcm16(raw_pair[0]);
      int16_t sample_r = raw12_to_pcm16(raw_pair[1]);
      int32_t diff = ((int32_t)sample_l - (int32_t)sample_r) * SEMG_DIGITAL_GAIN_FACTOR;
      last_ch1 = (int16_t)CLAMP(diff, INT16_MIN, INT16_MAX);
      last_ch2 = 0;
      block.samples[sample_idx][0] = last_ch1;
      block.samples[sample_idx][1] = last_ch2;
    }

    if (++sample_idx >= sample_count) {
      block.first_sample = first_sample;
      block.generation = generation;
      block.sample_count = sample_count;
      first_sample += sample_count;
      sample_idx = 0;

      if (!block_corrupted) {
        uint32_t submit_ticks = 0U;
        (void)counter_get_value(timer_dev, &submit_ticks);
        key = k_spin_lock(&semg_lock);
        state.last_submit_ticks = submit_ticks;
        k_spin_unlock(&semg_lock, key);
        int submit_ret = sensor_hub_submit_semg_block(&block);
        if (submit_ret == 0)
          ++blocks_ok;
        else if (submit_ret == -ENOBUFS)
          ++overflow_drops;
      }
      block_corrupted = false;

      int64_t now = k_uptime_get();
      if (now >= next_report) {
        LOG_INF("sEMG SAADC diferencial L-R (%s, 100x): blocos=%u falhas_adc=%u descartes=%u diff_pcm16=%d (PCM12=%d)",
            is_eco ? "ECO" : "PRECISION", blocks_ok, adc_errors, overflow_drops, last_ch1, last_ch1 / 16);
        blocks_ok = adc_errors = overflow_drops = 0;
        next_report = now + 5000;
      }
    }
  }
}

int semg_adc_init(void)
{
  if (semg_channels[0].dev != semg_channels[1].dev) {
    LOG_ERR("Canais sEMG devem compartilhar o mesmo controlador SAADC");
    return -EINVAL;
  }
  if (semg_channels[0].channel_id >= semg_channels[1].channel_id) {
    /* SAADC scan writes active channels in ascending channel_id order into raw_pair[]. */
    LOG_ERR(
        "Ordem invalida de channel_id no SAADC (%u >= %u)", semg_channels[0].channel_id, semg_channels[1].channel_id);
    return -EINVAL;
  }
  if (!device_is_ready(timer_dev)) {
    LOG_ERR("Timer de hardware sEMG (%s) nao esta pronto", timer_dev->name);
    return -ENODEV;
  }
  uint32_t freq = counter_get_frequency(timer_dev);
  if (freq != SEMG_TIMER_FREQ_HZ) {
    LOG_ERR("Frequencia inesperada em %s: %u Hz (esperado %u Hz)", timer_dev->name, freq, SEMG_TIMER_FREQ_HZ);
    return -EINVAL;
  }

  for (size_t i = 0; i < SENSOR_HUB_SEMG_CHANNELS; ++i) {
    if (!adc_is_ready_dt(&semg_channels[i])) {
      LOG_ERR("Controlador SAADC nao esta pronto para canal %u", (unsigned int)i);
      return -ENODEV;
    }
    int err = adc_channel_setup_dt(&semg_channels[i]);
    if (err != 0) {
      LOG_ERR("Falha ao configurar canal SAADC #%u (id=%u): %d", (unsigned int)i, semg_channels[i].channel_id, err);
      return err;
    }
  }

  /* Run offset calibration once at boot so runtime reads take ~24 us without stall. */
  struct adc_sequence cal_seq = {
    .channels = BIT(semg_channels[0].channel_id) | BIT(semg_channels[1].channel_id),
    .buffer = raw_pair,
    .buffer_size = sizeof(raw_pair),
    .resolution = semg_channels[0].resolution,
    .oversampling = 0,
    .calibrate = true,
  };
  int err = adc_read(semg_channels[0].dev, &cal_seq);
  if (err != 0) {
    LOG_ERR("Falha na calibracao inicial de offset do SAADC: %d", err);
    return err;
  }

  err = counter_set_guard_period(timer_dev, counter_get_top_value(timer_dev) / 2U, COUNTER_GUARD_PERIOD_LATE_TO_SET);
  if (err != 0) {
    LOG_ERR("Falha ao configurar guard_period de %s: %d", timer_dev->name, err);
    return err;
  }

  k_thread_create(&semg_adc_thread_data, semg_adc_stack, K_THREAD_STACK_SIZEOF(semg_adc_stack), semg_adc_thread, NULL,
      NULL, NULL, SEMG_ADC_PRIORITY, 0, K_NO_WAIT);
  k_thread_name_set(&semg_adc_thread_data, "sEMG_SAADC");

  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  state.ready = true;
  k_spin_unlock(&semg_lock, key);

  LOG_INF("sEMG SAADC diferencial (L-R)*100 pronto: L=P0.04 (AIN0/A0) - R=P0.07 (AIN3/A3), %u-bit, ADC_GAIN_1_6 (0-3.6 V), timer=%s",
      semg_channels[0].resolution, timer_dev->name);
  return 0;
}

bool semg_adc_is_ready(void)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  bool ready = state.ready;
  k_spin_unlock(&semg_lock, key);
  return ready;
}

void semg_adc_arm(uint32_t generation, const struct orc_profile* profile)
{
  if (!profile)
    return;

  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (!state.ready) {
    k_spin_unlock(&semg_lock, key);
    return;
  }
  (void)counter_cancel_channel_alarm(timer_dev, SEMG_TIMER_CHAN_ID);
  (void)counter_stop(timer_dev);
  state.running = false;
  state.armed = true;
  state.is_eco = (profile->id == ORC_PROFILE_ECO);
  state.sample_count = profile->semg_samples;
  state.eco_phase = 0U;
  state.tick_in_block = 0U;
  /* HFCLKAUDIO runs ~2.94 ppm below nominal 48 kHz (+0.94 tick per 20 ms ECO block). */
  state.trim_ticks = state.is_eco ? 1 : 0;
  state.generation = generation;
  ++state.epoch_seq;
  k_spin_unlock(&semg_lock, key);

  k_sem_reset(&semg_tick_sem);
}

void semg_adc_stop(void)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (state.ready) {
    (void)counter_cancel_channel_alarm(timer_dev, SEMG_TIMER_CHAN_ID);
    (void)counter_stop(timer_dev);
  }
  state.armed = false;
  state.running = false;
  ++state.epoch_seq;
  k_spin_unlock(&semg_lock, key);

  k_sem_reset(&semg_tick_sem);
}

void semg_adc_notify_audio_epoch(uint32_t generation)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (!state.ready || !state.armed || state.running || state.generation != generation) {
    k_spin_unlock(&semg_lock, key);
    return;
  }

  state.running = true;
  (void)counter_start(timer_dev);
  uint32_t now = 0U;
  (void)counter_get_value(timer_dev, &now);
  state.next_alarm_ticks = now + next_step_ticks_locked();
  struct counter_alarm_cfg alarm = {
    .callback = timer_alarm_cb,
    .ticks = state.next_alarm_ticks,
    .user_data = NULL,
    .flags = COUNTER_ALARM_CFG_ABSOLUTE | COUNTER_ALARM_CFG_EXPIRE_WHEN_LATE,
  };
  (void)counter_set_channel_alarm(timer_dev, SEMG_TIMER_CHAN_ID, &alarm);
  k_spin_unlock(&semg_lock, key);

  /* Sample 0 coincides with post-warmup microphone sample 0. */
  k_sem_give(&semg_tick_sem);
}

void semg_adc_on_block_consumed(bool waited_for_semg)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (!state.ready || !state.running) {
    k_spin_unlock(&semg_lock, key);
    return;
  }
  int delta = 0;
  if (waited_for_semg) {
    delta = -1;
  } else {
    uint32_t now = 0U;
    (void)counter_get_value(timer_dev, &now);
    uint32_t lead_ticks = now - state.last_submit_ticks;
    if (lead_ticks < SEMG_LEAD_MIN_TICKS)
      delta = -1;
    else if (lead_ticks > SEMG_LEAD_MAX_TICKS)
      delta = 1;
  }
  if (delta != 0) {
    int32_t next = (int32_t)state.trim_ticks + delta;
    state.trim_ticks = (int8_t)CLAMP(next, -SEMG_MAX_BLOCK_TRIM_TICKS, SEMG_MAX_BLOCK_TRIM_TICKS);
  }
  k_spin_unlock(&semg_lock, key);
}
