#!/bin/bash
set -euo pipefail
evidence=$(realpath "$1")
product=$(realpath "$2")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$product/components" "$tmp/components"
ln -s "$evidence/reviews" "$tmp/reviews"
mkdir "$tmp/host_tests"
cp -r "$evidence/host_tests/aircraft" "$tmp/host_tests"
ln -s "$product/host_tests/ui" "$tmp/host_tests/ui"
sed -i '/if result.returncode:/i print(result.stdout)' "$tmp/host_tests/aircraft/replay.py"
python3 -B "$tmp/host_tests/aircraft/replay.py"
