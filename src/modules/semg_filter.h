/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef SEMG_FILTER_H_
#define SEMG_FILTER_H_

#include <stdbool.h>
#include <stdint.h>

/* Band-pass (4th order Butterworth high-pass + low-pass) and mains notches applied on the DK
 * to the sEMG (L - R) difference, before the digital gain. Pure math: no locking, one
 * instance per consumer thread. */

#define SEMG_FILTER_NOTCH_HZ 60U
/* One notch on the mains and on each harmonic up to 540 Hz, all 6 Hz wide at -3 dB: the mains
 * measured here drifts between about 59.7 and 60 Hz. Those above 0.49 * rate are left out. */
#define SEMG_FILTER_NOTCH_COUNT 9U
#define SEMG_FILTER_NOTCH_WIDTH_HZ 6.0f
#define SEMG_FILTER_LOW_MIN_HZ 1U
#define SEMG_FILTER_HIGH_MAX_HZ 1249U
#define SEMG_FILTER_DEFAULT_LOW_HZ 20U
#define SEMG_FILTER_DEFAULT_HIGH_HZ 450U
#define SEMG_FILTER_MAX_STAGES (4U + SEMG_FILTER_NOTCH_COUNT) /* band-pass + notches */

struct semg_filter_config {
  bool bandpass;
  bool notch;
  uint16_t low_hz;  /* high-pass cut-off */
  uint16_t high_hz; /* low-pass cut-off, > low_hz */
};

struct semg_biquad {
  float b0, b1, b2, a1, a2;
  float s1, s2; /* transposed direct form II state */
};

struct semg_filter {
  struct semg_biquad stage[SEMG_FILTER_MAX_STAGES];
  uint8_t count;
  bool primed;
};

/* 0 when the cut-offs are in range and ordered, otherwise -EINVAL. */
int semg_filter_validate(const struct semg_filter_config* config);

/* Rebuild the stages for rate_hz and clear the state. Cut-offs that the rate cannot
 * represent (at or above 0.49 * rate) leave their stage out. */
void semg_filter_design(struct semg_filter* filter, const struct semg_filter_config* config, uint16_t rate_hz);

/* 8th order Butterworth low-pass at hz, for anti-aliasing before a rate change. */
void semg_filter_design_lowpass8(struct semg_filter* filter, float hz, float rate_hz);

/* Filter one sample. With no stages the input is returned unchanged. The first sample
 * after a design starts the stages in steady state, so an electrode offset does not
 * produce a start-up step. */
float semg_filter_step(struct semg_filter* filter, float input);

/* RMS gate applied after the digital gain: while the RMS of the last 100 ms stays at or
 * below the threshold the output is zero; once above, it stays open for 100 ms more.
 * Same rule as rms_gate() in the workstation. */
#define SEMG_GATE_WINDOW_MS 100U
#define SEMG_GATE_HOLD_MS 100U
#define SEMG_GATE_MAX_WINDOW 400U /* 100 ms at 4000 Hz */
#define SEMG_GATE_DEFAULT_THRESHOLD 3520U /* PCM16 RMS; 220 counts of PCM12 */

struct semg_gate_config {
  bool enabled;
  uint16_t threshold; /* PCM16 RMS, 1..32767 */
};

struct semg_gate {
  int16_t history[SEMG_GATE_MAX_WINDOW];
  int64_t sum_squares; /* exact running sum over history[0..window) */
  uint16_t window;
  uint16_t hold_samples;
  uint16_t index;
  uint16_t hold;
};

/* 0 when the threshold is in range, otherwise -EINVAL. */
int semg_gate_validate(const struct semg_gate_config* config);

/* Clear the window (the gate starts closed) and size it for rate_hz. */
void semg_gate_reset(struct semg_gate* gate, uint16_t rate_hz);

/* Feed one sample and return it, or 0 while the gate is enabled and closed. The window
 * keeps tracking while disabled, so enabling takes effect immediately. */
int16_t semg_gate_step(struct semg_gate* gate, const struct semg_gate_config* config, int16_t input);

#endif /* SEMG_FILTER_H_ */
