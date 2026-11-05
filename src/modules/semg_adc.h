/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef SEMG_ADC_H_
#define SEMG_ADC_H_

#include "orc_profile.h"
#include <stdbool.h>
#include <stdint.h>

/** Initialize physical 2-channel SAADC (P0.04/AIN1 + P0.07/AIN5) and 16 MHz timer. */
int semg_adc_init(void);

/** True when both SAADC channels and the 16 MHz hardware timer initialized cleanly. */
bool semg_adc_is_ready(void);

/** Arm sEMG capture for a new stream generation before board_audio_reset_stream(). */
void semg_adc_arm(uint32_t generation, const struct orc_profile* profile);

/** Stop hardware timer and discard any partial sEMG block. */
void semg_adc_stop(void);

/** ISR-safe hook called by board_audio on the first post-warmup sample of generation. */
void semg_adc_notify_audio_epoch(uint32_t generation);

/** Record block consumption timing to keep sEMG 0.25..2.0 ms ahead of audio without drift. */
void semg_adc_on_block_consumed(bool waited_for_semg);

#endif /* SEMG_ADC_H_ */
