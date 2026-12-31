#!/bin/sh
# Build and exercise the real LVGL screen objects without a display or a board.
set -eu
cd "$(dirname "$0")/.."
lib="${LVGL:-$HOME/Documents/Arduino/libraries/lvgl}"
python3 -B tools/build.py volume --stage-only --lvgl "$lib"
cmake -S "$lib" -B build/lvgl -DLV_CONF_PATH="$PWD/firmware/common/lv_conf.h" -DCMAKE_BUILD_TYPE=Release
cmake --build build/lvgl --target lvgl -j4
"${CXX:-c++}" -std=c++17 -DLV_CONF_INCLUDE_SIMPLE -Ibuild/volume/dial_volume -I"$lib" tests/preview.cpp build/lvgl/lib/liblvgl.a -o build/preview
mkdir -p build/frames
cd build/frames
../preview
cmp turn.ppm volume.ppm
