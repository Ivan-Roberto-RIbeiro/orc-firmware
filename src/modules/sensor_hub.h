/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef SENSOR_HUB_H_
#define SENSOR_HUB_H_
#include "orc_profile.h"
#include <zephyr/kernel.h>
#include <zephyr/types.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SENSOR_HUB_SAMPLES_PER_PACKET ORC_MIC_SAMPLES
/* Capacity, not the active count: ECO uses 30 pairs; Precision uses 25. */
#define SENSOR_HUB_SEMG_SAMPLES ORC_MAX_SEMG_SAMPLES
#define SENSOR_HUB_SEMG_CHANNELS ORC_SEMG_CHANNELS
#define SENSOR_FLAG_AUDIO BIT(0)
#define SENSOR_FLAG_SEMG BIT(1)
#define SENSOR_FLAG_IMU_VALID BIT(2)
#define SENSOR_FLAG_IMU_NEW BIT(3)
/* v4 flags distinguish independent raw and LZ4 blocks. */
#define SENSOR_FLAG_MIC_LZ4 BIT(4)
#define SENSOR_FLAG_SEMG_LZ4 BIT(5)
#define SENSOR_FLAG_PRECISION BIT(6)
/* Header bytes 24..29 carry pitch(i8), age(u8), roll(i16 LE), yaw(i16 LE). */
#define SENSOR_FLAG_IMU_YAW BIT(7)
#define MIC_RAW_SIZE ORC_MIC_SAMPLES
#define SEMG_RAW_SIZE ORC_MAX_SEMG_RAW_SIZE
#define TELEMETRY_HEADER_SIZE ORC_TELEMETRY_HEADER_SIZE
#define TELEMETRY_MAX_PAYLOAD ORC_MAX_PAYLOAD

/* Physical SAADC (semg_adc.c) or external producer: signed PCM16, 30 pairs/20 ms in ECO
 * or 25 pairs/10 ms in Precision. sample_count must match the
 * profile for the captured generation.
 * first_sample advances by sample_count including discarded blocks.
 * ECO rounds/saturates to PCM12; Precision sends the original PCM16 values.
 * generation must be captured BEFORE starting acquisition; stale blocks rejected.
 * Return -EAGAIN while stopped, -ESTALE across sessions, -ENOBUFS on overflow.
 * Return -EBUSY when CONFIG_ORC_SEMG_SIMULATION owns the source.
 * This queue copies data and is callable from an ISR (K_NO_WAIT).
 */
struct sensor_semg_block {
  uint32_t first_sample;
  uint32_t generation;
  uint8_t sample_count;
  int16_t samples[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS];
};
int sensor_hub_submit_semg_block(const struct sensor_semg_block* block);
uint32_t sensor_hub_generation_get(void);

/* Internal, naturally aligned slab object. Only the explicit wire header is sent. */
struct sensor_packet_t {
  void* fifo_reserved;
  uint32_t sequence_number;
  uint32_t captured_ms;
  uint32_t generation;
  uint32_t semg_first_sample;
  int16_t pitch;
  int16_t roll;
  int16_t yaw;
  uint16_t imu_age_ms;
  uint8_t flags;
  int8_t mic[SENSOR_HUB_SAMPLES_PER_PACKET];
  int16_t semg[SENSOR_HUB_SEMG_SAMPLES][SENSOR_HUB_SEMG_CHANNELS];
};
#define SENSOR_PACKET_PAYLOAD_SIZE (sizeof(struct sensor_packet_t) - sizeof(void*))
int sensor_hub_init(void);
/* Thread-context control; mode selection is rejected while streaming. */
int sensor_hub_set_profile(enum orc_profile_id id);
struct sensor_hub_status {
  const struct orc_profile* profile;
  uint32_t generation;
  bool streaming;
};
/* Consistent snapshot for GATT control reads; thread context. */
void sensor_hub_status_get(struct sensor_hub_status* status);
/* Toggle gate under the same lock as START/profile selection. */
int sensor_hub_gate_toggle(void);
int sensor_hub_start(void);
int sensor_hub_stop(void);
bool sensor_hub_is_running(void);
extern struct k_fifo sensor_data_fifo;
/* Optional GATT settings v1: version/profile/percent/flags, low/high/revision/session LE. */
#define SENSOR_SETTINGS_SIZE 12
void sensor_hub_settings_get(uint8_t value[SENSOR_SETTINGS_SIZE]);
int sensor_hub_settings_set(uint8_t profile, uint16_t low, uint16_t high, uint8_t percent);

#ifdef __cplusplus
}
#endif
#endif
