with open('C:/orc-firmware/src/modules/sensor_hub.h', 'w', encoding='utf-8') as f:
    f.write('''/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef SENSOR_HUB_H_
#define SENSOR_HUB_H_

#include <zephyr/kernel.h>
#include <zephyr/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SENSOR_HUB_SAMPLES_PER_PACKET   50
#define SENSOR_HUB_SAMPLING_RATE_HZ     2500
#define SENSOR_HUB_SAMPLE_INTERVAL_US   (1000000 / SENSOR_HUB_SAMPLING_RATE_HZ) // 400 us
#define SENSOR_HUB_IMU_DIVIDER          50 // 2500 Hz / 50 = 50 Hz

#define SENSOR_HUB_ERROR_CODE           ((int16_t)0xFFFF)

struct __packed sensor_sample_t {
    int8_t emg1;
    int8_t emg2;
    int8_t mic1;
    int8_t mic2;
};

struct __packed sensor_packet_t {
    void *fifo_reserved;
    uint32_t sequence_number;
    int16_t  pitch;
    int16_t  roll;
    struct sensor_sample_t samples[SENSOR_HUB_SAMPLES_PER_PACKET];
};

#define SENSOR_PACKET_PAYLOAD_SIZE (sizeof(struct sensor_packet_t) - sizeof(void *))

int sensor_hub_init(void);
int sensor_hub_start(void);
int sensor_hub_stop(void);
bool sensor_hub_is_running(void);

extern struct k_fifo sensor_data_fifo;

#ifdef __cplusplus
}
#endif

#endif /* SENSOR_HUB_H_ */
''')