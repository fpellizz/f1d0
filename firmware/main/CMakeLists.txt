idf_component_register(
    SRCS "main.c" "display.c" "face.c" "led.c" "radar.c" "button.c"
         "settings.c" "notify.c" "net.c" "captive_dns.c" "web.c" "info.c" "rainbow.c" "weather.c" "ble_presence.c" "ble_app.c" "phone_wifi.c" "mind.c" "panel.c" "wifi_vault.c" "ota.c" "friends.c" "netwatch.c" "ball.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "web/index.html"
    REQUIRES esp_lcd esp_driver_uart esp_driver_spi esp_driver_ledc esp_driver_gpio esp_timer
             nvs_flash esp_wifi esp_netif lwip esp_event esp_http_server esp_http_client esp-tls bt mbedtls
             esp_app_format spi_flash bootloader_support efuse app_update
)
