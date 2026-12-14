/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 *
 * sEMG from LINE IN (CONFIG_ORC_LINE_IN_SEMG): implements semg_adc.h without the SAADC.
 * board_audio subtracts IN2L - IN2R at 48 kHz and delivers 4 kHz samples from its I2S ISR.
 * This thread resamples them to the configured rate and applies the DK filters, gain and gate.
 * I2S and the PDM microphone share HFCLKAUDIO, so both streams keep the same time base.
 */

#include "semg_adc.h"
#include "sensor_hub.h"

#include <errno.h>
#include <math.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(semg_line, CONFIG_LOG_DEFAULT_LEVEL);

#define INPUT_RATE_HZ 4000U
#define CHUNK_SAMPLES 8U /* 2 ms */
/* Anti-alias -3 dB point as a fraction of the output rate (Nyquist = 0.5). */
#define ANTI_ALIAS_FRACTION 0.4f
#define INPUT_SCALE (1.0f / 256.0f) /* ISR samples are PCM16 with 8 fractional bits */

#define SEMG_STACK_SIZE 2048
#define SEMG_PRIORITY 5
BUILD_ASSERT(ORC_SEMG_RATE_MAX_HZ < INPUT_RATE_HZ, "the resampler emits at most one sample per input");

struct semg_chunk {
  uint32_t epoch;
  uint32_t first; /* input index since the epoch */
  uint32_t clipped;
  int32_t samples[CHUNK_SAMPLES];
};

K_MSGQ_DEFINE(semg_chunks, sizeof(struct semg_chunk), 32, 4);
static K_THREAD_STACK_DEFINE(semg_stack, SEMG_STACK_SIZE);
static struct k_thread semg_thread_data;

static struct k_spinlock semg_lock;
static struct {
  bool ready;
  bool armed;
  bool running;
  uint16_t rate_hz;
  uint8_t sample_count;
  uint32_t generation;
  uint32_t epoch;
} state;

/* Partial chunk, filled by the I2S ISR and cleared by the epoch start; semg_lock. */
static struct semg_chunk filling;
static uint32_t fill_count;
static uint32_t input_index;

static struct semg_adc_stats stats_window; /* semg_lock */
/* Digital gain over the filtered L - R; 1x because the codec PGA already amplifies. */
static atomic_t semg_gain = ATOMIC_INIT(1);

/* Requested settings (semg_lock); the thread redesigns its own copy on a new revision. */
static struct semg_filter_config filter_config = {
  .bandpass = true,
  .notch = true,
  .low_hz = SEMG_FILTER_DEFAULT_LOW_HZ,
  .high_hz = SEMG_FILTER_DEFAULT_HIGH_HZ,
};
static uint32_t filter_revision = 1U;
static struct semg_gate_config gate_config = { .enabled = false, .threshold = SEMG_GATE_DEFAULT_THRESHOLD };

static inline uint16_t sat_inc_u16(uint16_t value)
{
  return value == UINT16_MAX ? value : (uint16_t)(value + 1U);
}

/* Thread-owned processing state of the current epoch. */
static struct {
  uint32_t epoch;
  uint32_t generation;
  uint16_t rate_hz;
  uint8_t sample_count;
  uint32_t filter_revision;
  struct semg_filter anti_alias;
  struct semg_filter filter;
  struct semg_gate gate;
  float window[4]; /* oldest first */
  bool primed;
  uint32_t expected; /* next input index */
  uint32_t next_pos; /* next output after window[1], in 1/rate_hz of an input period */
  struct sensor_semg_block block;
  uint32_t first_sample;
  uint8_t index;
  bool corrupted;
} work;

