/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef SENSOR_HUB_H_
#define SENSOR_HUB_H_
#include "orc_profile.h"
#include <zephyr/kernel.h>
#include <zephyr/types.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Capacities, not active counts: one 20 ms packet holds 40 (2 kHz) or 80 (4 kHz) mic
 * samples and semg_rate/50 sEMG pairs (5..50), per the runtime sensor configuration. */
#define SENSOR_HUB_SAMPLES_PER_PACKET ORC_MAX_MIC_SAMPLES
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
#define MIC_RAW_SIZE ORC_MAX_MIC_RAW_SIZE
#define SEMG_RAW_SIZE ORC_MAX_SEMG_RAW_SIZE
#define TELEMETRY_HEADER_SIZE ORC_TELEMETRY_HEADER_SIZE
#define TELEMETRY_MAX_PAYLOAD ORC_MAX_PAYLOAD

/* Physical SAADC (semg_adc.c) or external producer: signed PCM16, semg_rate/50 pairs per
 * 20 ms block. sample_count must match the profile for the captured generation.
 * first_sample advances by sample_count including discarded blocks.
 * The UART link quantizes to the configured bit width (wire v6).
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
  /* Layout captured with the packet, so the sender never reads a changing profile. */
  uint8_t mic_samples;
  uint8_t mic_bits;
  uint8_t semg_samples;
  uint8_t semg_bits;
  uint8_t imu_rate_hz;
  int16_t mic[SENSOR_HUB_SAMPLES_PER_PACKET]; /* filtered, gated PCM16 */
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

/* Per-sensor configuration (UART test mode). Gains (mic PGA/digital, sEMG) apply at any
 * time; rates, bit widths and IMU ranges require the stream stopped (-EBUSY otherwise)
 * and start a new generation. The mic rate selects the ECO (2 kHz) or PRECISION (4 kHz)
 * chain. Lost on reboot. */
void sensor_hub_config_get(struct orc_sensor_config* config);
int sensor_hub_config_set(const struct orc_sensor_config* config);

/* Diagnostic window for the UART test-mode status panel. Counters cover the time
 * since the previous sensor_hub_diag_take(); mic levels use the filtered PCM16
 * capture (before PCM8 quantization) and update even while the stream is stopped.
 */
struct sensor_hub_diag {
  bool streaming;
  uint8_t profile;
  bool imu_present; /* BMI270 configured and its 50 Hz thread running. */
  bool imu_valid;   /* Last reading valid and <= 100 ms old. */
  int16_t pitch, roll, yaw;
  uint16_t imu_age_ms; /* UINT16_MAX when no reading exists. */
  uint16_t imu_valid_count;
  uint16_t imu_invalid_count;
  uint16_t audio_blocks;
  uint16_t audio_gaps;
  uint16_t mic_peak; /* |PCM16| maximum in the window. */
  uint16_t mic_rms;  /* PCM16 RMS in the window. */
  uint16_t slab_drops;
};
void sensor_hub_diag_take(struct sensor_hub_diag* out);

#ifdef __cplusplus
}
#endif
#endif
