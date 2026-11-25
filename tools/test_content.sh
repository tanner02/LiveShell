#!/usr/bin/env bash
# End-to-end host checks with two locally imported .lsw projects. GPL-3.0.
set -euo pipefail
if [[ "$#" != 2 ]]; then
  echo "Usage: $0 /absolute/path/web.lsw /absolute/path/scene.lsw" >&2
  exit 2
fi
web_bundle="$(realpath "$1")"
scene_bundle="$(realpath "$2")"
cd "$(dirname "$0")/.."
mkdir -p work/content-host
cc="${CC:-cc}"
cxx="${CXX:-c++}"
flags=(-O2 -g -fPIC -ffunction-sections -fdata-sections -DCONFIG_VERSION='"2026-06-04"' -D_GNU_SOURCE)
if [[ "${SANITIZE:-0}" == 1 ]]; then
  flags+=(-fsanitize=address,undefined,float-cast-overflow -fno-omit-frame-pointer -DLIVESHELL_RUNTIME_BUDGET_MS=250)
fi
for source in quickjs dtoa libregexp libunicode cutils; do
  "$cc" -std=gnu11 "${flags[@]}" -Wno-format-truncation -c "src/$source.c" -o "work/content-host/$source.o"
done
"$cxx" -std=c++17 "${flags[@]}" -Wall -Wextra -Wno-misleading-indentation -Wno-unused-parameter \
  -c src/liveshell_content.cpp -o work/content-host/content.o
for test in content_test content_scene_test content_scene_data_test content_scene_authority_test content_text_test content_effect_alpha_test content_gradient_color_blend_test content_gradient_script_test content_blur3_test content_precise_blur_test content_particle_test content_puppet_test content_opacity_test content_waterwaves_test content_shake_test content_web_images_test content_web_text_test content_web_fonts_test scenescript_test script_modules_test runtime_budget_test; do
  "$cxx" -std=c++17 "${flags[@]}" -I src "tests/$test.cpp" \
    work/content-host/{content,quickjs,dtoa,libregexp,libunicode,cutils}.o -lm -lpthread -o "work/content-host/$test"
done
work/content-host/content_test "$web_bundle" "$scene_bundle"
work/content-host/content_scene_test
work/content-host/content_scene_data_test
work/content-host/content_scene_authority_test work/content-host
work/content-host/content_text_test work/content-host
work/content-host/content_effect_alpha_test work/content-host
work/content-host/content_gradient_color_blend_test
work/content-host/content_gradient_script_test
work/content-host/content_blur3_test work/content-host
work/content-host/content_precise_blur_test
work/content-host/content_particle_test
work/content-host/content_puppet_test
work/content-host/content_opacity_test
work/content-host/content_waterwaves_test
work/content-host/content_shake_test
work/content-host/content_web_images_test
work/content-host/content_web_text_test
work/content-host/scenescript_test
work/content-host/script_modules_test
work/content-host/runtime_budget_test

web_font_fixture_dir="$(mktemp -d work/content-host/web-font-fixtures.XXXXXXXX)"
python3 tests/web_font_fixture.py --out "$web_font_fixture_dir"
work/content-host/content_web_fonts_test "$web_font_fixture_dir"
