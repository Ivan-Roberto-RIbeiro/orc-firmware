/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */

#include "semg_filter.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#define PI_F 3.14159265f
/* Quality factors of the two sections of a 4th order Butterworth. */
#define BUTTERWORTH4_Q1 0.54119610f
#define BUTTERWORTH4_Q2 1.30656300f
#define NYQUIST_FRACTION 0.49f

enum section_kind {
  SECTION_LOW_PASS,
  SECTION_HIGH_PASS,
  SECTION_NOTCH,
};

int semg_filter_validate(const struct semg_filter_config* config)
{
  if (!config || config->low_hz < SEMG_FILTER_LOW_MIN_HZ || config->high_hz > SEMG_FILTER_HIGH_MAX_HZ
      || config->low_hz >= config->high_hz)
    return -EINVAL;
  return 0;
}

static void add_section(struct semg_filter* filter, enum section_kind kind, float hz, float q, float rate_hz)
{
  if (filter->count >= SEMG_FILTER_MAX_STAGES || hz >= NYQUIST_FRACTION * rate_hz)
    return;

  float w0 = 2.0f * PI_F * hz / rate_hz;
  float cw = cosf(w0);
  float alpha = sinf(w0) / (2.0f * q);
  float a0 = 1.0f + alpha;
  float b0, b1, b2;

  switch (kind) {
  case SECTION_LOW_PASS:
    b1 = 1.0f - cw;
    b0 = b2 = b1 / 2.0f;
    break;
  case SECTION_HIGH_PASS:
    b1 = -(1.0f + cw);
    b0 = b2 = -b1 / 2.0f;
    break;
  default:
    b0 = b2 = 1.0f;
    b1 = -2.0f * cw;
    break;
  }

  struct semg_biquad* s = &filter->stage[filter->count++];
  s->b0 = b0 / a0;
  s->b1 = b1 / a0;
  s->b2 = b2 / a0;
  s->a1 = -2.0f * cw / a0;
  s->a2 = (1.0f - alpha) / a0;
}

void semg_filter_design(struct semg_filter* filter, const struct semg_filter_config* config, uint16_t rate_hz)
{
  memset(filter, 0, sizeof(*filter));
  if (semg_filter_validate(config) || rate_hz == 0U)
    return;

  float rate = (float)rate_hz;
  /* A lower edge above Nyquist would leave no band at all: keep the signal instead. */
  if (config->bandpass && (float)config->low_hz < NYQUIST_FRACTION * rate) {
    add_section(filter, SECTION_HIGH_PASS, config->low_hz, BUTTERWORTH4_Q1, rate);
    add_section(filter, SECTION_HIGH_PASS, config->low_hz, BUTTERWORTH4_Q2, rate);
    add_section(filter, SECTION_LOW_PASS, config->high_hz, BUTTERWORTH4_Q1, rate);
    add_section(filter, SECTION_LOW_PASS, config->high_hz, BUTTERWORTH4_Q2, rate);
  }
  if (config->notch) {
    for (uint32_t harmonic = 1U; harmonic <= SEMG_FILTER_NOTCH_COUNT; ++harmonic) {
      float hz = (float)(harmonic * SEMG_FILTER_NOTCH_HZ);
      add_section(filter, SECTION_NOTCH, hz, hz / SEMG_FILTER_NOTCH_WIDTH_HZ, rate);
    }
  }
}

void semg_filter_design_lowpass8(struct semg_filter* filter, float hz, float rate_hz)
{
  static const float q[] = { 0.50979558f, 0.60134489f, 0.89997622f, 2.56291545f };

  memset(filter, 0, sizeof(*filter));
  for (size_t i = 0; i < sizeof(q) / sizeof(q[0]); ++i)
    add_section(filter, SECTION_LOW_PASS, hz, q[i], rate_hz);
}

float semg_filter_step(struct semg_filter* filter, float input)
{
  float x = input;

  for (uint8_t i = 0; i < filter->count; ++i) {
    struct semg_biquad* s = &filter->stage[i];
    float y;
    if (!filter->primed) {
      /* State of a section that has seen x forever: output x * H(1). */
      y = x * (s->b0 + s->b1 + s->b2) / (1.0f + s->a1 + s->a2);
      s->s2 = s->b2 * x - s->a2 * y;
      s->s1 = s->b1 * x - s->a1 * y + s->s2;
    } else {
      y = s->b0 * x + s->s1;
      s->s1 = s->b1 * x - s->a1 * y + s->s2;
      s->s2 = s->b2 * x - s->a2 * y;
    }
    x = y;
  }
  filter->primed = true;
  return x;
}

int semg_gate_validate(const struct semg_gate_config* config)
{
  if (!config || config->threshold == 0U || config->threshold > INT16_MAX)
    return -EINVAL;
  return 0;
}

void semg_gate_reset(struct semg_gate* gate, uint16_t rate_hz)
{
  memset(gate, 0, sizeof(*gate));
  uint32_t window = (uint32_t)rate_hz * SEMG_GATE_WINDOW_MS / 1000U;
  if (window == 0U)
    window = 1U;
  if (window > SEMG_GATE_MAX_WINDOW)
    window = SEMG_GATE_MAX_WINDOW;
  gate->window = (uint16_t)window;
  gate->hold_samples = (uint16_t)((uint32_t)rate_hz * SEMG_GATE_HOLD_MS / 1000U);
}

int16_t semg_gate_step(struct semg_gate* gate, const struct semg_gate_config* config, int16_t input)
{
  if (gate->window == 0U)
    return input;

  int32_t old = gate->history[gate->index];
  gate->sum_squares += (int64_t)((int32_t)input * input) - (int64_t)(old * old);
  gate->history[gate->index] = input;
  if (++gate->index >= gate->window)
    gate->index = 0U;

  bool open = false;
  if (gate->sum_squares > (int64_t)config->threshold * config->threshold * gate->window) {
    gate->hold = gate->hold_samples;
    open = true;
  } else if (gate->hold > 0U) {
    --gate->hold;
    open = true;
  }
  return (open || !config->enabled) ? input : 0;
}
