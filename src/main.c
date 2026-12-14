/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifdef CONFIG_ORC_UART_LINK
#include "uart_link.h"
#else
#include "ble_telemetry.h"
#endif
#include "orc_controls.h"
#include "sensor_hub.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(main, CONFIG_LOG_DEFAULT_LEVEL);

int main(void)
{
  int ret;

  LOG_INF("=================================================");
  LOG_INF(" Firmware Tiresias Sensor Hub (nRF5340) ");
  LOG_INF("=================================================");

  ret = sensor_hub_init();
  if (ret != 0) {
    LOG_ERR("Falha ao inicializar Sensor Hub: %d", ret);
  }

  ret = orc_controls_init();
  if (ret)
    LOG_WRN("Botoes ORC indisponiveis: %d", ret);

#ifdef CONFIG_ORC_UART_LINK
  /* Test mode: BLE telemetry is not compiled and bt_enable() is not called. */
  ret = uart_link_init();
  if (ret != 0) {
    LOG_ERR("Falha ao inicializar o modo teste UART: %d", ret);
  }
  LOG_INF("MODO TESTE UART: conecte a workstation na COM da VCOM0 (USB de debug J-Link).");
#else
  ret = ble_telemetry_init();
  if (ret != 0) {
    LOG_ERR("Falha ao inicializar BLE Telemetry: %d", ret);
  }

  LOG_INF("Dispositivo anunciado como '%s'.", CONFIG_BT_DEVICE_NAME);
  LOG_INF("Envie [0x01] na caracteristica de Controle para iniciar a transmissao.");
#endif

  while (1) {
    orc_controls_poll();
    k_msleep(10);
  }

  return 0;
}