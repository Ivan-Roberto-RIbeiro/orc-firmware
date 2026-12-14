/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#include "semg_sim.h"

BUILD_ASSERT(SENSOR_HUB_SEMG_CHANNELS == 2);
BUILD_ASSERT(SENSOR_HUB_SEMG_SAMPLES == 30);
BUILD_ASSERT(CONFIG_ORC_SEMG_SIMULATION_MODE >= 1 && CONFIG_ORC_SEMG_SIMULATION_MODE <= 3);

/* One 50 Hz cycle at 1500 Hz, Q15. Integer arithmetic avoids adding floating
 * point work to the audio producer. Step 2 -> 100 Hz, step 3 -> 150 Hz.
 */
static const int16_t sine_q15[30]
    = { 0, 6813, 13328, 19260, 24351, 28377, 31163, 32587, 32587, 31163, 28377, 24351, 19260, 13328, 6813, 0, -6813,
        -13328, -19260, -24351, -28377, -31163, -32587, -32587, -31163, -28377, -24351, -19260, -13328, -6813 };

#ifdef CONFIG_ORC_MULTIMODE
/* One 50 Hz cycle at 2500 Hz; same tone frequencies and real-time envelopes. */
static const int16_t precision_sine_q15[50] = { 0, 4107, 8149, 12062, 15786, 19260, 22431, 25247, 27666, 29648, 31163,
  32187, 32702, 32702, 32187, 31163, 29648, 27666, 25247, 22431, 19260, 15786, 12062, 8149, 4107, 0, -4107, -8149,
  -12062, -15786, -19260, -22431, -25247, -27666, -29648, -31163, -32187, -32702, -32702, -32187, -31163, -29648,
  -27666, -25247, -22431, -19260, -15786, -12062, -8149, -4107 };
#endif

/* Stateless hash: channels decorrelate and dropped blocks require no catch-up.
 * All overflow is defined unsigned 32-bit arithmetic.
 */
static int32_t noise_sample(uint32_t sample, uint32_t channel)
{
  uint32_t x = sample + 0x9e3779b9U * (channel + 1U);
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return (int32_t)(x & 0xffffU) - 32768;
}

/* Four-second cycle: each channel contracts for two seconds, offset by two
 * seconds, with 200 ms ramps. Rest retains a small baseline (2% gain).
 */
static int32_t burst_gain(uint32_t sample, uint32_t channel, uint32_t rate)
{
  uint32_t cycle = rate * 4U, active = rate * 2U, ramp = rate / 5U;
  uint32_t phase = ((sample % cycle) + channel * active) % cycle;
  if (phase >= active)
    return 20;
  if (phase < ramp)
    return 20 + (int32_t)(phase * 980U / ramp);
  if (phase > active - ramp)
    return 20 + (int32_t)((active - phase) * 980U / ramp);
  return 1000;
}

void semg_sim_fill_profile(const struct orc_profile* profile, uint32_t first_sample,
    int16_t samples[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS])
{
  const int16_t* table = sine_q15;
  uint32_t period = ARRAY_SIZE(sine_q15);
#ifdef CONFIG_ORC_MULTIMODE
  if (profile->id == ORC_PROFILE_PRECISION) {
    table = precision_sine_q15;
    period = ARRAY_SIZE(precision_sine_q15);
  }
#endif
  for (uint32_t i = 0; i < profile->semg_samples; ++i) {
    uint32_t n = first_sample + i;
    for (uint32_t ch = 0; ch < SENSOR_HUB_SEMG_CHANNELS; ++ch) {
      int32_t tone = table[((n % period) * (ch + 2U)) % period];
      int32_t value;
      if (CONFIG_ORC_SEMG_SIMULATION_MODE == 1) {
        value = tone * (ch == 0 ? 12000 : 18000) / 32767;
      } else if (CONFIG_ORC_SEMG_SIMULATION_MODE == 2) {
        value = (tone / 4 + noise_sample(n, ch) / 2) * burst_gain(n, ch, profile->semg_rate_hz) / 1000;
      } else {
        value = noise_sample(n, ch);
      }
      samples[i][ch] = (int16_t)value;
    }
  }
}

void semg_sim_fill(uint32_t first_sample, int16_t samples[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS])
{
  semg_sim_fill_profile(orc_profile_get(ORC_PROFILE_ECO), first_sample, samples);
}

const char* semg_sim_mode_name(void)
{
  if (CONFIG_ORC_SEMG_SIMULATION_MODE == 1)
    return "senoides 100/150 Hz";
  if (CONFIG_ORC_SEMG_SIMULATION_MODE == 2)
    return "rajadas alternadas";
  return "ruido para estresse BLE";
}
