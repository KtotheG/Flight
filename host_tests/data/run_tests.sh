#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${CJSON_DIR:?Set CJSON_DIR to the cJSON v1.7.19 checkout}"
out=$(mktemp)
trap 'rm -f "$out"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_data.c components/flight_data/flight_map.c "$CJSON_DIR/cJSON.c" \
    host_tests/data/test_data.c -lm -o "$out"
"$out"
