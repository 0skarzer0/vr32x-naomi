# Handoff

Repositorio nuevo (2026-11-26). Diseño: [docs/diseno.md](docs/diseno.md).

## Estado

**El port en marcha (2026-11-28), solo en Flycast, sin probar en placa.** `build_vr.sh ROM.32x|.zip [OUT.bin]` compila
el núcleo de [PokaMilkTea/VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced)
(PicoDrive + el 3D de la carrera en C, "HLE"; commit 99b5ff9, se clona) con `port/vrde-naomi.patch` y el front end
`port/main.c` sobre KallistiOS 9926b70a + NAOMI_HOST (el parche de fzerox-naomi), y lo empaqueta con dc2naomi
(perfiles `vr32x` / `vr32x_dbg`, mandos `wheel`). Disco: IP.BIN, 1ST_READ.BIN y la ROM del usuario (VR.32X).

Lo que hay:
- **Menús, título, logos y selección:** PicoDrive entero con los SH-2 interpretados. 8-12 cuadros/s en Flycast. Atajos
  (en `vrde-naomi.patch`, comprobados en PC sin cambiar el resultado): las esperas del maestro (COMM0, `06000460`) y del
  esclavo (COMM2 con retardo, `06000592`/`06000608`) duermen al SH-2 como una espera de COMM detectada; la espera del
  FIFO del PWM (voz "SEGA", `0600424E`) salta el tiempo; el retardo fijo del borrado del framebuffer (`06004508`,
  ROM `0x24508`) pasa de 125 vueltas a 1.
- **Carrera (orden 2) y demo (orden 5): sin SH-2.** El maestro falso (`memory.c`, docs/experimento-sh2off.md) contesta
  al 68000 y copia la escena; PicoDrive pinta solo Mega Drive (`PVD_KILL_32X`) y `main.c` dibuja la lista del HLE con
  el PowerVR (lista opaca con z creciente = orden del pintor; los tramados a medias en la translúcida). En Flycast la
  carrera se juega entera (piloto automático `VR_CFLAGS=-DVR_AUTOPAD`) a 38-50 cuadros/s.
- Volante y pedales en analógico (`analog.c` de PokaMilkTea): stick X y gatillos del mando de Dreamcast que da el mapa
  `wheel`. Sonido por un stream del AICA a 22 050 Hz (sin escuchar todavía).
- Medidas en RAM: `vr_live` (cuadros/s, µs de emulación, vídeo, audio) y el perfilador `vr_pcprof`
  (`tools/pcprof.py vr.elf RAM.bin`).

- **HUD de carrera y de la demo:** con los SH-2 parados, al acabar cada escena `vrde_run_hud` (`32x.c`) hace lo que el
  maestro hace al final de la orden: la lista de `0600C800` (32 entradas en carrera, 16 en la demo) y, en la demo con
  3D, la clasificación de `0600C900` (`06004060`, en el intérprete, 6 entradas). Todos los tipos que salen en una
  partida están en C (bloques 1/10, RLE 7/9/11/12, tiempos 2/3/8, números 4/5/6), comprobados en PC contra el
  intérprete con el mismo estado (`VRDE_HUD_C=2` en un `vrdetrace` de pruebas: sin diferencias en 9000 cuadros). El
  13 y lo que falte van al intérprete (vuelta a un `bra .` en `C0000FF0`); los tipos > 13 se saltan. `main.c` apunta
  qué píxeles escribe y los pone encima (lista punch-through del PowerVR).
- Rendimiento en Flycast (`vr_live`, piloto automático): carrera ~17 ms por cuadro (52-58 cuadros/s): emulación
  ~13,8 ms (de ellos el HLE ~3 ms: 9 ms por escena, 20 por segundo), HUD 1,7-2, vídeo 1,3-1,6. Demo 47 cuadros/s.
  Menús 8-17 cuadros/s (SH-2 interpretados). Recortes hechos: Mega Drive solo en los cuadros con imagen nueva, las
  cubetas del HLE sin borrar enteras, mapa de bits en la tabla de parches del 68000, subir la imagen solo si cambia.
  **Ojo: el perfilador por vblank engaña cuando el bucle va enganchado al vblank** (menús): fiarse de los tiempos.

