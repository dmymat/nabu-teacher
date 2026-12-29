idf_component_register(
    SRCS main.cpp ai.cpp audio.cpp config.cpp display.cpp face.cpp memory.cpp mp3_shim.cpp net.cpp ota.cpp presence.cpp text.cpp wake.cpp web.cpp
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2s esp_driver_i2c esp_driver_gpio esp_wifi esp_http_client esp_http_server esp_https_ota esp_netif nvs_flash
             app_update esp_timer mbedtls
    EMBED_FILES ../models/okay_nabu.tflite
    EMBED_TXTFILES ../web/index.html)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
