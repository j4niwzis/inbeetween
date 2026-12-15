#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS="-fexceptions -mmutable-globals" \
  -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -DNDEBUG" "$@"
cmake --build build/web --target web --parallel "${JOBS:-1}"
cp build/web/Inbetween-02.html build/Inbetween-02.html
