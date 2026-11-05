# Procedencia del código reutilizado

## SpecTalkZX

Origen: [IgnacioMonge/SpecTalkZX-dev](https://github.com/IgnacioMonge/SpecTalkZX-dev), revisión `e569156cd1a43154f47aec800861d2338b671900`, checkout limpio inspeccionado el 2026-11-04.

Copyright (C) 2026 M. Ignacio Monge Garcia. El proyecto declara **GPL v2.0** en su README y GPL versión 2 en `src/main_build.c` y `src/spectalk.c`. OuijaZX conserva esa licencia en el código derivado; texto completo en [LICENSE](LICENSE). SpecTalkZX reconoce código derivado de BitchZX y trabajo de UART de Nihirash; este incremento no incorpora el driver UART.

| Destino | Fuente | Adaptación |
|---|---|---|
| `src/ui_render.asm` | `asm/spectalk_asm/{10_core_helpers,30_rendering,40_text_numeric_screen,80_ui_runtime}.asm` | Selección de rutinas de pantalla, banner, badge, Ikkle-4 y espera de frame; sin parser IRC ni cargador de overlays. Fuente incrustada; scratch de glifos y caché de fila en BSS propia. |
| `src/ui.c` | `overlay/spectalk_ovl.c:banner_render_ovl`, `src/spectalk.c:print_str64`, `notify` y bucle de notificaciones | Banner residente con nombre OuijaZX; mismo badge y cuatro temas. Avisos de 62 caracteres, combinación de dos avisos, entrada de seis caracteres por frame y caducidad de 250 frames. Sin filtrado de sintaxis IRC. |
| `assets/font64.bin` | `src/SPECTALK.DAT`, bytes 10..297 | Fuente empaquetada original, 288 bytes sin modificación. |
| `assets/themes.bin` | `src/SPECTALK.DAT`, bytes 298..397 | Cuatro registros originales de 25 bytes sin modificación. |

La fuente **Ikkle-4**, de **Jack Oatley**, figura como dominio público en el bloque `IKKLE-4 FONT DATA` de la fuente original. Se conserva su tabla y atribución. El wordmark usa la fuente del propio programa; no se ha creado ni aprobado una mascota gráfica nueva.

[assets/upstream.json](assets/upstream.json) fija la revisión, los segmentos y los SHA256 extraídos. Los hashes de los bloques ASM normalizan finales de línea y espacios finales; las adaptaciones de zonas y parámetros se documentan en la fuente. `tools/test_ui.py` ejecuta los píxeles producidos por el binario Z80.

## Spectranext

Autoridad externa: `C:/dev/SpectraNext`, revisión `766095a71b72f19ec0efd5635c3d150d6b6bdb83`, API 0.12.0. Se puede indicar otro checkout de esa revisión con `tools/build.py --spectranext RUTA`.

Se enlazan `driver/spxn.c` y `driver/spxn_rom.asm`; se incluyen `spxn.h`, `spxn_internal.h` y `spxn_rom.h`. El build comprueba revisión y ausencia de modificaciones en esos archivos, los prepara en `build/sdk` y compila allí para mantener intacta la autoridad. Se añaden `spxresolve`, `spxtls`, `spxn_stream`, `spxudp`, `spxinfo`, `spxf` y `spxf_replace.asm`: resolución, TLS/SNI, envíos parciales, UDP de estado propio, identidad y archivos XFS. API MATCH pública por HTTPS también en laboratorio; no hay fallback a HTTP.

`src/match_api.c` implementa el framing HTTP/JSON acotado sobre esos drivers; `src/net.c` utiliza la API pública ya existente, sin copiar el controlador MATCH ni crear otro servicio. El socket UDP propio conserva las conversaciones durante el reanuncio. `src/history.c` usa XFS temporal para evitar reservar 16KB de historial en el Spectrum; favoritos usan el reemplazo atómico del SDK. Slot0 debe corresponder a XFS local. No se atribuyen autenticación de identidad, cifrado P2P ni RAM física al servicio o a esa selección de slot.

No se ha localizado una declaración de licencia en README, docs ni driver de esa revisión. La reutilización local fue solicitada expresamente por el usuario propietario del workspace; no se asigna a esos archivos una licencia inferida. Confirmar su licencia antes de redistribuir los binarios enlazados. No se versiona una copia del SDK.

Revisión del 2026-11-05: los 17 archivos fijados siguen sin declaración localizada y los metadatos del repositorio de origen no identifican una licencia. Cierre pendiente: obtener una licencia o autorización de redistribución aplicable a esa revisión y registrar su procedencia; no trasladar automáticamente la GPL del cliente al SDK.

## NetChessZX / Shatranj

Origen: `C:/dev/NetChessZX`, revisión `66150ddd79244ec2b909ad75013b63ff0fb5de6b`, GPL v2 según README y LICENSE. Los archivos reutilizados coinciden con esa revisión; hay cambios ajenos en otras partes del checkout que OuijaZX no modifica.

- `src/spectrum/overlay/match_picker.inc`: campos de ancho fijo, caché de filas y selección incremental del lobby.
- `asm/overlay/direct/match_picker.asm`: cursor XOR de la primera interfaz; la pantalla compartida selecciona mediante atributos del panel izquierdo.
- `asm/spectrum/taboption.asm` y `timer_roll.asm`: motor original de opciones y animación Ikkle, descriptor CHAT/YO/TEMA y callbacks OuijaZX. Se conservan recorridos y caché; los puntos de bombeo atienden la conexión del cliente entre fases.
- Cursor de la barra derivado de `asm/ula/panel_draw.inc`. No se incorpora el motor de ajedrez ni MATCH como autenticación.

Las adaptaciones están en `src/ui.c`, `src/ui_render.asm` y callbacks de `src/app.c`. El mapa verifica que los alias de estado apuntan a BSS; las pruebas ejecutan el menú enlazado, el despacho y la preservación del chat. `assets/upstream.json` conserva hashes de fuentes.

## Scroll y sesión

`_scroll_main_zone` de SpecTalkZX se adapta al historial en filas4..19, columnas físicas11..31: copia por fila y scanline, incluidos cruces de tercios, atributos y limpieza de la última fila. No toca lista, banner, contexto ni entrada; conserva IX/IY/SP e IFF. La regla de ajuste de texto conserva corte por último espacio y corte duro para palabras largas, ahora a40caracteres. Framing y bombeo siguen el patrón del backend existente, con parser propio acotado; no se importa IRC.

## Herramientas

La maqueta `specs/mockups/split-view.c` enlaza directamente `src/ui_render.asm`: fuente, teclado, Ikkle, badge y taboption ya atribuidos arriba. Conserva el banner de `src/ui.c` y los patrones LED/sobre del ASM, con posiciones propias del panel dividido. GPL-2.0-only; no enlaza el SDK Spectranext ni incorpora código adicional de los orígenes. `build/mockup-build.json` fija los hashes usados.

Paginación de la maqueta: comportamiento adaptado a C desde `NetManZX@95394d6c3eafc5d45709744c9078e6f13b57b4f4`, `src/spectranext/ui.asm:657` (indicadores) y `:944` (cursores y páginas). El origen identifica a Ignacio Monge Garcia y declara `License: MIT` en su pantalla About (`:1856`); archivo SHA256 `061500e89c7561c304ff09b50816b9612473364eeddf577d48bd7c95b88cb195`. Se inspeccionó limpio y queda intacto. Se conserva la lógica de offset/límites con18filas en vez de11; no se enlazan su ABI ASM, firmware, UART, buffers de escaneo ni dependencias Next. Las flechas se dibujan en celdas propias8×8 usando el renderer de OuijaZX.

Compilación: z88dk ya instalado, `+zx`, SDCC `sdcc_iy`. Pruebas: paquetes locales `z80` y Pillow; no se añaden al programa del Spectrum. `LICENSE` procede del texto oficial de GNU GPL v2, descargado de `https://www.gnu.org/licenses/old-licenses/gpl-2.0.txt`.

`tools/run_lab.py` importa las funciones existentes de `SpectraNext/tools/dev.py` para preparar el perfil y abrir FuseX. Ensayos anteriores usaron `NetChessZX/tools/fusex_ctl.py` y `computer-use`. En T-13 se ejecutan únicamente pruebas host/CPU; el usuario controla el escritorio y FuseX. Estos módulos externos no se copian ni modifican.

Teclado: lector compacto `_in_inkey` y tabla de 120 bytes de `80_ui_runtime.asm`, más `_read_key` de `70_input_lookup.asm` de SpecTalkZX. Sustituyen el lector genérico y la repetición casera; conservan BREAK, cursores, Delete, supresión del cambio de mayúscula al soltar Shift y debounce del 0 tras Delete. Tres bytes de estado propios; pruebas con puertos de teclado emulados.

Barra inferior: límites y composición de `draw_status_bar_real`/`sb_build_status` adaptados de SpecTalkZX; renderer `print_status_left54_fast`/`print_line64_fast`, `sb_append`, patrones/blit del indicador y sobre de `src/inbox.c` reutilizados. La composición sustituye canales IRC por contactos sin incorporar IRC. Reloj con muestras NTP validadas por origen y nonce y avance nominal de 50Hz entre muestras; NTP no está autenticado y no se simula un RTC del cartucho.
