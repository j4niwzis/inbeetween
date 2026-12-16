#!/usr/bin/env bash
# Run from the repository root with the S04 motion and S05 actor assets installed.
set -euo pipefail
out=$1
mkdir -p "$out"
export OPENBLAS_NUM_THREADS=1
"$2" examples/sewn/relaxed52.txt --stream "$3" 2>"$out/physics.csv" |
    python3 -B tools/s05/sewn_shot.py "$4" "$5" "$out" |
    ffmpeg -y -v error -f rawvideo -s 1408x800 -r 22 -pix_fmt rgb24 -i - \
        -c:v libx264 -threads 2 -preset veryfast -crf 15 -pix_fmt yuv420p -movflags +faststart "$out/squat.mp4"
ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,duration "$out/squat.mp4"
python3 - "$out" <<'PY'
from pathlib import Path
import csv,sys
d=Path(sys.argv[1])
a,b=[list(csv.DictReader((d/name).open())) for name in ('physics.csv','check.csv')]
assert len(a)==427 and [int(r['frame']) for r in b]==list(range(397,469))
print('Шагов с самопересечением',sum(int(i['crossings'])>0 for i in a))
print('Кадры с пересечением брюк (с собой, с низом, с верхом)',*[sum(int(i[k])>0 for i in b)for k in ['self','lower','upper']])
PY