**En placa (2026-11-28, .251, `dc-vr32x_dc2naomict.bin.gz`):** el usuario: se ve todo bien salvo "un sprite de fondo por
delante de la carretera" (la banda verde de abajo: arreglado, ver abajo); suena (lento); volante y pedales responden muy bien; va lento en carrera y muy lento
en los menús. Medido con `pk.py` (`vr_live` en `0x8c0f5bc0`): carrera ~46 cuadros/s (emulación 15,9 ms, HUD 2,7, vídeo
2,2; el HLE 14,8 ms por escena), menús 8,7. **La placa va casi como Flycast** (no 1,8 veces más lenta como en F-Zero X).
Imagen nueva con contador de cuadros por segundo arriba a la derecha (`VR_CFLAGS=-DVR_FPS`), subida.
**Franjas de arriba y abajo (arreglado el 2026-11-28):** el "sprite de fondo delante de la carretera" era la capa de
Mega Drive (el suelo verde) en las líneas 208-223, porque se apagaba la capa del 32X. En el juego, las líneas 0-15 y
208-223 del framebuffer tienen el color 1 (negro con prioridad) y el HUD encima; las de la vista (16-207) se borran a 0
en cada orden (`060044F6`, maestro y esclavo). Ahora `vrde_run_hud` borra esas líneas como el juego y PicoDrive
compone las dos capas; el HLE va encima dentro de la vista. Imagen subida a la .251 (con contador).

**Rendimiento, segunda tanda (2026-12-01, medido en Flycast, media de toda la carrera con `VR_AUTOPAD`):** de
18,1 a 15,9 ms por cuadro. Lo hecho, cada cosa comprobada en PC sin cambios en las imágenes del HLE ni en el juego:
- HLE sin cálculo exacto (`-DHLE_INTEGER_ONLY` en `port/Makefile`): sin vértices ni matrices en doble precisión
  (ni `sin`/`cos`), vértice de 36 bytes, `sh2_word` en línea, y sin borrar las 1024 posiciones de vértice ni las 3201
  cubetas en cada escena (solo las usadas): 8,9 → 7,0 ms por escena.
- HUD: escritura directa al framebuffer con las reglas de PicoDrive y máscara en el núcleo (`vrde_hud_mask`); la
  imagen se monta de 4 en 4 píxeles y las franjas solo cuando cambian; la capa del 32X vuelve a estar apagada (la
  composición de PicoDrive, `do_loop_pp`, costaba un 11 %) y las franjas se componen en la textura del HUD.
- Vértices al PowerVR con `pvr_dr` (sin la copia de `pvr_prim`); sprites sin `POPT_ACC_SPRITES`.
- Z80: el bucle de espera de órdenes del programa de sonido (`0029`: `ld a,(0FFE)`) salta el tiempo (37 % del Z80).
- Mega Drive solo con el plano B en carrera y demo (plano A y sprites no se ven: mismas pantallas en 9000 cuadros).
- `port/Makefile` con `-MMD -MP`: antes, cambiar una cabecera no recompilaba (un cambio de `pico_int.h` no entró).
Imagen subida a la .251 (MD5 9014b46c…, con contador). `vr_live` en `0x8c0f5be0`; las sumas
de toda la carrera (`s_core`…`s_video`, entre `r_frames`) dan la media.

**Medida en placa (2026-12-01, 524 cuadros de carrera):** ~44 cuadros/s (el contador 41-51). Por cuadro: emulación
18,7 ms (incluye el HLE: 3,5 ms por cuadro, 10,6 por escena; antes 14,8), HUD 1,6, subidas 0,4, vídeo 1,9: 22,5 ms.
La placa va ~1,4 veces más lenta que Flycast en la emulación. Perfil de la placa (`vr_pcprof`, 8192 muestras, leído
con `pk.py` en segundo plano: tarda ~2 min, y `pi.py` corta a los 60 s): Z80 9,6 %, 68000 9,0 %, FM 7,7 %
(`chan_render` + envolventes), plano B 15 % (`FinalizeLine555` 5,8, `DrawLayer` + `TileNorm` 7,2, `memset32`),
`sq_fast_cpy` 5,2 % (subidas de texturas), HLE ~12 % (`hle_polygons`, `draw_model`, `emit`, `build`, `divdi3`).
Tiempo libre 0,8 %. Faltan ~6 ms por cuadro para 60.

**Bloques verdes en la carretera (fotos del usuario, 2026-12-01):** rectángulos de hierba sobre la carretera junto al
horizonte, solo en placa. Son casillas de 32x32 del PowerVR que se quedan sin sitio en su lista de polígonos (muchos
polígonos pequeños en el horizonte) y pierden los últimos; Flycast no tiene ese límite. Arreglado con
`opb_overflow_count = 3` en `pvr_init` (como F-Zero X). Imagen MD5 33f59ad8…, en la carpeta del usuario; **sin subir**
(la .251 no respondía) **ni probar en placa**.

