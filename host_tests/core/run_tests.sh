#!/usr/bin/env bash
# Build and run the Grok-track core host tests (location persistence + solar lighting).
# Needs: gcc (or clang) and cmake >= 3.16. Falls back to plain gcc if cmake is missing.
# Usage: bash host_tests/core/run_tests.sh [--no-sanitize]
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SAN=ON; [ "${1:-}" = "--no-sanitize" ] && SAN=OFF

if command -v cmake >/dev/null 2>&1; then
  GEN=()
  if ! command -v make >/dev/null 2>&1 && command -v ninja >/dev/null 2>&1; then GEN=(-G Ninja); fi
  cmake -S "$ROOT/host_tests/core" -B "$ROOT/build/host-core" "${GEN[@]}" -DCORE_SANITIZE=$SAN >/dev/null
  cmake --build "$ROOT/build/host-core" 2>&1 | tail -n 3
  set +e
  ctest --test-dir "$ROOT/build/host-core" --output-on-failure -V 2>&1 | grep -E '^[0-9]+: (\[|core_|baseline_|  max|  FAIL)|tests passed|tests failed|Test +#'
  rc=${PIPESTATUS[0]}
  exit "$rc"
fi

echo "cmake not found: using gcc directly"
L="$ROOT/components/core_location"; S="$ROOT/components/core_solar"; B="$ROOT/baseline/v0.3"
FLAGS="-std=c11 -Wall -Wextra -Werror -pedantic"
[ "$SAN" = ON ] && FLAGS="$FLAGS -fsanitize=address,undefined -fno-sanitize-recover=all"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
gcc $FLAGS -I"$L/include" -I"$L/test" "$L/core_location.c" "$L/test/test_location.c" -lm -o "$T/a" && "$T/a"
gcc $FLAGS -I"$L/include" -I"$L/test/mock" -I"$L/test" "$L/core_location.c" "$L/core_location_nvs.c" "$L/test/mock/mock_nvs.c" "$L/test/test_nvs_backend.c" -lm -o "$T/b" && "$T/b"
gcc $FLAGS -I"$L/include" -I"$S/include" -I"$L/test" "$L/core_location.c" "$S/core_solar.c" "$S/test/test_solar.c" -lm -o "$T/c" && "$T/c"
gcc $FLAGS -I"$L/include" -I"$S/include" -I"$L/test" -I"$B" "$L/core_location.c" "$S/core_solar.c" "$B/location.c" "$B/airspace_core.c" "$L/test/test_baseline_compat.c" -lm -o "$T/d" && "$T/d"
