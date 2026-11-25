#!/usr/bin/env bash
# Host integration check for the borrowed Canvas renderer. GPL-3.0.
set -euo pipefail
if [[ $# != 1 && $# != 4 && $# != 5 ]]; then
    echo "Usage: $0 /path/to/ColorfulMatrixConsolas.lsw [wide-fixture.lsw invalid-fixture.lsw wide-matrix.lsw [budget-retry-fixture.lsw]]" >&2
    exit 2
fi
bundle=$(realpath "$1")
shift
fixtures=()
for fixture in "$@"; do fixtures+=("$(realpath "$fixture")"); done
cd "$(dirname "$0")/../.."
scratch=$(mktemp -d /tmp/liveshell-web-canvas.XXXXXX)
printf 'Host Canvas build and logs in %s\n' "$scratch"
cc=${CC:-cc}
cxx=${CXX:-c++}
flags=(-O2 -D_GNU_SOURCE '-DCONFIG_VERSION="2026-06-04"')
includes=()
if [[ -n "${EGL_GL_INCLUDE_DIR:-}" ]]; then includes=(-I "$EGL_GL_INCLUDE_DIR"); fi
libraries=(-lEGL -lGL)
if [[ -n "${EGL_GL_LIBS:-}" ]]; then read -r -a libraries <<< "$EGL_GL_LIBS"; fi
if [[ -n "${LIVESHELL_QJS_OBJECTS:-}" ]]; then
    cp "$LIVESHELL_QJS_OBJECTS"/{quickjs,dtoa,libregexp,libunicode,cutils}.o "$scratch"
else
    for unit in quickjs dtoa libregexp libunicode cutils; do
        "$cc" -std=gnu11 "${flags[@]}" -c "src/$unit.c" -o "$scratch/$unit.o"
    done
fi
"$cxx" -std=c++17 "${flags[@]}" -c src/liveshell_content.cpp -o "$scratch/content.o"
"$cxx" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror "${includes[@]}" tests/web_canvas_gpu_test.cpp "$scratch"/{content,quickjs,dtoa,libregexp,libunicode,cutils}.o "${libraries[@]}" -Wl,--wrap=gettimeofday -lm -pthread -o "$scratch/test"
export EGL_PLATFORM=${EGL_PLATFORM:-surfaceless} LIBGL_ALWAYS_SOFTWARE=${LIBGL_ALWAYS_SOFTWARE:-1} LP_NUM_THREADS=${LP_NUM_THREADS:-4}
"$scratch/test" "$bundle" "$scratch" "${fixtures[@]}" 2>&1 | tee "$scratch/result.log"
