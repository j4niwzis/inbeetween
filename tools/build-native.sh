#!/usr/bin/env bash
# Optional native renderer for comparison clips. No interface or Emscripten.
set -eu
mkdir -p build
"${CXX:-c++}" -std=c++20 -O3 src/arm.cpp src/render.cc -o build/render
