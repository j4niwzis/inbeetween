#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build/desktop -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "$@"
cmake --build build/desktop --target render --parallel "${JOBS:-1}"
