/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#include "orc_profile.h"
#include <errno.h>
#include <stddef.h>
#include <zephyr/init.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

/* Defaults reproduce the former ECO stream: mic 2 kHz/8 bit, sEMG 1.5 kHz/12 bit. */
static struct orc_profile eco = {
  .id = ORC_PROFILE_ECO,
  .name = "ECO",
  .mic_rate_hz = 2000,
  .block_ms = ORC_BLOCK_MS,
  .wire_version = ORC_WIRE_VERSION,
};

#ifdef CONFIG_ORC_MULTIMODE
static struct orc_profile precision = {
  .id = ORC_PROFILE_PRECISION,
  .name = "PRECISION",
  .mic_rate_hz = 4000,
  .block_ms = ORC_BLOCK_MS,
  .wire_version = ORC_WIRE_VERSION,
};
#endif

BUILD_ASSERT(2000 * ORC_BLOCK_MS / 1000 == ORC_MIC_SAMPLES);
BUILD_ASSERT(4000 * ORC_BLOCK_MS / 1000 == ORC_MAX_MIC_SAMPLES);
BUILD_ASSERT(ORC_SEMG_RATE_MAX_HZ * ORC_BLOCK_MS / 1000 == ORC_MAX_SEMG_SAMPLES);
BUILD_ASSERT(ORC_SEMG_RATE_STEP_HZ * ORC_BLOCK_MS / 1000 == 1);
BUILD_ASSERT(ORC_MAX_MIC_SAMPLES <= UINT8_MAX && ORC_MAX_SEMG_SAMPLES <= UINT8_MAX);

static void rebuild(struct orc_profile* p, uint8_t mic_bits, uint16_t semg_rate_hz, uint8_t semg_bits)
{
  p->mic_samples = (uint8_t)(p->mic_rate_hz * ORC_BLOCK_MS / 1000U);
  p->mic_bits = mic_bits;
  p->semg_rate_hz = semg_rate_hz;
  p->semg_bits = semg_bits;
  p->semg_samples = (uint8_t)(semg_rate_hz * ORC_BLOCK_MS / 1000U);
  p->mic_raw_size = orc_packed_size(p->mic_samples, mic_bits);
  p->semg_raw_size = orc_packed_size(p->semg_samples * ORC_SEMG_WIRE_CHANNELS, semg_bits);
  p->max_payload = ORC_TELEMETRY_HEADER_SIZE + ORC_LAYOUT_SIZE + p->mic_raw_size + p->semg_raw_size;
}

void orc_profile_configure(uint8_t mic_bits, uint16_t semg_rate_hz, uint8_t semg_bits)
{
  rebuild(&eco, mic_bits, semg_rate_hz, semg_bits);
#ifdef CONFIG_ORC_MULTIMODE
  rebuild(&precision, mic_bits, semg_rate_hz, semg_bits);
#endif
}

static int profiles_init(void)
{
  orc_profile_configure(8, 1500, 12);
  return 0;
}
/* Descriptors must be valid before Sensor Hub or the UART link read them. */
SYS_INIT(profiles_init, PRE_KERNEL_1, 0);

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

int orc_config_validate(const struct orc_sensor_config* c)
{
  if (!c)
    return -EINVAL;
  if (c->mic_rate_hz == 4000 && !IS_ENABLED(CONFIG_ORC_MULTIMODE))
    return -ENOTSUP;
  if (c->mic_rate_hz != 2000 && c->mic_rate_hz != 4000)
    return -EINVAL;
  if (c->mic_bits < ORC_MIC_BITS_MIN || c->mic_bits > ORC_MIC_BITS_MAX || c->line_pga_db > ORC_LINE_PGA_MAX_DB
      || c->mic_digital_db < ORC_MIC_DIGITAL_MIN_DB || c->mic_digital_db > ORC_MIC_DIGITAL_MAX_DB)
    return -EINVAL;
  if (c->semg_bits < ORC_SEMG_BITS_MIN || c->semg_bits > ORC_SEMG_BITS_MAX || c->semg_rate_hz < ORC_SEMG_RATE_MIN_HZ
      || c->semg_rate_hz > ORC_SEMG_RATE_MAX_HZ || c->semg_rate_hz % ORC_SEMG_RATE_STEP_HZ
      || c->semg_gain < ORC_SEMG_GAIN_MIN || c->semg_gain > ORC_SEMG_GAIN_MAX)
    return -EINVAL;
  if (c->imu_rate_hz != 25 && c->imu_rate_hz != 50 && c->imu_rate_hz != 100)
    return -EINVAL;
  if (c->accel_range_g != 2 && c->accel_range_g != 4 && c->accel_range_g != 8 && c->accel_range_g != 16)
    return -EINVAL;
  switch (c->gyro_range_dps) {
  case 125:
  case 250:
  case 500:
  case 1000:
  case 2000:
    return 0;
  default:
    return -EINVAL;
  }
}

void orc_config_encode(const struct orc_sensor_config* c, uint8_t out[ORC_CONFIG_SIZE])
{
  out[0] = ORC_CONFIG_VERSION;
  out[1] = c->mic_bits;
  sys_put_le16(c->mic_rate_hz, out + 2);
  out[4] = c->line_pga_db;
  out[5] = (uint8_t)c->mic_digital_db;
  out[6] = c->semg_bits;
  out[7] = c->imu_rate_hz;
  sys_put_le16(c->semg_rate_hz, out + 8);
  sys_put_le16(c->semg_gain, out + 10);
  out[12] = c->accel_range_g;
  out[13] = 0;
  sys_put_le16(c->gyro_range_dps, out + 14);
}

int orc_config_decode(const uint8_t* d, uint16_t len, struct orc_sensor_config* out)
{
  if (!d || !out || len != ORC_CONFIG_SIZE || d[0] != ORC_CONFIG_VERSION || d[13] != 0)
    return -EINVAL;
  out->mic_bits = d[1];
  out->mic_rate_hz = sys_get_le16(d + 2);
  out->line_pga_db = d[4];
  out->mic_digital_db = (int8_t)d[5];
  out->semg_bits = d[6];
  out->imu_rate_hz = d[7];
  out->semg_rate_hz = sys_get_le16(d + 8);
  out->semg_gain = sys_get_le16(d + 10);
  out->accel_range_g = d[12];
  out->gyro_range_dps = sys_get_le16(d + 14);
  return orc_config_validate(out);
}
