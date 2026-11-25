#!/usr/bin/env bash
# Host-only parameterized blur/scene checks; no console operations.
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
build=$(mktemp -d "${TMPDIR:-/tmp}/liveshell-precise-blur.XXXXXXXX")
includes=${MESA_INCLUDE:-/root/.cache/liveshell-opengl/7234923-headless/third_party/mesa-26.2.0/include}
"${CXX:-clang++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -I "$includes" "$repo/tests/scene_precise_blur_gpu_test.cpp" -l:libEGL.so.1 -l:libGL.so.1 -o "$build/test"
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "$build/test"
printf 'Build retained at %s
' "$build"
