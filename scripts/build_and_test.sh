#!/usr/bin/env bash
# Configure, build and test PageForge Lite from a fresh build directory.
#
#   scripts/build_and_test.sh [build_dir] [--asan]
#
# --asan builds with -fsanitize=address,undefined and runs every test plus the
# tiny CLI checks under the sanitizers (Linux/WSL GCC or Clang).
set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-$SRC/build}"
ASAN=OFF
TYPE=Release
if [[ "${2:-}" == "--asan" || "${1:-}" == "--asan" ]]; then
  ASAN=ON
  TYPE=Debug
  [[ "${1:-}" == "--asan" ]] && BUILD="$SRC/build-asan"
fi

rm -rf "$BUILD"
cmake -S "$SRC" -B "$BUILD" -DCMAKE_BUILD_TYPE="$TYPE" -DPAGEFORGE_ENABLE_ASAN="$ASAN"
cmake --build "$BUILD" -j "$(nproc 2>/dev/null || echo 4)"

export ASAN_OPTIONS="detect_leaks=1:abort_on_error=1:halt_on_error=1"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
ctest --test-dir "$BUILD" --output-on-failure -j "$(nproc 2>/dev/null || echo 4)"

echo
echo "tiny.trace, 3 frames:"
for p in lru clock lru2 arc; do "$BUILD/sim" "$SRC/traces/tiny.trace" 3 "$p"; done
