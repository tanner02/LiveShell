#!/usr/bin/env bash
# Owned local GPU producer + raw-wire/every-pixel oracle. No console deployment.
set -euo pipefail
if (( $# > 1 )); then echo "Usage: $0 [new-output-directory]" >&2; exit 2; fi
if (( $# == 1 )); then
  # Refuse existing output directories so earlier evidence cannot be overwritten.
  mkdir -- "$1"
  out="$(cd "$1" && pwd)"
fi
cd "$(dirname "$0")/../.."
if [[ -z "${out:-}" ]]; then
  mkdir -p work
  out="$(mktemp -d "$PWD/work/frame-server-host.XXXXXX")"
fi
echo "frame_server_host output=$out"
cxx="${CXX:-c++}"
flags=(-std=c++17 -O2 -Wall -Wextra -Wpedantic)
if [[ "${SANITIZE:-0}" == 1 ]]; then
  flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer)
  # Mesa's process-global caches can outlive eglTerminate(). Keep ASan/UBSan
  # enabled; disable only server LeakSanitizer unless explicitly overridden.
  export FRAME_SERVER_ASAN_OPTIONS="${FRAME_SERVER_ASAN_OPTIONS:-${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0}"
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
"$cxx" "${flags[@]}" "${includes[@]}" tools/gpu/frame_server.cpp "${libraries[@]}" -o "$out/frame_server"
"$cxx" "${flags[@]}" tools/gpu/frame_client.cpp -o "$out/frame_client"
"${PYTHON:-python3}" tests/frame_server_host_test.py "$out"
