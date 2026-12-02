#!/bin/bash
# build_vr.sh "Virtua Racing Deluxe (USA).32x" [OUT.bin]
#
# Virtua Racing Deluxe (32X) para la NAOMI 2 (mueble del Crazy Taxi) con el núcleo de VirtuaRacingDeluxeEnhanced
#   https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced  (commit 99b5ff9, 2026-11-03)
# (PicoDrive + el 3D de la carrera reescrito en C), compilado contra KallistiOS 9926b70a con el parche NAOMI_HOST
# de dc2naomi (el de dkr-naomi y fzerox-naomi). Nuestros cambios al núcleo van en port/vrde-naomi.patch; el front end
# de la NAOMI (vídeo, sonido, mando, medidas) es port/main.c. Estado y fases: HANDOFF.md.
#
# En este repositorio no hay nada con copyright de terceros: ni la ROM ni el código de PokaMilkTea (se clona). Hace
# falta tu ROM, Virtua Racing Deluxe (USA), SHA-1 18dfdeb50780c2623e60a6587d7ed701a1cf81f1 (o un .zip que la
# contenga sola); va al disco de la imagen tal cual (VR.32X) y el programa la carga al arrancar.
#
# Necesita: sh-elf GCC 14-15 en /opt/toolchains/dc/sh-elf (dc-chain de KallistiOS), git, python3. Ubuntu 22.04 (WSL).
#
# Variables (todas opcionales):
#   WORK   dónde se clona y compila todo                                  (por defecto: $HOME/vr-build)
#   KOS    árbol de KallistiOS 9926b70a ya parcheado y compilado; si no existe se clona y compila ahí
#          (vale el de dkr-naomi, $HOME/dkr-build/kos-dkr)                 (por defecto: $WORK/kos-vr)
#   KOS_PATCH  el parche NAOMI_HOST de KOS 9926b70a                        (por defecto: ../fzerox-naomi/kos/...)
#   JOBS   trabajos en paralelo                                            (por defecto: 8)
#   D2N    clon de dc2naomi con los perfiles vr32x/vr32x_dbg               (por defecto: ../dc2naomi junto a este repo)
#   KOS_NAOMI_ENV environ.sh del árbol KOS_SUBARCH=naomi (loader)          (por defecto: /opt/toolchains/dc/kos-naomi/environ.sh)
#   VR_CFLAGS  opciones del front end, p. ej. -DVR_AUTOPAD (piloto automático para pruebas)
#   MUSIC  el .zip de VGM de la música del juego (Virtua Racing Deluxe (32X), 29 pistas): la música va pregrabada en
#          el disco (MUSIC.BIN, tools/music) en vez de emular el FM, que cuesta ~2,5 ms por cuadro (sin él: FM emulado)
#   PROFILE vr32x, o vr32x_dbg (log de KOS en pantalla y diagnóstico)    (por defecto: vr32x)
set -eo pipefail   # (sin -u: el environ.sh de KallistiOS lee variables sin definir)

ROMIN=$(realpath "${1:?uso: build_vr.sh ROM.32x [OUT.bin]}")
HERE=$(cd "$(dirname "$0")" && pwd)
D2N=$(realpath -m "${D2N:-$HERE/../dc2naomi}")
KOS_NAOMI_ENV=${KOS_NAOMI_ENV:-/opt/toolchains/dc/kos-naomi/environ.sh}
PROFILE=${PROFILE:-vr32x}
OUT=$(realpath -m "${2:-$HERE/build/${PROFILE}_dc2naomict.bin}")
WORK=${WORK:-$HOME/vr-build}
KOS=${KOS:-$WORK/kos-vr}
KOS_PATCH=${KOS_PATCH:-$HERE/../fzerox-naomi/kos/kos-9926b70a-naomi_host.patch}
JOBS=${JOBS:-8}

VRDE_URL=https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced.git
VRDE_REV=99b5ff98473d958b4e6d3d987bce0ec16c57a869
ROM_SHA1=18dfdeb50780c2623e60a6587d7ed701a1cf81f1
ZLIB_URL=https://github.com/madler/zlib.git
ZLIB_REV=v1.3.1
KOS_URL=https://github.com/KallistiOS/KallistiOS.git
KOS_REV=9926b70aeafc8398675caef98813f10d15d8a329

say() { echo; echo "== $*"; }
fail() { echo "build_vr.sh: $*" >&2; exit 1; }
mkdir -p "$WORK"

# 0. la ROM (sola o dentro de un .zip), comprobada por su SHA-1
ROM=$WORK/VR.32X
case "$ROMIN" in
    *.zip|*.ZIP) python3 -I - "$ROMIN" "$ROM" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
roms = [n for n in z.namelist() if n.lower().endswith((".32x", ".bin"))]
if len(roms) != 1: sys.exit("el .zip debe tener una sola ROM, tiene %d" % len(roms))
open(sys.argv[2], "wb").write(z.read(roms[0]))
PY
    ;;
    *) cp "$ROMIN" "$ROM" ;;
esac
[ "$(sha1sum "$ROM" | cut -c1-40)" = $ROM_SHA1 ] || fail "$ROMIN no es Virtua Racing Deluxe (USA) (SHA-1 $ROM_SHA1)"

