# Handoff

Repositorio nuevo (2026-11-26). Diseño: [docs/diseno.md](docs/diseno.md).

## Estado

Etapa 1a en curso: prueba de concepto (`poc/`) de los SH-2 nativos con la MMU en Flycast.

## Entorno

- Compilación en WSL (Ubuntu 22.04): sh-elf en `/opt/toolchains/dc/sh-elf`, KallistiOS 680d1862 con `NAOMI_HOST` y
  `-m4-single-only` en `~/g4a-build/kos` (la de `gens4all-naomi/build_gens4all.sh`).
- Imagen NAOMI: `dc2naomi/build.sh` con el perfil `gens4all_dbg` (registro de la KallistiOS en pantalla) mientras no
  haya perfil propio.
- Flycast sin pantalla: `~/fcrun.sh` / `~/fcmed/run1.sh` en WSL.
- ROM del usuario: `C:\Users\Usuario\Documents\dc2naomi\virtuaracing` (no se sube nunca).

## Datos de la ROM (USA)

Ver `tools/scan_rom.py` y docs/diseno.md: código SH-2 en ROM `0x20000` (48 KB) -> SDRAM `0x06000000`; maestro PC
`0x06000280` VBR `0x06000000`; esclavo PC `0x06000288` VBR `0x06000140`.

## Siguientes pasos

1. `poc/`: KallistiOS + MMU, cargar la ROM, mapear las zonas, arrancar el maestro en un hilo y ver en el registro
   hasta dónde llega (primer acceso a una página trampa).
2. Manejador de trampas (lectura/escritura de COMM y periféricos, salto en hueco de retardo).
3. 68000 de Gens4All.
