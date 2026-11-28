#!/usr/bin/env python3
"""pcprof.py vr.elf RAM.bin [N]: cuenta por función las muestras del perfilador de port/main.c (vr_pcprof).

RAM.bin es un volcado de los 32 MB de RAM (0x8c000000 en el desplazamiento 0), de Flycast (run1.sh DUMP=1) o de la
placa. Las funciones salen de sh-elf-nm del mismo vr.elf. Imprime las N más frecuentes (20 por defecto).
"""
import bisect
import collections
import struct
import subprocess
import sys

NM = "/opt/toolchains/dc/sh-elf/bin/sh-elf-nm"


def symbols(elf):
    out = subprocess.run([NM, "-n", elf], capture_output=True, text=True, check=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "tTwW":
            addrs.append(int(parts[0], 16))
            names.append(parts[2])
    return addrs, names


def main():
    elf, ram = sys.argv[1], open(sys.argv[2], "rb").read()
    top = int(sys.argv[3]) if len(sys.argv) > 3 else 20
    addrs, names = symbols(elf)
    base = None
    for line in subprocess.run([NM, elf], capture_output=True, text=True).stdout.splitlines():
        if line.endswith(" _vr_pcprof"):
            base = int(line.split()[0], 16) - 0x8c000000
    assert ram[base:base + 7] == b"VRPCPRF", "no está vr_pcprof en el volcado"
    pos = struct.unpack_from("<I", ram, base + 8)[0]
    n = min(pos, 8192)
    count, callers = collections.Counter(), collections.defaultdict(collections.Counter)

    def name_of(pc):
        pc |= 0x80000000
        k = bisect.bisect_right(addrs, pc & 0x9fffffff) - 1
        return names[k] if k >= 0 else hex(pc)

    for i in range(n):
        pc, pr = struct.unpack_from("<II", ram, base + 12 + 8 * i)
        name = name_of(pc)
        count[name] += 1
        callers[name][name_of(pr)] += 1
    print(f"{n} muestras")
    for name, c in count.most_common(top):
        who = ", ".join(f"{w} {100 * k // c}%" for w, k in callers[name].most_common(2))
        print(f"{100.0 * c / n:5.1f} %  {name:32} (PR: {who})")


if __name__ == "__main__":
    main()
