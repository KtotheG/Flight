#!/usr/bin/env bash
set -euo pipefail
BUILD="${1:?usage: run.sh BUILD_DIR}"
EMU="${ESP_EMU:-esp-emu}"
OUT="${FLIGHT_NETWORK_LOG_DIR:-$BUILD/network-evidence}"
mkdir -p "$OUT"
sock="$BUILD/hosted-network.sock"
c6="$BUILD/managed_components/espressif__esp_hosted/slave/build"
test -f "$c6/merged_flash.bin"
test -f "$c6/network_adapter.elf"
test -f "$BUILD/merged_flash.bin"

RUST_LOG=info "$EMU" --chip esp32c6 --firmware "$c6/merged_flash.bin" \
    --elf "$c6/network_adapter.elf" --hosted "bridge:slave:$sock" --net user \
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
grep -E "FLIGHT_PRODUCTION_HTTPS_PASS status=200 bytes=[1-9][0-9]*" "$OUT/p4.log"
