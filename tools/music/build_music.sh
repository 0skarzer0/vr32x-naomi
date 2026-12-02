#!/bin/bash
# build_music.sh PICODRIVE_DIR MUSIC.zip OUT.BIN : compiles vgm2raw and adpcm for this PC (with PicoDrive's YM2612
# and SN76489 from PICODRIVE_DIR) and makes the pre-recorded music file (build_music.py). Called by build_vr.sh when
# MUSIC is set.
set -eo pipefail
P=$(realpath "${1:?uso: build_music.sh PICODRIVE_DIR MUSIC.zip OUT.BIN}")
HERE=$(cd "$(dirname "$0")" && pwd)
BIN=$(mktemp -d)
gcc -O2 -w -I"$P" -I"$P/pico" -o "$BIN/vgm2raw" "$HERE/vgm2raw.c" "$P/pico/sound/ym2612.c" "$P/pico/sound/sn76496.c" -lm
gcc -O2 -Wall -o "$BIN/adpcm" "$HERE/adpcm.c"
python3 -I "$HERE/build_music.py" "${2:?falta MUSIC.zip}" "${3:?falta OUT.BIN}" "$BIN"
rm -rf "$BIN"
