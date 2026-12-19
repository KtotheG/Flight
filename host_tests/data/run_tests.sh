#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${CJSON_DIR:?Set CJSON_DIR to the cJSON v1.7.19 checkout}"
out=$(mktemp)
out2=$(mktemp)
out3=$(mktemp)
out4=$(mktemp)
trap 'rm -f "$out" "$out2" "$out3" "$out4"' EXIT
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
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_data.c components/flight_data/flight_feed.c \
    components/flight_data/flight_http_headers.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_aircraft_pipeline.c -lm -o "$out3"
"$out3"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include \
    components/flight_data/flight_cache.c host_tests/data/test_cache.c -o "$out4"
"$out4"

# Compile the actual firmware refresh path with mock storage and transport.
refresh_dir=$(mktemp -d)
trap 'rm -f "$out" "$out2" "$out3" "$out4" "$refresh_dir/refresh_map.inc" "$refresh_dir/display_wake.inc" "$refresh_dir/awc.inc" "$refresh_dir/selected_detail.inc" "$refresh_dir/dispatch.inc" "$refresh_dir/render.inc" "$refresh_dir/pending.inc" "$refresh_dir/restore_stations.inc"; rmdir "$refresh_dir"' EXIT
sed -n '/^static bool redraw_pending(/,/^}/p; /^static bool refresh_map(/,/^}/p' main/main.c > "$refresh_dir/refresh_map.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$refresh_dir" \
    components/flight_data/flight_map.c host_tests/data/test_map_refresh.c -lm -o "$out4"
"$out4"

sed -n '/^static void wake_display(/,/^static void close_dialog(/{ /^static void close_dialog(/!p; }' \
    main/main.c > "$refresh_dir/display_wake.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$refresh_dir" host_tests/data/test_display_wake.c -o "$out4"
"$out4"

sed -n '/^#define AWC_STATION_SWITCH_INTERVAL /p; /^static int64_t awc_/p; /^static char awc_/p; /^static int awc_request(/,/^}/p; /^static bool refresh_nearest(/,/^}/p; /^static void refresh_awc(/,/^}/p; /^static void refresh_weather(/,/^}/p' \
    main/main.c > "$refresh_dir/awc.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$refresh_dir" -I"$CJSON_DIR" \
    components/flight_data/flight_data.c "$CJSON_DIR/cJSON.c" host_tests/data/test_awc_schedule.c -lm -o "$out4"
"$out4"

sed -n '/^            if (!strcmp(selected, a->hex))$/,/;$/p' main/main.c > "$refresh_dir/selected_detail.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -DCHECK_MISSING_HOME -Icomponents/flight_data/include -I"$refresh_dir" -I"$CJSON_DIR" \
    components/flight_data/flight_data.c "$CJSON_DIR/cJSON.c" host_tests/data/test_home_distance.c -lm -o "$out4"
"$out4"

# Exercise the production dispatch order with all combinations of due work.
sed -n '/^static bool redraw_pending(/,/^}/p' main/main.c > "$refresh_dir/pending.inc"
sed -n '/^    if (bsp_display_lock(100)) {/,/^}/ { /^}/!p; }' main/main.c > "$refresh_dir/render.inc"
sed -n '/^        \/\* At most one foreground HTTPS/,/^    }$/ { /^    }$/!p; }' \
    main/main.c > "$refresh_dir/dispatch.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -I"$refresh_dir" \
    host_tests/data/test_dispatch.c -o "$out4"
"$out4"

# Validate recovered station preferences with mock NVS.
sed -n '/^static void restore_stations(/,/^}/p' main/main.c > "$refresh_dir/restore_stations.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$refresh_dir" -I"$CJSON_DIR" \
    components/flight_data/flight_data.c "$CJSON_DIR/cJSON.c" host_tests/data/test_restore_stations.c -lm -o "$out4"
"$out4"

# Exercise the optional aircraft timing diagnostic with a deterministic clock.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined \
    -fno-sanitize-recover=all -Imain host_tests/data/test_freshness_timing.c -o "$out4"
"$out4"

# Follow view: shared geo-to-screen projection used by every map layer while following.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include \
    components/flight_data/flight_map.c host_tests/data/test_follow_view.c -lm -o "$out4"
"$out4"

# FC-23 extra weather layers: Open-Meteo grid and aviationweather.gov METAR category parsing.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_wxlayer.c components/flight_data/flight_map.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_wxlayer.c -lm -o "$out4"
"$out4"
