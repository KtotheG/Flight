#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${CJSON_DIR:?Set CJSON_DIR to the cJSON v1.7.19 checkout}"
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
out="$temp/test_phone"
# Exercise the production main-loop session expiry check.
sed -n '/^        if (phone_expires && (/,/^        }/p' main/main.c > "$temp/phone_expiry.inc"
test -s "$temp/phone_expiry.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined \
    -fno-sanitize-recover=all -Ihost_tests/phone/fakes -Ihost_tests/emulator/phone/main/include -Imain -I"$temp" \
    -Icomponents/flight_ui/include -Icomponents/flight_data/include -I"$CJSON_DIR" \
    main/phone.c components/flight_data/flight_data.c components/flight_data/flight_portal.c \
    components/flight_data/flight_geocode.c "$CJSON_DIR/cJSON.c" \
    host_tests/phone/test_phone.c -lm -o "$out"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_ui/include host_tests/phone/test_color.c -o "$temp/test_color"
"$temp/test_color"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_ui/include host_tests/phone/test_symbol.c -o "$temp/test_symbol" -lm
"$temp/test_symbol"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" components/flight_data/flight_portal.c \
    components/flight_data/flight_geocode.c "$CJSON_DIR/cJSON.c" host_tests/phone/test_portal.c -o "$temp/test_portal" -lm
"$temp/test_portal"
# Home location entry: address/ZIP/coordinate detection, URL encoding and geocoder parsing.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Icomponents/flight_data/include -I"$CJSON_DIR" \
    components/flight_data/flight_geocode.c "$CJSON_DIR/cJSON.c" host_tests/phone/test_geocode.c -o "$temp/test_geocode" -lm
"$temp/test_geocode"
"$out"
