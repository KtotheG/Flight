#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${LVGL_DIR:?}" "${LVGL_BUILD:?simulator build directory}" "${CJSON_DIR:?}"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/probe"; rmdir "$tmp"' EXIT
cc -std=gnu11 -O2 -Wall -Wextra -Werror \
    -DLV_CONF_INCLUDE_SIMPLE -DLV_KCONFIG_IGNORE -DLV_LVGL_H_INCLUDE_SIMPLE \
    -Ihost_tests/ui -I"$LVGL_DIR" -I"$LVGL_BUILD/lvgl" -I"$CJSON_DIR" \
    -Icomponents/flight_ui/include -Icomponents/flight_data/include \
    host_tests/aircraft/probe.c components/flight_data/{flight_data,flight_map}.c \
    "$CJSON_DIR/cJSON.c" "$LVGL_BUILD/lvgl/lib/liblvgl.a" \
    $(pkg-config --cflags --libs sdl2 libcurl) -lm -o "$tmp/probe"
SDL_VIDEODRIVER=dummy "$tmp/probe" "$@"
