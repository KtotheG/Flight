set(flight_root "${CMAKE_CURRENT_LIST_DIR}/../../../..")
set(data_root "${flight_root}/components/flight_data")
set(probe_sources "network_probe.c" "${flight_root}/main/network.c")

# This standalone target compiles production network.c outside the app.
# Include its portable helpers as each lands, without pulling in UI or JSON.
foreach(helper IN ITEMS flight_http_headers flight_cache flight_netdiag)
    if(EXISTS "${data_root}/${helper}.c")
        list(APPEND probe_sources "${data_root}/${helper}.c")
    endif()
endforeach()

idf_component_register(SRCS ${probe_sources}
    INCLUDE_DIRS "${flight_root}/main" "${data_root}/include"
    PRIV_REQUIRES esp_event esp_http_client esp_netif esp_timer esp_wifi mbedtls)
