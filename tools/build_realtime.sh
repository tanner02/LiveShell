#!/usr/bin/env bash
# Build LiveShell and its required upstream libraries. GPL-3.0.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
: "${ONIONHEN:?Set ONIONHEN to the v0.9.0-beta2 source checkout}"
: "${PS5_PAYLOAD_SDK:?Set PS5_PAYLOAD_SDK to the installed PS5 payload SDK}"
BUILD="${BUILD:-$HERE/work/realtime-build}"
export CMAKE_TOOLCHAIN_FILE="$PS5_PAYLOAD_SDK/toolchain/prospero.cmake"
cmake -S "$HERE/tools/realtime" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DONIONHEN_ROOT="$ONIONHEN" -DPS5_PAYLOAD_SDK="$PS5_PAYLOAD_SDK"
cmake --build "$BUILD" --target liveshell --parallel "${JOBS:-8}"
sha256sum "$BUILD/bin/liveshell.elf"
if [[ -n "${OUT:-}" ]]; then cp "$BUILD/bin/liveshell.elf" "$OUT"; fi
