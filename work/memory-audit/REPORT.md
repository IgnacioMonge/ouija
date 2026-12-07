# Auditoría de memoria e historial de OuijaZX

Fecha: 2026-12-07. Fuentes: `main` `80df7c9`. Solo lectura: no se ha modificado código de producción y no hay commit.

**Evidencia.** Un build desechable de `80df7c9` con el perfil LAN reproduce el TAP versionado byte a byte: 43.011 B, SHA256 `6c4162da18cf393e…`, residente 31.935 B, fin de BSS `$FD2A`, 46 B de margen. Las direcciones y los tamaños salen de ese mapa. Los T-states se midieron sobre ese binario con el arnés de `tools/test_chat_pages.py` y `tools/bench_render.py`. Ese simulador cuenta cero T-states dentro de la ROM del cartucho y cero latencia de XFS: las cifras son el coste del lado del cliente, y el de la ROM se suma aparte en §3.1. Los datos del cartucho proceden del desensamblado de la parte Z80 del firmware `1.4-5217bab9` (`C:\dev\SpectraNext\build\firmware\1.4-5217bab9\z80\flash.bin`, SHA256 `28b86356…`), con las rutinas clave comprobadas byte a byte. El recuento de páginas y los bancos de 128K se ejecutaron además en FuseX 0.8 con esa misma imagen Z80 (§3.1 y §4).

**Confianza.** `PROVEN`: código o artefacto actual. `LIKELY`: falta una comprobación acotada. `NEEDS BUILD`: estimación que solo confirma una compilación. `HW PENDING`: hace falta el cartucho real.

Ficheros de apoyo en esta carpeta: `spx-paging-128k.md` (desensamblado y análisis del firmware), `measure-history.py` (medidas de §5.2), `sixbit-prototype.asm` y `sixbit-prototype-test.py` (prototipo de §6.2), `fusex-probe.asm`, `fusex-probe.py` y `fusex-probe-48.json` / `fusex-probe-128.json` (prueba en FuseX y sus resultados).

## 0. Resumen

1. **El historial se guarda en bruto, y dos veces.** Cada fila de pantalla es un registro fijo de 64 B con 43 B útiles como máximo. Va al fichero XFS de sesión y a una página SRAM por chat.
2. **El cartucho entrega 20 páginas SRAM, no 25.** Comprobado en el firmware 1.4 y ejecutado en FuseX; falta contarlo en el cartucho real. El cliente pide 24 y las pruebas simulan 25. Hoy solo 12 chats consiguen página; los otros 4 leen de XFS con una ventana de 6 filas.
3. **El fichero XFS no persiste nada.** Se trunca al arrancar y nunca se confirma en flash. Cuesta 4 llamadas XFS por fila y 1.084 B de residente.
4. **Subir `HISTORY_ROWS` a 128 con el formato actual no cabe.** Serían 2 páginas por chat: 6 chats con las 12 páginas disponibles.
5. **128 filas caben en la página actual** con un registro de 32 B y texto en 6 bits. El panel ya pasa todo a mayúsculas al dibujar, así que la pantalla solo cambia en cinco símbolos.
6. **El margen de 46 B se puede multiplicar sin tocar comportamiento.** Bajo `$6000` hay 756 B de RAM muerta desde que `48dccd0` subió el origen, más los 256 B del búfer de impresora.
7. **128K: el cartucho no bloquea la paginación, pero no compensa usarla.** Deja `$7FFD = $10` (ROM 48, banco 0, sin bloqueo). En FuseX los bancos conmutan y conviven con la paginación del cartucho. Todo el ensamblador propio, los datos, el BSS y la pila del cliente viven en `$C000-$FFFF`, justo donde se conmutan los bancos.

Orden propuesto (§6): P0 búferes a la RAM muerta, P1 compactar las regiones fijas de 8 a 6 páginas, P2 fila de 32 B con 128 filas, P3 retirar XFS del historial. Margen final estimado: unos 1.300 B.

## 1. Hallazgos

### [MEDIUM] H-1 — El cartucho entrega 20 páginas; el cliente pide 24 y las pruebas simulan 25
- Tipo: ROBUSTNESS. Confianza: PROVEN (asignador y reservas de arranque en el firmware 1.4; recuento ejecutado en FuseX con esa ROM). HW PENDING en el cartucho real: FuseX no emula el RP2350.
- Ficheros: `src/memory.asm:19`, `src/memory_map.h:49-51`, `tools/cart_sram.py:11`, `tools/test_chat_pages.py:89` y `:130`.
- Qué: `RESERVEPAGE` recorre una tabla de 23 bytes en `$3FD4` y solo entrega las páginas `$C1-$D7`. Al arrancar, tres módulos de la ROM se quedan una cada uno: TNFS, el gestor de snapshots y el esxDOS nativo. Quedan 20 (`$C4-$D7`). El cliente necesita 8 obligatorias y pide hasta 16 de historial.
- Evidencia: `flash.bin` `$0D31`: `06 17 21 D4 3F 08 7E A7 28 05 2C 10 F9 37 C9 08 77 7D D6 D4 C6 C1 C9` (`ld b,$17 / ld hl,$3FD4 / … / sub $D4 / add a,$C1`). Reservas sin liberación en la página 03 `$2059`, la 09 `$2603` y la 0D `$2052`. `tools/cart_sram.py:11` modela `$C3-$DB`, 25 páginas, y `mirrors()` prueba 16 chats con página: un cartucho que no existe.
- Ejecución en FuseX (`fusex-probe-48.json`, `fusex-probe-128.json`): tras arrancar, la tabla `$3FD4` vale `03 09 0D` y veinte ceros. Pedir páginas hasta el acarreo entrega 20, de `$C4` a `$D7`, igual en 48K y en 128K.
- Impacto:
  - Los chats 13 a 16 de una sesión nunca tienen copia SRAM. Dependen del fichero XFS y de la ventana de 6 filas.
  - El texto de §31.6 del dossier («hasta una página opcional de 4 KiB por chat») solo se cumple para 12 chats.
  - Si se usan *streams* de BASIC antes de cargar, la ROM reserva más páginas y quedan menos.
  - El cliente nunca llama a `FREEPAGE` y la tabla solo se borra en el arranque del cartucho (`$0147`). Hoy no tiene efecto, porque el cliente no vuelve a BASIC (H-5). Cualquier salida a BASIC futura tendría que liberar las páginas: si no, una segunda carga encontraría menos de las 8 obligatorias en cuanto la primera hubiera usado más de 4 de historial.
- Solución: P1 y P2 (§6) dejan los 16 chats en SRAM con 20 páginas. Corregir el modelo de `tools/cart_sram.py` a `$C4-$D7`.
- Comprobación pendiente en el cartucho: cargar la misma prueba (`fusex-probe.asm`) y leer el recuento. Se esperan 20.

### [MEDIUM] H-2 — El primer mensaje de cada chat rellena el fichero con registros nulos
- Tipo: PERF/UX. Confianza: PROVEN (número de llamadas); duración HW PENDING.
- Fichero: `src/history.c:151-156`.
- Qué: `history_write` escribe registros de 64 B a cero desde `allocated` hasta la clave pedida. La clave es `chat * 64 + fila`, así que el primer mensaje del chat *n* rellena lo que quede sin escribir de los chats anteriores.
- Evidencia: medido en el binario. Con el chat 0 lleno, la primera fila del chat 3 hace **2 SEEK + 130 WRITE** y 305.540 T del lado del cliente. Una fila normal hace 2 SEEK + 2 WRITE y 23.223 T. El caso típico es el segundo chat de la sesión: si el primero tiene 3 filas, su primer mensaje escribe 61 registros nulos. El peor caso son 960.
- Impacto: una pausa al recibir o enviar el primer mensaje de cada chat nuevo. Cada WRITE cruza al controlador del cartucho con las interrupciones deshabilitadas.
- Solución: desaparece con P3. Como arreglo aislado, reservar el fichero una vez en `history_init`.

