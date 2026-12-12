idf_component_register(SRCS "flight_data.c" "flight_map.c" "flight_radar_tiles.c" "flight_rain.c" "flight_radar_pixels.c" "flight_cache.c" "flight_feed.c" "flight_http_headers.c"
                       INCLUDE_DIRS "include" PRIV_REQUIRES json)
