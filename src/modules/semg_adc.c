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
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <hal/nrf_saadc.h>
#include <math.h>
#include <string.h>

LOG_MODULE_REGISTER(semg_adc, CONFIG_LOG_DEFAULT_LEVEL);

#if !DT_NODE_EXISTS(DT_PATH(zephyr_user)) || !DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
#error "zephyr,user io-channels ausente em app.overlay para os 2 canais sEMG"
#endif

BUILD_ASSERT(DT_PROP_LEN(DT_PATH(zephyr_user), io_channels) == SENSOR_HUB_SEMG_CHANNELS,
    "zephyr,user io-channels deve conter exatamente 2 canais sEMG");
BUILD_ASSERT(DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(semg_timer)),
    "Alias semg-timer deve apontar para um timer de hardware habilitado");

BUILD_ASSERT(IS_ENABLED(CONFIG_ADC_ASYNC), "sEMG precisa de CONFIG_ADC_ASYNC para limitar a espera");

#define SEMG_ADC_DT_SPEC(node_id, prop, idx) ADC_DT_SPEC_GET_BY_IDX(node_id, idx),

static const struct adc_dt_spec semg_channels[SENSOR_HUB_SEMG_CHANNELS]
    = { DT_FOREACH_PROP_ELEM(DT_PATH(zephyr_user), io_channels, SEMG_ADC_DT_SPEC) };

static const struct device* const timer_dev = DEVICE_DT_GET(DT_ALIAS(semg_timer));

#define SEMG_TIMER_CHAN_ID 0U
#define SEMG_TIMER_FREQ_HZ 16000000U
/* Any rate (multiple of 50 Hz): steps of floor/ceil(16 MHz / rate) distributed by a
 * remainder accumulator, so each 20 ms block is exactly 320000 ticks
 * (e.g. 1500 Hz -> [10666, 10667, 10667]; 2500 Hz -> 6400). */
BUILD_ASSERT(SEMG_TIMER_FREQ_HZ % ORC_SEMG_RATE_STEP_HZ == 0);
/* Keep sEMG block completion 0.25 ms..2.0 ms (4000..32000 ticks @ 16 MHz) ahead of audio. */
#define SEMG_LEAD_MIN_TICKS 4000U
#define SEMG_LEAD_MAX_TICKS 32000U
/* Micro-ajuste maximo por bloco inteiro: +/-8 ticks (+/-500 ns em 20 ms = +/-25 ppm). */
#define SEMG_MAX_BLOCK_TRIM_TICKS 8

/* Preempts BLE RX (8), LZ4 sender (11), SensorHub (12) and I2C IMU (13) for <5 us jitter. */
#define SEMG_ADC_STACK_SIZE 2560 /* holds the filter stages; their design uses the FPU */
#define SEMG_ADC_PRIORITY 5
#ifdef CONFIG_BT
BUILD_ASSERT(SEMG_ADC_PRIORITY < CONFIG_BT_RX_PRIO);
#endif

static K_THREAD_STACK_DEFINE(semg_adc_stack, SEMG_ADC_STACK_SIZE);
static struct k_thread semg_adc_thread_data;
static K_SEM_DEFINE(semg_tick_sem, 0, 32);

static struct k_spinlock semg_lock;
static struct {
  bool ready;
  bool armed;
  bool running;
  uint16_t rate_hz;
  uint8_t sample_count;
  uint32_t step_rem;
  uint8_t tick_in_block;
  int8_t trim_ticks;
  uint32_t generation;
  uint32_t epoch_seq;
  uint32_t next_alarm_ticks;
  uint32_t last_submit_ticks;
} state;

/* Calibration scan at boot (driver), then a single result per polled conversion. */
static int16_t raw_buf[SENSOR_HUB_SEMG_CHANNELS] __aligned(4);

/* Stall diagnosis, protected by semg_lock: tells a dead alarm chain from a conversion
 * that the SAADC never releases. */
#define SEMG_STALL_LOG_INTERVAL_MS 5000
static uint32_t alarm_count;
static uint32_t reads_started;
static uint32_t reads_done;

/* Diagnostic window (UART test mode); protected by semg_lock. Never alters samples. */
static struct semg_adc_stats stats_window;

static void stats_reset_locked(void)
{
  memset(&stats_window, 0, sizeof(stats_window));
}

static inline uint16_t sat_inc_u16(uint16_t value)
{
  return value == UINT16_MAX ? value : (uint16_t)(value + 1U);
}