### [MEDIUM] H-3 — Doble almacenamiento del historial, sin persistencia
- Tipo: TRADEOFF. Confianza: PROVEN.
- Ficheros: `src/history.c:1-3`, `src/history.c:67`, `src/history.c:139-168`, `src/memory.asm:46-118`.
- Qué: `/OUIJAZX.HST` se abre con `SPXF_TRUNC` en cada arranque y su cabecera dice «Session file only; no explicit flash commit». Un fichero XFS nuevo vive en la RAM del controlador hasta un commit (`C:\dev\SpectraNext\docs\storage.md:222-223`). El historial no sobrevive ni a recargar el programa ni a apagar. Aun así cada fila se escribe en XFS y después en la página SRAM.
- Evidencia medida, por fila escrita: 2 SEEK + 2 WRITE en XFS y 2 ventanas de paginación SRAM. Un mensaje de 120 caracteres son 4 filas: 16 llamadas XFS y 8 ventanas. El ACK reescribe la primera fila: 4 llamadas y 3 ventanas más. Con página SRAM, leer no toca XFS (0 llamadas en 12 filas).
- Impacto: el fichero solo aporta algo a los chats sin página (H-1). Cuesta `history.c` entero (1.070 B de código y 14 B de constantes), hasta 65.536 B de la RAM XFS del controlador y la latencia de H-2.
- Solución: P3, cuando P1 y P2 hayan dado página a los 16 chats.

### [MEDIUM] H-4 — El margen de 46 B no admite los perfiles que `build.py` acepta
- Tipo: ROBUSTNESS. Confianza: PROVEN (build).
- Ficheros: `tools/build.py:208-211`, `tools/build.py:278-281`.
- Qué: `--service` admite 32 caracteres y `--stun` 63. El perfil LAN usa 11 y 13.
- Evidencia: compilado `80df7c9` con un servicio de 32 caracteres y un servidor STUN de 63. `build.py` termina con `Resident/BSS overlaps the reserved stack: 0xfd9b`. El BSS acaba 67 B dentro de la pila reservada: ese perfil necesita 113 B más que el LAN.
- Impacto: el perfil de nombres largos ya no enlaza, y cualquier cambio de más de 46 B rompe también el LAN.
- Solución: P0 devuelve entre 522 B y 764 B con 0 B de residente.

### [LOW] H-5 — 756 B de RAM muerta bajo el origen, más 256 B del búfer de impresora
- Tipo: OBSERVATION. Confianza: PROVEN (mapa y cargador); uso seguro HW PENDING.
- Ficheros: `tools/build.py:233` (`-zorg=24576`), `tools/cold.py:127-135`.
- Qué: `48dccd0` subió el origen de `$5DC0` a `$6000` porque el cargador BASIC de tres bloques exige 512 B libres bajo CLEAR. El programa BASIC ocupa 65 B y termina en `$5D0C`. El CRT fija la pila en `$FF58` y el cliente no vuelve a BASIC, así que `$5D0C-$5FFF` (756 B) queda sin uso mientras corre. El búfer de impresora `$5B00-$5BFF` (256 B) tampoco se usa: la IM1 de la ROM solo toca las variables de sistema de `$5C00-$5CB5`.
- Impacto: 1.012 B de RAM que no cuentan, con el BSS a 46 B de la pila.
- Solución: P0.

### [LOW] H-6 — El registro de fila desperdicia un tercio de su tamaño como mínimo
- Tipo: OBSERVATION. Confianza: PROVEN.
- Ficheros: `src/history_row.h:6-14`, `src/conversation.c:9`, `src/conversation.c:191-201`, `src/client_limits.h:17`.
- Qué: una fila guardada es tipo (1 B), un espacio fijo (1 B), hasta 40 caracteres y el NUL: 43 B como máximo dentro de 64 B. El byte 1 siempre vale `' '`.
- Corrección de una premisa: **la etiqueta del remitente no se guarda**. `wrap_row` solo escribe tipo, espacio y texto. `format_chat` (`src/ui.c:926-1060`) la deriva al dibujar del nombre actual del contacto o de `YOU`. Lo que queda fijado al guardar es el ancho de la primera fila, que depende de la longitud del nombre en ese momento (`src/conversation.c:208-210`). Deduplicar la etiqueta no ahorra nada.

### [LOW] H-7 — Las regiones SRAM fijas ocupan 8 páginas al 56 %
- Tipo: OBSERVATION. Confianza: PROVEN.
- Ficheros: `src/memory_map.h:13-51`, `src/memory.c:103-114`, `src/memory.asm:331-395`.
- Qué: cada región tiene su página entera. Las cinco de datos suman 9.529 B en 20.480 B (tabla de §3.2). Con 20 páginas en total, cada página fija de más es un chat sin historial en SRAM.
- Solución: P1.

### [LOW] H-8 — Cada cambio de overlay copia 3.840 B con las interrupciones deshabilitadas
- Tipo: PERF/UX. Confianza: PROVEN.
- Fichero: `src/memory.asm:399-444`.
- Qué: `_overlay_enter` copia siempre el hueco completo, aunque `panels` ocupe 2.107 B y `saved` 3.095 B.
- Evidencia: `memory_read` de 3.840 B mide 81.707 T, 1,17 frames, más 437 T de ROM.
- Impacto: con CONFIG, HELP o una lista guardada en pantalla, cada repintado del panel alterna `panels` y `match` mientras hay una petición MATCH en curso: dos copias, 2,3 frames.
- Solución: copiar solo la longitud real de cada overlay (tabla de 3 palabras, unos 12 B). No es prioritaria.

### [LOW] H-9 — El botón Magic (NMI) dentro de una ventana de paginación corrompe la copia
- Tipo: ROBUSTNESS. Confianza: PROVEN (firmware, estático); comportamiento en el cartucho HW PENDING.
- Ficheros: `src/memory.asm:220-306`; `flash.bin` `$0066-$00EB`.
- Qué: el manejador NMI fija la Página B desde `($3FF6)` sin guardar la anterior (`$00BB: ld a,($3ff6) / call $0f49`) y siempre vuelve por `$007C`, es decir, con el cartucho despaginado. `DI` no enmascara la NMI.
- Impacto: si se pulsa Magic durante una copia, el `LDIR` sigue contra la ROM del Spectrum y `call POPPAGEB` salta a `$3E8A` de esa ROM. La ventana normal dura unos 3.000 T; el cambio de overlay, 82.000 T.
- Solución: no hay arreglo completo desde el cliente. Acortar la ventana del overlay (H-8) reduce la exposición. Conviene anotarlo en el dossier como límite conocido.

### [LOW] H-10 — El dossier §32 y la documentación de SpectraNext describen otro mapa
- Tipo: OBSERVATION. Confianza: PROVEN.
- Ficheros: `specs/ouijazx.md:1171-1205`, `HANDOFF.md`, `C:\dev\SpectraNext\docs\memory.md:137-140` y `:155-165`.
- Qué: §32 dice origen `$5DC0`, cuatro páginas obligatorias, historial en las regiones 4 a 19, página fría con el marco y los temas, y «no hay overlays». El código tiene origen `$6000`, ocho regiones obligatorias (cuatro las reserva `memory_init` y cuatro el cargador), historial en las regiones 8 a 23, página de assets aparte y tres overlays. `memory.md` de SpectraNext sitúa la copia de pantalla de la NMI en `$C1-$C2` y la RAM de desarrollo desde `$C3`; en el firmware 1.4 la copia usa `$DA-$DB` y `$C1-$C3` las reserva la ROM al arrancar.
- Impacto: el dossier es la única fuente de decisiones (`AGENTS.md`). El modelo de pruebas de H-1 hereda el error de `memory.md`.

