idf_component_register(SRCS "main.c" "network.c" "phone.c" "flight_radar.c" "rain_layer.c" "wx_layer.c" "sectional_layer.c" "portal.c" INCLUDE_DIRS "."
                       REQUIRES json esp_timer core_location core_solar flight_ui flight_data nvs_flash
                                esp_http_client esp_http_server mbedtls esp_wifi esp_netif fatfs wear_levelling lwip)