/* Ganho digital sobre a diferenca L - R (A0/P0.04 menos A3/P0.07); padrao 32x (+30 dB).
 * Ajustavel em tempo real pela configuracao UART (1..1000x). */
static atomic_t semg_gain = ATOMIC_INIT(32);

/* Requested DK filters, protected by semg_lock; the capture thread redesigns its own
 * copy when the revision changes, so coefficients are never shared between threads. */
static struct semg_filter_config filter_config = {
  .bandpass = true,
  .notch = true,
  .low_hz = SEMG_FILTER_DEFAULT_LOW_HZ,
  .high_hz = SEMG_FILTER_DEFAULT_HIGH_HZ,
};
static uint32_t filter_revision = 1U;

/* Requested RMS gate, protected by semg_lock; the window belongs to the capture thread. */
static struct semg_gate_config gate_config = {
  .enabled = false,
  .threshold = SEMG_GATE_DEFAULT_THRESHOLD,
};

/* Hardware differential (A0 - A3): both wires are sampled at the same instant, and the
 * analog gain makes the converter's own noise smaller at the input. 14-bit result after
 * averaging 16 conversions per sample (8 above 1500 Hz); gain 4 with the 0.6 V reference
 * spans +/-150 mV. */
#define SEMG_DIFF_RAW_MAX 8191
#define SEMG_DIFF_RAW_MIN (-8192)
/* Same input scale as the former 12-bit 0..3.6 V subtraction (16 PCM16 units per 3.6 V / 4096),
 * so a digital gain still means the same output per millivolt: (0.15 / 8192) / (3.6 / 4096) * 16. */
#define SEMG_DIFF_PCM16_PER_CODE (1.0f / 3.0f)

/* No internal bias: the electrode GND sets the input level, so both ladders stay bypassed. */
#define SEMG_INPUT_CONFIG \
  ((SAADC_CH_CONFIG_RESP_Bypass << SAADC_CH_CONFIG_RESP_Pos) \
      | (SAADC_CH_CONFIG_RESN_Bypass << SAADC_CH_CONFIG_RESN_Pos) \
      | (SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos))
/* TACQ 10 us, about 12 us per conversion. */
#define SEMG_DIFF_CONFIG \
  (SEMG_INPUT_CONFIG | (SAADC_CH_CONFIG_GAIN_Gain4 << SAADC_CH_CONFIG_GAIN_Pos) \
      | (SAADC_CH_CONFIG_TACQ_10us << SAADC_CH_CONFIG_TACQ_Pos) \
      | (SAADC_CH_CONFIG_MODE_Diff << SAADC_CH_CONFIG_MODE_Pos) \
      | (SAADC_CH_CONFIG_BURST_Enabled << SAADC_CH_CONFIG_BURST_Pos))
/* Highest rate that averages 16 conversions (about 200 us); faster ones use 8 (about 100 us). */
#define SEMG_OVERSAMPLE_16X_MAX_HZ 1500U

