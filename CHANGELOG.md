# Changelog

Cambios relevantes de OuijaZX. El proyecto todavía no tiene una versión publicada.

## [Unreleased]

### Added

- Tema 1: la línea de entrada pasa a papel negro con texto blanco brillante y prompt cian brillante; las reglas de 1 px y el divisor son blancos; las pestañas del `taboption`, los avisos de la fila 2, su cursor y el texto de la barra de estado pasan a negro. En todos los temas, `(n/8)` usa el color de `CONTACTOS`.
- Nombre oficial **OUI-JA!** en el banner (`OUI-JA! - SPECTRANEXT MESSENGER`, a 1 px del borde; tema 4: `OUI-JA!` centrado). Las pestañas del `taboption` también empiezan a 1 px del borde; el texto Ikkle-4 se ve 1 px más a la derecha y el cursor del menú conserva sus márgenes. OuijaZX sigue siendo el nombre de desarrollo del repositorio, los binarios, los ficheros XFS y el servicio MATCH.
- CHAT > OLVID libera una ranura y descarta su conversación/borrador; bloqueado mientras ese contacto espera ACK. Conserva la preferencia de favorito y los demás enlaces; un anuncio posterior puede volver a incorporarlo. La maqueta fija muestra «Solo en cliente».
- Maqueta TAP interactiva de pantalla compartida: 24 contactos ficticios con paginación, chat lateral, estados gráficos, sobres parpadeantes, borradores separados y taboption oculto hasta EDIT. Renderer compartido actual, fuente y cuatro temas existentes; sin red ni SDK, con fuentes, build reproducible y pruebas del binario Z80.
- Concepto inicial de mensajería para Spectranext con lobby, presencia y conversaciones privadas.
- Handoff, dossier de producto, criterios propuestos y primeras tareas para continuar el desarrollo.
- Propuesta original de Gemini y referencias a las bases técnicas de SpecTalkZX y NetChessZX/Shatranj.
- Cliente Spectranext con lobby, estados, favoritos, ocho conversaciones, borradores separados, historial circular y scroll; banner, cuatro temas y avisos Ikkle-4 de SpecTalkZX.
- Lector de teclado original de SpecTalkZX, con BREAK, cursores, borrado y repetición; barra inferior con identidad, conversación, conectados, reloj e indicador de conexión.
- Selector y `taboption` de NetChessZX con las acciones fuera del historial y la entrada; dibujo incremental y pantalla inactiva en reposo.
- Descubrimiento y emparejamiento mediante MATCH público de Spectranext, sin servidor OuijaZX: HTTPS para el lobby y enlaces UDP directos que se conservan al reanunciar presencia.
- Acuses del destinatario vinculados a UUID, endpoint y secuencia, deduplicado y reintento acotado. La línea de entrada se vacía al enviar; si no llega confirmación o el envío falla, el texto vuelve a ella salvo que ya se haya empezado otro borrador.
- Historial temporal en XFS y favoritos locales mediante reemplazo atómico del SDK; reloj NTP.
- Laboratorio con FuseX del backend Spectranext, API pública, dos peers sin eco y fixture STUN local reutilizada de NetChessZX.
- Build TAP con SDK externo fijado, registro de memoria/hashes, pruebas HTTP, almacenamiento, cliente, transporte y binario Z80; atribución y licencia del código derivado.

### Changed

