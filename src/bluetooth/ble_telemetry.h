/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef BLE_TELEMETRY_H_
#define BLE_TELEMETRY_H_

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * UUIDs Customizados de 128 bits para o Serviço Tiresias:
 * Serviço:         12345678-1234-5678-1234-56789abcdef0
 * Telemetria (Tx): 12345678-1234-5678-1234-56789abcdef1 (Notify - ECO <=162 / Precision <=172 bytes)
 * Controle (Rx):   12345678-1234-5678-1234-56789abcdef2 (Read status / Write Start, Stop, profile)
 * Botoes/estado:   12345678-1234-5678-1234-56789abcdef3 (Read 8 bytes, gate/zero IMU)
 */

#define BT_UUID_TIRESIAS_SERVICE_VAL BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0)

#define BT_UUID_TIRESIAS_TELEMETRY_VAL BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef1)

#define BT_UUID_TIRESIAS_CTRL_VAL BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef2)

#define BT_UUID_TIRESIAS_SERVICE BT_UUID_DECLARE_128(BT_UUID_TIRESIAS_SERVICE_VAL)
#define BT_UUID_TIRESIAS_TELEMETRY BT_UUID_DECLARE_128(BT_UUID_TIRESIAS_TELEMETRY_VAL)
#define BT_UUID_TIRESIAS_CTRL BT_UUID_DECLARE_128(BT_UUID_TIRESIAS_CTRL_VAL)
#define BT_UUID_TIRESIAS_FEATURES                                                                                      \
  BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef3))

/* Configuracao opcional Read 12 / Write 8: filtro e porcentagem do gate. */
#define BT_UUID_TIRESIAS_SETTINGS                                                                                      \
  BT_UUID_DECLARE_128(BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef4))

/* Comandos recebidos via Característica de Controle */
#define BLE_CTRL_CMD_START_TEST 0x01
#define BLE_CTRL_CMD_STOP_TEST 0x02
/* SET_PROFILE: [0x03, 0=ECO / 1=Precision], only while stopped. */
#define BLE_CTRL_CMD_SET_PROFILE 0x03

/* Inicialização do subsistema BLE Telemetry */
int ble_telemetry_init(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_TELEMETRY_H_ */
