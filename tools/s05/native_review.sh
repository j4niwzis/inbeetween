#!/usr/bin/env bash
# Run from the repository root. The solver sends one sample every six ticks.
set -euo pipefail
out=$1
mkdir -p "$out"
"$2" examples/sewn/relaxed52.txt --stream "$3" 2>"$out/physics.csv" |
    "$4" "$5" 2>"$out/check.csv" |
    ffmpeg -y -v error -f rawvideo -s 1408x800 -r 22 -pix_fmt rgb24 -i - \
        -c:v libx264 -threads 2 -preset veryfast -crf 15 -pix_fmt yuv420p -movflags +faststart "$out/squat.mp4"
awk -F, 'NR>1 {if ($1 != NR-2) exit 1; hits += ($9>0)} END {if (NR!=428) exit 1; print "Ticks with crossings",hits}' "$out/physics.csv"
awk -F, 'NR>1 {if ($1 != NR+395) exit 1; a+=($2>0); b+=($3>0); c+=($4>0)}
    END {if (NR!=73) exit 1; print "Frames with contact violations (self/lower/upper)",a,b,c}' "$out/check.csv"
ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,duration "$out/squat.mp4"
