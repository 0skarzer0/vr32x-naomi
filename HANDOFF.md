# Handoff

Repositorio nuevo (2026-11-26). Diseño: [docs/diseno.md](docs/diseno.md).

## Estado

**Cancelado por el usuario (2026-11-26)** tras ver que hace falta un recompilador SH-2 → C. Se deja el estudio por si se retoma.

**Plan corregido (2026-11-26):** el código SH-2 no puede ejecutarse tal cual en el SH-4: el SH-4 de la NAOMI es
little-endian y el SH-2 del 32X big-endian. Nuevo camino: recompilación estática SH-2 → C + intérprete de respaldo
(docs/diseno.md, al final). Pendiente de que el usuario decida si sigue adelante con ese tamaño de proyecto.

Lo que sí está hecho: cabecera y análisis de la ROM (`tools/scan_rom.py`); arranque del maestro desensamblado:
`0x06000280` salta por el vector 0 de su VBR; inicializa, escribe `M_OK` en COMM0 y espera en `0x06000452` a que el
68000 ponga COMM0 distinto de 0; luego ejecuta órdenes de la tabla `0x06000780` indexada por el byte COMM0+1.
Esclavo: PC por su vector `0x06000544`, pila `0x06010000`; maestro pila `0x0600FF80`.

## Entorno

- Compilación en WSL (Ubuntu 22.04): sh-elf en `/opt/toolchains/dc/sh-elf`, KallistiOS 680d1862 con `NAOMI_HOST` y
  `-m4-single-only` en `~/g4a-build/kos` (la de `gens4all-naomi/build_gens4all.sh`).
- Desensamblar el código SH-2: `sh-elf-objdump -D -b binary -m sh2 --endian=big --adjust-vma=0x06000000`.
- Imagen NAOMI: `dc2naomi/build.sh` con el perfil `gens4all_dbg` (registro de la KallistiOS en pantalla) mientras no
  haya perfil propio.
- Flycast sin pantalla: `~/fcrun.sh` / `~/fcmed/run1.sh` en WSL.
- ROM del usuario: `C:\Users\Usuario\Documents\dc2naomi\virtuaracing` (no se sube nunca).

## Datos de la ROM (USA)

Ver `tools/scan_rom.py` y docs/diseno.md: código SH-2 en ROM `0x20000` (48 KB) -> SDRAM `0x06000000`; maestro PC
`0x06000280` VBR `0x06000000`; esclavo PC `0x06000288` VBR `0x06000140`.

## Siguientes pasos

1. Recompilador: descubrir el código desde entradas, vectores y tablas de órdenes; emitir C con macros de memoria.
2. Intérprete SH-2 de respaldo para lo no traducido.
3. Medir en la placa el C recompilado de una función caliente (transformación, relleno de líneas) frente a lo que
   pide el juego, antes de construir el resto.
4. 68000 de Gens4All y registros del 32X.
