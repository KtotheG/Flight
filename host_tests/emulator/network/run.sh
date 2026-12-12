#!/usr/bin/env bash
set -euo pipefail
BUILD="${1:?usage: run.sh BUILD_DIR}"
C6_BUILD="${2:-$BUILD/managed_components/espressif__esp_hosted/slave/build}"
EMU="${ESP_EMU:-esp-emu}"
OUT="${FLIGHT_NETWORK_LOG_DIR:-$BUILD/network-evidence}"
mkdir -p "$OUT"
sock="$BUILD/hosted-network.sock"
test -f "$C6_BUILD/merged_flash.bin"
test -f "$C6_BUILD/network_adapter.elf"
test -f "$BUILD/merged_flash.bin"

RUST_LOG=info "$EMU" --chip esp32c6 --firmware "$C6_BUILD/merged_flash.bin" \
    --elf "$C6_BUILD/network_adapter.elf" --hosted "bridge:slave:$sock" --net user \
    >"$OUT/c6.log" 2>&1 &
slave=$!
cleanup() { kill "$slave" 2>/dev/null || true; wait "$slave" 2>/dev/null || true; }
trap cleanup EXIT
for _ in $(seq 1 60); do test -S "$sock" && break; sleep 1; done
test -S "$sock" || { cat "$OUT/c6.log"; exit 1; }
sleep 2
timeout 240 env RUST_LOG=info "$EMU" --chip esp32p4 --firmware "$BUILD/merged_flash.bin" \
    --elf "$BUILD/flight_production_network.elf" --hosted "bridge:host:$sock" \
    >"$OUT/p4.log" 2>&1 || true
cat "$OUT/c6.log" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_NETWORK_PASS" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_DHCP_PASS" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_RECONNECT_PASS" "$OUT/p4.log"
grep -E "FLIGHT_PRODUCTION_DNS_PASS [0-9]+\\." "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_SNTP_PASS" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_PROVIDER_PASS name=AWC" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_PROVIDER_PASS name=IEM" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_PROVIDER_PASS name=ADSB" "$OUT/p4.log"
grep -F "FLIGHT_PRODUCTION_HTTPS_PASS" "$OUT/p4.log"

# Only after the transport assertions, use the CI-installed IDF for an
# isolated application build. Local users can supply a prepared trial build.
if [[ -n "${FLIGHT_TRIAL_BUILD:-}" || -f "${RUNNER_TEMP:-}/idf/export.sh" ]]; then
    cleanup
    trap - EXIT
    ESP_EMU="$EMU" bash "$(dirname "$0")/frame_trial.sh" "$C6_BUILD" "$OUT"
fi
