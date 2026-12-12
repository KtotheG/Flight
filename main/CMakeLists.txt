idf_component_register(SRCS "main.c" "rain_layer.c" "network.c" "phone.c" INCLUDE_DIRS "."
                       REQUIRES core_location core_solar flight_ui flight_data nvs_flash
                                esp_http_client esp_http_server mbedtls esp_wifi esp_netif json)
