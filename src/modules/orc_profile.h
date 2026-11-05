/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef ORC_PROFILE_H_
#define ORC_PROFILE_H_

#include <stdint.h>

enum orc_profile_id {
  ORC_PROFILE_ECO = 0,
  ORC_PROFILE_PRECISION = 1,
};

#define ORC_PROFILE_MASK 1U
#define ORC_MIC_SAMPLES 40U
#define ORC_SEMG_CHANNELS 2U
#define ORC_MAX_SEMG_SAMPLES 30U
#define ORC_MAX_SEMG_RAW_SIZE 100U
#define ORC_TELEMETRY_HEADER_SIZE 32U
#define ORC_MAX_PAYLOAD (ORC_TELEMETRY_HEADER_SIZE + ORC_MIC_SAMPLES + ORC_MAX_SEMG_RAW_SIZE)

/* Immutable descriptors; all rates are per channel and sizes are uncompressed bytes. */
struct orc_profile {
  enum orc_profile_id id;
  const char* name;
  uint16_t mic_rate_hz;
  uint16_t semg_rate_hz;
  uint8_t semg_bits;
  uint8_t semg_samples;
  uint8_t block_ms;
  uint8_t wire_version;
  uint16_t semg_raw_size;
  uint16_t max_payload;
};

/* NULL for invalid IDs or Precision when CONFIG_ORC_MULTIMODE is disabled. */
const struct orc_profile* orc_profile_get(enum orc_profile_id id);
/* Bit 0 = ECO; bit 1 = Precision compiled into this application. */
uint8_t orc_profile_supported_mask(void);

#endif
