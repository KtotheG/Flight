set(flight_root "${CMAKE_CURRENT_LIST_DIR}/../../../..")
idf_component_register(SRCS "phone_loopback.c" "${flight_root}/main/phone.c"
    INCLUDE_DIRS "${flight_root}/main" "${flight_root}/components/flight_ui/include"
    PRIV_INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_event flight_data esp_http_server esp_http_client esp_netif)
