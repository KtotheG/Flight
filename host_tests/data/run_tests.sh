#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${CJSON_DIR:?Set CJSON_DIR to the cJSON v1.7.19 checkout}"
out=$(mktemp)
out2=$(mktemp)
trap 'rm -f "$out" "$out2"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_data.c components/flight_data/flight_map.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_data.c -lm -o "$out"
"$out"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_data.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_icao_short.c -lm -o "$out2"
"$out2"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include \
    components/flight_data/flight_cache.c host_tests/data/test_cache.c -o "$out"
"$out"
out3=$(mktemp)
trap 'rm -f "$out" "$out2" "$out3"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_data.c components/flight_data/flight_feed.c components/flight_data/flight_map.c \
    components/flight_data/flight_http_headers.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_aircraft_pipeline.c -lm -o "$out3"
"$out3"
"${CC:-cc}" -std=c11 -pedantic -Werror -Wall -Wextra -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include \
    components/flight_data/flight_radar_tiles.c components/flight_data/flight_map.c \
    host_tests/data/test_radar_tiles.c -lm -o "$out"
"$out"
"${CC:-cc}" -std=c11 -pedantic -Werror -Wall -Wextra -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_rain.c "$CJSON_DIR/cJSON.c" host_tests/data/test_rain.c -lm -o "$out"
"$out"
"${CC:-cc}" -std=c11 -pedantic -Werror -Wall -Wextra -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include \
    components/flight_data/flight_radar_tiles.c components/flight_data/flight_map.c \
    components/flight_data/flight_radar_pixels.c host_tests/data/test_radar_pixels.c -lm -o "$out"
"$out"
