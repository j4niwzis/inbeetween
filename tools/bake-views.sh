#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

# The player writes a profile and an orbit frame for every recorded instant.
demo=${1:-build/desktop/bake_demo}
clip=${2:-build/arm.ibb}
movie=${3:-build/bake-views.mp4}
"$demo" create "$clip"
"$demo" verify "$clip"
"$demo" play "$clip" |
  ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s 960x640 -framerate 48 -i - \
    -filter_complex "[0:v]crop=720:640:120:0,split=2[a][b];[a]select='not(mod(n,2))',setpts=N/(24*TB)[l];[b]select='mod(n,2)',setpts=N/(24*TB)[r];[l][r]hstack=inputs=2,pad=1440:720:0:80:color=0x141d2a,drawbox=x=719:y=0:w=2:h=720:color=0x141d2a:t=fill,drawtext=font='DejaVu Sans':text='01   /   PROFILE':fontsize=21:x=34:y=27:fontcolor=0x98edd8,drawtext=font='DejaVu Sans':text='02   /   ORBIT    180°':fontsize=21:x=754:y=27:fontcolor=0x98edd8,drawtext=font='DejaVu Sans':text='INBETWEEN    /    ONE BAKE':fontsize=18:x=1140:y=30:fontcolor=white" \
    -r 24 -c:v libx264 -preset veryfast -crf 15 -pix_fmt yuv420p -movflags +faststart "$movie"