### [LOW] H-11 — Subir `HISTORY_ROWS` a 128 con el formato actual rompe estos sitios
- Tipo: ROBUSTNESS. Confianza: PROVEN.
- `src/history.c:43`: `offset = (uint16_t)(key << 6)` desborda desde la clave 1024. También `:116` y `:128`.
- `src/memory.c:14` y `:17`: `HISTORY_ROWS == 64`, `HISTORY_KEYS == 1024`, una página por chat.
- `src/memory.asm:56` (`cp 4`), `:58-61` (×64), `:64` (`and 15`), `:77`, `:261-266` (64 marcas cada 64 B).
- `src/memory.c:84-85` (host), `tools/test_ui.py:41` y `:119`, `tools/test_chat_pages.py:39-49`.
- No fallan los índices `uint8_t` del anillo. Con 128 filas, `history_head + history_count` vale 255 como máximo, y los centinelas `HISTORY_ROWS` y 255 siguen distinguiéndose (`src/conversation.c:128`, `:174-181`, `src/ui.c:1124`).

## 2. Mapa de la RAM principal

### 2.1 Rangos

| Rango | Bytes | Contenido |
|---|---:|---|
| `$4000-$5AFF` | 6.912 | Pantalla. El bloque frío (3.367 B) se carga aquí antes de `memory_boot`. |
| `$5B00-$5BFF` | 256 | Búfer de impresora. Sin uso. |
| `$5C00-$5CCA` | 203 | Variables de sistema y canales. Las usa la IM1 de la ROM. |
| `$5CCB-$5D0B` | 65 | Cargador BASIC. |
| `$5D0C-$5FFF` | 756 | Sin uso tras arrancar (H-5). |
| `$6000-$DCBE` | 31.935 | Residente: código, constantes y datos iniciados. Es lo que va en el TAP. |
| `$DCBF-$FD29` | 8.299 | BSS. Durante la carga aloja el bloque de staging (7.544 B). |
| `$FD2A-$FD57` | 46 | Margen. |
| `$FD58-$FF57` | 512 | Pila reservada. La suite de interfaz ejercita 143 B. ROM, IM1 y NMI sin medir. |
| `$FF58-$FFFF` | 168 | UDG. Sin uso. |

Desde `$CB08` hasta el final, todo vive en `$C000-$FFFF`: el ensamblador propio (`code_user`), las constantes, los datos, el BSS y la pila.

### 2.2 Residente por módulo (31.935 B)

| Módulo | Código | Constantes y datos | BSS |
|---|---:|---:|---:|
| `ui.c` | 6.365 | 337 | 524 |
| `net.c` | 5.675 | 260 | 892 |
| `app.c` | 5.049 | 60 | 8 |
| `contacts.c` | 2.358 | 21 | 455 |
| `conversation.c` | 2.274 | 6 | 501 |
| `ui_render.asm` | 2.033 | 338 | 551 |
| `history.c` | 1.070 | 14 | 532 |
| `memory.asm` + `memory.c` | 770 | 36 | 4.646 |
| `communication.c` | 696 | 1 | 130 |
| SDK XFS (`spxf_*`) | 871 | 0 | 9 |
| Resto del SDK (TCP, TLS, UDP, resolución) | 1.414 | 0 | 5 |
| Otros (`app_ports`, `codec`, `saved`, `sound`, `main`, puertos, stubs, libc) | ≈ 2.290 entre código y datos | | 46 |

Las `spxf_*` del residente (seek 145, read 139, write 114, open_words 104, forget 93, path_bad 68, close 55, has_kind 48 y tres menores) las usan `history.c` y, por la tabla de exportaciones, el overlay `saved`.

### 2.3 BSS (8.299 B)

| Bloque | Bytes | % | Para qué |
|---|---:|---:|---|
| `_overlay_slot` | 3.840 | 46,3 | Hueco de ejecución de overlays (`src/memory.asm:38`) |
| `_ovl_match_bss` | 768 | 9,3 | BSS del overlay `match`; usa 712 B |
| `window` | 522 | 6,3 | Ventana XFS de 6 filas y búfer de las listas guardadas (`src/history.c:24`) |
| `chat_cache` | 516 | 6,2 | 12 filas de 43 B tal como están dibujadas |
| `links` | 510 | 6,1 | Enlaces UDP |
| `contacts.c` | 455 | 5,5 | Directorio de 128 filas |
| `draft` + `pending_text` | 242 | 2,9 | Borrador activo y copia de retransmisión |
| Estado de los 16 chats | 240 | 2,9 | `conversation_states`, `receiving`, `row`, `owners` |
| `lobby_cache` | 216 | 2,6 | 12 filas del directorio en pantalla |
| `packet` | 148 | 1,8 | Datagrama UDP |
| Resto | 842 | 10,1 | |

El 55,5 % del BSS es el mecanismo de overlays.

## 3. Páginas SRAM del cartucho

### 3.1 Inventario, coste e interrupciones (firmware 1.4-5217bab9)

Hay 32 páginas de 4 KiB, `$C0-$DF`.

| Páginas | Uso | Reservables |
|---|---|---|
| `$C0` | Fija en `$3000`: variables, tabla de saltos, pilas del cartucho | no |
| `$C1-$C3` | TNFS, gestor de snapshots y esxDOS nativo. Reservadas al arrancar | ocupadas |
| `$C4-$D7` | Libres tras un arranque en frío | **20** |
| `$D8` | Fuera del asignador. Uso desconocido | no |
| `$D9` | Área de trabajo del esxDOS | no |
| `$DA-$DB` | Copia de pantalla del menú NMI | no |
| `$DC-$DF` | Reescritura de la configuración en flash | no |

Coste en la ROM de cada llamada, en T-states nominales con el `CALL` incluido. Los estados de espera del cartucho real no están medidos.

| Llamada | T-states |
|---|---:|
| `PAGEIN` (`$3FF9`: un `RET`) | 27 |
| `PAGEOUT` (`$007C`: un `RET`) | 27 |
| `PUSHPAGEB` | 198 |
| `POPPAGEB` | 185 |
| Secuencia completa de una copia del cliente | **437** |
| `RESERVEPAGE` | 110 + 35 por posición; 880 en el peor caso |

**Ejecutado en FuseX** con la imagen Z80 de este firmware, como 48K y como 128K: `RESERVEPAGE` entrega exactamente `$C4-$D7` y la tabla de dueños en `$3FD4` muestra `03`, `09` y `0D` en las tres primeras posiciones. En 48K la prueba corrió después de salir del índice de recursos que el firmware abre al arrancar; en 128K, entrando en «48 BASIC» desde el menú del cartucho. El recuento es el mismo: el índice no retiene páginas.

Una lectura de 64 B cuesta 2.411 T del cliente más 437 T de ROM. La paginación no es un coste relevante: 437 T son el 0,6 % de un frame.

Interrupciones:
- **IM1.** Con el cartucho paginado, `$0038` solo incrementa un contador y vuelve. El firmware no necesita interrupciones para la red: la hace el RP2350. El `DI` de `docs/memory.md` es una convención. Aquí conviene mantenerlo porque `PUSHPAGEB` y `POPPAGEB` usan una palabra temporal compartida (`$3F88`) y no son reentrantes. El cliente ya trabaja con las interrupciones deshabilitadas salvo en `frame_wait`.
- **NMI.** Es el riesgo real (H-9).
- **`RESERVEPAGE` destruye `AF'`** además de `A`. Hoy no afecta: SDCC no usa `AF'`.

### 3.2 Regiones del cliente

