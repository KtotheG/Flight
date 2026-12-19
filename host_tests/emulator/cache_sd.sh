#!/usr/bin/env bash
# Offline JFK saved-ui fixture. Source IDF 5.4.5, set ESP_EMU, and select
# a Python with Pillow via PILLOW_PYTHON if the IDF venv lacks Pillow.
set -euo pipefail
: "${IDF_PATH:?Source ESP-IDF first}" "${ESP_EMU:?Set ESP_EMU}"
here=$(cd "$(dirname "$0")" && pwd)
build=$(realpath "${1:?P4 build directory}")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
for scenario in jpeg png complete truncated; do
    echo "Mounted cache test $scenario"
    mkdir -p "$scratch/$scenario/flight"
    "${PILLOW_PYTHON:-python3}" - "$scenario" "$scratch/$scenario/flight" <<'PY'
from pathlib import Path
import sys
from PIL import Image

case = sys.argv[1]
for ext in ("jpg", "png"):
    if (case == "jpeg" and ext == "png") or (case == "png" and ext == "jpg"):
        continue
    # Keep the name synchronized with flight_map_key and boot.sh saved-ui.
    path = Path(sys.argv[2]) / ("v4_40639160_-73763940_25." + ext)
    size = (1024, 600) if ext == "jpg" else (128, 75)
    Image.new("RGB", size, (12, 34, 55)).save(path)
    if case == "truncated":
        path.write_bytes(path.read_bytes()[:-25])
PY
    export FLIGHT_EMU_SD="$scratch/$scenario.img"
    python "$IDF_PATH/components/fatfs/fatfsgen.py" --long_name_support \
        --output_file "$FLIGHT_EMU_SD" --partition_size 8388608 --sector_size 512 \
        --fat_type 16 --fat_count 2 "$scratch/$scenario"
    export FLIGHT_EMU_LOG="$scratch/$scenario.log"
    bash "$here/boot.sh" "$build" saved-ui || { cat "$FLIGHT_EMU_LOG"; exit 1; }
    grep -F 'range=2.5 NM, mode=photo' "$FLIGHT_EMU_LOG"
done