**Menús (2026-12-01):** perfil en Flycast con `VR_CFLAGS=-DVR_PROF_MENUS -DVR_PROF_SH2` (el perfilador apunta qué
SH-2 corre el intérprete y su PC; `vrde_cur_sh2` en `run_sh2`): ~60 % del tiempo en el intérprete. Recortes, con los
mismos resultados (vrdetrace en PC: hashes de pantalla, sonido, RAM, SDRAM y framebuffer idénticos en 2600 cuadros):
- La espera del reproductor PWM (`0600424E-254`, cola llena) acaba la porción del SH-2 al leer la cola llena
  (`memory.c`, lectura del registro 0x34): antes solo se saltaba si la porción empezaba dentro (13 % del tiempo).
- Dos bucles de copia del maestro en C dentro del intérprete (`vrde_fast_loop`, `sh2pico.c`): `060051CA` (una imagen
  al framebuffer) y `06005AF6` (suma de color), comprobando antes que el código es exactamente ese (~20 %).
Menús 10,6 -> 12,3 cuadros/s en Flycast (`vrrun.sh` imprime `MENUS`: `vr_live.m_frames`/`s_menu`). Lo que queda: el
rasterizador del maestro que corre en el array de la caché (`C0000000-C00007FF`, ~20 %), el del esclavo (~10 %), la
capa del 32X en software (`do_loop_pp`/`do_loop_rl`, ~10 %) y la Mega Drive. **Para 60 hace falta un recompilador de
SH-2 a SH-4** (backend `emit_sh4.c` para el DRC de PicoDrive, como `emit_mips.c`) **y** pintar la capa del 32X en el
PowerVR: aun con los SH-2 gratis, lo demás son ~35 ms por cuadro. Imagen MD5 ecf6848c…, en la carpeta del usuario,
sin subir (la .251 no respondía) ni probar en placa.

**Recompilador de SH-2 para SH-4 (2026-12-01):** backend nuevo `cpu/drc/emit_sh4.c` para el DRC de PicoDrive (en
`vrde-naomi.patch`; hecho a partir de `emit_riscv.c`). Activo por defecto (`VR_DRC ?= 1` en `port/Makefile`;
`VR_DRC=0` = solo intérprete; al cambiarlo hay que borrar `$WORK/build`). Decisiones: r1 AT, r2/r3/r11 banderas
emuladas (FNZ/FC/FV), r14 contexto, r13 SR, r12 R0; constantes de `mov #imm8` o de un pool de literales
(`mov.l @(disp,pc)`, se vacía cada 0x200 bytes en `emith_pool_check`); saltos lejanos siempre de 12 bytes
(`mov.l lit,r1 / jmp @r1 / nop / lit`), y los condicionales se invierten sobre uno; los bloques `EMITH_JMP_*`
reservan 3 instrucciones (`bt`/`bf` corto, o `bf +1 / bra / nop`). Cachés: `arch_icache_sync_range`. El HUD de
carrera sigue en el intérprete (necesita su gancho de accesos, también en la variante DRC de `sh2pico.c`).
En Flycast: **menús 12,3 -> 25 cuadros/s**, la carrera igual; los menús, la carrera y la demo se ven bien. Entre
pantallas de menú salen rayas horizontales unos cuadros: parece la transición del propio juego (sin comprobar
contra el intérprete cuadro a cuadro: el DRC no cuenta ciclos igual y los estados divergen). Imagen MD5
c086b6a2…, en la carpeta del usuario, sin subir (la .251 no respondía) **ni probar en placa**.

**Menús con el recompilador, segunda tanda (2026-12-01):**
- Las rayas horizontales entre pantallas de menú son del juego: salen igual con el intérprete (`VR_DRC=0`).
- En los menús PicoDrive solo pinta cuando el 32X cambia de imagen (su bit FS) o cada 3 cuadros (`menu_fs`).
- Sin imagen nueva (menús y carrera) no se manda escena al PowerVR ni se espera por él; el ritmo lo da el contador
  de vblanks (como mucho un cuadro por vblank de media, recuperando hasta 4 de retraso: `pace_*` en `main.c`).
- La espera del PWM con el recompilador: no hay `ppc`, así que basta con que el maestro lea la cola llena.
Flycast: menús **33,7 cuadros/s** de trabajo (contador ~30; títulos 60), casi todo emulación (`vr_live.m_core`;
pinta 2 de cada 5 cuadros); carrera 15,6 ms por cuadro (vídeo 0,5, antes 1,0). El perfilador por vblank ya no
vale para los menús (cae en la espera del ritmo): descartar las muestras de `main`. `vr_live` en `0x8c105ee0`.
Imagen MD5 8b528001…, en la carpeta del usuario, sin subir ni probar en placa.

