#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
export OPENBLAS_NUM_THREADS=1
python3 film.py | ffmpeg -y -v error -f rawvideo -s 1280x720 -pix_fmt rgb24 -r 24 -i - \
  -an -c:v libx264 -threads 2 -preset fast -crf 15 -pix_fmt yuv420p -movflags +faststart "${1:-S05.mp4}"
