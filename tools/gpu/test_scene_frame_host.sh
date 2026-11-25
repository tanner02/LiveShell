#!/usr/bin/env bash
# Authored bundle -> scene-data/scripts -> real EGL quad producer -> Worker.
set -euo pipefail
if (( $# < 1 || $# > 2 )); then echo "Usage: $0 /absolute/authored-scene.lsw [new-output-directory]" >&2; exit 2; fi
fixture="$(realpath "$1")"
if (( $# == 2 )); then mkdir -- "$2"; out="$(cd "$2" && pwd)"; fi
cd "$(dirname "$0")/../.."
if [[ -z "${out:-}" ]]; then mkdir -p work; out="$(mktemp -d "$PWD/work/scene-frame-gpu-host.XXXXXX")"; fi
echo "scene_frame_gpu_host output=$out"
exec > >(tee "$out/host.log") 2> >(tee "$out/host.errors.log" >&2)
sha256sum "$fixture"
python3 - "$fixture" "$out/unsupported.lsw" <<'PY'
import json, struct, sys
with open(sys.argv[1], 'rb') as f:
    magic=f.read(8); n=struct.unpack('<I',f.read(4))[0]; manifest=json.loads(f.read(n)); pixels=f.read()
assert magic==b'LSWALL01'
manifest['version']=8
manifest['scene']['puppets']=[{
    'bones':[{'parent':-1,'bind':[1,0,0,1,0,0]}],
    'vertices':[[-1,-1,0,1,0,-1,-1,-1,1,0,0,0],[1,-1,1,1,0,-1,-1,-1,1,0,0,0],[-1,1,0,0,0,-1,-1,-1,1,0,0,0]],
    'indices':[0,1,2],'clips':[]}]
layer=manifest['scene']['layers'][-1]
layer['effects']=[]
layer['puppet']=0
layer['puppetAnimations']=[]
layer['blend']='multiply'  # Valid scene, outside the current GPU puppet blend subset.
encoded=json.dumps(manifest,separators=(',',':')).encode()
with open(sys.argv[2], 'wb') as f:
    f.write(magic+struct.pack('<I',len(encoded))+encoded+pixels)
PY
cc="${CC:-cc}"; cxx="${CXX:-c++}"
flags=(-O1 -g -fPIC -ffunction-sections -fdata-sections -DCONFIG_VERSION='"2026-06-04"' -D_GNU_SOURCE)
if [[ "${SANITIZE:-1}" == 1 ]]; then
  flags+=(-fsanitize=address,undefined,float-cast-overflow -fno-omit-frame-pointer -DLIVESHELL_RUNTIME_BUDGET_MS=250)
  export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0"
fi
# A caller may explicitly supply matching freshly built content/QuickJS objects;
# otherwise all objects are compiled in this run's unique evidence directory.
if [[ -n "${CONTENT_OBJECT_DIR:-}" ]]; then
  objects="$(realpath "$CONTENT_OBJECT_DIR")"
  sha256sum "$objects"/{content,quickjs,dtoa,libregexp,libunicode,cutils}.o > "$out/reused-objects.sha256"
else
  objects="$out"
  for source in quickjs dtoa libregexp libunicode cutils; do
    "$cc" -std=gnu11 "${flags[@]}" -Wno-format-truncation -c "src/$source.c" -o "$objects/$source.o"
  done
  "$cxx" -std=c++17 "${flags[@]}" -Wall -Wextra -Wno-misleading-indentation -Wno-unused-parameter -c src/liveshell_content.cpp -o "$objects/content.o"
fi
includes=(); if [[ -n "${EGL_GL_INCLUDE_DIR:-}" ]]; then includes+=(-I "$EGL_GL_INCLUDE_DIR"); fi
if [[ -n "${EGL_GL_LIBS:-}" ]]; then read -r -a libraries <<< "$EGL_GL_LIBS"
elif command -v pkg-config >/dev/null && pkg-config --exists egl gl; then read -r -a libraries <<< "$(pkg-config --libs egl gl)"
else libraries=(-lEGL -lGL); fi
strict=(-std=c++17 -Wall -Wextra -Wpedantic -Werror)
links=("$objects"/{content,quickjs,dtoa,libregexp,libunicode,cutils}.o "${libraries[@]}" -lm -lpthread)
"$cxx" "${strict[@]}" "${flags[@]}" "${includes[@]}" tests/scene_frame_gpu_test.cpp "${links[@]}" -o "$out/scene_frame_gpu_test"
"$cxx" "${strict[@]}" "${flags[@]}" "${includes[@]}" -DLIVESHELL_GPU_SCENE_PROBE tools/gpu/frame_server.cpp "${links[@]}" -o "$out/scene_frame_server"
export EGL_PLATFORM="${EGL_PLATFORM:-surfaceless}" LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}"
"$out/scene_frame_gpu_test" "$fixture" "$out/unsupported.lsw" "$out/does-not-exist.lsw"
export LIVESHELL_GPU_SCENE_FILE="$fixture"
"$out/scene_frame_server" 25 > "$out/server.log" 2> "$out/server.errors.log" &
server_pid=$!
trap 'kill "$server_pid" 2>/dev/null || true; wait "$server_pid" 2>/dev/null || true' EXIT
for (( i=0; i<200; ++i )); do
  if grep -q 'event=ready' "$out/server.log"; then break; fi
  if ! kill -0 "$server_pid" 2>/dev/null; then cat "$out/server.errors.log" >&2; exit 1; fi
  sleep .01
done
grep -q 'event=ready' "$out/server.log"
"$out/scene_frame_gpu_test" "$fixture" "$out/unsupported.lsw" "$out/does-not-exist.lsw" worker
wait "$server_pid"
trap - EXIT
cat "$out/server.log"
grep -q 'result=PASS frames=4 ' "$out/server.log"
echo 'scene_frame_gpu_host result=PASS host_mesa_only=1 no_console_fps_claim=1'