**Tercera tanda (2026-12-01):** perfilador con su propio reloj (TMU1 a 997 Hz) en las compilaciones con
`VR_PROF_MENUS`/`VR_PROF_ALL`/`VR_PROF_TMU`: el de vblank engaña (cae en lo que pasa al final del cuadro).
`VR_PROF_CPUS` apunta además el PC del 68000 y el del Z80 (`cpuprof.py`, en el scratchpad). Lo medido en Flycast:
- Menús (29,5 ms): código recompilado 30 % (casi la mitad, los ayudantes de acceso a memoria), capa del 32X 9 %,
  FM 10 %, Mega Drive ~12 %, Z80 5 %, manejadores de memoria del SH-2 ~10 %.
- Carrera (13,2 ms de núcleo): sonido ~22 % (FM 11,6, Z80 8,1, PSG 2,1), cielo ~17 %, 68000 ~10 %, HLE ~12 %.
  El Z80 no espera: es el reproductor de muestras del motor (decodifica y escribe cada muestra al DAC del YM2612,
  con esperas `ld b,4 / djnz`), trabajo de verdad. El 68000 no tiene ningún bucle caliente (lo más, 1 %).
Recortes: en `emit_sh4.c`, el acarreo de los ayudantes de memoria con `shll` (T) en vez de 7 instrucciones, y
`tst_r_imm` diferido (`mov #imm / tst` en EQ/NE); en carrera, PicoDrive no pinta las filas de la Mega Drive que tapa
entera una franja opaca del HUD (`hud_row_opaque`, `md_scan_begin`). Ganancia pequeña (menús 29,7 -> 29,5 ms,
carrera 13,46 -> 13,23). Lo que queda grande: el cielo con el PowerVR (mosaico del plano B), el 68000 en
ensamblador, o simplificar el sonido. Imagen MD5 e9c986aa…, en la carpeta del usuario, sin subir ni probar en placa.

