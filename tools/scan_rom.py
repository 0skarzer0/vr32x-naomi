#!/usr/bin/env python3
"""scan_rom.py ROM.32x [--all]

Lee la cabecera 32X de la ROM y busca en el código SH-2 lo que no se puede ejecutar tal cual en un SH-4:
instrucciones privilegiadas o de otro significado (ldc/stc SR, rte, sleep, trapa, tas.b) y literales que apuntan a
zonas del 32X (SDRAM, ROM, framebuffer, registros del sistema, RAM interna y periféricos del SH-2).

No escribe nada: solo informa. Las cifras son cotas superiores, porque en la zona SH-2 hay datos mezclados con el
código y una palabra de datos puede parecer una instrucción.
"""
import struct
import sys
import zipfile
from collections import Counter, defaultdict


def load(path):
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            name = next(n for n in z.namelist() if n.lower().endswith(".32x"))
            return z.read(name)
    return open(path, "rb").read()


def header(rom):
    if rom[0x3C0:0x3D0].rstrip() != b"MARS CHECK MODE":
        sys.exit("no es una ROM de 32X (falta 'MARS CHECK MODE' en 0x3C0)")
    src, dst, size, m_pc, s_pc, m_vbr, s_vbr = struct.unpack(">7I", rom[0x3D4:0x3F0])
    return dict(src=src, dst=dst, size=size, m_pc=m_pc, s_pc=s_pc, m_vbr=m_vbr, s_vbr=s_vbr)


OPS = {  # nombre: (máscara, valor)
    "ldc Rm,SR": (0xF0FF, 0x400E),
    "ldc.l @Rm+,SR": (0xF0FF, 0x4007),
    "stc SR,Rn": (0xF0FF, 0x0002),
    "stc.l SR,@-Rn": (0xF0FF, 0x4003),
    "ldc Rm,VBR": (0xF0FF, 0x402E),
    "stc VBR,Rn": (0xF0FF, 0x0022),
    "rte": (0xFFFF, 0x002B),
    "sleep": (0xFFFF, 0x001B),
    "trapa": (0xFF00, 0xC300),
    "tas.b": (0xF0FF, 0x401B),
}

AREAS = [  # (nombre, desde, hasta)
    ("ROM (caché)       0x02", 0x02000000, 0x02400000),
    ("ROM (sin caché)   0x22", 0x22000000, 0x22400000),
    ("SDRAM (caché)     0x06", 0x06000000, 0x06040000),
    ("SDRAM (sin caché) 0x26", 0x26000000, 0x26040000),
    ("framebuffer       0x04", 0x04000000, 0x04020000),
    ("FB overwrite      0x04", 0x04020000, 0x04040000),
    ("framebuffer       0x24", 0x24000000, 0x24020000),
    ("FB overwrite      0x24", 0x24020000, 0x24040000),
    ("sistema 32X       0x20004", 0x20004000, 0x20004400),
    ("sistema 32X       0x4000", 0x00004000, 0x00004400),
    ("RAM interna SH-2  0xC0", 0xC0000000, 0xC0001000),
    ("periféricos SH-2  0xFFFFFE", 0xFFFFFE00, 0xFFFFFFFF),  # 0xFFFFFFFF suele ser una máscara: fuera
]


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rom = load(sys.argv[1])
    h = header(rom)
    print(f"ROM {len(rom)} bytes; cabecera 32X:")
    print(f"  código SH-2: ROM 0x{h['src']:X} -> SDRAM +0x{h['dst']:X}, 0x{h['size']:X} bytes")
    print(f"  maestro: PC 0x{h['m_pc']:08X} VBR 0x{h['m_vbr']:08X}   esclavo: PC 0x{h['s_pc']:08X} VBR 0x{h['s_vbr']:08X}")
    lo, hi = h["src"], h["src"] + h["size"]
    sdram = lambda a: 0x06000000 + h["dst"] + a - lo

    print("\nInstrucciones a revisar (dirección SH-2):")
    for name, (m, v) in OPS.items():
        hits = [a for a in range(lo, hi, 2) if struct.unpack(">H", rom[a:a + 2])[0] & m == v]
        shown = " ".join(f"{sdram(a):08X}" for a in hits[:10]) + (" ..." if len(hits) > 10 else "")
        print(f"  {name:16}{len(hits):4}  {shown}")

    print("\nLiterales de 32 bits por zona:")
    by_area, periph = Counter(), defaultdict(list)
    for a in range(lo, hi, 4):
        x = struct.unpack(">I", rom[a:a + 4])[0]
        for name, b, e in AREAS:
            if b <= x < e:
                by_area[name] += 1
                if x >= 0xC0000000 or 0x20004000 <= x < 0x20004400 or 0x4000 <= x < 0x4400:
                    periph[name].append((sdram(a), x))
    for name, _, _ in AREAS:
        print(f"  {name:28}{by_area[name]:5}")
    print("\nLiterales de periféricos y registros (dirección del literal -> valor):")
    for name, lst in periph.items():
        vals = Counter(x for _, x in lst)
        print(f"  {name}: " + ", ".join(f"{x:08X}x{n}" for x, n in sorted(vals.items())))
        if "--all" in sys.argv:
            for a, x in lst:
                print(f"      {a:08X}: {x:08X}")


if __name__ == "__main__":
    main()
