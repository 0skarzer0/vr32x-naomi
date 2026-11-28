#!/bin/bash
# Experimento: Virtua Racing Deluxe con los SH-2 parados en carrera (2026-11-28).
#
#   bash run.sh "RUTA/Virtua Racing Deluxe (USA).32x" [DIR_TRABAJO]
#
# Clona PokaMilkTea/VirtuaRacingDeluxeEnhanced en el commit probado, aplica sh2off.patch, compila vrdetrace y
# juega dos veces la carrera de prueba del propio proyecto (tools/race_inputs.txt): normal, y con -o 1350 (desde
# ese cuadro, en cuanto el 68000 manda la orden de carrera los SH-2 no se ejecutan y un maestro falso le responde).
# Luego compara las dos ejecuciones con compare.py. En Linux o WSL; hace falta gcc, make, zlib y python3.
set -e
ROM=$(readlink -f "$1")
WORK=${2:-$HOME/vr-sh2off}
HERE=$(cd "$(dirname "$0")" && pwd)
COMMIT=99b5ff98473d958b4e6d3d987bce0ec16c57a869
FRAMES=9000
[ -f "$ROM" ] || { echo "uso: bash run.sh ROM.32x [DIR_TRABAJO]"; exit 1; }

mkdir -p "$WORK"
cd "$WORK"
if [ ! -d vrde ]; then
	git clone -q https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced vrde
	git -C vrde checkout -q $COMMIT
	git -C vrde apply "$HERE/sh2off.patch"
fi
make -C vrde -j"$(nproc)" build/vrdetrace > make.log 2>&1 || { tail make.log; exit 1; }
INPUTS=$(cat vrde/tools/race_inputs.txt)

run() {   # run DIR [opciones extra]
	local dir=$1; shift
	rm -rf "$dir"; mkdir -p "$dir"; cd "$dir"
	local t0=$(date +%s.%N)
	../vrde/build/vrdetrace -n $FRAMES $INPUTS "$@" -h 1400 -m 9000:9100 -m C8C0:C8C2 -d 2000 \
		-w 1800 -w 6000 -w 7000 -w 8900 "$ROM" 2>/dev/null > trace.txt
	echo "$(date +%s.%N) - $t0" | bc > seconds.txt
	cd ..
}
run normal
run sh2off -o 1350
python3 "$HERE/compare.py" normal sh2off
