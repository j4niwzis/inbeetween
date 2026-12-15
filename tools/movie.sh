#!/usr/bin/env bash
set -eu
# 96-frame cycle twice, with a continuous orbit on the right.
python3 - <<'PY' | ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s 960x640 -framerate 48 -i - \
 -filter_complex "[0:v]crop=710:640:125:0,split=2[a][b];[a]select='not(mod(n,2))',setpts=N/(24*TB)[l];[b]select='mod(n,2)',setpts=N/(24*TB)[r];[l][r]hstack=inputs=2,pad=1420:716:0:76:color=0x141d2a,drawbox=x=709:y=0:w=2:h=716:c=0x141d2a:t=fill,drawtext=fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf:text='01    /    INBETWEEN':fontsize=23:x=34:y=26:fontcolor=0x98edd8,drawtext=fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf:text='Profile':fontsize=23:x=550:y=25:fontcolor=white,drawtext=fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf:text='Orbit   /   360°':fontsize=23:x=746:y=25:fontcolor=white,drawtext=fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf:text='Rig + silhouette':fontsize=23:x=1216:y=25:fontcolor=0xffac69" \
 -r 24 -frames:v 192 -vcodec libx264 -preset veryfast -crf 15 -pix_fmt yuv420p -movflags +faststart build/Inbetween.mp4
import subprocess as sp,sys
for i in range(192):
 f=i%96
 def ease(x):
  x=min(1,max(0,x))
  return x*x*(3-2*x)
 a=8+121*(ease((f/96-.05)/.38)-ease((f/96-.52)/.45))
 for yaw,pitch,mode in [(0,5,1), (i*1.875-65, 10, 3)]:
  sp.run(['build/desktop/render',*map(str,[f,a,yaw,pitch,mode])],stdout=sys.stdout.buffer,check=True)
PY