static void emit_sample(float value)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  bool redesign = work.filter_revision != filter_revision;
  struct semg_filter_config wanted = filter_config;
  struct semg_gate_config gating = gate_config;
  work.filter_revision = filter_revision;
  k_spin_unlock(&semg_lock, key);
  if (redesign)
    semg_filter_design(&work.filter, &wanted, work.rate_hz);

  /* Filter before the gain: offset and mains must not use up the output range. */
  float amplified = semg_filter_step(&work.filter, value) * (float)atomic_get(&semg_gain);
  int32_t diff = (int32_t)lroundf(CLAMP(amplified, -1.0e9f, 1.0e9f));
  int16_t pcm = (int16_t)CLAMP(diff, INT16_MIN, INT16_MAX);
  work.block.samples[work.index][0] = semg_gate_step(&work.gate, &gating, pcm);
  work.block.samples[work.index][1] = 0;

  int32_t magnitude = diff < 0 ? -diff : diff;
  key = k_spin_lock(&semg_lock);
  stats_window.diff_last = pcm;
  stats_window.diff_peak = MAX(stats_window.diff_peak, (uint16_t)MIN(magnitude, (int32_t)INT16_MAX));
  if (diff > INT16_MAX || diff < INT16_MIN)
    stats_window.diff_saturated = sat_inc_u16(stats_window.diff_saturated);
  stats_window.samples = sat_inc_u16(stats_window.samples);
  k_spin_unlock(&semg_lock, key);

  if (++work.index < work.sample_count)
    return;
  work.block.first_sample = work.first_sample;
  work.block.generation = work.generation;
  work.block.sample_count = work.sample_count;
  work.first_sample += work.sample_count;
  work.index = 0;
  if (!work.corrupted && sensor_hub_submit_semg_block(&work.block) == -ENOBUFS) {
    key = k_spin_lock(&semg_lock);
    stats_window.overflow_drops = sat_inc_u16(stats_window.overflow_drops);
    k_spin_unlock(&semg_lock, key);
  }
  work.corrupted = false;
}

/* One 4 kHz input: anti-alias, then 4-point cubic (Lagrange) interpolation at each output
 * instant k / rate. Output k lies between window[1] and window[2]. */
static void feed_input(float input)
{
  float x = semg_filter_step(&work.anti_alias, input);
  if (!work.primed) {
    work.primed = true;
    for (size_t i = 0; i < ARRAY_SIZE(work.window); ++i)
      work.window[i] = x;
    work.next_pos = 2U * work.rate_hz; /* output 0 is input 0, at window[1] two inputs from now */
    return;
  }
  memmove(work.window, work.window + 1, 3U * sizeof(work.window[0]));
  work.window[3] = x;
  work.next_pos -= work.rate_hz;
  if (work.next_pos >= work.rate_hz)
    return;
  float m = (float)work.next_pos / (float)work.rate_hz;
  const float* w = work.window;
  float y = w[0] * (-m * (m - 1.0f) * (m - 2.0f) / 6.0f) + w[1] * ((m + 1.0f) * (m - 1.0f) * (m - 2.0f) / 2.0f)
      + w[2] * (-(m + 1.0f) * m * (m - 2.0f) / 2.0f) + w[3] * ((m + 1.0f) * m * (m - 1.0f) / 6.0f);
  work.next_pos += INPUT_RATE_HZ;
  emit_sample(y);
}

