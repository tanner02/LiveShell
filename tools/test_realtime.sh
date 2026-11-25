#!/usr/bin/env bash
# Portable host checks; does not load code on a console.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p work/realtime-tests
cxx="${CXX:-c++}"
flags=(-std=c++17 -O2 -Wall -Wextra -Wpedantic)
if [[ "${SANITIZE:-0}" == 1 ]]; then flags+=(-g -fsanitize=address,undefined -fno-omit-frame-pointer); fi
for name in text_layout text_scene blur3 precise_blur precise_blur_layers precise_blur_codec scene scene_options realtime_adapter canvas layers scene_prepare mesh2d puppet2d opacity homography2d waterwaves shake_math shake frame_protocol frame_io frame_worker scene_source scene_source_store scene_source_cache content_request prepared_scene prepared_worker gpu_frame_adapter prepared_realtime_adapter pacing_trace native_pacing_trace; do
  test_flags=()
  if [[ "$name" == frame_io || "$name" == frame_worker || "$name" == prepared_worker || "$name" == pacing_trace ]]; then test_flags+=(-pthread); fi
  "$cxx" "${flags[@]}" "${test_flags[@]}" "tests/${name}_test.cpp" -o "work/realtime-tests/${name}_test"
  "work/realtime-tests/${name}_test"
done
if command -v node >/dev/null; then node tests/scene_controls_test.cjs; fi
