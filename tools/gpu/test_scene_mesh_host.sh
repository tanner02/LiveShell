#!/usr/bin/env bash
# Actual Mesa EGL mesh oracle; no device access. Build on the Linux filesystem.
set -euo pipefail
if (( $# > 1 )); then echo "Usage: $0 [new-output-directory]" >&2; exit 2; fi
build_root="${XDG_CACHE_HOME:-$HOME/.cache}/liveshell-host-checks"
mkdir -p "$build_root"
if (( $# == 1 )); then
  mkdir -- "$1"
  out="$(cd "$1" && pwd -P)"
else
  out="$(mktemp -d "$build_root/scene-mesh-gpu-host.XXXXXXXX")"
fi
cd "$(dirname "$0")/../.."
echo "scene_mesh_gpu_host output=$out"
exec > >(tee "$out/host.log") 2> >(tee "$out/host.errors.log" >&2)
trap 'status=$?; printf "%s\n" "$status" > "$out/exit-status.txt"' EXIT
# Keep compilation/linking off DrvFS even when proof output was requested there.
build="$(mktemp -d "$build_root/scene-mesh-gpu-build.XXXXXXXX")"
printf '%s\n' "$build" > "$out/build-path.txt"
flags=(-std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror)
if [[ "${SANITIZE:-1}" == 1 ]]; then
  flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer)
  export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0:halt_on_error=1"
  export UBSAN_OPTIONS="${UBSAN_OPTIONS:+$UBSAN_OPTIONS:}halt_on_error=1:print_stacktrace=1"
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
tests=(scene_vertex_stream_test scene_mesh_batches_test scene_mesh_gpu_test)
sha256sum tests/scene_vertex_stream_test.cpp tests/scene_mesh_batches_test.cpp tests/scene_mesh_gpu_test.cpp tools/gpu/test_scene_mesh_host.sh tools/gpu/*.hpp src/*.hpp > "$out/source.sha256"
: > "$out/build-commands.txt"
: > "$out/binary.sha256"
for test in "${tests[@]}"; do
  links=()
  if [[ "$test" == scene_mesh_gpu_test ]]; then links=("${libraries[@]}"); fi
  printf '%q ' "${CXX:-c++}" "${flags[@]}" "${includes[@]}" "tests/$test.cpp" "${links[@]}" -o "$build/$test" >> "$out/build-commands.txt"
  printf '\n' >> "$out/build-commands.txt"
  "${CXX:-c++}" "${flags[@]}" "${includes[@]}" "tests/$test.cpp" "${links[@]}" -o "$build/$test"
  cp "$build/$test" "$out/$test"
  sha256sum "$out/$test" >> "$out/binary.sha256"
done
sha256sum -c "$out/source.sha256" > "$out/post-build-source-verification.log"
export EGL_PLATFORM="${EGL_PLATFORM:-surfaceless}"
export LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}"
printf 'test\texit_status\n' > "$out/test-status.tsv"
for test in "${tests[@]}"; do
  set +e
  timeout 180s "$build/$test" > "$out/$test.log" 2> "$out/$test.errors.log"
  status=$?
  set -e
  cat "$out/$test.log"
  cat "$out/$test.errors.log" >&2
  printf '%s\t%s\n' "$test" "$status" >> "$out/test-status.tsv"
  if [[ "$status" != 0 ]]; then exit "$status"; fi
done
sha256sum -c "$out/source.sha256" > "$out/source-verification.log"
echo 'scene_mesh_gpu_host result=PASS tests=3 host_only=1'
