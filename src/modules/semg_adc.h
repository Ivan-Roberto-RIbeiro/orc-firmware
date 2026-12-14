/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef SEMG_ADC_H_
#define SEMG_ADC_H_

#include "orc_profile.h"
#include "semg_filter.h"
#include <stdbool.h>
#include <stdint.h>

/* Implemented by semg_adc.c (SAADC, A0/A3) or, with CONFIG_ORC_LINE_IN_SEMG, by semg_line.c
 * (LINE IN through the codec); details below that name the SAADC apply to the first. */

/** Initialize physical 2-channel SAADC (P0.04/AIN0 + P0.07/AIN3) and 16 MHz timer. */
int semg_adc_init(void);

/** True when both SAADC channels and the 16 MHz hardware timer initialized cleanly. */
bool semg_adc_is_ready(void);

/** Arm sEMG capture for a new stream generation before board_audio_reset_stream(). */
void semg_adc_arm(uint32_t generation, const struct orc_profile* profile);

/** Stop hardware timer and discard any partial sEMG block. */
void semg_adc_stop(void);

/** ISR-safe hook called by board_audio on the first post-warmup sample of generation. */
void semg_adc_notify_audio_epoch(uint32_t generation);

/** Digital (L - R) multiplier, 1..1000 (default 32; 1 with the LINE IN sEMG); applies on the next sample. */
void semg_adc_set_gain(uint16_t gain);
uint16_t semg_adc_get_gain(void);

/** Band-pass and 60 Hz notch applied to (L - R) before the gain; both on at boot with
 * 20..450 Hz. Applies on the next sample and restarts the filter state.
 * Returns 0 or -EINVAL. */
int semg_adc_set_filter(const struct semg_filter_config* config);
void semg_adc_get_filter(struct semg_filter_config* out);

/** RMS gate applied after the gain, before wire quantization; off at boot. Applies on the
 * next sample. Returns 0 or -EINVAL. The diagnostic diff_* values stay ungated. */
int semg_adc_set_gate(const struct semg_gate_config* config);
void semg_adc_get_gate(struct semg_gate_config* out);

/** Record block consumption timing to keep sEMG 0.25..2.0 ms ahead of audio without drift. */
void semg_adc_on_block_consumed(bool waited_for_semg);

/* Diagnostic window for the UART test-mode status panel (read-only, no effect on samples).
 * raw_* are kept for the DIAG layout and always 0: switching the inputs to read each wire
 * disturbed the differential samples. diff_* are the
 * filtered (L-R)*gain PCM16 values before wire quantization; diff_saturated also counts
 * clipping of the +/-150 mV differential input. min/max/last are 0 when samples == 0
 * (the SAADC timer only runs while streaming).
 */
struct semg_adc_stats {
  bool ready;
  bool running;
  uint16_t samples;
  uint16_t adc_errors;
  uint16_t overflow_drops;
  uint16_t raw_last[2];
  uint16_t raw_min[2];
  uint16_t raw_max[2];
  int16_t diff_last;
  uint16_t diff_peak;
  uint16_t diff_saturated;
};

/** Copy the current diagnostic window and start a new one. Thread context. */
void semg_adc_stats_take(struct semg_adc_stats* out);

/** LINE IN only: one 4 kHz (TIP - RING) sample, PCM16 with 8 fractional bits. I2S ISR.
 * clipped: one of the codec inputs reached full scale since the previous sample. */
void semg_line_push_isr(int32_t sample_q8, bool clipped);

#endif /* SEMG_ADC_H_ */