# 1. KallistiOS 9926b70a con el parche NAOMI_HOST, en su propio árbol
if [ ! -f "$KOS/lib/dreamcast/libkallisti.a" ] || ! git -C "$KOS" apply -R --check "$KOS_PATCH" 2>/dev/null; then
    [ -f "$KOS_PATCH" ] || fail "no está el parche de KOS $KOS_PATCH (KOS_PATCH=..., en fzerox-naomi/kos/)"
    say "KallistiOS $KOS_REV + NAOMI_HOST en $KOS"
    [ -d "$KOS/.git" ] || git clone -q "$KOS_URL" "$KOS"
    git -C "$KOS" checkout -q -f "$KOS_REV"
    git -C "$KOS" apply "$KOS_PATCH"
    rm -f "$KOS/lib/dreamcast/libkallisti.a"
    sed -e "s#KOS_BASE=\"/opt/toolchains/dc/kos\"#KOS_BASE=\"$KOS\"#" \
        "$KOS/doc/environ.sh.sample" > "$KOS/environ.sh"
    echo 'export KOS_CFLAGS="${KOS_CFLAGS} -DNAOMI_HOST"' >> "$KOS/environ.sh"
    (cd "$KOS" && source ./environ.sh && make -j"$JOBS")
fi

# 2. VirtuaRacingDeluxeEnhanced en su commit, con nuestro parche (si el árbol tiene otra versión, se restaura)
V=$WORK/vrde
VPATCH=$HERE/port/vrde-naomi.patch
[ -d "$V/.git" ] || git clone -q "$VRDE_URL" "$V"
if [ "$(git -C "$V" rev-parse HEAD)" != $VRDE_REV ] || ! git -C "$V" apply -R --check "$VPATCH" 2>/dev/null; then
    say "VirtuaRacingDeluxeEnhanced $VRDE_REV + vrde-naomi.patch"
    git -C "$V" checkout -q -f $VRDE_REV
    git -C "$V" checkout -q -- .
    git -C "$V" apply "$VPATCH"
fi

# 3. zlib (PicoDrive la usa para los .zip y las partidas guardadas)
Z=$WORK/zlib
[ -d "$Z/.git" ] || git clone -q "$ZLIB_URL" "$Z"
git -C "$Z" checkout -q $ZLIB_REV

# 4. el programa
say "el programa para SH-4"
source "$KOS/environ.sh"
B=$WORK/build
make -C "$HERE/port" -j"$JOBS" VRDE="$V" ZLIB="$Z" BUILD="$B" VR_CFLAGS="$VR_CFLAGS"
NM="$KOS_CC_BASE/bin/$KOS_CC_PREFIX-nm"
printf "_end = 0x%s (el residente empieza en 0x8dc00000), vr_live en 0x%s\n" \
    "$("$NM" "$B/vr.elf" | awk '/ _end$/{print $1}')" "$("$NM" "$B/vr.elf" | awk '/ _vr_live$/{print $1}')"

# 5. el disco como ficheros (disposición "rebuild" de dc2naomi): IP.BIN, 1ST_READ.BIN y la ROM
DISC=$WORK/disc
rm -rf "$DISC"; mkdir -p "$DISC"
[ -x "$KOS/utils/makeip/makeip" ] || make -C "$KOS/utils/makeip"
"$KOS/utils/makeip/makeip" "$HERE/ip.txt" "$DISC/IP.BIN" >/dev/null
cp "$B/1ST_READ.BIN" "$ROM" "$DISC/"
# la música pregrabada (opcional): MUSIC=el .zip de VGM de Virtua Racing Deluxe (32X) -> MUSIC.BIN; sin ella suena
# el FM emulado
if [ -n "$MUSIC" ]; then
    say "música pregrabada: $MUSIC"
    bash "$HERE/tools/music/build_music.sh" "$V/third_party/picodrive" "$(realpath "$MUSIC")" "$DISC/MUSIC.BIN"
fi
ls -la "$DISC"

# 6. la imagen de NAOMI (el loader de dc2naomi se compila con el árbol KOS_SUBARCH=naomi)
say "dc2naomi: $PROFILE -> $OUT"
[ -f "$D2N/build.sh" ] || fail "D2N=$D2N no es un clon de dc2naomi (con los perfiles vr32x/vr32x_dbg)"
[ -f "$KOS_NAOMI_ENV" ] || fail "no está $KOS_NAOMI_ENV (KallistiOS con KOS_SUBARCH=naomi, para el loader)"
mkdir -p "$(dirname "$OUT")"
(cd "$D2N" && source "$KOS_NAOMI_ENV" && REBUILD=1 ./build.sh "$PROFILE" "$DISC" "$OUT")
python3 -I - "$OUT" <<'PY'
import gzip, os, sys
src = sys.argv[1]; name = os.path.basename(src)
with open(src + ".gz", "wb") as raw, gzip.GzipFile(filename=name, mode="wb", fileobj=raw, compresslevel=6, mtime=0) as gz:
    with open(src, "rb") as f:
        while (b := f.read(1 << 20)): gz.write(b)
print(src + ".gz", os.path.getsize(src + ".gz"), "bytes")
PY
