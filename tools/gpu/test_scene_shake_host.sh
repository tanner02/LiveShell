#!/usr/bin/env bash
# Real Mesa EGL shake scene oracles; no console deployment.
set -euo pipefail
if (( $# > 1 )); then echo "Usage: $0 [new-output-directory]" >&2; exit 2; fi
if (( $# == 1 )); then
  mkdir -- "$1"
  out="$(cd "$1" && pwd)"
fi
cd "$(dirname "$0")/../.."
if [[ -z "${out:-}" ]]; then
  mkdir -p work
  out="$(mktemp -d "$PWD/work/scene-shake-gpu-host.XXXXXX")"
fi
echo "scene_shake_gpu_host output=$out"
exec > >(tee "$out/host.log") 2> >(tee "$out/host.errors.log" >&2)
flags=(-std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror)
if [[ "${SANITIZE:-1}" == 1 ]]; then
  flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer)
  export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0"
fi
includes=()
if [[ -n "${EGL_GL_INCLUDE_DIR:-}" ]]; then includes+=(-I "$EGL_GL_INCLUDE_DIR"); fi
if [[ -n "${EGL_GL_LIBS:-}" ]]; then
  read -r -a libraries <<< "$EGL_GL_LIBS"
elif command -v pkg-config >/dev/null && pkg-config --exists egl gl; then
  read -r -a libraries <<< "$(pkg-config --libs egl gl)"
else
  libraries=(-lEGL -lGL)
fi
"${CXX:-c++}" "${flags[@]}" tests/scene_shake_field_test.cpp -o "$out/scene_shake_field_test"
"${CXX:-c++}" "${flags[@]}" "${includes[@]}" tests/scene_shake_gpu_test.cpp "${libraries[@]}" -o "$out/scene_shake_gpu_test"
export EGL_PLATFORM="${EGL_PLATFORM:-surfaceless}"
export LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}"
"$out/scene_shake_field_test"
"$out/scene_shake_gpu_test"