**El cielo con el PowerVR (2026-12-02):** en carrera el VDP está fijo: scroll de pantalla entera (reg 11 = 0),
plano B de 128x32 celdas en C000 (reg 4 = 6, reg 16 = 3), hscroll en EC00 (reg 13 = 3B), H40 sin sombra/brillo
(reg 12 = 81), color de fondo 0. Ahora PicoDrive no pinta nada en carrera: el plano B está en una textura RGB565 de
1024x256 que `sky_update` rehace por celdas (entrada de la tabla, tile usado o línea de paleta cambiados; solo se
comparan los tiles que usa la tabla) y `sky_rows` lo dibuja con un rectángulo (UV repetida, scroll de la imagen).
Se captura al final del cuadro anterior al de la imagen (el juego cambia scroll y paleta en el vblank, al final del
cuadro emulado). Colores como `PicoDrawUpdateHighPal` (RGB565 con el escalón no lineal). Si el VDP sale de ese modo,
pinta PicoDrive (`sky_ready = 0`). Comprobado con `VR_CFLAGS=-DVR_SKY_CHECK` (PicoDrive sigue pintando y se compara
cada imagen): **0 píxeles distintos de 86 millones** en una carrera. Flycast: carrera 15,4 -> **13,1 ms** por cuadro
(núcleo 13,2 -> 10,8; el contador marca 59-60).
**Error de la tanda anterior, corregido:** el salto de las filas bajo las franjas del HUD (`PicoScanBegin`) movía la
imagen: PicoDrive no avanza su búfer en las líneas saltadas, así que todo subía 16 filas (cielo 16 filas más alto en la
imagen e9c986aa). Quitado. Imagen MD5 897ee8a4…, **subida a la .251** (comprobado el MD5).
`vr_live` en `0x8c107ee0`.
**En placa (2026-12-02, contador de la imagen 897ee8a4, visto por el usuario):** carrera **60** cuadros/s, bajando a
48-50 al pasar los puntos de control; menús: selección de modo 28-30, de circuito 22-24, de coche 22-24, resultados al
acabar (sin 3D) 23-25. Lanzar desde la Pi sin la web: `setsid nohup python3 /sbin/piforce/wipiloader.py
dc-vr32x_dc2naomict.bin.gz 10.0.0.4 relayoff hackon crazy-taxi generic-driving-no-ffb-support &` (deja en marcha el
`dc2naomi_vmu.py watch` del juego anterior si lo había: matarlo).
**Prueba sin sonido (2026-12-02):** `VR_CFLAGS="-DVR_FPS -DVR_NOSOUND"` quita FM, PSG y PWM (el Z80 sigue). Flycast:
núcleo de carrera 10,8 -> 8,3 ms. Imagen MD5 edaeda77… subida a la .251 **con el nombre de la normal** (hay que
volver a subir la 897ee8a4 después). **En placa sin sonido FM** (se siguen oyendo el DAC: tambores, platillos, voces,
motor, derrapes): logo 60, demo 48-60 (baja con otros coches o escenario complejo), selección de modo 32-35, coche
25-26, circuito 24-27, salida de boxes 60, puntos de control 59 y vuelve a 60, resultados 26-28. Así que el bajón de
los puntos de control es la música FM; los menús ganan poco (el resto es SH-2/32X). La música del juego está en la
carpeta del usuario como VGM (29 pistas, 10,6 min; 5 con bucle): idea de pistas pregrabadas en el AICA.
**Quién toca la música (2026-12-02, `VR_CFLAGS=-DVR_Z80LOG`, anillo `vr_zlog` de escrituras del 68000 en la RAM del
Z80 y en el YM2612):** el driver de música va **en el 68000** (código en la ROM ~0x030D00, mapeada en 0x8B0Dxx;
escribe el YM2612 directamente, 12-24 escrituras por cuadro). El Z80 solo toca el DAC: tras subir su driver (cuadro
14) el 68000 solo le manda efectos por `0FFE` (01, 02, 1D… motor/derrapes/voces) y `0FFD`.
**Música pregrabada (2026-12-02):** el driver del 68000 es un SMPS: RAM en `$FF8500`, cola de órdenes `$FF850A-D`,
orden en curso `$9(a6)`, pausa `$7(a6)`; canciones $81-$9E (tabla en la ROM `$32AB8`), efectos FM $A0-$D2, $D8-$EF
efectos del DAC al Z80 (`0FFE` = orden - $D7), $F0 fundido corto (5 pasos cada 2 cuadros) y parar todo, $F1/$F2
parar efectos, el resto de $Fx y < $80 parar todo. **Parche** (`music_patch_rom` en `port/main.c`, solo si hay
`MUSIC.BIN` y la ROM cuadra): en ROM 0x30574 un `jsr` a 0x7F000 (hueco de $FF) que escribe la orden en `$A0FFFE`
(gancho `vrde_music_hook` en `pico/memory.c`) y cambia las canciones por $80: el FM solo hace los efectos (y sin
canales sonando apenas cuesta: el YM2612 de PicoDrive salta los canales callados). **Tabla canción -> pista:**
`VR_CFLAGS=-DVR_MUSIC_SCAN` pide cada canción cada 300 cuadros y guarda sus primeras escrituras FM (`vr_mscan`);
comparadas con los VGM (Jaccard de registros de instrumento y luego inclusión) salen todas claras salvo $9D (sus
instrumentos están en el final de "Demonstration": le doy ese trozo, sin oírlo en el juego). $9B = "Demonstration"
entera (la demo la pide; `vr_mus_log` = órdenes recibidas). `tools/music/`: `vgm2raw.c` (VGM -> PCM 22050 Hz con el
YM2612/SN76489 de PicoDrive y su mezcla, DAC incluido: los tambores de la música van en el DAC), `adpcm.c` (IMA ADPCM,
un byte por cuadro estéreo, estado del decodificador en el bucle), `build_music.py` (tabla y `MUSIC.BIN`, 14 MB).
`MUSIC=pack.zip` en `build_vr.sh` lo mete en el disco. En la NAOMI: hilo de sonido lee por delante 4 KB del disco
(NetDIMM) a un anillo de 32 KB, decodifica y suma a la salida de PicoDrive; pausa del driver = música parada. Flycast:
núcleo de carrera 10,8 -> **7,1 ms**. Imagen MD5 021c67b5… (11,4 MB) en la .251 con el nombre normal. **Probada en
placa (2026-12-02):** el usuario: "funciona estupendamente", la da por versión 1.0. Música: la del pack de 32X (no
la de Model 1, que es otro chip, YMW258, y otras pistas).
**Mandos (2026-12-02, esquema del usuario: mando de Mega Drive de 3 botones):** perfil `vr32x` de dc2naomi con
`"pads": "wheelud"`: volante = izquierda/derecha (analógico; cruceta en los topes), palanca = arriba/abajo (marchas),
acelerador = B, freno = A (analógicos en carrera por `analog.c`; también como botones por encima de 64 para los
menús), START = START (al soltar), START con el acelerador pisado = C (vista). El mapa manda START+acelerador como Y
y no manda los pedales con START pulsado: `pad_read` convierte Y en C y sigue con el último valor de los pedales.
Imagen MD5 41aec0a5…. **En placa (usuario):** START+acelerador no cambiaba la vista. Causa: con el pad de 6
botones que emula PicoDrive el juego pone `$C314 = 1` (bit 0 de `$C818`, ROM 0x4B06) y elige la vista directa por
botón lógico (ROM 0xB7A4): X = vista 0, **C = 1** (la de salida: no cambiaba nada), Y = 2, Z = 3; solo con un pad de 3
botones C las pasa en ciclo (0xB802). Botones lógicos: tabla física -> lógica en `$FE82` (de Opciones; por defecto
B = gas 4, A = freno 6, abajo/arriba = marchas 1/0, C = 10, X = 5, Y = 9, Z = 8), mantenidos/pulsados en
`$C970`/`$C972`, vista en `$C048`. Ahora `pad_read` hace el ciclo: cada START+acelerador lee `$C048` y pulsa el botón
de la vista siguiente. Comprobado en Flycast con `VR_CFLAGS="-DVR_AUTOPAD -DVR_AUTOVIEW"` (`vr_viewlog`: C llega como
lógico $400 y deja la vista 1; Y la pasa a 2). Ojo: con el piloto automático Flycast solo llega al cuadro ~3700 en
100 s. **Menús:** acelerador = A (entrar), freno = B (volver), a petición del usuario; en carrera (`vrde_sh2_off`)
acelerador = B, freno = A. Imagen MD5 6abfd29f… en la .251 y lanzada; **sin probar en placa**.

