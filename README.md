# vr32x-naomi

**Virtua Racing Deluxe** (Sega 32X, 1994) en la **NAOMI 2**, con el código SH-2 del juego **recompilado a C** para el
SH-4 de la placa (sin emular los SH-2) y el 68000, el Z80 y el sonido de Mega Drive con los núcleos de Gens4All.

**Estado:** cancelado (2026-11-26); queda el estudio. La idea inicial (ejecutar el código SH-2 tal cual) no vale por el orden de bytes; ahora es una recompilación estática. No hay nada jugable. Diseño en [docs/diseno.md](docs/diseno.md),
estado y pasos en [HANDOFF.md](HANDOFF.md).

En este repositorio no hay nada con copyright de terceros: ni la ROM, ni BIOS, ni imágenes. La ROM la pone cada uno
(`Virtua Racing Deluxe (USA).32x`) y los parches se aplican al cargarla.

## Herramientas

- `tools/scan_rom.py ROM.32x|ROM.zip`: cabecera 32X y lo que el código SH-2 usa que no corre igual en un SH-4.

## Agradecimientos

- **Matías Zanolli** y colaboradores de [sega-vr-disasm](https://github.com/matiaszanolli/sega-vr-disasm) (MIT): el
  desensamblado y la documentación del juego, sin los que esto no se plantearía.
- **TapamN** (Gens4All), **Stéphane Dallongeville** (Gens), **Oscar Orallo** (FAME), **Richard Mitton** (RAZE).
- [KallistiOS](https://github.com/KallistiOS/KallistiOS).
