idf_component_register(
    SRCS "main.c" "display.c" "face.c" "led.c" "radar.c" "button.c"
    INCLUDE_DIRS "."
    REQUIRES esp_lcd esp_driver_uart esp_driver_spi esp_driver_ledc esp_driver_gpio esp_timer
)