**Partículas en las vistas altas (2026-12-02):** el usuario: chispas y hierba bien en la vista trasera, "como
rayas" en la inclinada y la aérea. Causa probable: el relleno de los SH-2 (vrde `src/sh2raster.c`) incluye los dos
extremos de cada línea y una línea de más (cubre ~medio píxel más por cada lado); el PowerVR solo lo cubierto, y de
lejos las partículas miden 1-4 píxeles (las planas, área 0, desaparecían). `hle_polygons` engorda ahora 0,5 píxeles de
consola los polígonos de hasta 12×12 (`expand_small`, como `expand_polygon` de vrde; los planos, como rectángulo de
1 píxel de grueso) y manda cada polígono como tira en zigzag (hasta 8 vértices). En Flycast, cuadro congelado con
`VR_CFLAGS="-DVR_AUTOPAD -DVR_AUTOVIEW -DVR_FREEZE=2035"` (vista aérea, entrando en la hierba; `-DVR_NOEXPAND` para
el antes): la hierba sale entera detrás del coche en vez de restos sueltos; lo grande no cambia. Imagen MD5
51658bf2…. **En placa:** vista inclinada perfecta; en la aérea, demasiado gordo (el fuego del escape, todo junto).
Ahora engorda 1/8 del lado mayor, entre 1/8 y 1/2 píxel (`SMALL_EXPAND`; los planos, al menos 0,6 de grueso).
Imagen MD5 c5a9214c…. **Probado en placa: bien** (el usuario: "déjalo así").

**Sin franjas negras (2026-12-02, a petición del usuario):** como vrde en panorámico (`fills_borders`). Con la vista
completa (16-207: carrera y demo), en `hud_compose` el color 1 de las franjas (el negro) es transparente y
`video_frame` no tapa las líneas 0-15 y 208-223: se ven los polígonos que ya pintaba el PowerVR (los que cruzan el
borde), y debajo el plano B; arriba el plano B es negro, así que sus filas 16-63 se estiran a 0-63 (`SKY_STRETCH`,
`md_rows_from`). Si la vista no está completa (transiciones, la demo al cerrarse), franjas negras con `black_rows`.
`-DVR_KEEP_BORDERS` deja las del original. Comprobado en Flycast con `VR_FREEZE` 1850 (trasera, junto al box) y 2035
(aérea): sin huecos. Imagen MD5 6c53ed4b…. **Probado en placa: "genial, sin cortes arriba ni abajo".**

