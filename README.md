# vr32x-naomi

**Virtua Racing Deluxe** (Sega 32X, 1994) en la **NAOMI 2**, con el código SH-2 del juego **recompilado a C** para el
SH-4 de la placa (sin emular los SH-2) y el 68000, el Z80 y el sonido de Mega Drive con los núcleos de Gens4All.

**Estado:** en marcha (2026-11-28), solo en Flycast: el núcleo de
[VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced) (PicoDrive + el 3D de la
carrera en C) sobre KallistiOS. Los menús van con los SH-2 interpretados (lentos); la carrera y la demo, sin SH-2, con
el 3D dibujado por el PowerVR (38-50 cuadros/s en Flycast). Falta el HUD de carrera y probarlo en placa. Estado y
pasos en [HANDOFF.md](HANDOFF.md).

Compilar (WSL): `bash build_vr.sh "Virtua Racing Deluxe (USA).32x"` (o el `.zip`) → `build/vr32x_dc2naomict.bin.gz`
para el mueble del Crazy Taxi. Necesita `../dc2naomi` (perfil `vr32x`) y `../fzerox-naomi` (parche de KallistiOS).

En este repositorio no hay nada con copyright de terceros: ni la ROM, ni BIOS, ni imágenes. La ROM la pone cada uno
(`Virtua Racing Deluxe (USA).32x`) y los parches se aplican al cargarla.

## Herramientas

- `build_vr.sh`, `port/`: el port (front end `port/main.c`, cambios al núcleo en `port/vrde-naomi.patch`).
- `tools/pcprof.py vr.elf RAM.bin`: cuenta por función las muestras del perfilador del port.
- `tools/scan_rom.py ROM.32x|ROM.zip`: cabecera 32X y lo que el código SH-2 usa que no corre igual en un SH-4.
- `tools/music/`: la música pregrabada (`MUSIC=pack.zip bash build_vr.sh ...`): pasa el pack VGM de la música del
  juego (no está aquí: lo pone cada uno) a IMA ADPCM con el FM y el PSG de PicoDrive, por número de canción del driver.

- `experiments/sh2off/`: el experimento de la carrera sin SH-2 (parche sobre VirtuaRacingDeluxeEnhanced, `run.sh`
  para reproducirlo, `compare.py`).

## Agradecimientos

- **PokaMilkTea** ([VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced)): el 3D de
  la carrera reescrito en C y comprobado píxel a píxel, y `vrdetrace`, base del experimento.
- **notaz** y colaboradores de [PicoDrive](https://github.com/notaz/picodrive).
- **CRV** y [VGMRips](https://vgmrips.net/): el pack VGM de la música de Virtua Racing Deluxe (32X), del que sale la
  música pregrabada; música de **Naofumi Hataya**, **Takenobu Mitsuyoshi** y **Tomoko Sasaki** (Sega).

- **Matías Zanolli** y colaboradores de [sega-vr-disasm](https://github.com/matiaszanolli/sega-vr-disasm) (MIT): el
  desensamblado y la documentación del juego, sin los que esto no se plantearía.
- **TapamN** (Gens4All), **Stéphane Dallongeville** (Gens), **Oscar Orallo** (FAME), **Richard Mitton** (RAZE).
- [KallistiOS](https://github.com/KallistiOS/KallistiOS) y [zlib](https://github.com/madler/zlib) (Jean-loup Gailly y
  Mark Adler).
