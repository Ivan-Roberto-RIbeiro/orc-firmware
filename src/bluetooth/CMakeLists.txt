# Test mode (CONFIG_ORC_UART_LINK) replaces BLE telemetry with src/modules/uart_link.c.
if(NOT CONFIG_ORC_UART_LINK)
    target_sources(app PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/ble_telemetry.c
    )
endif()
