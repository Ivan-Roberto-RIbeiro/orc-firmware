target_sources(app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/orc_profile.c
    ${CMAKE_CURRENT_SOURCE_DIR}/orc_controls.c
    ${CMAKE_CURRENT_SOURCE_DIR}/sensor_hub.c
    ${CMAKE_CURRENT_SOURCE_DIR}/board_audio.c
    ${CMAKE_CURRENT_SOURCE_DIR}/sensores_test.c
)

target_sources_ifdef(CONFIG_ORC_SEMG_SIMULATION app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/semg_sim.c
)

if(NOT CONFIG_ORC_SEMG_SIMULATION)
    target_sources(app PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/semg_adc.c
    )
endif()
