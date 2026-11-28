# Experimento: la carrera sin los SH-2 (2026-11-28, en PC)

## La pregunta

[PokaMilkTea/VirtuaRacingDeluxeEnhanced](https://github.com/PokaMilkTea/VirtuaRacingDeluxeEnhanced) ejecuta el juego
de 32X en PicoDrive y rehace en C (`src/hle.c`) el 3D de la carrera, que en el 32X pintan los dos SH-2 por software,
con la misma aritmética (comprobado píxel a píxel). Lo dibuja con la GPU. En la NAOMI 2 eso lo haría el PowerVR, y
emular dos SH-2 a 23 MHz en un SH-4 a 200 MHz no cabe. Pero en PC el HLE **no sustituye a los SH-2: corre a la vez**
(sigue sus registros COMM, el cambio de framebuffer, el HUD que copia el maestro...). ¿Puede ir la carrera sin ellos?

## Lo que hacen los SH-2 en carrera (medido con `vrdetrace -c -a`)

Cada tick (3 cuadros, 20 por segundo):

1. 68000: COMM1 bajo = 0; COMM0 bajo = 2 (orden de carrera; la demo del título es la 5); COMM0 alto = 1 ("adelante").
2. Maestro: COMM1 bajo = 2 (recibido). 68000: COMM1 bajo = 0.
3. El 68000 manda la escena por DREQ: 1280 palabras (2560 bytes) a la SDRAM `0600C000`.
4. Maestro y esclavo trabajan (se coordinan por COMM2). El maestro ordena en su sitio la lista de tramos de pista de
   la escena.
5. Maestro: COMM0 alto = 0, COMM1 bajo = 1 (imagen terminada), y cambia de framebuffer (bit FS).

En carrera los SH-2 solo tocan, de los registros del 32X, COMM, el relleno automático del VDP (`0x104-0x10A`, borrar
el framebuffer), la longitud de DREQ y el control. **No tocan el PWM**: el sonido de carrera no depende de ellos. El
68000 no puede leer la SDRAM, así que lo único que le llega de los SH-2 son los valores de COMM.

## El experimento (`experiments/sh2off/`)

`sh2off.patch` sobre el commit `99b5ff9` de PokaMilkTea:

- `pico/32x/32x.c`: `run_sh2` no ejecuta nada mientras `vrde_sh2_off` (solo avanza el contador de ciclos).
- `pico/32x/memory.c`: un **maestro falso**. Cuando el 68000 escribe COMM0 alto = 1 con la orden 2, para los SH-2 y
  contesta COMM1 = 2. La escena que el 68000 escribe en el FIFO de DREQ se copia directamente a la SDRAM `0600C000`
  (y avisa al HLE). Al final del tercer cuadro tras recibirla escribe COMM0 alto = 0, COMM1 = 1 y cambia el
  framebuffer. Con cualquier otra orden, los SH-2 vuelven a ejecutarse.
- `src/vrdetrace.c`: opción `-o CUADRO` (el experimento, desde ese cuadro) y, con `-h`, cada imagen del HLE en
  `hle_all.bin` para comparar ejecuciones.

`bash experiments/sh2off/run.sh ROM.32x` lo clona, aplica, compila y juega dos veces la carrera de prueba del
propio proyecto (`tools/race_inputs.txt`, 9000 cuadros: título, selección de coche, carrera, GAME OVER y
resultados), normal y con `-o 1350`; `compare.py` compara.

## Resultado

| Qué | Normal | SH-2 parados en carrera |
|---|---|---|
| Imágenes del HLE en carrera | 2163, idénticas a lo que pintan los SH-2 | **las mismas 2163, idénticas** (una sale un cuadro antes o después) |
| Ritmo (puntero de ticks `$FFC8C0`) | 20 ticks/s | igual salvo 3 cuadros (un cuadro de desfase en un cambio de tick) |
| Estado del coche (`$FF9000-$FF90FF`) | — | 202 palabras sueltas distintas en 172 de 9000 cuadros: momentáneas, no se acumulan |
| Escena en SDRAM | — | 49 de 2560 bytes: la lista de tramos que el maestro ordena en su sitio (el HLE copia la escena antes y ordena por su cuenta) |
| Pantalla al final (resultados) | — | **idéntica**: al salir de la carrera los SH-2 vuelven y pintan lo mismo |
| Tiempo, 9000 cuadros | 24,3 s | 12,4 s |

**Conclusión: en carrera los SH-2 sobran.** El 68000 solo necesita las respuestas de COMM, y el HLE construye la
misma imagen con la escena recibida.

## Lo que falta para la NAOMI 2

1. **HUD**: posición, tiempo, vueltas, velocidad y GAME OVER los copia el maestro de la ROM al framebuffer después
   del 3D; sin SH-2 no aparecen (en las capturas el 32X se queda con la última imagen pintada). Hay que dibujarlos
   nosotros; `src/hud.c` ya sabe qué píxeles son. La aguja y el mapa ya son del HLE.
2. **Fuera de la carrera** (título, selección de coche con el coche en 3D, resultados) siguen los SH-2: intérprete de
   PicoDrive en el SH-4 (casi todo el tiempo esperan en COMM: hay que medir si llega) o más HLE. La demo del título
   (orden 5) puede ir como la carrera.
3. **El cielo y los planos** son de la capa de Mega Drive: PicoDrive los pinta por software (como Gens4All).
4. **El 68000** con FAME, que en la Dreamcast tiene versión en ensamblador SH-4 (Gens4All).
5. **Licencia**: lo propio de PokaMilkTea es "all rights reserved" con condiciones de uso no comercial como las de
   PicoDrive. Para el mueble del usuario vale; para publicar un port, pedirle permiso.
