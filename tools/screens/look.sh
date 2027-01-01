#!/bin/sh
# Tiles a run's PNGs nine to a picture, for looking at every one without
# opening 91 files. Needs ffmpeg.  tools/screens/look.sh <name>
cd "$(dirname "$0")/../../build/screens/$1" || exit 1
rm -rf look && mkdir look
tile() { # <file prefixes> <output letter> <cell size>
  find . -maxdepth 1 -name "[$1]*.png" | sed 's|^\./||' | sort -V > "look/$2.txt"
  mkdir "look/$2"                       # one size first: a tile needs it
  while read -r f; do
    ffmpeg -nostdin -v error -i "$f" -vf "scale=$3:force_original_aspect_ratio=decrease:flags=lanczos,pad=$3:color=0x555555" "look/$2/$f"
    echo "file '$PWD/look/$2/$f'" >> "look/$2.list"
  done < "look/$2.txt"
  ffmpeg -nostdin -v error -f concat -safe 0 -i "look/$2.list" \
    -vf "tile=3x3:padding=8:color=0x555555" -fps_mode passthrough "look/$2%02d.png"
  rm -r "look/$2" "look/$2.list"
}
tile DX device 480:360
tile WT page 480:620
find "$PWD/look" -name '*.png' | sort