| Región | Contenido | Usado | De 4.096 B | Quién reserva |
|---|---|---:|---:|---|
| 0 | Directorio: 128 × 21 B | 2.688 | 65,6 % | `memory_init` |
| 1 | Borradores: 16 × 121 B | 1.936 | 47,3 % | `memory_init` |
| 2 | Listas guardadas: 2 × 261 B | 522 | 12,7 % | `memory_init` |
| 3 | Catálogo de avisos: 91 × 37 B (2.452 B de texto real) | 3.367 | 82,2 % | `memory_init` |
| 4 | Assets: marco ZX0 (hueco de 560 B), 4 temas (76 B cada uno), tira del menú (152 B) | 1.016 | 24,8 % | cargador |
| 5 | Overlay `match`, expandido | 3.720 | 90,8 % | cargador |
| 6 | Overlay `saved`, expandido | 3.095 | 75,6 % | cargador |
| 7 | Overlay `panels`, expandido | 2.107 | 51,4 % | cargador |
| 8-23 | Historial, una página por chat: 64 × 64 B | ≤ 2.752 útiles | ≤ 67,2 % | bajo demanda, al escribir |

Las ocho primeras son obligatorias: sin ellas `memory_boot` falla. Suman 18.451 B en 32.768 B (56,3 %). Con 20 páginas disponibles quedan 12 para historial.

Dónde se desperdicia:
- **Historial:** 21 B de cada 64 B como mínimo. Con filas de 20 a 25 caracteres, más del 60 %.
- **Listas (región 2):** 3.574 B libres.
- **Assets (región 4):** 3.080 B libres.
- **Borradores (región 1):** 2.160 B libres.
- **Catálogo (región 3):** 915 B de relleno por usar registros fijos de 37 B.
- **Overlays:** el hueco es de 3.840 B para un máximo real de 3.720 B.

### 3.3 Staging y carga

El TAP lleva tres bloques CODE. `OuijaStg` (7.544 B: los assets en bruto y los tres overlays en ZX0) se carga sobre el futuro BSS desde `$DCBF`. `memory_stage` (`src/memory.asm:331`) reserva las regiones 4 a 7 y expande cada overlay dentro de su página. `OuijaCold` (3.367 B) se carga en `$4000` y `memory_boot` lo copia a la región 3. El bloque de staging debe acabar antes de `$FD58` y hoy acaba en `$FA37` (`tools/cold.py:150-153`).

## 4. Spectrum 128K

**¿Fuerza el cartucho el modo 48K?** Selecciona la ROM de 48 BASIC, pero no bloquea la paginación. PROVEN en el firmware: la inicialización del módulo VFS (página 4, `$26F2`, bytes `01 FD 1F 3E 04 ED 79 06 7F 3E 10 ED 79`) escribe `$1FFD = $04` y `$7FFD = $10`. Eso es ROM 1 (48 BASIC), banco 0 en `$C000`, pantalla normal y el bit 5 a cero. Es idéntico en los firmwares 1.5 y 1.6. No hay otra escritura de `$7FFD` en el arranque.

**¿Por qué la ROM 48?** El cartucho se despagina al ejecutar `$007C`, donde la ROM 48 tiene un `RET` y la ROM 0 del 128 tiene `POP BC`. `CALLBAS`, la trampa de `RST 8` y la trampa de arranque en `$1296` también dan por hecho las direcciones de la ROM 48. El bit 4 de `$7FFD` debe seguir a 1.

**¿Puede el cliente usar los bancos?** Sí en FuseX; HW PENDING en el cartucho real. Prueba ejecutada en FuseX 0.8 como 128K con la imagen Z80 del firmware 1.4 (`fusex-probe.asm`, `fusex-probe-128.json`), desde «48 BASIC» del menú del cartucho:

| Paso | Resultado | Significado |
|---|---|---|
| Escribir `$A1` en el banco 1 y `$A3` en el banco 3; volver al banco 1 y leer | `$A1` | La paginación no está bloqueada |
| Con el banco 3 en `$C000`: `PAGEIN`, `RESERVEPAGE`, `PUSHPAGEB`, copiar `($C000)` a la página SRAM y releerla | `$A3` | Se copia de un banco a SRAM con el cartucho paginado |
| Tras `POPPAGEB`, `FREEPAGE` y `PAGEOUT`, leer `($C000)` | `$A3` | Las llamadas del cartucho no tocan `$7FFD` |
| Banco 1 otra vez | `$A1` | |
| Banco 0 otra vez | `$00`, igual que al entrar | El banco 0 queda intacto |

La misma prueba en 48K lee `$A3` en todos los pasos, como corresponde a una máquina sin bancos (`fusex-probe-48.json`).

Lo que el desensamblado añade:
- El menú NMI y el módulo de emparejamiento detectan y restauran ROM, banco y pantalla. Detectan el banco sondeando la memoria (toman prestado `$8000-$81FF` y lo restauran), no leyendo `BANKM`. `docs/memory.md` dice que solo detectan: es incorrecto para 1.4.
- El firmware trae `/sys/SPXBR128.TAP`, que hace `OUT 32765,16/20/22` y llama a las funciones de ficheros del cartucho con otro banco en `$C000`.
- Límite de la prueba: FuseX modela el hardware del cartucho y no emula el RP2350. El comportamiento del CPLD real con `$7FFD` queda sin comprobar.

**¿Ayudaría?** Poco, y a un coste alto:

| Uso | Viabilidad | Qué exigiría |
|---|---|---|
| Historial en bancos (5 libres, 80 KiB) | Posible | Rutina de copia y búferes por debajo de `$C000` (hoy `row` y `window` están por encima), detección de 128K al arrancar y dos caminos de código. Unos 60 a 90 B de residente también en 48K. |
| Overlays ejecutados en un banco | No | BSS y pila están en `$C000-$FFFF`. Haría falta otro mapa de enlace, es decir, otro TAP. |
| Búferes de red o de pantalla | No | Se usan en cada frame; no pueden estar tras un conmutador. |

Qué funcionaría solo en 128K: 16 chats con 128 filas cada uno, frente a los 12 de 128 y 4 de 64 que salen de la SRAM (§6). En un 48K el cliente usaría el esquema SRAM sin cambios.

**Recomendación:** no usar los bancos. El límite real del cliente es el residente en el mapa de 48K, y los bancos no lo alivian. La ganancia es de capacidad de historial en cuatro chats, a cambio de un segundo camino sin verificar en hardware.

## 5. Historial de chats

### 5.1 Cómo funciona hoy

- **Formato** (`src/history_row.h`): `tipo`, espacio, texto y NUL en 64 B. Tipos: `>` primera fila recibida, `i` continuación recibida, `?` `+` `!` primera fila enviada (pendiente, confirmada, fallida), `o` continuación enviada.
- **Partido al guardar** (`src/conversation.c:191-228`): `store_message` corta el mensaje con `wrap_row` y guarda una fila por línea. La primera fila tiene 38 celdas menos la etiqueta; las demás, 40.
- **Anillo por chat:** `history_head` y `history_count` en `ConversationState` (6 B por chat). Clave = `chat * 64 + fila física`.
- **Escritura** (`src/history.c:139-168`): invalida la copia SRAM, busca, escribe el registro con el byte 0 a 1, vuelve a buscar, escribe el byte 0 real y copia la fila a SRAM.
- **Lectura** (`src/history.c:92-137`): primero la copia SRAM. Sin página, una ventana de 6 filas sobre XFS.
- **Dibujo** (`src/ui.c:1062-1130`): `draw_chat` pide fila a fila con `view_history`. `ui_chat_row` formatea en `chat_text`, compara con `chat_cache` y pinta solo lo que cambia. El marcador de ACK se repinta desde la caché sin leer el historial.

### 5.2 Medidas

Coste del lado del cliente, binario de `80df7c9`. Cada ventana SRAM añade 437 T de ROM.

