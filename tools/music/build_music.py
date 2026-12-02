#!/usr/bin/env python3
"""build_music.py MUSIC.zip OUT.BIN BINDIR : the pre-recorded music of Virtua Racing Deluxe for the NAOMI port.

MUSIC.zip is the VGM pack of the game's music (Virtua Racing Deluxe (32X), 29 .vgz tracks: the user supplies it, it is
not in this repository). Each track is rendered with PicoDrive's FM/PSG/DAC (BINDIR/vgm2raw, tools/music/vgm2raw.c),
compressed to IMA ADPCM (BINDIR/adpcm) and indexed by the song number the game's sound driver uses ($81-$9E).

The song -> track table was found by asking the driver for every song in the emulator and comparing its first FM
writes with each VGM (2026-12-02, HANDOFF). $9B is "Demonstration" (the attract mode asks for it, 44 s, then $F0).
$9D has no track of its own in the pack: its instruments are those of the end of "Demonstration" (from DEMO_CUT),
so it gets that part (not heard yet in the game).

OUT.BIN: "VRMU", u32 count, then count entries of 8 x u32 (id, data offset, frames, loop frame or -1, loop state:
left predictor, left index, right predictor, right index), then the ADPCM data (one byte per stereo frame at 22050 Hz).
"""
import gzip
import os
import struct
import subprocess
import sys
import tempfile
import zipfile

RATE = 22050
DEMO_CUT = 1663850 * RATE // 44100       # the instrument load of $9D inside "01 - Demonstration" (37.73 s)

SONGS = {
    0x81: "02", 0x82: "03", 0x83: "04", 0x84: "05", 0x85: "08", 0x86: "09", 0x87: "10", 0x88: "11", 0x89: "12",
    0x8a: "14", 0x8b: "15", 0x8c: "16", 0x8d: "17", 0x8e: "24", 0x8f: "23", 0x90: "18", 0x91: "19", 0x92: "21",
    0x93: "26", 0x94: "13", 0x95: "28", 0x96: "20", 0x97: "27", 0x98: "25", 0x99: "06", 0x9a: "22",
    0x9b: "01", 0x9c: "29", 0x9d: ("01", DEMO_CUT, None), 0x9e: "07",
}


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    zpath, out, bindir = sys.argv[1:]
    z = zipfile.ZipFile(zpath)
    names = {n[:2]: n for n in z.namelist() if n.endswith(".vgz")}
    tmp = tempfile.mkdtemp()
    raws = {}
    for num in sorted(set(v if isinstance(v, str) else v[0] for v in SONGS.values())):
        if num not in names:
            sys.exit("%s: falta la pista %s" % (zpath, num))
        vgm, raw = os.path.join(tmp, num + ".vgm"), os.path.join(tmp, num + ".raw")
        open(vgm, "wb").write(gzip.decompress(z.read(names[num])))
        frames, loop = map(int, subprocess.check_output([os.path.join(bindir, "vgm2raw"), vgm, raw]).split())
        raws[num] = (raw, frames, loop)
    entries, data = [], bytearray()
    for sid in sorted(SONGS):
        v = SONGS[sid]
        num, start, end = (v, 0, None) if isinstance(v, str) else v
        raw, frames, loop = raws[num]
        end = frames if end is None else end
        pcm = open(raw, "rb").read()[start * 4:end * 4]
        part = os.path.join(tmp, "%02x.raw" % sid)
        open(part, "wb").write(pcm)
        lp = loop - start if loop >= start and loop < end else -1
        adp = part + ".adp"
        st = list(map(int, subprocess.check_output([os.path.join(bindir, "adpcm"), part, adp, str(lp)]).split()))
        a = open(adp, "rb").read()
        entries.append((sid, len(data), len(a), lp, *st))
        data += a
        print("%02x <- %s [%d, %d) %.1f s%s" % (sid, names[num], start, end, len(a) / RATE,
                                                 ", bucle en %.1f s" % (lp / RATE) if lp >= 0 else ""))
    hdr = b"VRMU" + struct.pack("<I", len(entries))
    base = len(hdr) + 32 * len(entries)
    for sid, off, n, lp, pl, il, pr, ir in entries:
        hdr += struct.pack("<IIIiiiii", sid, base + off, n, lp, pl, il, pr, ir)
    open(out, "wb").write(hdr + data)
    print(out, len(hdr) + len(data), "bytes")


if __name__ == "__main__":
    main()
