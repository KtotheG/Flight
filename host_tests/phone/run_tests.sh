#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${CJSON_DIR:?Set CJSON_DIR to the cJSON v1.7.19 checkout}"
out=$(mktemp)
trap 'rm -f "$out"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined \
    -fno-sanitize-recover=all -Ihost_tests/phone/fakes -Ihost_tests/emulator/phone/main/include -Imain \
    -Icomponents/flight_ui/include -Icomponents/flight_data/include -I"$CJSON_DIR" \
    main/phone.c components/flight_data/flight_data.c "$CJSON_DIR/cJSON.c" \
    host_tests/phone/test_phone.c -lm -o "$out"
"$out"
