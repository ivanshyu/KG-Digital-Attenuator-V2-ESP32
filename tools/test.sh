#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/tests
for name in controls controller; do
  "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Ifirmware/common -Ifirmware/diagnostics -Ifirmware/volume \
    "tests/${name}_test.cpp" -o "build/tests/$name"
  "build/tests/$name"
done