static uint32_t next_step_ticks_locked(void)
{
  uint32_t total = SEMG_TIMER_FREQ_HZ + state.step_rem;
  uint32_t step = total / state.rate_hz;
  state.step_rem = total % state.rate_hz;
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
  ++alarm_count;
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

/* The averaged conversion takes up to about 200 us. The margin covers preemption by other ISRs while
 * a failure still costs about one sample period, instead of the several it used to queue. */
#define SEMG_CONVERSION_TIMEOUT_US 400
#define SEMG_STOP_TIMEOUT_US 100
#define SEMG_STUCK_LOG_INTERVAL_MS 5000

static bool saadc_event_wait(nrf_saadc_event_t event, uint32_t timeout_us)
{
  uint32_t start = k_cycle_get_32();
  uint32_t limit = k_us_to_cyc_ceil32(timeout_us) + 1U;
  while (!nrf_saadc_event_check(NRF_SAADC, event)) {
    /* Re-check after the deadline: this thread may have been preempted past it. */
    if (k_cycle_get_32() - start > limit)
      return nrf_saadc_event_check(NRF_SAADC, event);
  }
  return true;
}

static void semg_select_diff(void)
{
  NRF_SAADC->CH[0].CONFIG = SEMG_DIFF_CONFIG;
  nrf_saadc_channel_input_set(NRF_SAADC, 0U, NRF_SAADC_INPUT_AIN0, NRF_SAADC_INPUT_AIN3);
  nrf_saadc_resolution_set(NRF_SAADC, NRF_SAADC_RESOLUTION_14BIT);
  nrf_saadc_oversample_set(NRF_SAADC, NRF_SAADC_OVERSAMPLE_16X);
}

/* Take the SAADC over from the Zephyr driver, after its setup and calibration read left
 * the channels, inputs and resolution configured. The driver stops, reconfigures and
 * re-enables the peripheral before every single read, and some of those starts never
 * produced a conversion. Here it is configured once and stays enabled.
 * No other code in this application uses the SAADC. */
static void semg_take_over_saadc(void)
{
  irq_disable(SAADC_IRQn);
  nrf_saadc_int_set(NRF_SAADC, 0U);
  /* Leave the two-channel scan of the calibration with a STOP: nRF53 erratum 65 concerns
   * the change between multiple and single channels. Only channel 0 is used from here on. */
  nrf_saadc_event_clear(NRF_SAADC, NRF_SAADC_EVENT_STOPPED);
  nrf_saadc_task_trigger(NRF_SAADC, NRF_SAADC_TASK_STOP);
  (void)saadc_event_wait(NRF_SAADC_EVENT_STOPPED, SEMG_STOP_TIMEOUT_US);
  nrf_saadc_disable(NRF_SAADC);
  for (size_t i = 0; i < SENSOR_HUB_SEMG_CHANNELS; ++i)
    nrf_saadc_channel_input_set(
        NRF_SAADC, semg_channels[i].channel_id, NRF_SAADC_INPUT_DISABLED, NRF_SAADC_INPUT_DISABLED);
  nrf_saadc_buffer_init(NRF_SAADC, raw_buf, 1U);
  semg_select_diff();
  nrf_saadc_enable(NRF_SAADC);
}

/* One polled conversion of the current selection, called only from the capture thread. On a timeout the
 * peripheral is stopped and re-enabled, and -ETIMEDOUT is returned. */
static int semg_convert(void)
{
  nrf_saadc_event_clear(NRF_SAADC, NRF_SAADC_EVENT_STARTED);
  nrf_saadc_event_clear(NRF_SAADC, NRF_SAADC_EVENT_END);
  nrf_saadc_task_trigger(NRF_SAADC, NRF_SAADC_TASK_START);
  bool started = saadc_event_wait(NRF_SAADC_EVENT_STARTED, SEMG_CONVERSION_TIMEOUT_US);
  if (started) {
    nrf_saadc_task_trigger(NRF_SAADC, NRF_SAADC_TASK_SAMPLE);
    if (saadc_event_wait(NRF_SAADC_EVENT_END, SEMG_CONVERSION_TIMEOUT_US)) {
      /* The buffer was written by EasyDMA: do not let the compiler reuse old values. */
      __DMB();
      return 0;
    }
  }

  /* Snapshot before the recovery; shows which step did not finish. */
  static int64_t next_log;
  int64_t now = k_uptime_get();
  if (now >= next_log) {
    next_log = now + SEMG_STUCK_LOG_INTERVAL_MS;
    LOG_WRN("SAADC sem resposta a %s: enable=%u status=%u amount=%u", started ? "SAMPLE" : "START",
        NRF_SAADC->ENABLE, NRF_SAADC->STATUS, NRF_SAADC->RESULT.AMOUNT);
  }
  nrf_saadc_event_clear(NRF_SAADC, NRF_SAADC_EVENT_STOPPED);
  nrf_saadc_task_trigger(NRF_SAADC, NRF_SAADC_TASK_STOP);
  (void)saadc_event_wait(NRF_SAADC_EVENT_STOPPED, SEMG_STOP_TIMEOUT_US);
  nrf_saadc_disable(NRF_SAADC);
  nrf_saadc_enable(NRF_SAADC);
  return -ETIMEDOUT;
}

static void semg_adc_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);

  struct sensor_semg_block block;
  uint32_t local_epoch = 0;
  uint32_t first_sample = 0;
  uint8_t sample_idx = 0;
  bool block_corrupted = false;
  struct semg_filter filter = { 0 };
  uint32_t local_filter_revision = 0U; /* 0: design before the next sample */
  static struct semg_gate gate; /* static: its window does not fit the stack budget */

  uint32_t blocks_ok = 0;
  uint32_t adc_errors = 0;
  uint32_t overflow_drops = 0;
  int16_t last_ch1 = 0;
  int16_t last_ch2 = 0;
  float last_input = 0.0f;
  bool have_input = false; /* a valid sample was seen in this session */
  int64_t next_report = k_uptime_get() + 5000;

  while (1) {
    k_sem_take(&semg_tick_sem, K_FOREVER);

    k_spinlock_key_t key = k_spin_lock(&semg_lock);
    bool running = state.running;
    uint32_t epoch = state.epoch_seq;
    uint32_t generation = state.generation;
    uint8_t sample_count = state.sample_count;
    uint16_t rate_hz = state.rate_hz;
    k_spin_unlock(&semg_lock, key);

    if (!running || sample_count == 0U)
      continue;

    if (epoch != local_epoch) {
      local_epoch = epoch;
      /* Between conversions: this thread is the only user of the SAADC. */
      nrf_saadc_oversample_set(NRF_SAADC,
          rate_hz <= SEMG_OVERSAMPLE_16X_MAX_HZ ? NRF_SAADC_OVERSAMPLE_16X : NRF_SAADC_OVERSAMPLE_8X);
      first_sample = 0;
      sample_idx = 0;
      block_corrupted = false;
      blocks_ok = adc_errors = overflow_drops = 0;
      next_report = k_uptime_get() + 5000;
      have_input = false;
      local_filter_revision = 0U; /* new session: new rate and state */
    }

    key = k_spin_lock(&semg_lock);
    ++reads_started;
    k_spin_unlock(&semg_lock, key);

    int ret = semg_convert();

    key = k_spin_lock(&semg_lock);
    ++reads_done;
    bool still_valid = state.running && state.epoch_seq == local_epoch;
    bool redesign = filter_revision != local_filter_revision;
    bool new_session = local_filter_revision == 0U;
    struct semg_filter_config wanted = filter_config;
    struct semg_gate_config gating = gate_config;
    local_filter_revision = filter_revision;
    k_spin_unlock(&semg_lock, key);
    if (redesign)
      semg_filter_design(&filter, &wanted, rate_hz);
    if (new_session)
      semg_gate_reset(&gate, rate_hz);
    if (!still_valid)
      continue;

    if (ret != 0) {
      block_corrupted = true;
      ++adc_errors;
      /* The block is discarded, but the filter must keep its time base: a skipped step
       * shifts the mains phase and rings as a false burst in the following blocks. */
      if (have_input)
        (void)semg_filter_step(&filter, last_input);
      key = k_spin_lock(&semg_lock);
      stats_window.adc_errors = sat_inc_u16(stats_window.adc_errors);
      k_spin_unlock(&semg_lock, key);
    } else {
      /* Diferenca A0 - A3 feita no SAADC. Filtra (passa-banda/notch) e so entao aplica o
       * ganho digital, para que deslocamento e rede de 60 Hz nao consumam a escala.
       */
      int16_t raw = raw_buf[0];
      /* Clipping at the converter is hidden by the filter, so it is counted here. */
      bool clipped = raw >= SEMG_DIFF_RAW_MAX || raw <= SEMG_DIFF_RAW_MIN;
      last_input = (float)raw * SEMG_DIFF_PCM16_PER_CODE;
      have_input = true;
      float filtered = semg_filter_step(&filter, last_input);
      float amplified = filtered * (float)atomic_get(&semg_gain);
      int32_t diff = (int32_t)lroundf(CLAMP(amplified, -1.0e9f, 1.0e9f));
      last_ch1 = (int16_t)CLAMP(diff, INT16_MIN, INT16_MAX);
      last_ch2 = 0;
      block.samples[sample_idx][0] = semg_gate_step(&gate, &gating, last_ch1);
      block.samples[sample_idx][1] = last_ch2;

      key = k_spin_lock(&semg_lock);
      int32_t magnitude = diff < 0 ? -diff : diff;
      stats_window.diff_last = last_ch1;
      stats_window.diff_peak = MAX(stats_window.diff_peak, (uint16_t)MIN(magnitude, (int32_t)INT16_MAX));
      if (clipped || diff > INT16_MAX || diff < INT16_MIN)
        stats_window.diff_saturated = sat_inc_u16(stats_window.diff_saturated);
      stats_window.samples = sat_inc_u16(stats_window.samples);
      k_spin_unlock(&semg_lock, key);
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
        if (submit_ret == 0) {
          ++blocks_ok;
        } else if (submit_ret == -ENOBUFS) {
          ++overflow_drops;
          key = k_spin_lock(&semg_lock);
          stats_window.overflow_drops = sat_inc_u16(stats_window.overflow_drops);
          k_spin_unlock(&semg_lock, key);
        }
      }
      block_corrupted = false;

      int64_t now = k_uptime_get();
      if (now >= next_report) {
        LOG_INF("sEMG SAADC diferencial L-R (%u Hz, %dx): blocos=%u falhas_adc=%u descartes=%u diff_pcm16=%d",
            rate_hz, (int)atomic_get(&semg_gain), blocks_ok, adc_errors, overflow_drops, last_ch1);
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
    /* SAADC scan writes active channels in ascending channel_id order into raw_buf[]. */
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

  /* Run offset calibration once at boot so runtime reads take ~200 us without stall. */
  struct adc_sequence cal_seq = {
    .channels = BIT(semg_channels[0].channel_id) | BIT(semg_channels[1].channel_id),
    .buffer = raw_buf,
    .buffer_size = sizeof(raw_buf),
    .resolution = semg_channels[0].resolution,
    .oversampling = 0,
    .calibrate = true,
  };
  int err = adc_read(semg_channels[0].dev, &cal_seq);
  if (err != 0) {
    LOG_ERR("Falha na calibracao inicial de offset do SAADC: %d", err);
    return err;
  }
  semg_take_over_saadc();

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

  LOG_INF("sEMG SAADC diferencial por hardware pronto: A0/P0.04 (AIN0) - A3/P0.07 (AIN3), 14-bit, ganho 4 (+/-150 mV), media 16x (8x acima de 1500 Hz), timer=%s",
      timer_dev->name);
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
  state.rate_hz = profile->semg_rate_hz;
  state.sample_count = profile->semg_samples;
  state.step_rem = 0U;
  state.tick_in_block = 0U;
  /* HFCLKAUDIO runs ~2.94 ppm below nominal 48 kHz (+0.94 tick per 20 ms block). */
  state.trim_ticks = 1;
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

void semg_adc_set_gain(uint16_t gain)
{
  atomic_set(&semg_gain, (atomic_val_t)CLAMP(gain, 1U, 1000U));
}

uint16_t semg_adc_get_gain(void)
{
  return (uint16_t)atomic_get(&semg_gain);
}

int semg_adc_set_filter(const struct semg_filter_config* config)
{
  int err = semg_filter_validate(config);
  if (err)
    return err;
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  filter_config = *config;
  if (++filter_revision == 0U)
    filter_revision = 1U;
  k_spin_unlock(&semg_lock, key);
  LOG_INF("Filtros sEMG no DK: passa-banda %s %u-%u Hz, notches 60-540 Hz %s", config->bandpass ? "ON" : "OFF",
      config->low_hz, config->high_hz, config->notch ? "ON" : "OFF");
  return 0;
}

void semg_adc_get_filter(struct semg_filter_config* out)
{
  if (!out)
    return;
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  *out = filter_config;
  k_spin_unlock(&semg_lock, key);
}

int semg_adc_set_gate(const struct semg_gate_config* config)
{
  int err = semg_gate_validate(config);
  if (err)
    return err;
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  gate_config = *config;
  k_spin_unlock(&semg_lock, key);
  LOG_INF("Gate sEMG no DK: %s, limiar RMS %u (PCM16)", config->enabled ? "ON" : "OFF", config->threshold);
  return 0;
}

void semg_adc_get_gate(struct semg_gate_config* out)
{
  if (!out)
    return;
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  *out = gate_config;
  k_spin_unlock(&semg_lock, key);
}

void semg_adc_stats_take(struct semg_adc_stats* out)
{
  if (!out)
    return;
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  *out = stats_window;
  out->ready = state.ready;
  out->running = state.running;
  stats_reset_locked();
  uint32_t alarms = alarm_count;
  uint32_t started = reads_started;
  uint32_t done = reads_done;
  k_spin_unlock(&semg_lock, key);

  /* Counters run since boot: compare consecutive lines to see which one stopped. */
  static int64_t next_stall_log;
  if (out->running && out->samples == 0U && k_uptime_get() >= next_stall_log) {
    next_stall_log = k_uptime_get() + SEMG_STALL_LOG_INTERVAL_MS;
    LOG_WRN("sEMG sem amostras com timer armado: alarmes=%u leituras=%u concluidas=%u", alarms, started, done);
  }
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
