#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${LVGL_DIR:?LVGL 9.3.0 checkout}" "${CJSON_DIR:?cJSON 1.7.19 checkout}" "${UI_BUILD:?CMake host_tests/ui build}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B host_tests/ui/rain_fixture.py >"$tmp/check.c"
"${CC:-cc}" -g -std=gnu11 -fsanitize=address,undefined -Wall -Wextra -Werror \
    -DLV_CONF_INCLUDE_SIMPLE -DLV_KCONFIG_IGNORE -DLV_LVGL_H_INCLUDE_SIMPLE \
    -Icomponents/flight_data/include -I"$CJSON_DIR" -isystem "$LVGL_DIR" \
    -isystem host_tests/ui -isystem "$UI_BUILD/lvgl" "$tmp/check.c" \
    components/flight_data/{flight_rain,flight_radar_tiles,flight_radar_pixels,flight_map}.c \
    "$CJSON_DIR/cJSON.c" "$UI_BUILD/lvgl/lib/liblvgl.a" -lm -o "$tmp/check"
"$tmp/check"