- Cliente y maqueta usan la fuente de 64 columnas de Bow Commander (Shrek / MB Maniax), extraída del firmware Spectranext 1.3-f844ddb7, en el formato empaquetado existente; licencia sin localizar, pendiente antes de redistribuir. `0`/`O`, `S`/`5` y `Z`/`2` comparten glifo y `\`, `^`, `` ` `` y `~` se dibujan como ✓, ↑, £ y `"`.
- El badge del banner (tema1) pasa a ser la franja Spectranext del diseño `assets/badge-spectranext.scr`, alineada a la derecha en las filas0..1; `tools/test_ui.py` la compara píxel a píxel. Residente −77B, BSS sin cambios.
- Simplificación Z80: conversores hex/decimal compartidos, mezcla de entropía común y reloj único en el modelo; retirados textos/campos MATCH sin consumidor y restos sin uso. Se conserva la validación de entrada UDP/JSON y HTTP409.
- Al añadir una fila al chat visible se usa el texto ya en RAM: cero lecturas XFS adicionales por fila. Los ACK siguen leyendo sólo la fila cuyo marcador cambia.
- Rediseño de pantalla compartida **Mockup 1 (Shatranj Split-View Coherente)** en cliente y maqueta: barra superior de NetChessZX permanente en fila2 con4grupos `taboption` reales (`CHAT: NUEVO/FAVOR/BORRA/VIVO/OLVID`, `ESTAD: DISPO/AUSEN/OCUPA`, `RED: CONEC/DESCO`, `TEMA: UNO/DOS/TRES/ALTO`) sin texto informativo fijo (`EDIT:MENU` retirado) y con avisos Ikkle deslizantes a la derecha, conservando la línea blanca bajo el banner; cabeceras de sección en fila3 (`CONTACTOS   (n/8)` a la izquierda y nombre del par alineado a la derecha junto al icono de estado en celda31, en la fuente de 64 columnas una línea más abajo; indicadores `*`/`^` en `ikkle-4` en `col64=22/24`; sin texto de estado redundante); reglas horizontales de1px en fila4 (`x=0..71` y `x=81..255`) y divisor vertical equidistante en celda9 (`x=76`, `y=26..165`, sin tocar ninguna línea horizontal); contactos en filas5..19 (`LOBBY_ROWS=15`, los ocho contactos en una página; la maqueta conserva la paginación de sus24contactos ficticios); chat de 15 filas en filas 5..19 (`columnas22..63`; la maqueta conserva 16), barra de estado SpecTalkZX a ancho completo en fila21 y editor SpecTalkZX de64columnas a ancho completo en filas22..23 (`theme_attrs[7]` con prompt `> ` en `theme_attrs[6]`). Los envíos pendientes muestran `< ` en amarillo (sin el carácter `?` transitorio) y pasan a `< ` en verde al recibir el ACK (`<!` en rojo si falla).
- Editor de línea con cursor desplazable por contacto (`CS+5`/`CS+8`), inserción y borrado intermedios con cursor subrayado en scanline7, respuesta rápida `CS+2` (`TAB` al último contacto con mensajes no leídos o alternancia con la conversación previa) y atajos directos de historial (`CS+3`/`SS+Q` arriba, `CS+4`/`SS+W` abajo, `SS+I`/`SS+E` `VIVO`).
- Optimizaciones de rendimiento en almacenamiento, red y vídeo: asignación secuencial bajo demanda en `src/history.c` (`0` escrituras XFS en `history_init` y `0` lecturas XFS en ranuras no escritas), petición HTTP coalescida en una única llamada `spxn_send_all` y copia del cuerpo por tramos con `memcpy` en `src/match_api.c`, y actualización in-place del marcador `<?`/`<`/`<!` (`dirty_row`/`dirty_mark`) con una sola lectura XFS al confirmar o fallar un envío.
- El scroll y las actualizaciones del cliente quedan limitados al panel o carácter afectado; se conserva la lista durante recepción, scroll y cambio de chat. Entrantes `>`, salientes `<` y marcas breves de pendiente/fallo sustituyen las cabeceras de autor separadas. Se mantienen ACK, reintentos XFS, borradores e historial por contacto; builds de cartucho y laboratorio con pruebas CPU y memoria registradas.
- Protocolo P2P incompatible con builds anteriores: los mensajes `M` del cliente y de los peers de laboratorio llevan una sesión de emisor de4bytes antes del texto, y la entrega se identifica por (sesión, ID).
- Residente −1.690B frente a T-17 en ambas variantes (laboratorio36.129B; cartucho35.809B), 958B de residente menos en T-19, incluidos63B de BSS: `app_peer` confía en la validación de serial de `match_api`, literales repetidos compartidos, envío HTTP con una sola salida de error, rutinas ASM de caracteres grandes fusionadas y relleno del panel de chat simplificado, sin la acción `LEAVE` que nunca se usaba.
- Los avisos caben en las39columnas disponibles; se acortan los que no cabían y el de socket UDP perdido remite a `RED > CONEC`.
- `tools/archive.py` archiva cada variante como conjunto completo (TAP, `CODE.bin`, mapa, configuración, `build.json`, `ui-tests.json`) sólo si las pruebas CPU certifican ese build, y verifica todos los hashes.
- Dossier con contrato de mensajes, límites medidos y cobertura separada de CPU, laboratorio, TLS y hardware.
- Evidencia host/CPU de las variantes actuales de cartucho y laboratorio, separada de las pruebas históricas de FuseX con API pública; pendientes manuales y físicos explícitos.

