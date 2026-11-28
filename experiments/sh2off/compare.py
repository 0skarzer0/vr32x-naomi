#!/usr/bin/env python3
"""compare.py NORMAL SH2OFF: compares the two runs of run.sh.

- the car's state ($FF9000-$FF90FF) and the tick pointer ($FFC8C0) frame by frame (M lines);
- the scene the 68000 sent (SDRAM 0600C000, 0xA00 bytes) at frame 2000;
- every race picture the HLE drew (hle_all.bin, written by the patched vrdetrace with -h);
- the screen at the end, and the running time.
"""
import struct
import sys

W, H = 320, 224


def m_lines(d):
    return [l.split() for l in open(f"{d}/trace.txt") if l.startswith("M ")]


def f_lines(d):
    return [l.split() for l in open(f"{d}/trace.txt") if l.startswith("F ")]


def main():
    a, b = sys.argv[1], sys.argv[2]

    ma, mb = m_lines(a), m_lines(b)
    words = frames = 0
    differing = set()
    tick_diff = 0
    for x, y in zip(ma, mb):
        if x[2] == "FFC8C0":
            tick_diff += x[3] != y[3]
            continue
        n = sum(u != v for u, v in zip(x[3:], y[3:]))
        words += n
        if n:
            differing.add(x[1])
    print(f"estado del coche: {len(differing)} cuadros con alguna palabra distinta de {len(ma) // 2} "
          f"({words} palabras); puntero de ticks distinto en {tick_diff} cuadros")

    sa = open(f"{a}/sdram_002000.bin", "rb").read()[0xC000:0xCA00]
    sb = open(f"{b}/sdram_002000.bin", "rb").read()[0xC000:0xCA00]
    d = [i for i in range(len(sa)) if sa[i] != sb[i]]
    print(f"escena en SDRAM (cuadro 2000): {len(d)} bytes distintos de {len(sa)} "
          "(la lista de tramos de pista, que el maestro ordena en su sitio después de recibirla)")

    n = 4 + W * H
    ha = open(f"{a}/hle_all.bin", "rb").read()
    hb = open(f"{b}/hle_all.bin", "rb").read()
    same = sum(ha[i * n + 4:(i + 1) * n] == hb[i * n + 4:(i + 1) * n] for i in range(min(len(ha), len(hb)) // n))
    shifted = sum(ha[i * n:i * n + 4] != hb[i * n:i * n + 4] for i in range(min(len(ha), len(hb)) // n))
    print(f"imágenes del HLE en carrera: {len(ha) // n} y {len(hb) // n}; idénticas {same}; "
          f"en otro cuadro {shifted}")

    fa, fb = f_lines(a), f_lines(b)
    print(f"pantalla en el último cuadro ({fa[-1][1]}): {'igual' if fa[-1][3] == fb[-1][3] else 'distinta'}")
    for name in (a, b):
        print(f"tiempo {name}: {float(open(f'{name}/seconds.txt').read()):.1f} s")
    hl = [l for l in open(f"{a}/trace.txt") if l.startswith("HLE:")]
    if hl:
        print(f"{a}, HLE frente a los SH-2: {hl[-1].strip()}")


if __name__ == "__main__":
    main()
