idf_component_register(
    SRCS main.cpp ai.cpp alarm.cpp info.cpp audio.cpp config.cpp crash.cpp display.cpp face.cpp live.cpp memory.cpp mp3_shim.cpp net.cpp news.cpp ota.cpp podcast.cpp presence.cpp reminders.cpp remote_log.cpp skills.cpp text.cpp topics.cpp wake.cpp web.cpp
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2s esp_driver_i2c esp_driver_gpio esp_wifi esp_http_client esp_http_server esp_https_ota esp_netif nvs_flash
             app_update esp_timer esp_system mbedtls
    EMBED_FILES ../models/okay_nabu.tflite
    EMBED_TXTFILES ../web/index.html ../web/admin.html)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
