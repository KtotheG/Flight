#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${LVGL_DIR:?LVGL 9.3.0 checkout}" "${CJSON_DIR:?cJSON 1.7.19 checkout}" "${UI_BUILD:?CMake host_tests/ui build}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Werror \
    -DLV_CONF_INCLUDE_SIMPLE -DLV_KCONFIG_IGNORE -DLV_LVGL_H_INCLUDE_SIMPLE \
    -Icomponents/flight_data/include -I"$CJSON_DIR" -isystem "$LVGL_DIR" \
    -isystem host_tests/ui -isystem "$UI_BUILD/lvgl" -Imain -Ihost_tests/radar \
    host_tests/radar/test.c components/flight_data/flight_map.c \
    "$CJSON_DIR/cJSON.c" "$UI_BUILD/lvgl/lib/liblvgl.a" -lm -o "$tmp/check"
"$tmp/check"

# FC-25 FAA VFR Sectional: tile URL/zoom clamp, plan/crop math, JPEG+PNG decode,
# and firmware layer failure handling (ASan+UBSan).
"${CC:-cc}" -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra -Werror \
    -Wno-unused-function -DLV_CONF_INCLUDE_SIMPLE -DLV_KCONFIG_IGNORE -DLV_LVGL_H_INCLUDE_SIMPLE \
    -Icomponents/flight_data/include -Icomponents/flight_ui/include -Ihost_tests/sectional \
    -isystem "$LVGL_DIR" -isystem host_tests/ui -isystem "$UI_BUILD/lvgl" -Imain \
    host_tests/data/test_sectional.c components/flight_data/flight_sectional.c \
    components/flight_data/flight_map.c "$UI_BUILD/lvgl/lib/liblvgl.a" -lm -o "$tmp/sectional"
"$tmp/sectional"
