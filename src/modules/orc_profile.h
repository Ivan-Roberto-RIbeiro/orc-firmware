/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef ORC_PROFILE_H_
#define ORC_PROFILE_H_

#include <stdbool.h>
#include <stdint.h>

/*
 * UART test mode (C:\orc-test-mode): the profile id only selects the microphone
 * chain (ECO = 2000 Hz FIR, PRECISION = 4000 Hz). Every packet covers 20 ms and
 * its layout (sample counts and bit widths) comes from the runtime sensor
 * configuration, so packets travel as self-describing wire v6. See
 * docs/uart-test-mode.md. The BLE telemetry of C:\orc-firmware (v4/v5) is not
 * built in this tree.
 */
enum orc_profile_id {
  ORC_PROFILE_ECO = 0,
  ORC_PROFILE_PRECISION = 1,
};

#define ORC_PROFILE_MASK 1U
/* board_audio block: 40 PCM16 samples (20 ms at 2 kHz, 10 ms at 4 kHz). */
#define ORC_MIC_SAMPLES 40U
#define ORC_BLOCK_MS 20U
#define ORC_MAX_MIC_SAMPLES 80U /* 4000 Hz x 20 ms */
#define ORC_SEMG_CHANNELS 2U    /* internal pair; only channel 0 (L - R) is sent */
#define ORC_SEMG_WIRE_CHANNELS 1U
#define ORC_MAX_SEMG_SAMPLES 50U /* 2500 Hz x 20 ms */
#define ORC_TELEMETRY_HEADER_SIZE 32U
#define ORC_LAYOUT_SIZE 8U
#define ORC_WIRE_VERSION 6U
#define ORC_MAX_MIC_RAW_SIZE (ORC_MAX_MIC_SAMPLES * 2U)
#define ORC_MAX_SEMG_RAW_SIZE (ORC_MAX_SEMG_SAMPLES * ORC_SEMG_WIRE_CHANNELS * 2U)
#define ORC_MAX_PAYLOAD \
  (ORC_TELEMETRY_HEADER_SIZE + ORC_LAYOUT_SIZE + ORC_MAX_MIC_RAW_SIZE + ORC_MAX_SEMG_RAW_SIZE)

/* Runtime descriptor; changed only while the stream is stopped (Sensor Hub control lock). */
struct orc_profile {
  enum orc_profile_id id;
  const char* name;
  uint16_t mic_rate_hz;
  uint8_t mic_samples; /* per 20 ms packet: 40 or 80 */
  uint8_t mic_bits;
  uint16_t semg_rate_hz;
  uint8_t semg_bits;
  uint8_t semg_samples; /* per 20 ms packet, per channel */
  uint8_t block_ms;
  uint8_t wire_version;
  uint16_t mic_raw_size;  /* bit-packed bytes before LZ4 */
  uint16_t semg_raw_size; /* bit-packed bytes before LZ4 */
  uint16_t max_payload;
};

/* NULL for invalid IDs or Precision when CONFIG_ORC_MULTIMODE is disabled. */
const struct orc_profile* orc_profile_get(enum orc_profile_id id);
/* Bit 0 = ECO; bit 1 = Precision compiled into this application. */
uint8_t orc_profile_supported_mask(void);

/*
 * Sensor configuration v1 (16 bytes LE, UART CONFIG_READ/CONFIG_WRITE):
 *   0 version=1 | 1 mic_bits | 2..3 mic_rate_hz | 4 line_pga_db | 5 mic_digital_db (i8)
 *   6 semg_bits | 7 imu_rate_hz | 8..9 semg_rate_hz | 10..11 semg_gain (x, linear)
 *   12 accel_range_g | 13 reserved=0 | 14..15 gyro_range_dps
 */
#define ORC_CONFIG_VERSION 1U
#define ORC_CONFIG_SIZE 16U
#define ORC_MIC_BITS_MIN 8U
#define ORC_MIC_BITS_MAX 16U
#define ORC_LINE_PGA_MAX_DB 29
#define ORC_MIC_DIGITAL_MIN_DB (-20)
/* The nRF PDM gain stops at +20 dB; the codec input volume reaches +31 dB. */
#ifdef CONFIG_ORC_LINE_IN_SEMG
#define ORC_MIC_DIGITAL_MAX_DB 20
#else
#define ORC_MIC_DIGITAL_MAX_DB 31
#endif
#define ORC_SEMG_BITS_MIN 8U
#define ORC_SEMG_BITS_MAX 16U
#define ORC_SEMG_RATE_MIN_HZ 250U
#define ORC_SEMG_RATE_MAX_HZ 2500U
#define ORC_SEMG_RATE_STEP_HZ 50U /* integer samples per 20 ms packet */
#define ORC_SEMG_GAIN_MIN 1U
#define ORC_SEMG_GAIN_MAX 1000U

struct orc_sensor_config {
  uint16_t mic_rate_hz;  /* 2000 (ECO chain) or 4000 (Precision chain) */
  uint8_t mic_bits;      /* 8..16, quantized from filtered PCM16 */
  uint8_t line_pga_db;    /* CS47L63 LINE IN analog PGA, 0..29 dB: sEMG, or analog mic */
  int8_t mic_digital_db; /* microphone digital gain, dB (nRF PDM or IN2L_VOL) */
  uint16_t semg_rate_hz; /* 250..2500, multiple of 50 */
  uint8_t semg_bits;     /* 8..16, quantized from (L - R) x gain PCM16 */
  uint16_t semg_gain;    /* digital (L - R) multiplier, 1..1000 (default 32; 1 with LINE IN sEMG) */
  uint8_t imu_rate_hz;   /* BMI270 polling: 25, 50 or 100 */
  uint8_t accel_range_g; /* 2, 4, 8 or 16 */
  uint16_t gyro_range_dps; /* 125, 250, 500, 1000 or 2000 */
};

/* Range check only (no hardware access). Returns 0 or -EINVAL / -ENOTSUP. */
int orc_config_validate(const struct orc_sensor_config* config);
void orc_config_encode(const struct orc_sensor_config* config, uint8_t out[ORC_CONFIG_SIZE]);
int orc_config_decode(const uint8_t* data, uint16_t len, struct orc_sensor_config* out);

/* Rebuild both profile descriptors (layout shared by ECO and PRECISION). Stream stopped. */
void orc_profile_configure(uint8_t mic_bits, uint16_t semg_rate_hz, uint8_t semg_bits);

/* Bytes of count samples packed at bits each. */
static inline uint16_t orc_packed_size(uint16_t count, uint8_t bits)
{
  return (uint16_t)(((uint32_t)count * bits + 7U) / 8U);
}

#endif