| Operación | Con página SRAM | Solo XFS |
|---|---|---|
| Leer una fila | 3.277 T, 1 ventana, 0 XFS | 13.511 T, 1 SEEK + 1 READ |
| Leer una página de 12 filas | 39.324 T, 12 ventanas, 0 XFS | 102.848 T, 1 SEEK + 2 READ |
| Escribir una fila | 23.223 T, 2 ventanas, 2 SEEK + 2 WRITE | 20.168 T, 2 SEEK + 2 WRITE |
| Primera fila de un chat lejano (H-2) | 305.540 T, 2 SEEK + 130 WRITE | 299.705 T, igual |
| Desplazar el chat una fila, sin contar la lectura | 103.012 T | |
| Recibir una línea en el chat abierto | 202.927 T | |

`memory_read`: 1.088 T para 1 B y 21 T por byte adicional (2.411 T para 64 B).

**Leer no es el cuello de botella.** Los 103.012 T del desplazamiento se midieron con el historial sustituido por el stub del arnés: son scroll y dibujo de una fila, sin lectura. Leer esa fila de SRAM añade 3.714 T (3.277 T más 437 T de ROM), el 3,6 %. El coste está en las escrituras XFS y en el dibujo. Un formato que gaste 2.200 T más por fila en desempaquetar sube un desplazamiento el 2 %; al abrir un chat son 12 filas, unos 27.000 T más.

### 5.3 Alternativas

«Residente» es código nuevo neto frente a hoy. Las estimaciones son NEEDS BUILD salvo la de B, que tiene prototipo.

| Opción | B por fila | Filas por página | Acceso a la fila *n* | Residente | Pérdida |
|---|---:|---:|---|---:|---|
| A. Actual: fila fija de 64 B en ASCII | 64 | 64 | directo, `n << 6` | 0 | ninguna |
| B. **Fila fija de 32 B, texto en 6 bits** | 32 | **128** | directo, `n << 5` | +125 B (prototipo: 117 B) | mayúsculas y 5 símbolos |
| C. Fila fija en 7 bits (36 B) | 36 | 113; 64 si se exige potencia de dos | `n * 36` | +130 B | ninguna |
| D. Filas de longitud variable con índice de 2 B | texto + 3 | de 97 (filas llenas) a unas 300 | índice en la página | +250 a +350 B | ninguna |
| E. Mensajes enteros, partidos al leer | texto + 3 por mensaje | de 100 a unas 300 filas equivalentes | recorrer mensajes y volver a partir | +350 a +500 B, +57 B de BSS | ninguna |
| F. Fila de 64 B en 2 páginas por chat | 64 | 128 | directo | +30 B | solo 6 chats con página |

Bytes por mensaje:

| Mensaje | A | B | D | E |
|---|---:|---:|---:|---:|
| 10 caracteres (1 fila) | 64 | 32 | 13 | 13 |
| 38 caracteres (1 fila llena) | 64 | 32 | 41 | 41 |
| 60 caracteres (2 filas) | 128 | 64 | 66 | 63 |
| 120 caracteres (4 filas) | 256 | 128 | 132 | 123 |

Lectura:
- **B dobla la capacidad con el mismo almacenamiento y conserva el acceso directo.** Es la única que garantiza 128 filas en una página.
- **D y E ganan con mensajes cortos, pero no pueden prometer 128.** En el peor caso (filas llenas) dan 97.
- **D y E cuestan el triple de código.** Necesitan un anillo por bytes: desalojar los mensajes viejos hasta que quepa el nuevo y tratar el texto que cruza el final de la página. E, además, parte de nuevo en cada lectura y necesita el mensaje entero en RAM.
- **E no elimina la dependencia del ancho de la etiqueta.** El número de filas de un mensaje cambiaría con el nombre del contacto, y con él `scroll`, `history_count` y `pending_row`. Habría que guardar ese ancho en cada mensaje.
- **C no llega a 128** y pierde las máscaras de potencia de dos del anillo (`src/client_limits.h:19`).
- **La compresión general (ZX0, diccionario) no encaja.** El acceso es por fila y el marcador de ACK se reescribe.

### 5.4 Texto en 6 bits: qué cambia

