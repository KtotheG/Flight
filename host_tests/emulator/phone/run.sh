#!/usr/bin/env bash
set -euo pipefail
: "${ESP_EMU:?Set ESP_EMU to the ESP-EMU executable}"
build="$(realpath "${1:?Supply the configured ESP-IDF test build directory}")"
log="$(realpath -m "${FLIGHT_EMU_LOG:-flight-phone-loopback.log}")"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
cd "$build"
python -m esptool --chip esp32p4 merge_bin -o "$scratch/flash.bin" @flash_args
rom=()
if [[ -n "${FLIGHT_EMU_ROM:-}" ]]; then
    : "${FLIGHT_EMU_EFUSE:?Set the matching eFuse fixture}"
    rom=(--rom "$FLIGHT_EMU_ROM" --efuse "$FLIGHT_EMU_EFUSE")
fi
timeout 25s "$ESP_EMU" --chip esp32p4 --firmware "$scratch/flash.bin" \
    --elf flight_phone_loopback.elf "${rom[@]}" --timeout 8s >"$log" 2>&1
rg -F 'FLIGHT_PHONE_LOOPBACK_PASS' "$log"
if rg -e 'Firmware abort|Guru Meditation|ESP_ERROR_CHECK failed|assert failed' "$log"; then
    exit 1
fi
