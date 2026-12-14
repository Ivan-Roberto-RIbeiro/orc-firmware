/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#include "orc_profile.h"
#include <stddef.h>
#include <zephyr/sys/util.h>

static const struct orc_profile eco = {
  .id = ORC_PROFILE_ECO,
  .name = "ECO",
  .mic_rate_hz = 2000,
  .semg_rate_hz = 1500,
  .semg_bits = 12,
  .semg_samples = 30,
  .block_ms = 20,
  .wire_version = 4,
  .semg_raw_size = 90,
  .max_payload = 162,
};

#ifdef CONFIG_ORC_MULTIMODE
static const struct orc_profile precision = {
  .id = ORC_PROFILE_PRECISION,
  .name = "PRECISION",
  .mic_rate_hz = 4000,
  .semg_rate_hz = 2500,
  .semg_bits = 16,
  .semg_samples = 25,
  .block_ms = 10,
  .wire_version = 5,
  .semg_raw_size = 100,
  .max_payload = 172,
};
#endif

BUILD_ASSERT(2000 * 20 / 1000 == ORC_MIC_SAMPLES);
BUILD_ASSERT(4000 * 10 / 1000 == ORC_MIC_SAMPLES);
BUILD_ASSERT(1500 * 20 / 1000 == ORC_MAX_SEMG_SAMPLES);
BUILD_ASSERT(2500 * 10 / 1000 <= ORC_MAX_SEMG_SAMPLES);
BUILD_ASSERT(25 * ORC_SEMG_CHANNELS * sizeof(int16_t) == ORC_MAX_SEMG_RAW_SIZE);
BUILD_ASSERT(ORC_MAX_PAYLOAD == 172);

const struct orc_profile* orc_profile_get(enum orc_profile_id id)
{
  if (id == ORC_PROFILE_ECO)
    return &eco;
#ifdef CONFIG_ORC_MULTIMODE
  if (id == ORC_PROFILE_PRECISION)
    return &precision;
#endif
  return NULL;
}

uint8_t orc_profile_supported_mask(void)
{
  return BIT(ORC_PROFILE_ECO) | (IS_ENABLED(CONFIG_ORC_MULTIMODE) ? BIT(ORC_PROFILE_PRECISION) : 0);
}