**HUD pegado a los bordes y cámara más cerca (2026-12-02, a petición del usuario):** sin franjas, lo de arriba
(POSITION, TIME, LAP TIME, cuentarrevoluciones) sube 16 líneas y lo de abajo (SPEED, nombre del circuito) baja 16; el
mapa no se mueve. Cada gráfico entero: `vrde_hud_mask` guarda ahora la entrada de la lista del HUD + 1 que escribió
cada byte (`vrde_hud_item` en pico/32x/32x.c, 0x80 la ventana de la demo); `hud_compose_moved` saca la caja de cada uno
y `hud_item_shift` decide (arriba si acaba en la fila 135 o antes y empieza en la 50 o antes o acaba antes de la
columna 96; abajo si empieza en la 170 o después). Medido en Flycast: textos filas 24-45, cuentarrevoluciones 57-129
columnas 11-85, abajo 178-200, marca del mapa ~105-118 columnas 250-266. La aguja (polígonos del HUD del HLE con
`hud_anchor` < 0) sube en `hle_polygons`. Cámara: `hle_camera_scale` (parche en hle.c, `camera_position`) escala el
desplazamiento de la cámara respecto al coche; 240/256 (`VR_CAMERA_SCALE`), no con la cámara dentro del coche ni con la
fija (flag 2). Ojo: `wsl_build.sh` rehace `~/vr-build/vrde` desde `port/vrde-naomi.patch`: regenerar el parche antes
de compilar. Comprobado en Flycast (`VR_FREEZE` 1745 y 1850). **Probado en placa (2026-12-02):** el usuario: "todo
funciona perfecto".

**Probado y descartado:** no pintar el cielo en las filas que tapa el 3D. Debajo del horizonte el suelo gris es la
propia capa de Mega Drive, no polígonos: solo ~50 de 192 filas quedaban tapadas, y calcularlo costaba más (además,
`fminf`/`fmaxf`/`ceilf` son llamadas a la biblioteca en este compilador, con `fpclassify`: no usarlas en bucles).

**Pendiente, por orden:** (1) **rendimiento en placa** (ideas por lo medido: el cielo solo en las líneas que se
ven o a menos resolución, FM a menos muestras, por qué el Z80 sigue en 9,6 %, menos subidas de textura); (2) **rendimiento**: lo grande es PicoDrive (68000 FAME en C, Z80, FM, VDP,
~11 ms en Flycast); idea: el FAME en ensamblador del SH-4 de Gens4All (API distinta: trabajo largo); (3) los menús
(8-17 cuadros/s, la selección de circuito la peor); (4) mandos: el mapa `wheel` vale para probar, quizá uno propio
(cámara con X/Y/Z); sonido sin escuchar; (5) la licencia de PokaMilkTea si se publica la imagen.

Antes de esto: **experimento en PC** (docs/experimento-sh2off.md, `experiments/sh2off/`): la carrera va con los SH-2
parados y las imágenes del HLE salen idénticas.

Antes: **cancelado (2026-11-26)** al ver que la idea de ejecutar el código SH-2 tal cual no vale (el SH-4 de la NAOMI
es little-endian y el SH-2 big-endian) y que hacía falta un recompilador SH-2 → C (docs/diseno.md, al final). El POC de
Dreamcast publicado en Dreamcast-Talk (2026-11-26, 20 fps) es un programa de KallistiOS cerrado con un recompilador y
la ROM dentro; no hay código publicado.

Lo que sí está hecho: cabecera y análisis de la ROM (`tools/scan_rom.py`); arranque del maestro desensamblado:
`0x06000280` salta por el vector 0 de su VBR; inicializa, escribe `M_OK` en COMM0 y espera en `0x06000452` a que el
68000 ponga COMM0 distinto de 0; luego ejecuta órdenes de la tabla `0x06000780` indexada por el byte COMM0+1.
Esclavo: PC por su vector `0x06000544`, pila `0x06010000`; maestro pila `0x0600FF80`.

## Entorno

- Compilación en WSL (Ubuntu 22.04), sh-elf GCC 15 en `/opt/toolchains/dc/sh-elf`. `build_vr.sh` compila su propia
  KallistiOS en `$WORK/kos-vr` (por defecto `~/vr-build`). Desde la copia de Windows (saltos CRLF) hay que compilar una
  copia LF: lo que hizo esta sesión fue copiar el repo a `~/vr32x-src` con `sed 's/
$//'` y un clon de dc2naomi en
  `~/vr-build/d2n` (`D2N=...`, `KOS_PATCH=~/fzerox-naomi/kos/kos-9926b70a-naomi_host.patch`).