### Fixed

- `tools/archive.py` sólo acepta `lab`/`native`, verifica el destino dentro de `build/` y prepara/verifica el conjunto temporal antes de sustituirlo mediante renombrado; los fallos conservan el conjunto anterior (en una ruta de recuperación indicada si también falla rollback).
- La carga de favoritos completa las lecturas cortas; error, EOF prematuro o longitud imposible bloquean sobrescrituras. Una apertura fallida permite crear el primer archivo y un contenido completo inválido permite repararlo, según la limitación del firmware para distinguir archivo ausente de fallo de apertura.
- La sesión del emisor se genera al transmitir el primer `M` con el UUID real del enlace, también si se envía desde el lobby; los reintentos mantienen la sesión.
- BORRA reinicia una recepción parcial para que el reintento guarde el mensaje completo.
- En `src/app.c` (`app_key`), pre-decrementar `cur` antes de `memmove` en `Delete` (`key == 12`) evita el defecto de generación de código de SDCC (`--opt-code-size`) que truncaba el byte alto `H` al evaluar `(c->draft + cur) - 1`.
- En `src/ui.c` y `specs/mockups/split-view.c`, `colour`, `draw_context`/`header` y `draw_lobby`/`draw_envelope` preservan el papel y el bit `BRIGHT` de cada zona en los cuatro temas y sólo colorean la celda8 cuando hay un sobre visible, eliminando bloques `BRIGHT` espurios en los temas2y3.
- `tools/build.py` extrae los archivos del SDK desde `git show <SDK_REVISION>:driver/<archivo>` para no depender del `HEAD` activo en el repositorio vecino `SpectraNext` ni modificar su árbol.
- Si el guardado XFS falla a mitad de un envío multilínea, la primera fila ya escrita pasa a `<!` en vez de quedar huérfana como `<?`; se conserva el borrador para reintentar.
- Las respuestas `PEERS` del lobby descartan entradas individuales con `name` incompatible (más de23caracteres, UTF-8 o escapes no imprimibles) sin rechazar la lista completa; el emparejamiento directo (`PAIR`) mantiene el rechazo estricto.
- `tools/test_net.py` y `tests/test_net.c` cubren las variantes con y sin `--name`, incluido el respaldo `SPXINFO_STRING_MATCH_NAME`, el saneado de caracteres y el fallback al serial.
- Si se pierde el ACK y el par vuelve a emparejar (o nos reconectamos) antes del timeout de envío, el receptor reconoce el reintento por (sesión, ID) y emite `A` sin duplicarlo en el historial. Un par con sesión nueva entrega aunque repita ID y texto: antes, un hash de8bits podía confirmar con `A` un mensaje nuevo sin guardarlo.
- Al cambiar de contacto, un `< ` pendiente ya no conserva el verde de una fila confirmada, ni al revés: se reescribe el atributo del marcador aunque coincidan los glifos.
- Una escritura de historial interrumpida a mitad de fila ya no deja texto nuevo mezclado con el anterior; la fila se lee como «Historial no disponible».
- Marcar o desmarcar un favorito sin conexión se guarda en `/OUIJAZX.FAV` y persiste tras reiniciar; si slot0 no estaba disponible al cargar los favoritos, no se reescribe el archivo.
- Los avisos largos ya no invaden las pestañas `CHAT / ESTAD / RED / TEMA`.
- Los conjuntos archivados de laboratorio y cartucho ya no mezclan un TAP nuevo con mapa, `CODE.bin` o configuración anteriores.
- Con el anillo de32filas lleno y la lectura en el tope (`scroll == 16`), la llegada de una fila nueva refresca `UI_CHAT` para no dejar en pantalla la fila expulsada ni saltar dos líneas al bajar.
- Si un mensaje ya salió por UDP (`message_wire`) y el enlace caduca antes del ACK, un HTTP `409` posterior al reintentar `SELECT` conserva el estado `<?` (entrega desconocida) en lugar de marcarlo como `<!` (fallo conocido antes de enviar).
- Un error HTTP en `COMPLETE` libera `pair_slot` y rota `instance` aunque el código no sea `409`; un `PAIR` rechazado rota `instance` y respeta el freno `notified`; un `409` en `SELECT` emite únicamente el aviso de contacto ocupado sin concatenar el de fallo general de MATCH.
- Las respuestas HTTP `4xx`/`5xx` de MATCH sin cuerpo o con cuerpo no JSON/error largo se entregan como `MATCH_REPLY_ERROR` conservando el código HTTP, en lugar de descartarse como fallo de transporte `-1`.
- Las filas vacías o de continuación en el chat conservan el atributo base `theme_attrs[5]` en la celda del marcador (columna física 11), evitando activar `BRIGHT` sobre el papel en temas claros tras un scroll, y `app_peer` omite `ui_render` cuando el contacto anunciado no cambia.
- Se eliminan de `src/ui_render.asm` y `src/ui.h` 536B de código residente y 10B de BSS heredados que no tenían llamadas (`_notif_clear`, `_notif_draw`, `_print_line64_fast`, `_print_status_left54_fast`, `_draw_indicator`, `_inbox_draw`, `_lobby_cursor`, `blank_glyph`, `_taboption_set_menu`, `taboption_menu_ptr`, `_netchesszx_setup_nav_key_alias`, `alto_clear_old_separator`, `_plf_*` y saltos redundantes en `_sb_append`), sincronizando `specs/mockups/split-view.c`, `THIRD_PARTY.md` y `assets/upstream.json`.
- Cliente y maqueta encadenan los mensajes sin filas vacías artificiales, mantienen los colores de entrada del tema y conservan la línea blanca bajo el banner con taboption. El dibujo actualiza sólo los caracteres, atributos o iconos que cambian; reconstrucción completa únicamente al arrancar o cambiar de tema, con límites de escrituras de vídeo comprobados en Z80.
- Las consultas del lobby reutilizan HTTPS cuando el framing y el servidor lo permiten; evita repetir TLS en cada consulta y reconecta ante cierre, error o datos inesperados.
- Una recepción con escritura XFS fallida reanuda las filas pendientes sin duplicar las ya guardadas; el avance se descarta al cambiar de sesión.
- Los mensajes UDP rechazan NUL y cualquier byte no imprimible en todo el payload, antes de guardar o emitir un ACK.
- Caducar un enlace conserva cuerpo, instancia e ID de una petición HTTPS pendiente durante sus reintentos; antes de enviarla permite volver a anunciar presencia.
- Los peers de laboratorio confirman recepción sin generar eco; envío y recepción no sustituyen el contenido de la barra inferior.
- Recibos antiguos, de otro contacto o de un emparejamiento anterior no confirman mensajes nuevos; un fallo de selección pendiente no cancela el envío a otro contacto.
- Compatibilidad con los defectos de caché SNI y drenaje CLOSE_WAIT de FuseX 0.8, sin modificar el emulador ni desactivar TLS.
