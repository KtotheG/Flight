idf_component_register(SRCS "flight_data.c" "flight_map.c" "flight_feed.c" "flight_http_headers.c" "flight_cache.c" "flight_netdiag.c" "flight_portal.c" "flight_geocode.c" "flight_wxlayer.c" "flight_sectional.c"
                       INCLUDE_DIRS "include" PRIV_REQUIRES json)