- Flycast: como `dc2naomi/tools/flycast/run1.sh` con `FCBIN=/root/flycast/build/flycast FC_SYSM_RAM=1 FC_PEDALS=1
  DUMP=1`; `vr_live` y `vr_pcprof` se leen del volcado `/tmp/ram.bin` (dirección con `sh-elf-nm vr.elf`).
- Desensamblar el código SH-2: `sh-elf-objdump -D -b binary -m sh2 --endian=big --adjust-vma=0x06000000`.
- Imagen NAOMI: `dc2naomi/build.sh` con el perfil `gens4all_dbg` (registro de la KallistiOS en pantalla) mientras no
  haya perfil propio.
- Flycast sin pantalla: `~/fcrun.sh` / `~/fcmed/run1.sh` en WSL.
- ROM del usuario: `C:\Users\Usuario\Documents\dc2naomi\virtuaracing` (no se sube nunca).

## Datos de la ROM (USA)

Ver `tools/scan_rom.py` y docs/diseno.md: código SH-2 en ROM `0x20000` (48 KB) -> SDRAM `0x06000000`; maestro PC
`0x06000280` VBR `0x06000000`; esclavo PC `0x06000288` VBR `0x06000140`.

## Siguientes pasos

**Modo espejo siempre disponible (2026-12-03):** el juego lo desbloquea al ganar los 5 circuitos (indicador $FFFDA8,
que no se guarda). `mirror_patch_rom` (main.c) aplica al cargar el código Game Genie RE0T-C6TG de la ROM de EE. UU.
($012D06 = NOP en el `beq` tras `tst.b ($FDA8).w`): a la derecha de Options sale "Virtua Racing" al revés. Comprobado
en Flycast (`VR_CFLAGS="-DVR_AUTOPAD -DVR_AUTOMIRROR"`: la sexta opción y una carrera en espejo bien dibujada).
En placa (79bc715f…) los circuitos salían bien invertidos pero el volante iba al revés: en espejo el juego cambia
izquierda por derecha en la cruceta (bit 7 de $FFFDA8, `read_direction` de analog.c), pero el volante analógico de
vrde escribe el objetivo de dirección directamente y no pasaba por ahí. `pad_read` invierte ahora el stick cuando
ese bit está puesto (la repetición guarda el valor ya invertido, así que cuadra). Imagen MD5 55b3096e… en la .251,
**probado en placa** (2026-12-03): circuito invertido y volante correcto.

**Fallo conocido, sin arreglar: el título.** Al pulsar START en la demo, la ventana azul del título se cierra sobre
el 3D pero se queda abierta una franja en medio con la última imagen de la demo. Pasa igual con `-DVR_KEEP_BORDERS`:
no viene de quitar las franjas. Con los SH-2 parados la Mega Drive solo se pinta al llegar imagen 3D nueva
(`PicoIn.skipFrame = !md_render_next`) y el 3D se dibuja encima de la Mega Drive en toda la ventana de la demo; al
cerrarse, el juego deja de mandar 3D. Probado y descartado: repintar la Mega Drive sin 3D tras 6 cuadros (con y sin
plano A y sprites) deja solo el cielo del plano B, también entre demos. Falta saber qué hay en el 32X en ese momento
(con los SH-2 en marcha, qué escribe el maestro en el framebuffer al cerrar la ventana).

**Versión 1.1 (2026-12-02, etiqueta v1.1):** sin franjas negras, letreros pegados a los bordes, cámara un 6 % más
cerca y sin contador de cuadros (release sin `-DVR_FPS`; imagen MD5 8b002e70… en la .251). Probada en placa.

**Versión 1.0 (2026-12-02, decisión del usuario):** se deja así. Probado en placa: carrera a 60, música, mandos,
vistas y partículas. Pendiente si se retoma: la demo baja a 50-57 con muchos coches o escenario complejo (al jugar,
lo mismo en esas situaciones, p. ej. la salida). Idea: el HLE monta la escena (~7 ms en Flycast) siempre en el mismo
de cada 3 cuadros; repartir ese trabajo entre los tres quitaría el pico. Medir antes en placa (`r_*` de `vr_live`).

Con el camino nuevo (HLE): ver "Lo que falta" en docs/experimento-sh2off.md. Los pasos de abajo son del camino del
recompilador, aparcado.


1. Recompilador: descubrir el código desde entradas, vectores y tablas de órdenes; emitir C con macros de memoria.
2. Intérprete SH-2 de respaldo para lo no traducido.
3. Medir en la placa el C recompilado de una función caliente (transformación, relleno de líneas) frente a lo que
   pide el juego, antes de construir el resto.
4. 68000 de Gens4All y registros del 32X.
