set(flight_root "${CMAKE_CURRENT_LIST_DIR}/../../../..")
set(data_root "${flight_root}/components/flight_data")
# Exercise the application's transport, parsers and projection with the
# same provider responses. Keep LVGL and board peripherals out of this probe.
set(probe_sources "network_probe.c" "${flight_root}/main/network.c"
    "${data_root}/flight_http_headers.c" "${data_root}/flight_cache.c"
    "${data_root}/flight_data.c" "${data_root}/flight_map.c")

idf_component_register(SRCS ${probe_sources}
    INCLUDE_DIRS "${flight_root}/main" "${data_root}/include"
    PRIV_REQUIRES esp_event esp_http_client esp_netif esp_timer esp_wifi mbedtls json)
