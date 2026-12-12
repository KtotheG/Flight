#!/usr/bin/env bash
# Run the exact target binaries with an idle GT911 I2C register-file fixture.
set -euo pipefail
: "${IDF_PATH:?Source the ESP-IDF environment first}"
: "${ESP_EMU:?Set ESP_EMU to the ESP-EMU v1.4.0 executable}"
build="$(realpath "${1:?Specify the ESP-IDF build directory}")"
state="${2:-empty}"
boots="${3:-1}"
if [[ ! "$boots" =~ ^[1-9][0-9]*$ ]]; then
    echo "Boot count must be a positive integer" >&2
    exit 2
fi
logs="$(realpath -m "${FLIGHT_EMU_LOG:-flight-emu-${state}.log}")"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
capture=(cat)
if [[ -n "${FLIGHT_TRIAL_SOCKET:-}" ]]; then
    capture=(python3 "$(realpath "$(dirname "$0")/network/stamp_uart.py")")
fi
cd "$build"
flash="$scratch/flash.bin"
extra=()
case "$state" in
    empty) expected=EMPTY ;;
    saved|corrupt|legacy-ui|saved-ui|invalid-ui)
        expected=READY
        if [[ "$state" == corrupt ]]; then expected=CORRUPT; fi
        python - "$scratch" "$state" <<'PY'
from pathlib import Path
import struct
import sys
import zlib

base = Path(sys.argv[1])
# Public JFK coordinates as a synthetic saved-home fixture.
record = struct.pack("<4siiII", b"AIR1", 40639160, -73763940, 5, 0)
crc = zlib.crc32(record)
if sys.argv[2] == "corrupt":
    crc ^= 1
(base / "home.bin").write_bytes(record + struct.pack("<I", crc))
rows = [
    "key,type,encoding,value",
    "airspace,namespace,,",
    f'home0,file,binary,{base / "home.bin"}',
]
if sys.argv[2] in {"legacy-ui", "saved-ui", "invalid-ui"}:
    rows += ["flight_ui,namespace,,", "theme,data,u8,1", "photo,data,u8,1"]
    if sys.argv[2] == "invalid-ui":
        rows += ["range,data,u16,50", "range_t10,data,u16,75", "ring_color,data,u8,255"]
    else:
        rows += ["range,data,u16,50"]
        if sys.argv[2] == "saved-ui":
            rows += ["ring_color,data,u8,3", "range_t10,data,u16,25"]
(base / "nvs.csv").write_text("\n".join(rows) + "\n")
PY
        python "$IDF_PATH/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py" \
            generate "$scratch/nvs.csv" "$scratch/nvs.bin" 0x6000 --version 2
        extra=(0x9000 "$scratch/nvs.bin") ;;
    *) echo "Expected empty, saved, corrupt, legacy-ui, saved-ui or invalid-ui" >&2; exit 2 ;;
esac
python -m esptool --chip esp32p4 merge_bin -o "$flash" @flash_args "${extra[@]}"
display=
case "$state" in
    legacy-ui) display='range=50.0 NM, mode=photo, theme=1, ring=0' ;;
    saved-ui) display='range=2.5 NM, mode=photo, theme=1, ring=3' ;;
    invalid-ui) display='range=25.0 NM, mode=photo, theme=1, ring=0' ;;
esac
rom=()
if [[ -n "${FLIGHT_EMU_ROM:-}" ]]; then
    : "${FLIGHT_EMU_EFUSE:?Set the matching eFuse fixture}"
    rom=(--rom "$FLIGHT_EMU_ROM" --efuse "$FLIGHT_EMU_EFUSE")
fi
sd=()
sd_state=unavailable
if [[ -n "${FLIGHT_EMU_SD:-}" ]]; then
    sd=(--sd "$FLIGHT_EMU_SD")
    sd_state=mounted
fi
bridge=()
wall=25
duration=8
if [[ -n "${FLIGHT_TRIAL_SOCKET:-}" ]]; then
    test -S "$FLIGHT_TRIAL_SOCKET"
    bridge=(--hosted "bridge:host:$FLIGHT_TRIAL_SOCKET")
    duration=360
    wall=390
fi
: >"$logs"
for ((boot = 1; boot <= boots; boot++)); do
    printf 'Boot %s/%s, fixture %s\n' "$boot" "$boots" "$state" | tee -a "$logs"
    # Use the same explicit user backend as the hosted C6 test. Check
    # emulator timers more frequently without changing the 8s device run.
    # docker run -t supplies a controlling terminal. GNU timeout creates a
    # separate process group, so an emulator UART read can stop the group.
    # Boot fixtures are noninteractive. Keep the watchdog and disconnect RX.
    started=$SECONDS
    timeout --verbose --kill-after=5s "${wall}s" "$ESP_EMU" --net user --batch-size 5000 --chip esp32p4 --firmware "$flash" --elf airspace_personal.elf \
        "${rom[@]}" "${sd[@]}" "${bridge[@]}" --timeout "${duration}s" \
        --i2c-dev 1:0x5d,width=2,fill=0,reg=0x8140=0x39,reg=0x8141=0x31,reg=0x8142=0x31 \
        </dev/null 2>&1 | "${capture[@]}" >"$scratch/boot.log" || {
        status=$?
        cat "$scratch/boot.log" >>"$logs"
        printf 'ESP-EMU exited with status %s after %ss wall time\n' "$status" "$((SECONDS - started))" | tee -a "$logs" >&2
        exit 1
    }
    cat "$scratch/boot.log" >>"$logs"
    printf 'ESP-EMU wall time %ss\n' "$((SECONDS - started))" | tee -a "$logs"
    grep -F 'Display initialized' "$scratch/boot.log"
    grep -F 'TouchPad_ID:0x39,0x31,0x31' "$scratch/boot.log"
    grep -F "UI ready, home=$expected, SD=$sd_state" "$scratch/boot.log"
    if [[ -n "$display" ]]; then
        grep -F "Display settings: $display" "$scratch/boot.log"
    fi
    if grep -E 'Firmware abort|Guru Meditation|ESP_ERROR_CHECK failed' "$scratch/boot.log"; then
        exit 1
    fi
done
