# Diseño: Virtua Racing Deluxe (32X) en la NAOMI 2

> **Corrección importante (2026-11-26, mismo día):** el plan de abajo de "ejecutar el código SH-2 tal cual en el
> SH-4" **no funciona**: el SH-4 de la NAOMI (como el de la Dreamcast) arranca en **little-endian**, fijado por una
> patilla en el reinicio, y el SH-2 del 32X es **big-endian**. El mismo código máquina leído por el SH-4 sale con los
> bytes de cada instrucción cruzados, y cada `mov.w`/`mov.l` de datos lee los bytes al revés. No hay forma de
> cambiar el orden de bytes por página en el SH-4. Ver "Camino corregido: recompilación estática" al final. Lo demás
> (mapa de memoria, registros del 32X, 68000 de Gens4All, pantalla, sonido, volante) sigue valiendo.

Escrito el 2026-11-26, antes de tener nada funcionando. Lo marcado **(medido)** sale de `tools/scan_rom.py` sobre la
ROM USA; lo demás es plan.

## La idea

El 32X tiene un 68000 (lógica del juego, física, mandos, sonido) y dos SH-2 a 23 MHz (todo el 3D, que pintan por
software en un framebuffer). El SH-4 de la NAOMI ejecuta casi todas las instrucciones del SH-2 tal cual, así que:

- **Los SH-2 no se emulan**: su código, el de la ROM del usuario, corre **nativo en el SH-4** (200 MHz).
- **El 68000, el Z80, el YM2612 y el PSG** se emulan con los núcleos de Gens4All (FAME en ensamblador SH-4, RAZE),
  que ya funcionan en la placa con sonido (repositorio `gens4all-naomi`).
- Lo que falta se escribe aquí: los registros del 32X vistos desde el 68000 y desde los SH-2, el VDP del 32X, el
  sonido PWM y la presentación por el PowerVR.

Emular los dos SH-2 no es viable (el SH-2 de Gens4All es el ensamblador x86 de Gens y nunca se compiló para
Dreamcast; un intérprete en C no llegaría a 2 x 23 MHz en un SH-4 de 200 MHz con el 68000 al lado).

## Cabecera y código SH-2 (medido)

- Código SH-2: ROM `0x20000`, 48 KB, que el arranque del 32X copia a la SDRAM `0x06000000`. Parte se ejecuta
  directamente desde la ROM (`0x022xxxxx`).
- Maestro: PC `0x06000280`, VBR `0x06000000`. Esclavo: PC `0x06000288`, VBR `0x06000140`.

## Mapa de memoria: la MMU del SH-4

El código SH-2 usa direcciones fijas del 32X, sobre todo en *literal pools*. En vez de reescribirlas, la MMU del SH-4
(TLB por software de la KallistiOS: `mmu_init`, `mmu_page_map`, páginas de 4 KB) hace que esas mismas direcciones
virtuales apunten a RAM de la NAOMI:

| SH-2 | Qué es | En el SH-4 |
|---|---|---|
| `0x02000000-0x023FFFFF` y `0x22...` | ROM (con y sin caché) | copia de la ROM en RAM (3 MB) |
| `0x06000000-0x0603FFFF` y `0x26...` | SDRAM 256 KB | bloque de RAM |
| `0x04000000-0x0401FFFF` y `0x24...` | framebuffer visible desde el SH-2 | buffer en RAM (dos, según FS) |
| `0x04020000-...` y `0x24020000-...` | framebuffer en modo *overwrite* (no escribe ceros) | página trampa |
| `0xC0000000-0xC0000FFF` | RAM interna del SH-2 (4 KB; código del *pipeline* 1) | bloque de RAM (P3 también pasa por la MMU) |
| `0x20004000-0x200043FF` | registros del 32X: COMM, PWM, VDP, paleta | página trampa |
| `0xFFFFFE00-...` | periféricos internos del SH-2 (DIVU, DMAC, FRT, caché) | literales parcheados a una página trampa |

