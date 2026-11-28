# vr32x-naomi

**Virtua Racing Deluxe** (Sega 32X, 1994) en la **NAOMI 2**, con el código SH-2 del juego **recompilado a C** para el
SH-4 de la placa (sin emular los SH-2) y el 68000, el Z80 y el sonido de Mega Drive con los núcleos de Gens4All.

**Estado:** reabierto (2026-11-28) por otro camino: el 3D en C de
[VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced) en lugar de los SH-2.
Comprobado en PC que la carrera va con los SH-2 parados ([docs/experimento-sh2off.md](docs/experimento-sh2off.md)).
No hay nada jugable en la NAOMI. El camino del recompilador SH-2 → C (cancelado el 2026-11-26) queda en el diseño. Diseño en [docs/diseno.md](docs/diseno.md),
estado y pasos en [HANDOFF.md](HANDOFF.md).

En este repositorio no hay nada con copyright de terceros: ni la ROM, ni BIOS, ni imágenes. La ROM la pone cada uno
(`Virtua Racing Deluxe (USA).32x`) y los parches se aplican al cargarla.

## Herramientas

- `tools/scan_rom.py ROM.32x|ROM.zip`: cabecera 32X y lo que el código SH-2 usa que no corre igual en un SH-4.

- `experiments/sh2off/`: el experimento de la carrera sin SH-2 (parche sobre VirtuaRacingDeluxeEnhanced, `run.sh`
  para reproducirlo, `compare.py`).

## Agradecimientos

- **PokaMilkTea** ([VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced)): el 3D de
  la carrera reescrito en C y comprobado píxel a píxel, y `vrdetrace`, base del experimento.
- **notaz** y colaboradores de [PicoDrive](https://github.com/notaz/picodrive).

- **Matías Zanolli** y colaboradores de [sega-vr-disasm](https://github.com/matiaszanolli/sega-vr-disasm) (MIT): el
  desensamblado y la documentación del juego, sin los que esto no se plantearía.
- **TapamN** (Gens4All), **Stéphane Dallongeville** (Gens), **Oscar Orallo** (FAME), **Richard Mitton** (RAZE).
- [KallistiOS](https://github.com/KallistiOS/KallistiOS).
