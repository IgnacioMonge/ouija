# Procedencia del código reutilizado

## SpecTalkZX

Origen: repositorio de desarrollo privado `IgnacioMonge/SpecTalkZX-dev`, revisión `e569156cd1a43154f47aec800861d2338b671900`, checkout limpio inspeccionado el 2026-11-04. Esa revisión no está en el repositorio público [IgnacioMonge/spectalkzx](https://github.com/IgnacioMonge/spectalkzx), del mismo autor y con la misma licencia.

Copyright (C) 2026 M. Ignacio Monge Garcia. El proyecto declara **GPL v2.0** en su README y GPL versión 2 en `src/main_build.c` y `src/spectalk.c`. OuijaZX conserva esa licencia en el código derivado; texto completo en [LICENSE](LICENSE). SpecTalkZX reconoce código derivado de BitchZX y trabajo de UART de Nihirash; este incremento no incorpora el driver UART.

| Destino | Fuente | Adaptación |
|---|---|---|
| `src/ui_render.asm` | `asm/spectalk_asm/{10_core_helpers,30_rendering,40_text_numeric_screen,80_ui_runtime}.asm` | Selección de rutinas de pantalla, banner, Ikkle-4 y espera de frame; sin parser IRC ni cargador de overlays. Fuente incrustada; scratch de glifos y caché de fila en BSS propia. El badge de dither se sustituyó en T-21 por `draw_badge` (ver más abajo). |
| `src/ui.c` | `overlay/spectalk_ovl.c:banner_render_ovl`, `src/spectalk.c:print_str64`, `notify` y bucle de notificaciones | Banner residente con nombre OuijaZX y cuatro temas; en el tema1 dibuja el badge Spectranext de T-21. Avisos de 62 caracteres, combinación de dos avisos, entrada de seis caracteres por frame y caducidad de 250 frames. Sin filtrado de sintaxis IRC. |
| `assets/themes.bin` | `src/SPECTALK.DAT`, bytes 298..397 | Cuatro registros originales de 25 bytes; desde T-23, los bytes 6..7 del tema 1 (prompt y entrada) son `$45`/`$47` en lugar de `$29`/`$28`, y el byte 14 (reglas y divisor) es `$47` en lugar de `$05`. El hash de `assets/upstream.json` es el del extracto original. |

El formato empaquetado de la fuente de 64 columnas (3 bytes por carácter, dos filas por byte) y su renderer siguen siendo los de SpecTalkZX; desde T-21 los glifos proceden de Bow Commander.

La fuente **Ikkle-4**, de **Jack Oatley**, figura como dominio público en el bloque `IKKLE-4 FONT DATA` de la fuente original. Se conserva su tabla y atribución; desde T-23 cada glifo ocupa las tres columnas derechas de su celda (desplazado 1 px) y `#`, `%` y `&` son cuadros de 3 px. Desde T-40 el wordmark usa el SVG aportado por el usuario; no se ha creado una mascota gráfica nueva.

[assets/upstream.json](assets/upstream.json) fija la revisión, los segmentos y los SHA256 extraídos. Los hashes de los bloques ASM normalizan finales de línea y espacios finales; las adaptaciones de zonas y parámetros se documentan en la fuente. `tools/test_ui.py` ejecuta los píxeles producidos por el binario Z80.

## Logo Ouija

`assets/ouija.svg`: copia exacta de `ouija_a_suave.svg`, aportado por el usuario el 2026-11-13 con la instrucción de sustituir el texto del banner (SHA256 `50f6391a6976b897361e0d270ef5d2ea4f88f830b025685942012199f0dc2859`). El archivo no declara autor ni licencia adicional; se registra su uso solicitado, sin atribuirle una licencia no acreditada.

`tools/export_logo.py` usa PySide6, ya instalado en el host, para renderizar por separado los cinco paths `letter-*` y generar `assets/logo.bin`: 80×16 px, 1 bit, 10 bytes por línea, 160 B, sin fuente ni rasterizador en el cliente. Por ajuste solicitado por el usuario, se omite `dots`, se alinean las cinco letras a una altura común de 14 px y se coloca la j en su propio espacio, sin que su remate pase bajo la i. Se mantienen las proporciones relativas de ancho entre letras y un hueco entre ellas, dentro de los 74 px útiles. En el raster de 14 px se afinan por dentro las bases de o/u/a de 5 a 3 px, conservando contorno, trazos verticales y línea de base. El SVG original permanece intacto. El bitmap se conserva como fuente del diseño T-40. El cliente v40 usa el logo de su SCREEN$ versionada.

## Fuente de 64 columnas: Bow Commander

Origen: firmware Spectranext 1.3-f844ddb7 (`1.3-f844ddb7-spectranext.uf2`, SHA256 `d61c634c8cf5b3f9ba7dcd70f5289a7e61f7dfd378018b2c2df2777c4a8b95b0`), sistema de archivos embebido, `/sys/browser.tap` (SHA256 `72141c932823cc9601717285970265f4a4f171a301afca900d5ded9f575f9ace`). Su `authors.txt` lo atribuye a **Bow Commander (ZX Spectrum 128k + EsxDos)**, Shrek / MB Maniax, 2026, <https://shrek128.itch.io/bow-commander>. Bloque `bow1` (CODE 32768), desplazamiento `0x752`: 224 glifos 4×8 para los códigos 32..255 (SHA256 `0b17825ed9326dc24cdc6d018c75edf0cc750b643d5689ecf9e28a3c8d955ae8`).

`assets/font64.bin` toma los códigos 32..126, filas 1..6, nibble alto, y añade el punto medio propio de OuijaZX en el código 127. La fuente usa el formato SpecTalkZX (288 bytes, SHA256 `b280e134eafc18543fe7307a0fd7dd31980356fd20fa554bb284f9fd33941bac`). Diferencias heredadas: `0`/`O`, `S`/`5` y `Z`/`2` son idénticos; `\`, `^`, `` ` `` y `~` se dibujan como ✓, ↑, £ y `"`; `|` pierde las filas 0 y 7 de su glifo original.

Uso solicitado por el usuario propietario del workspace el 2026-11-07 («Vamos a usar esta fuente en OuijaZX»). Licencia: dominio público, según declaración del usuario de la misma fecha («Es de dominio publico»). Se conserva la atribución.

## Badge Spectranext

`assets/badge-spectranext.scr`: SCREEN$ aportado por el usuario el 2026-11-07 (SHA256 `d5a5996b089d66da4e19c28dd64dac05eb3cf22c8f46436419306bcc965a350c`). Filas 13..14 (celdas 11..20 y 10..19) pasan a las filas 0..1 del banner, celdas 22..31 y 21..30; desde T-25, celdas 23..31 (sin la décima) y 22..31. `draw_badge` guarda los dos bitmaps de celda y los diez atributos; `tools/test_ui.py` compara los píxeles dibujados con el archivo.

## Navegación de la maqueta: SPX Browser

Referencia: firmware Spectranext beta `beta-1.4-5217bab9-SPECTRAN.EXT` (canal OTA beta, `https://ota.spectranext.net/ota-updates-beta`, SHA256 `5a8f5f415e7701220adda1213fb9c0d6f3aa78f33e8a31b478ba00f949b7e42e`), sistema de archivos embebido, `/sys/SPXBR128.TAP` (SHA256 `80643a54f83c960541de2701e26b4cd5331513796c02aadd385a56d9d0756e33`). Su `authors.txt` lo describe como «SPX Browser», navegador de dos paneles para Spectranext y esxDOS, sin autor ni licencia declarados. Rutinas analizadas: geometría en `SPX CORE` `$9BF8` (SHA256 del bloque `6871666e611e1d74bb432229193e5a6e4537a2f23143665aaf0af4d63738d745`) y dibujo en `SPX VIEW` `$CF79`, banco4 (`6505df28279c6247b9e481f17a7af225ca3569dc2076a7524afad422a572c411`).

`specs/mockups/split-view.c` reimplementa sólo el método: la lista se desplaza de una en una cuando el cursor sale de la ventana; no se copian bytes. Solicitado por el usuario el 2026-11-07 (T-22). T-31 retira el pulgar que `draw_divider` dibujaba con el mismo método, inalcanzable con ocho contactos.

## Spectranext

Autoridad externa [IgnacioMonge/SpectraNext](https://github.com/IgnacioMonge/SpectraNext), revisión `7b5440e0a7e3b79a823c659c86620b797e21520a`, API 0.15.0. `tools/build.py --spectranext RUTA` acepta cualquier checkout que contenga ese commit.

El build extrae los archivos del commit y ejecuta el objetivo `library` del SDK en un directorio temporal. z88dk enlaza las operaciones usadas desde `spectranext.lib` con ABI `sdcc_iy`, incluidos el puente ROM, resolución/TLS, envío por tramos, UDP, identidad y XFS. `build.json` registra los hashes de la extracción, de la biblioteca y de las cabeceras.

OuijaZX aplica `tools/spectranext-save.patch` a esa copia de `driver/spxf_replace.asm`. El verificador usa la ventana de historial que el cliente cede durante el guardado. El parche conserva la licencia MIT del SDK y su SHA256 figura en `build.json`.

`src/match_api.c` implementa el framing HTTP/JSON acotado sobre esos drivers; `src/net.c` utiliza la API pública ya existente, sin copiar el controlador MATCH ni crear otro servicio. El socket UDP propio conserva las conversaciones durante el reanuncio. `src/history.c` guarda el historial de sesión (12 chats × 128 filas empaquetadas a 6 bits, una página de 4 KiB en la SRAM del cartucho por chat) sin escribirlo en XFS; favoritos, bloqueados, ajustes y nombres persisten en el slot 0 de XFS mediante `spxf_replace_atomic`. Slot 0 debe corresponder a XFS local. No se atribuyen autenticación de identidad, cifrado P2P ni RAM física al servicio o a esa selección de slot.

Copyright (c) 2026 M. Ignacio Monge García. El commit fijado declara licencia MIT para el código original del SDK. El conjunto `build/native` conserva el texto de esa revisión en `SpectraNext-LICENSE.txt`.

### Recursos web de Spectranext

`tools/pages.py` usa `tools/package_resource.py` y `tools/build_installer.py` de [IgnacioMonge/SpectraNext](https://github.com/IgnacioMonge/SpectraNext), revisión `fd0eb45`, para generar el sitio de GitHub Pages. El `boot.zx` remoto, `OUIJA.ZX`, `OUIJA.INS` y el formato `SPXI` de `OUIJA.PKG` son código generado por el SDK, con la licencia MIT de esa revisión, cuyo texto no cambia desde `7b5440e`. Las letras del panel del instalador son glifos de Ikkle-4 de Jack Oatley, ya atribuida arriba. La raíz del sitio y `install/` llevan `LICENSE` (GPL-2.0) y `SpectraNext-LICENSE.txt` (MIT) fuera de `index.txt`.

## NetChessZX / Shatranj

Origen: repositorio de desarrollo privado `IgnacioMonge/NetChessZX`, revisión `66150ddd79244ec2b909ad75013b63ff0fb5de6b`, GPL v2 según README y LICENSE. Esa revisión no está en el repositorio público [IgnacioMonge/shatranj](https://github.com/IgnacioMonge/shatranj), del mismo autor y con la misma licencia. Los archivos reutilizados coinciden con esa revisión; hay cambios ajenos en otras partes del checkout que OuijaZX no modifica.

- `src/spectrum/overlay/match_picker.inc`: campos de ancho fijo, caché de filas y selección incremental del lobby; la pantalla compartida selecciona mediante atributos del panel izquierdo.
- `asm/spectrum/taboption.asm` y `timer_roll.asm`: motor original de opciones y animación Ikkle, descriptor fijo `taboption_menu` y callbacks OuijaZX; desde T-25, cinco pestañas (STATUS, USERS, THEME y las directas CONFIG y ABOUT) con etiquetas de 6 caracteres: producto por 6 en `taboption_label_ptr`, caché y tira de glifos de 6+8 bytes, pestañas cada 8 columnas, `_ui_menu_counts` exportado y `ui_menu_toggle`, propio de OuijaZX, que reescribe en RAM las etiquetas de las opciones binarias antes de abrir el menú. Se conservan recorridos y caché; desde T-23 las pestañas empiezan en la columna 0 y el cursor invierte un rectángulo alineado a la columna par de cada pestaña; los puntos de bombeo atienden la conexión del cliente entre fases. Desde T-27 el texto queda un píxel a la derecha de sus celdas: `tr_paint` rota cada fila y una celda impar termina en el bit 7 del byte siguiente, `tab_shift` (propio de OuijaZX) desplaza igual los nombres y el cursor invierte x = 4·col..4·col+4·len+2.
- Cursor de la barra derivado de `asm/ula/panel_draw.inc`. No se incorpora el motor de ajedrez ni MATCH como autenticación.

Las adaptaciones están en `src/ui.c`, `src/ui_render.asm` y callbacks de `src/app.c`. El mapa verifica que los alias de estado apuntan a BSS; las pruebas ejecutan el menú enlazado, el despacho y la preservación del chat. `assets/upstream.json` conserva hashes de fuentes.

## Scroll y sesión

`_scroll_main_zone` de SpecTalkZX se adapta en v40 al chat en filas 5..16, columnas físicas (bytes) 1..21 (21 celdas interiores; columnas de 64 caracteres 3..43): copia por fila y scanline, incluidos cruces de tercios, y atributos. Desde T-26 desplaza en ambos sentidos, mueve con el panel la caché de texto del chat y no limpia la fila que entra: su texto y su caché siguen coincidiendo y el código C sólo reescribe lo que cambia. Desde T-36 sube de una vez las filas que pide (1..11 en las 12 filas de v40), para que un mensaje de varias filas desplace el panel una sola vez. No toca lista, banner, contexto ni entrada; conserva IX/IY/SP e IFF. La regla de ajuste de texto conserva corte por último espacio y corte duro para palabras largas, ahora a 40 caracteres. Framing y bombeo siguen el patrón del backend existente, con parser propio acotado; no se importa IRC.

## Herramientas

La maqueta `specs/mockups/split-view.c` enlaza la revisión histórica de `src/ui_render.asm` que fija `tools/build_mockup.py`: fuente, teclado, Ikkle, badge y taboption ya atribuidos arriba. Conserva el banner de `src/ui.c` y los patrones LED/sobre de SpecTalkZX, con posiciones propias del panel dividido. GPL-2.0-only; no enlaza el SDK Spectranext ni incorpora código adicional de los orígenes. `build/mockup-build.json` fija los hashes usados.

Paginación de la maqueta: comportamiento adaptado a C desde `NetManZX@95394d6c3eafc5d45709744c9078e6f13b57b4f4`, `src/spectranext/ui.asm:657` (indicadores) y `:944` (cursores y páginas). El origen identifica a Ignacio Monge Garcia y declara `License: MIT` en su pantalla About (`:1856`); archivo SHA256 `061500e89c7561c304ff09b50816b9612473364eeddf577d48bd7c95b88cb195`. Se inspeccionó limpio y queda intacto. Se conserva la lógica de offset/límites con18filas en vez de11; no se enlazan su ABI ASM, firmware, UART, buffers de escaneo ni dependencias Next. Las flechas se dibujan en celdas propias8×8 usando el renderer de OuijaZX.

Desde T-22 el cursor de la maqueta desplaza la lista de una en una, como el SPX Browser (sección anterior), y las teclas de página mueven la ventana15filas; de NetManZX quedan las flechas sólo hacia contactos ocultos. Se retira el contador de páginas.

Compilación: z88dk ya instalado, `+zx`, SDCC `sdcc_iy`. Pruebas: paquetes locales `z80` y Pillow; no se añaden al programa del Spectrum. `LICENSE` procede del texto oficial de GNU GPL v2, descargado de `https://www.gnu.org/licenses/old-licenses/gpl-2.0.txt`.

## FuseX

Origen: `https://github.com/speccytools/fusex`, etiqueta `1.10.0-fusex-0.8`, commit `8af56cc309c3376e2acaa9bbbe4a08a89e165ae9`, GNU GPL v2 (`COPYING`). OuijaZX no incorpora su código: `tools/fusex/fusex-1.10-spectranext-dns-sni-cache.patch` modifica `peripherals/nic/spectranext_controller.c` para que `SPECTRANEXT_CMD_DNS_GETHOSTBYNAME` registre el nombre en la caché SNI con `dns_response_hostname_identified`, la función que ya usa `dns_processor.c`. `fusex-1.10-macos-sdl2-ui.patch` corrige la selección de menú y guardado entre Cocoa y SDL2 en `ui.c`/`uimedia.c`, conservando sus implementaciones. `tools/build_fusex.py` clona esa etiqueta con `libspectrum`, `mbedtls` y `libssh2`; usa `build_win32.sh` en Windows o los autotools y makefiles existentes con SDL2 en macOS. Conserva `COPYING` en la app local; fuentes, dependencias y resultado quedan en `build/`, fuera del repositorio. También copia allí la flash Z80, la página del controlador y la ROMFS del firmware Spectranext `1.4-5217bab9`, desempaquetadas por la herramienta canónica en SpectraNext o en el build local; el repositorio no las incorpora. El perfil macOS y su cargador XFS reutilizan `prepare_fusex_profile` de SpectraNext. El usuario controla el escritorio y las pruebas en FuseX.

Teclado: lector compacto `_in_inkey` y tabla de 120 bytes de `80_ui_runtime.asm`, más `_read_key` de `70_input_lookup.asm` de SpecTalkZX. Sustituyen el lector genérico y la repetición casera; conservan BREAK, cursores, Delete, supresión del cambio de mayúscula al soltar Shift y debounce del 0 tras Delete. Tres bytes de estado propios; pruebas con puertos de teclado emulados.

Barra inferior: límites y composición de `draw_status_bar_real`/`sb_build_status` adaptados de SpecTalkZX; `sb_append` reutilizado en ASM y patrones del indicador y sobre de `src/inbox.c` dibujados desde `src/ui.c`. La composición sustituye canales IRC por contactos sin incorporar IRC. Reloj con muestras NTP validadas por origen y nonce y avance nominal de 50Hz entre muestras; NTP no está autenticado y no se simula un RTC del cartucho.


## Pantalla v40 y ZX0

La fuente visual es el SCREEN$ de 6912 bytes aprobado por el autor de OuijaZX. Se conserva íntegro en `assets/ui-v40.screen`. El cliente usa el logo de ese SCREEN$ y un marco extraído sin los datos de la conversación. El SVG T-40 y el badge T-21 documentados arriba corresponden al diseño anterior.

El build utiliza el compresor ZX0 de z88dk y enlaza `asm_dzx0_standard` para descomprimir el marco en la memoria de vídeo. ZX0, copyright © 2021 Einar Saukas, licencia BSD de tres cláusulas. Texto de la licencia distribuido con z88dk:

> BSD 3-Clause License
>
> Copyright (c) 2021, Einar Saukas
> All rights reserved.
>
> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are met:
>
> 1. Redistributions of source code must retain the above copyright notice, this
>    list of conditions and the following disclaimer.
>
> 2. Redistributions in binary form must reproduce the above copyright notice,
>    this list of conditions and the following disclaimer in the documentation
>    and/or other materials provided with the distribution.
>
> 3. Neither the name of the copyright holder nor the names of its
>    contributors may be used to endorse or promote products derived from
>    this software without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
> AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
> IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
> DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
> FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
> DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
> SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
> CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
> OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
> OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
