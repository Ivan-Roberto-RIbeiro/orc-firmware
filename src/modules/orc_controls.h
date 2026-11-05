/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef ORC_CONTROLS_H_
#define ORC_CONTROLS_H_
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Thread context only. State is volatile and protected by an internal mutex. */
int orc_controls_init(void);
void orc_controls_poll(void);
int orc_controls_gate_toggle(bool streaming, uint16_t rate);
bool orc_controls_calibrating(void);
void orc_controls_reset_gate(void);
uint8_t orc_controls_gate_percent_get(void);
/* Sensor Hub validates range and serializes this against START/B4. */
void orc_controls_gate_percent_set(uint8_t percent, bool reset);
void orc_controls_audio(int16_t* samples, size_t count, uint16_t rate);
void orc_controls_audio_gap(void);
void orc_controls_imu(float ax, float ay, float az, float gx, float gy, float gz, float dt_s, bool valid,
    int16_t* pitch, int16_t* roll, int16_t* yaw);
/* v1, flags, threshold PCM16 LE, calibration milliseconds LE, revision LE. */
#define ORC_CONTROLS_STATUS_SIZE 8
void orc_controls_status(uint8_t value[ORC_CONTROLS_STATUS_SIZE]);
#endif