static void semg_line_thread(void* p1, void* p2, void* p3)
{
  ARG_UNUSED(p1);
  ARG_UNUSED(p2);
  ARG_UNUSED(p3);
  struct semg_chunk chunk;
  float last_input = 0.0f;

  while (1) {
    k_msgq_get(&semg_chunks, &chunk, K_FOREVER);

    k_spinlock_key_t key = k_spin_lock(&semg_lock);
    bool valid = state.running && chunk.epoch == state.epoch;
    bool new_session = valid && chunk.epoch != work.epoch;
    uint16_t rate_hz = state.rate_hz;
    uint8_t sample_count = state.sample_count;
    uint32_t generation = state.generation;
    if (valid && chunk.clipped)
      stats_window.diff_saturated = sat_inc_u16(stats_window.diff_saturated);
    k_spin_unlock(&semg_lock, key);
    if (!valid || rate_hz == 0U || sample_count == 0U || sample_count > SENSOR_HUB_SEMG_SAMPLES)
      continue;

    if (new_session) {
      memset(&work, 0, sizeof(work)); /* filter revision 0: design before the first output */
      work.epoch = chunk.epoch;
      work.generation = generation;
      work.rate_hz = rate_hz;
      work.sample_count = sample_count;
      semg_filter_design_lowpass8(&work.anti_alias, ANTI_ALIAS_FRACTION * (float)rate_hz, (float)INPUT_RATE_HZ);
      semg_gate_reset(&work.gate, rate_hz);
    }
    /* A lost chunk keeps the time base: hold the last input and discard the block. */
    while (work.expected != chunk.first) {
      work.corrupted = true;
      feed_input(last_input);
      ++work.expected;
    }
    for (size_t i = 0; i < CHUNK_SAMPLES; ++i) {
      last_input = (float)chunk.samples[i] * INPUT_SCALE;
      feed_input(last_input);
    }
    work.expected += CHUNK_SAMPLES;
  }
}

void semg_line_push_isr(int32_t sample_q8, bool clipped)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (!state.running) {
    k_spin_unlock(&semg_lock, key);
    return;
  }
  filling.samples[fill_count++] = sample_q8;
  filling.clipped |= clipped ? 1U : 0U;
  if (fill_count == CHUNK_SAMPLES) {
    filling.epoch = state.epoch;
    filling.first = input_index;
    input_index += CHUNK_SAMPLES;
    if (k_msgq_put(&semg_chunks, &filling, K_NO_WAIT))
      stats_window.overflow_drops = sat_inc_u16(stats_window.overflow_drops);
    fill_count = 0U;
    filling.clipped = 0U;
  }
  k_spin_unlock(&semg_lock, key);
}

int semg_adc_init(void)
{
  k_thread_create(&semg_thread_data, semg_stack, K_THREAD_STACK_SIZEOF(semg_stack), semg_line_thread, NULL, NULL,
      NULL, SEMG_PRIORITY, 0, K_NO_WAIT);
  k_thread_name_set(&semg_thread_data, "sEMG_LINE");
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  state.ready = true;
  k_spin_unlock(&semg_lock, key);
  LOG_INF("sEMG no LINE IN pronto: TIP - RING (IN2L - IN2R), 4000 Hz reamostrado, ganho digital %dx",
      (int)atomic_get(&semg_gain));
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
  if (state.ready) {
    state.running = false;
    state.armed = true;
    state.rate_hz = profile->semg_rate_hz;
    state.sample_count = profile->semg_samples;
    state.generation = generation;
    ++state.epoch;
  }
  k_spin_unlock(&semg_lock, key);
}

void semg_adc_stop(void)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  state.armed = false;
  state.running = false;
  ++state.epoch;
  k_spin_unlock(&semg_lock, key);
}

/* Sample 0 follows the first post-warmup microphone sample, by less than one DMA buffer. */
void semg_adc_notify_audio_epoch(uint32_t generation)
{
  k_spinlock_key_t key = k_spin_lock(&semg_lock);
  if (state.ready && state.armed && !state.running && state.generation == generation) {
    state.running = true;
    fill_count = 0U;
    input_index = 0U;
    filling.clipped = 0U;
  }
  k_spin_unlock(&semg_lock, key);
}

void semg_adc_set_gain(uint16_t gain)
{
  atomic_set(&semg_gain, (atomic_val_t)CLAMP(gain, ORC_SEMG_GAIN_MIN, ORC_SEMG_GAIN_MAX));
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
  memset(&stats_window, 0, sizeof(stats_window));
  k_spin_unlock(&semg_lock, key);
}

void semg_adc_on_block_consumed(bool waited_for_semg)
{
  /* Nothing to trim: sEMG and microphone run from the same audio clock. */
  ARG_UNUSED(waited_for_semg);
}