Los dos alias (con y sin caché) van a la misma memoria física. La caché de operandos del SH-4 se indexa con bits que
los dos alias comparten, así que no hay incoherencia.

**Páginas trampa**: sin entrada en la tabla de la MMU. Cada acceso provoca un fallo de TLB; el manejador lee la
instrucción en `SPC`, la emula (lectura/escritura de 8/16/32 bits con su efecto: COMM, relleno del VDP, paleta,
división, DMA...) y continúa en la siguiente. Si la instrucción estaba en el hueco de un salto (SPC apunta al salto),
se emula también el salto.

## Instrucciones que no son iguales (medido, cotas superiores)

En los 48 KB hay datos mezclados con el código, así que algunos aciertos son falsos:

| Instrucción | Aciertos | Plan |
|---|---|---|
| `ldc Rm,SR` | 2 (`0600045E`, `06000590`) | `trapa`: en el SH-4 cambiaría MD/RB/BL; solo se guarda la máscara IMASK |
| `stc SR,Rn` | 30 (casi todos datos) | revisar a mano los verdaderos; `trapa` que devuelva el SR del SH-2 |
| `rte` | 3 (`060006C6`, `06000736`, `06000CBA`) | `trapa`: el `rte` del SH-2 saca PC y SR de la pila |
| `stc VBR,Rn` | 6 | revisar; probablemente datos |
| `trapa` | 72 | datos casi seguro (en el código no hay excepciones de software) |
| `sleep`, `tas.b`, `ldc VBR` | 0 | — |

Los parches se aplican al cargar la ROM (tabla en el programa), nunca a la ROM del usuario.

## Literales a zonas del 32X (medido)

- Registros del sistema (`0x20004xxx`): 67. COMM `0x20..0x2F`, FIFO de DREQ `0x12`, PWM `0x30`, VDP `0x100`,
  paleta `0x200`.
- Periféricos del SH-2: 13. DIVU `FFFFFF00/04/14` (división, la usa el 3D), DMAC `FFFFFF80` (canal 0, con DREQ desde
  el 68000), FRT `FFFFFE10`, `FFFFFE00`.
- RAM interna (`0xC0...`): 126, sobre todo el *pipeline* 1 del esclavo, que copia ahí su código y lo ejecuta.
- Framebuffer *overwrite*: 2.

## Los tres procesadores en uno

- El 68000 corre en el hilo principal, por trozos de líneas como en Gens4All (`Do_Genesis_Frame`).
- Maestro y esclavo son dos hilos de la KallistiOS con su propia pila y sus registros iniciales de la cabecera.
- Los SH-2 se pasan el tiempo esperando a que cambie un registro COMM. Como esos registros están en una página
  trampa, el manejador ve cada lectura: si el mismo hilo lee el mismo valor varias veces seguidas, está esperando y
  se le cede el procesador (el 68000 o el otro SH-2). Así no hace falta encontrar los bucles de espera a mano.
- **Interrupciones** de los SH-2 (CMD desde el 68000, VBlank, PWM): se entregan en esas mismas trampas, si el nivel
  supera la máscara guardada: se apilan PC y SR como haría el SH-2 y se salta al vector de su VBR. El `rte` parcheado
  hace lo contrario.
- **Caché de instrucciones**: el esclavo copia código a la RAM interna. Se invalida la caché de instrucciones de esa
  zona al ceder el procesador (4 KB, barato).

## Pantalla y sonido

- Framebuffer del 32X: modo de 8 bits con paleta y tabla de líneas, 320x224. Cada fotograma se convierte a textura
  del PowerVR (a 16 bits con la paleta) y se dibuja encima o debajo de los planos de Mega Drive que pinta Gens4All,
  según la prioridad del 32X.
- Sonido: YM2612 y PSG de Gens4All; PWM nuevo (dos canales, ciclo y muestras en `0x20004030-0x3F`), mezclado en el
  mismo flujo.

## Volante

El juego de 32X solo lee la cruceta. La dirección se lee en `steering_input_processing` (`$0094F4` del 68000, según
el desensamblado de `sega-vr-disasm`). Tercera etapa: parche para que tome el volante en analógico.

