#!/usr/bin/env bash
# Separate paired trial. Never reuse the build directory of a flashable release.
set -eo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
slave=$(realpath "$1")
out=$(realpath "$2")
: "${ESP_EMU:?ESP-EMU executable required}"
if [[ -z "${IDF_PATH:-}" ]]; then
    source "${RUNNER_TEMP:?}/idf/export.sh"
fi
set -u
scratch=$(mktemp -d)
pid=
cleanup_trial() {
    if [[ -n "$pid" ]]; then kill "$pid" 2>/dev/null || true; wait "$pid" || true; fi
    rm -rf "$scratch"
}
trap cleanup_trial EXIT
if [[ -n "${FLIGHT_TRIAL_BUILD:-}" ]]; then
    build=$(realpath "$FLIGHT_TRIAL_BUILD")
else
    mkdir "$scratch/app"
    git -C "$root" archive HEAD | tar -x -C "$scratch/app"
    cd "$scratch/app"
    cat sdkconfig.rev3 >> sdkconfig.defaults
    # Release idle TLS record buffers while keeping key material in internal RAM.
    echo CONFIG_MBEDTLS_DYNAMIC_BUFFER=y >> sdkconfig.defaults
    idf.py -DFLIGHT_FRAME_TRIAL=ON build
    build="$scratch/app/build"
fi
grep -q 'FLIGHT_FRAME_TRIAL=1' "$build/compile_commands.json"
export FLIGHT_TRIAL_SOCKET="$scratch/c6.sock"
"$ESP_EMU" --chip esp32c6 --firmware "$slave/merged_flash.bin" \
    --elf "$slave/network_adapter.elf" --net user --hosted "bridge:slave:$FLIGHT_TRIAL_SOCKET" \
    --timeout 410s </dev/null >"$out/trial-c6.log" 2>&1 &
pid=$!
for _ in $(seq 1 45); do test -S "$FLIGHT_TRIAL_SOCKET" && break; sleep 1; done
sleep 2
export FLIGHT_EMU_LOG="$out/trial-p4.log"
bash "$root/host_tests/emulator/boot.sh" "$build" saved
grep -F 'sta ip:' "$FLIGHT_EMU_LOG"
python3 "$root/host_tests/emulator/network/frame_stats.py" "$FLIGHT_EMU_LOG"
python3 "$root/host_tests/emulator/network/stages.py" "$FLIGHT_EMU_LOG"
# Never sample after an HTTP error. If transport alone failed, wait out
# the entire five-minute feed cooldown plus maximum positive jitter.
if ! grep 'trial: FETCH ' "$FLIGHT_EMU_LOG" | grep -Ev 'status=(200|0) ' >/dev/null; then
    if grep -q 'trial: FETCH .*status=0 ' "$FLIGHT_EMU_LOG"; then
        sleep 335
    else
        sleep 5
    fi
    python3 "$root/host_tests/emulator/network/compare.py" | tee "$out/host-comparison.log"
fi
