/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef ORC_SEMG_SIM_H_
#define ORC_SEMG_SIM_H_

#include "sensor_hub.h"

/* Fill profile->semg_samples PCM16 pairs (capacity 30). Derived from first_sample:
 * sequence gaps advance the signal and START resets it with the packet counter.
 * Called only by Sensor Hub; no timer, ADC, heap allocation or sleeping.
 */
void semg_sim_fill_profile(const struct orc_profile* profile, uint32_t first_sample,
    int16_t samples[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS]);
/* Compatibility wrapper for an ECO block. */
void semg_sim_fill(uint32_t first_sample, int16_t samples[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS]);
const char* semg_sim_mode_name(void);

#endif
