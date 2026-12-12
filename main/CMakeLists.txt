# The game itself (../game) is plain C shared with the PC build (../host); main/ is the board.
file(GLOB GAME_SRCS "${CMAKE_CURRENT_LIST_DIR}/../game/*.c")
idf_component_register(
    SRCS "app_main.c" "board.c" "audio.c" "sdlog.c" "net.c" "web.c" ${GAME_SRCS}
    INCLUDE_DIRS "." "../game"
    PRIV_REQUIRES esp_system esp_lcd esp_lcd_ek79007 esp_lcd_touch esp_lcd_touch_gt911 esp_driver_ledc esp_driver_i2c esp_driver_i2s
                  esp_hw_support esp_codec_dev fatfs sdmmc esp_driver_sdmmc nvs_flash spiffs esp_wifi esp_netif esp_event
                  esp_http_server esp_http_client esp-tls mbedtls esp_timer esp_app_format app_update multideck_return
    EMBED_FILES "../web/index.html")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers -Wno-unused-parameter -Wno-format-truncation -O2)
