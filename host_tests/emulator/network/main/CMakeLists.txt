set(flight_root "${CMAKE_CURRENT_LIST_DIR}/../../../..")
idf_component_register(SRCS "network_probe.c" "${flight_root}/main/network.c"
    INCLUDE_DIRS "${flight_root}/main"
    PRIV_REQUIRES esp_crt_bundle esp_event esp_http_client esp_netif esp_wifi mbedtls)