## Riesgos

1. **MMU en Flycast**: Flycast la emula (la usan los juegos de WinCE), pero no está claro que en modo NAOMI. Es lo
   primero que se prueba (`poc/`).
2. **Coste de las trampas**: cada acceso a COMM o a periféricos cuesta una excepción (cientos de ciclos). Si algún
   bucle caliente (división en el rasterizador) lo nota, se parchea a una llamada directa.
3. **Sincronización**: el original depende de tiempos reales entre CPUs; con hilos cooperativos puede bloquearse en
   sitios que hay que ir encontrando.

## Etapas

1. Arranque en Flycast: SH-2 nativos + 68000 de Gens4All hasta la primera imagen.
   - 1a. `poc/`: el maestro y el esclavo corren nativos con la MMU y llegan a su bucle de espera de COMM.
   - 1b. 68000 + registros del 32X desde el 68000.
   - 1c. VDP del 32X y presentación.
2. Sonido PWM y fotogramas por segundo medidos en la placa.
3. Volante analógico, imagen de la NetDIMM y perfil del mueble.

## Referencias

- `matiaszanolli/sega-vr-disasm` (MIT): desensamblado y documentación del juego. Ojo, su documentación tiene
  errores (p. ej. toma `400E`, `ldc R0,SR`, por `ldc R0,VBR`).
- `gens4all-naomi`: Gens4All 4.3 en la NAOMI; `gens4all/src/mem/mem_m68k_32x.inc` y `sega32x.c` (Gens, x86) como
  referencia del 32X desde el 68000.
- Manuales del 32X en `sega-vr-disasm/docs/32x-hardware-manual*.md`.

## Camino corregido: recompilación estática SH-2 → C

Como con el Daytona (i960 → C), el código de los SH-2 se convierte en C con una herramienta propia y el GCC de la
Dreamcast lo compila para el SH-4.

- **Memoria con su orden de bytes resuelto en un solo sitio**: macros de lectura/escritura. Dos opciones a medir:
  guardar todo en palabras de 32 bits ya invertidas (`read32(a)` directo, `read16(a ^ 2)`, `read8(a ^ 3)`: lo más
  barato), o dejarlo big-endian e invertir en cada acceso (`swap.b`/`swap.w`, tres instrucciones). Los accesos
  del 68000 a ROM, framebuffer y COMM pasan por funciones propias, así que pueden convertir el formato.
- **Encontrar el código**: desde las entradas de la cabecera, los vectores (VBR `0x06000000` y `0x06000140`) y las
  tablas de órdenes (p. ej. `0x06000780`, indexada por COMM0), siguiendo saltos. Las listas de funciones de
  `sega-vr-disasm` ayudan a comprobar que no falta nada.
- **Saltos indirectos** (`jmp`/`jsr @Rn`, `braf`): tabla de dirección SH-2 → función C. Lo que no esté traducido cae
  en un **intérprete SH-2** lento que avisa de la dirección, para añadirla.
- **Código copiado en marcha**: el esclavo copia parte de su código a la RAM interna (`0xC0000000`). Se traduce el
  bloque de origen y se asocia a su dirección de ejecución.
- **Registros del 32X y periféricos del SH-2**: con las macros de memoria ya no hace falta MMU: cada acceso fuera de la
  RAM normal llama a una función (COMM, VDP, DIVU, DMAC...). Las esperas sobre COMM ceden el procesador ahí.
- **Coste**: el C recompilado suele ser varias veces más lento que el código original instrucción a instrucción. El
  SH-4 tiene unas 8 veces el reloj de un SH-2 y el esclavo va al 73 % a 20 fps: hay margen, pero ya no es "sobrado".
  Hay que medirlo pronto (la división, `mac.l` y el relleno de líneas son lo caliente).

Es un proyecto bastante más grande que el planteado al principio: un recompilador SH-2 (unas 140 instrucciones, con
huecos de retardo) y un intérprete de respaldo, antes de ver la primera imagen.