El panel de chat, el editor y los avisos convierten a mayúsculas antes de dibujar (`cf_upper`, `src/ui.c:1052-1058`, llamado en `:312`, `:989`, `:1036` y `:1296`). El alfabeto visible son los 64 códigos `$20-$5F`. Guardar cada carácter como `(c >= $60 ? c - $20 : c) - $20` conserva lo que se ve, con una excepción: `` ` `` `{` `|` `}` `~` pasan a `@` `[` `\` `]` `^`.

No hay más casos: el historial solo admite `$20-$7E`. `history_write` rechaza cualquier otro byte (`src/history.c:147`), `history_read` da la fila por inválida (`src/history.c:134`) y los mensajes recibidos con bytes fuera de ese rango se descartan antes (`src/communication.c:71`).

El texto que viaja por la red no cambia. La retransmisión usa `pending_text`, no el historial (`src/conversation.c:288-295`), y ningún camino del código recupera del historial el texto original.

Registro de 32 B: byte 0, el tipo (1 = inválido, como hoy); byte 1, la longitud del texto; bytes 2 a 31, los 40 caracteres. La longitud permite a `format_chat` seguir midiendo la primera fila para recortar la etiqueta. 128 × 32 = 4.096: la página queda llena y la clave pasa a `chat * 128 + fila`.

## 6. Propuesta

### 6.1 Modelo

| Dónde | Qué vive ahí | Criterio |
|---|---|---|
| **Residente `$6000+`** | Código de cada frame, estado de 6 B por chat, cachés de pantalla, fila en curso | Se lee en cada frame o dentro de un dibujo |
| **RAM muerta `$5B00-$5BFF` y `$5D0C-$5FFF`** | Búferes sin valor inicial: `window`; si hace falta, `draft` y `pending_text` | No van en el TAP ni necesitan ponerse a cero |
| **SRAM, 6 páginas fijas** | Directorio y listas; borradores y assets; catálogo; tres overlays | Datos fríos o por contacto, copiados bajo demanda |
| **SRAM, 14 páginas de historial** | Filas de 32 B. Único almacén del historial | Acceso directo y sin XFS en el camino del mensaje |
| **XFS** | Favoritos, bloqueados y configuración. El historial, solo si se decide persistirlo | Lo que debe sobrevivir al apagado |
| **Bancos 128K** | Nada | §4 |

Memoria sigue siendo la única capa que pagina. `conversation_line` conserva su contrato (devuelve tipo, espacio, texto y NUL), así que `ui.c`, `chat_cache` y `format_chat` no cambian.

**Reparto de las 14 páginas de historial.** Con registros de 32 B, una página guarda 128 filas de un chat o 64 filas de dos. Los 16 chats caben así:

| Páginas de historial | Chats con 128 filas | Chats con 64 filas |
|---:|---:|---:|
| 12 (sin compactar las fijas) | 8 | 8 |
| **14 (6 fijas)** | **12** | **4** |
| 15 (5 fijas, sin holgura) | 14 | 2 |

Los chats se asignan por índice creciente (`src/conversation.c:90-95`), así que los 12 primeros que se abren en una sesión tienen 128 filas. Ningún chat queda peor que hoy: los cuatro últimos conservan las 64 filas actuales y dejan de depender de XFS.

### 6.2 Pasos, por beneficio y riesgo

| Paso | Qué | Residente | BSS sobre `$6000` | Margen acumulado | Riesgo |
|---|---|---:|---:|---:|---|
| P0 | `window` (522 B) a `$5DC0`. Opcional: `draft` y `pending_text` (242 B) a `$5B00` | 0 B | −522 B (−764 B) | 568 B (810 B) | Bajo. HW PENDING |
| P1 | Regiones fijas de 8 a 6 páginas | ≈ 0 B | −2 B | 570 B | Bajo |
| P2 | Fila de 32 B en 6 bits; 128 filas en 12 chats y 64 en 4 | ≈ +165 B | −20 B | ≈ 425 B | Medio |
| P3 | Retirar XFS del historial | ≈ −900 B | −10 B | ≈ 1.335 B | Medio. Cambia §31.6 |
| P4 | Copiar solo la longitud real de cada overlay (H-8) | ≈ +12 B | 0 | ≈ 1.320 B | Bajo |

Las cifras de residente son estimaciones. Cada paso necesita su compilación y sus nueve suites.

**P0. Búferes a la RAM muerta.** `window` no necesita valor inicial: `loaded = 0` ya la invalida. Se declara por dirección en ensamblador, como `chat_cache`, y `tools/test_layers.py` necesita una excepción para ese símbolo. No cambia el comportamiento ni el TAP. Riesgo: que el menú NMI del cartucho o algún camino de la ROM use esas zonas. El análisis del firmware solo encontró que el menú toma prestado `$8000-$81FF` y lo restaura. Hay que confirmarlo en el cartucho abriendo el menú Magic con un chat a medio leer. `tools/test_chat_pages.py` usa `$5B00` como búfer de prueba y habría que moverlo si se ocupa el búfer de impresora. En una máquina 128K esa zona son las variables de la ROM 128, que no se usan: el cartucho deja seleccionada la ROM 48 y el menú NMI no lee `BANKM`.

**P1. Compactar las regiones fijas.** Directorio y listas en una página (3.210 B); borradores y assets en otra (2.952 B); el catálogo en la suya. Las macros de región pasan a ser página más desplazamiento base y se resuelven al compilar. En `memory.asm` cambian tres constantes (`_memory_pages+2` y los desplazamientos 4 y 265). Efecto inmediato, antes de tocar el formato: 14 chats con copia SRAM en lugar de 12. Una compactación a 5 páginas (`panels` con borradores, 53 B libres) es posible, pero deja al overlay sin sitio para crecer.

**P2. Fila de 32 B.** Empaquetar y desempaquetar van dentro de la ventana de paginación de `memory.asm`, directamente entre la página y el búfer del llamante, sin búfer intermedio. Cambian las constantes de H-11, `row` baja de 64 B a 44 B y hay que rehacer las pruebas de `tools/test_chat_pages.py` y `tools/test_ui.py`. El tamaño del anillo pasa a depender del chat (128 o 64), lo que añade unos 40 B en `conversation.c`.

Prototipo ensamblado y probado fuera del repositorio: 3.000 filas aleatorias por variante, ida y vuelta correcta y sin escrituras fuera del registro ni del búfer de 43 B.

| Variante | Bytes (empaquetar + desempaquetar) | Empaquetar 40 caracteres | Desempaquetar 40 caracteres |
|---|---:|---:|---:|
| Bit a bit | 53 + 37 = 90 | 11.899 T | 12.301 T |
| Por grupos: 4 caracteres en 3 bytes | 65 + 52 = 117 | 5.931 T | 3.602 T |

Recomendada: por grupos. Leer una fila pasa de 3.277 T a unos 5.500 T: 2.200 T más, el 2 % de un desplazamiento de una fila. En el prototipo cada byte lleva un carácter en sus 6 bits bajos y dos bits del cuarto carácter en los altos; esa disposición es la que hace corto el código Z80.

Mientras XFS siga (hasta P3), el fichero usa el mismo registro de 32 B. Su tamaño máximo no cambia (16 × 128 × 32 = 65.536 B) y `key << 5` cabe en 16 bits. El relleno de H-2 empeora: hasta 127 registros nulos por chat anterior en lugar de 63. Por eso P2 y P3 deben entrar juntos; si no, el relleno tiene que escribirse en bloques.

**P3. Retirar XFS del historial.** Cuando los 16 chats tienen sitio en SRAM, el fichero queda sin uso. `history_read` pasa a ser `memory_history(READ)` más la comprobación del byte 0, y `history_write`, la validación más `memory_history(WRITE)`. Desaparecen `seek_row`, `write_record`, la ventana de lectura, `history_expect_older` y el aviso `NO_HISTORY`. `storage_scratch` y `storage_verify_buffer` se quedan, porque las listas guardadas usan `window`.
- Una fila escrita pasa de 4 llamadas XFS y 2 ventanas a 0 llamadas y 1 ventana. H-2 y H-3 desaparecen.
- La página se reserva al abrir el chat. Si el cartucho no tiene páginas (H-1), el chat no se abre y se avisa, como hoy con «16 chats open».
- Las `spxf_*` siguen en el residente: el overlay `saved` las usa y no caben en él (3.095 B + 816 B > 3.840 B, sin contar `spxf_close`).

### 6.3 Lo que no se propone

- **Ejecutar overlays dentro de la ventana del cartucho** para ahorrar los 3.840 B del hueco. Con el cartucho paginado no hay ROM del Spectrum, y un `PAGEOUT` dentro de una llamada anidada dejaría el código sin mapear. `C:\dev\SpectraNext\docs\memory.md:17-19` lo desaconseja.
- **Leer 12 filas en una sola ventana.** Ahorra unos 27.000 T al abrir un chat (44.568 T en doce ventanas frente a unos 17.600 T en una). El dibujo de las 12 filas no se midió; una sola cuesta del orden de 100.000 T. Cuesta código y no cambia lo que se percibe.
- **Registros de longitud variable.** Triple de código para una capacidad que no se puede prometer.
- **Dos páginas por chat.** Con 20 páginas no caben ni 8 chats.

## 7. Preguntas abiertas para el usuario

1. **¿El historial debe sobrevivir al apagado?** Hoy no sobrevive ni a recargar el programa. Si no hace falta, P3 retira XFS del historial. Si hace falta, se añade después un volcado de las páginas a XFS con commit, dentro del overlay `saved`: de 300 a 500 B de overlay, 8 B de residente y desgaste de flash. Es compatible con P1 a P3.
2. **¿Se acepta el texto en 6 bits?** El historial guardaría mayúsculas y cambiaría `` ` `` `{` `|` `}` `~` por `@` `[` `\` `]` `^`. La pantalla ya muestra mayúsculas. La alternativa sin pérdida (D) cuesta unos 250 B más y garantiza 97 filas, no 128.
3. **¿Vale el reparto de 12 chats con 128 filas y 4 con 64?** Alternativas: 14 chats con 128 filas y ningún historial para los dos últimos (más simple, unos 40 B menos); o conservar XFS para los chats sin página (P3 no ahorra los 900 B).
4. **¿Se rehace §32 del dossier con este cambio?** (H-10). La documentación de SpectraNext también necesita la corrección de las páginas `$C1-$C3` y de los bancos 128K; es otro repositorio.
5. **¿Quién prueba en el cartucho?** FuseX ya da 20 páginas y bancos operativos. En el cartucho real faltan: repetir el recuento (H-1), abrir el menú Magic con búferes en `$5B00` y `$5DC0` (P0) y, solo si interesan los bancos, repetir la prueba de §4. `fusex-probe.asm` sirve para las dos primeras.

## 8. Cobertura

- **Alcance:** `src/memory.asm`, `src/memory.c`, `src/memory.h`, `src/memory_map.h`, `src/client_limits.h`, `src/history.c`, `src/history_row.h`, `src/conversation.c`, el dibujo del chat en `src/ui.c`, `tools/build.py`, `tools/cold.py`, `tools/cart_sram.py`, `tools/test_chat_pages.py`, el dossier §31 y §32, y la documentación, el firmware 1.4 y el código de FuseX 0.8 de SpectraNext.
- **Artefactos:** mapa, binarios y `build.json` de dos builds desechables de `80df7c9` (perfil LAN y perfil de nombres máximos), borrados al terminar.
- **Verificado contra los bytes del firmware:** `RESERVEPAGE`, la tabla de saltos, `SETPAGEB`, `PUSHPAGEB`, `POPPAGEB`, las reservas de arranque de las páginas 03, 09 y 0D, la entrada y la salida de la NMI y la escritura de `$7FFD`. El resto del análisis del firmware (módulo de emparejamiento, `SPXBR128.TAP`, FuseX) procede de una pasada delegada y no se ha vuelto a comprobar.
- **Sin cubrir:** latencia real de XFS y de la paginación en el cartucho; pila de ROM, IM1 y NMI; `net.c`, `contacts.c` y `ui_render.asm` más allá de sus tamaños; la revisión de oficio (craft) del modo `full`. No se probó nada en el cartucho real.
- **FuseX:** dos ejecuciones (48K y 128K) en un escritorio Win32 privado, sin ventanas visibles ni teclas en el escritorio del usuario. Se usó una copia privada de `build/fusex/1.10.0-fusex-0.8` con las ROM del firmware 1.4 instaladas por `tools/build_fusex.py` (`install_firmware`); la instalación del checkout principal lleva las ROM 1.2 y no se tocó. La imagen Z80 se identifica en pantalla como `1.4-82a28c20` y su SHA256 es el que fija `tools/build_fusex.py:27`. El resultado se leyó de una captura decodificada contra la fuente de la ROM 48, no a ojo. Al arrancar, el firmware descargó por red su índice de recursos público: es su comportamiento por defecto.
- **Defecto de FuseX encontrado:** su servidor GDB no arranca en este build de Windows (`Cannot start gdbserver on port …, code: 10093`, Winsock sin iniciar). No afecta al cliente; impide leer memoria sin capturas.
- **Las cifras de bytes de §6 son estimaciones**, salvo los tamaños del prototipo de 6 bits.

## 9. Registro de espacio

Decisiones del usuario (2026-12-07) sobre las preguntas de §7: el historial no tiene que sobrevivir al apagado (entra P3); se acepta el texto en 6 bits; un solo tipo de almacén, **12 chats con 128 filas**; se rehace §32 del dossier.

Todas las cifras de esta sección salen de un build del perfil LAN (`--service ouijazx.dev --stun 192.168.0.211 --stun-port 3478 --utc-offset 60`) y de `build/build.json`, guardado tras cada paso en `work/memory-audit/builds/`. Punto de partida, `80df7c9`: residente 31.935 B, BSS 8.299 B, fin del BSS `$FD2A`, `headroom_to_stack` 46 B. Nada de esto está probado en el cartucho: **HW PENDING**.

| # | Oportunidad | Estado | Medido con build | `headroom_to_stack` al cerrar |
|---|---|---|---|---:|
| 1 | P0: `window` (522 B) a `$5DC0` | Hecha | BSS −522 B; residente +1 B | 567 B |
| 2 | Búfer de impresora `$5B00-$5BFF`: `draft` y `pending_text` (242 B) | Hecha | BSS −242 B; residente −8 B | (con el 3) |
| 2 | Resto de `$5D0C-$5FFF`: fila de historial leída (43 B) en `$5FCA` | Hecha, con el 7 | Sustituye a la ventana de lectura, que ya estaba bajo el origen: 0 B de BSS | (con el 8) |
| 2 | Lo que queda libre: 180 B en `$5D0C-$5DBF`, 11 B en `$5FF5-$5FFF` y 14 B en `$5BF2-$5BFF` | Descartada por ahora | El único búfer que cabe y no necesita valor inicial es `packet` de Conexión (148 B): daría un 6 % más sobre un margen de 2.389 B y pasaría a memoria contendida | |
| 3 | `$FF58-$FFFF` (168 B, zona UDG): la pila termina en `$FFFF` | Hecha | Suelo de pila de `$FD58` a `$FE00`: +168 B | 985 B |
| 4 | Reducir la pila de 512 B | Descartada por ahora | Ver «Pila» | |
| 4 | Mover la pila a la RAM muerta | Descartada | El mayor hueco libre son 180 B y la zona es memoria contendida | |
| 5 | `MAX_CHATS` de 16 a 12 | Hecha | BSS −192 B: Conexión −120, Conversaciones −44, Comunicación −28. Aviso «12 chats open: USER > CLOSE one» | (con el 6) |
| 6 | P1: regiones fijas de 8 a 6 páginas | Hecha | Residente +2 B neto entre los pasos 5 y 6: `memory_pages` −6 B (de 24 a 18 páginas), Conversaciones +8 B. Overlay `saved` +11 B (3.095 → 3.106 B) | 1.175 B |
| 7 | P2: registro de 32 B a 6 bits, 128 filas | Hecha | `memory.asm` +67 B. `row` de Conversaciones, de 64 a 43 B: BSS −21 B. `chat_cache` no cambia | (con el 8) |
| 8 | P3: historial sin XFS | Hecha | `history.c` −956 B, `spxf_seek` −145 B, `spxf_write` −114 B, auxiliar de SDCC −13 B, `app.c` −28 B, Conversaciones −8 B, `memory.c` +4 B. BSS de `history.c` −10 B | 2.400 B |
| 9 | P4: copiar solo la longitud real del overlay | Hecha | `memory.asm` +11 B; bloque de staging +18 B en el TAP. Copia de 81.558 T a 78.998 T (`match`), 66.104 T (`saved`) y 45.125 T (`panels`) | 2.389 B |
| 10 | `tools/cart_sram.py`: modelo `$C4-$D7` | Hecha | Sin bytes en el TAP. Las pruebas reservan como el firmware 1.4: 20 páginas | |
| 11 | Perfil de nombres máximos (servicio de 32 caracteres, STUN de 63) | Enlaza | Residente 30.861 B: 113 B más que el perfil LAN | 2.276 B |

### Pasos 2 y 3

- `draft` y `pending_text` ocupan `$5B00-$5BF1`; quedan 14 B libres en el búfer de impresora. Ninguno se lee antes de escribirse.
- El CRT arranca con `ld sp,$0000` (comprobado en `OuijaZX_CODE.bin`). El primer `push` escribe en `$FFFE`. El cliente no imprime UDG por la ROM.
- Las nueve suites pasan con este build. TAP 43.000 B, SHA256 `e5eb2f687090ee2c0caa14fcdbdee16fbf830de255c9774ce559c9c289f63dc4`.
- Menú NMI del cartucho en FuseX con la ROM 1.4 (`fusex-nmi.asm`, `fusex-nmi.json`): pila en `$FFFF`, patrón en `$5B00-$5BFF` y `$5D0C-$5FFF`, abrir el menú, salir con `G`. El patrón sigue intacto y el contador de frames avanza después.
- IM1 de la ROM simulada con todas las teclas solas y por parejas (`im1-stack.py`): no escribe en `$5B00-$5BFF` ni en `$5D0C-$5FFF`, ni en `48.rom` ni en las ROM de 48 BASIC de las máquinas 128K (`128-1.rom`, `plus2-1.rom`, `plus3-3.rom`).

### Pasos 5 y 6: 12 chats y seis páginas fijas

- Build `builds/03-12-chats-6-fixed-pages.json`: residente 31.930 B, BSS 7.343 B, fin `$F969`, TAP 43.024 B, SHA256 `473b0075cdfabe2efcab6817397e206c1136b0db7cc35b1f66552b887fcb952b`.
- Páginas: 0 directorio y listas guardadas (3.210 B); 1 catálogo (3.330 B); 2 assets y borradores (2.468 B); 3 a 5 overlays; 6 a 17 una por chat. Son 18 de las 20 que entrega el firmware. Las dos que sobran se dejan a la ROM, que reserva páginas propias si BASIC abre *streams*.
- `memory_boot` exige las 18. Con menos, el cliente muestra «No free SRAM. Press ENTER to retry» y conserva lo reservado para el reintento. `tools/test_chat_pages.py` lo comprueba con 17 y con 6 páginas.

### Pasos 7 y 8: registro de 32 B y historial solo en SRAM

- Build `builds/04-packed-sram-history.json`: residente 30.737 B, BSS 7.311 B, fin `$F4A0`, TAP 41.799 B, SHA256 `cb17656b66f082799decc98489a18acc06572ded61ecaffda7378b1c42f26f49`.
- La atribución por módulo sale de comparar los mapas de los dos builds. Suma −1.193 B de residente y −32 B de BSS.
- `chat_cache` (516 B) es la caché de las 12 filas dibujadas, a 43 B cada una. Su tamaño depende de `CHAT_ROWS` y de `CHAT_WIDTH`, no del registro ni de `MAX_CHATS`.
- `spxf_*`: no hace falta ninguna lista de funciones sin uso. `spectranext.lib` lleva una función por módulo y el enlazador solo trae las que se llaman: `spxf_seek` y `spxf_write` salieron solas al retirar el fichero. `spxf_open`, `spxf_read`, `spxf_close` y `spxf_select_slot` solo las llama el overlay `saved`. Ese overlay enlaza con `spectranext.lib`, pero su límite de BSS es 0 y esas funciones comparten la tabla de ficheros abiertos (`spxf_private_open_count`, `_handles` y `_kinds`), que es BSS del residente. Por eso se quedan en el residente, retenidas con cuatro alias `defc` en `src/overlay_stubs.asm`, y el overlay las resuelve por `ovl_exports.asm`. Miden lo mismo que antes.
- Empaquetado dentro de la ventana de paginación, probado aparte con 6.000 filas aleatorias: leer una fila cuesta como mucho 4.620 T y escribirla 6.905 T, más 437 T de ROM.
- `history_write` conserva la validación: fila vacía, sin espacio tras el tipo, de más de 40 caracteres o con bytes fuera de 32 a 126. Un registro cuya longitud pasa de 40 se lee como «sin fila», así que una página recién reservada no enseña basura.

### Paso 9: longitud real del overlay

- `tools/cold.py` rellena cada overlay hasta 3.840 B y añade su longitud como palabra antes de comprimirlo. `overlay_enter` usa el modo de copia 8, que lee esa palabra de la página ya paginada y copia solo esos bytes.
- Medida (`measure-overlay-copy.py`, lado del cliente; la ROM añade 437 T): antes 81.558 T siempre, 1,17 frames. Ahora `match` 78.998 T (1,13 frames), `saved` 66.104 T (0,95) y `panels` 45.125 T (0,65). La alternancia `panels` + `match` de H-8 baja de 163.116 T a 124.123 T, un 24 %.
- `tools/test_ui.py` comprueba que la página lleva la longitud y que, al cambiar de overlay, los bytes del hueco que quedan detrás del overlay nuevo son los que dejó el anterior.
- Sigue sin resolverse lo que P4 no puede resolver: cargar `match` aún supera un frame con las interrupciones deshabilitadas.

### Paso 11: nombres de longitud máxima

- Build `builds/05-max-names-overlay-length.json`, con un servicio de 32 caracteres, un STUN de 63 y el puerto 65535: TAP 41.930 B, residente 30.861 B, BSS 7.311 B, `headroom_to_stack` 2.276 B.
- El perfil cuesta 113 B más que el LAN. En `80df7c9` el margen del LAN era de 46 B. Que ese perfil no cabía entonces es una deducción de esas dos cifras: no se compiló en `80df7c9`.
- Este build es anterior a un cambio de comentario en `src/memory_map.h`. Su huella de fuentes difiere de la del build final; el código no.

### Build final

- `builds/06-final-lan.json`: TAP 41.828 B, SHA256 `b47db8563f9d618adeee6a4baf0b8aea143007154925933cfeb5ce30a4e26c2e`. Residente 30.748 B (`$6000-$D81B`), BSS 7.311 B (`$D81C-$F4AA`), `headroom_to_stack` **2.389 B**, pila en `$FE00-$FFFF`.
- Frente a `80df7c9`: residente −1.187 B, BSS −988 B, margen de 46 B a 2.389 B.
- Las nueve suites pasan con este build: capas con objetos del cartucho, cliente, red, renderer contra el cliente, v40, interfaz Z80 (47 comprobaciones, pila 143 B, analizador 66 B), listas guardadas, páginas de chat y archivado. `git diff --check` limpio. El TAP está copiado en `build/lan/OuijaZX.tap`.
- FuseX con la ROM 1.4, en un escritorio Win32 privado (`fusex-client-boot.py`, `fusex-client-boot.png`): el TAP final, cargado con `LOAD ""` tras salir del índice de Spectranet, reserva sus 18 páginas y llega a la bienvenida, con el reloj NTP en marcha y el paso «2/3 Finding public address». No pasó de ahí: el STUN de la LAN no estaba en marcha. El chat, el historial y el cambio de overlays no se han ejecutado en FuseX.
- Nada se ha probado en el cartucho: **HW PENDING**. Lo que las pruebas no pueden asegurar es que el cartucho real deje 20 páginas libres por la ruta de carga habitual. Si deja menos de 18, el cliente no arranca; la alternativa es reservar la página de cada chat al abrirlo, como antes.
- Commit en la rama `claude/memory-audit-34361e`, sobre `main` `80df7c9`; sin integrar en `main` ni push.
- Fuera de este trabajo: la demo de CONFIG (`tools/build_config_demo.py`, `specs/mockups/demo_memory.c`) ya no compilaba en `80df7c9`, porque su aserción espera `MEMORY_FRAME_SLOT == 640` y `MEMORY_THEME_SLOT == 96` y el mapa tiene 560 y 76. Estos cambios la alejan más: `STACK_TOP` vale `$10000` y las regiones comparten página. No se ha tocado.
- El bloque de staging (7.585 B) se carga sobre el futuro BSS y debe acabar antes de `$FE00`: hoy acaba en `$F5BD`. Es una cota para el residente, no para la BSS.

### Pila

| Consumidor | Bytes | Cómo se midió |
|---|---:|---|
| Cliente, peor camino de `tools/test_ui.py` | 143 | Centinela en la pila simulada; incluye las direcciones de retorno de las llamadas al cartucho, no lo que el firmware apila dentro |
| Overlay `match`, analizador | 66 | `tools/test_ui.py` |
| IM1 de la ROM | 16 (48K), 20 (ROM 48 de las 128K) | `im1-stack.py`, incluida su dirección de retorno |
| Firmware: `PAGEIN` + `PUSHPAGEB` + `POPPAGEB` + `PAGEOUT` | 8 | FuseX con la ROM 1.4, centinela bajo una pila propia (`fusex-stack.asm`, `fusex-stack.json`); 6 B más que la dirección de retorno |
| Firmware: `PAGEIN` + `RESERVEPAGE` + `PAGEOUT`, y con `FREEPAGE` | 2 | Igual; solo la dirección de retorno |
| Firmware: llamadas XFS, TLS y UDP | Sin medir | Necesitan red real o el cartucho; `build/build.json` sigue con `stack_high_water: NOT MEASURED` |

Suma de lo medido: 143 + 6 + 20 = 169 B de 512 B. No se reduce la reserva porque las llamadas de red del firmware, las más profundas previsibles, no están medidas. Mover la pila a la RAM muerta no compensa: después de los pasos 1 y 2 el mayor hueco libre son 180 B, y `$5B00-$5FFF` es memoria contendida.
