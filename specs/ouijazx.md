# OuijaZX: dossier de producto

Decisión T-17 del usuario (2026-11-06): «El MOCKUP 1 es EXACTAMENTE lo que estaba buscando. Qué crack. Ponte con todo: 1, 2 y 3 (rendimiento)». Se integra en `codex/ui-editor` el layout **Mockup 1 (Shatranj Split-View Coherente)**, el editor de línea con cursor de SpecTalkZX y atajos directos, las tres optimizaciones de rendimiento (asignación XFS secuencial bajo demanda, envío HTTP coalescido y parser `memcpy` en bloque, y actualización in-place de marcadores ACK/fallo sin releer las16filas de XFS) y los ajustes de la revisión en FuseX (`taboption` de4grupos `CHAT / ESTAD / RED / TEMA` sin texto informativo en fila2, cabeceras de fila3 y paginación de fila20 en `ikkle-4`, y divisor vertical equidistante en `x=76`, `y=26..165` sin tocar las líneas horizontales). Los intentos previos rechazados de T-15/T-16 permanecen archivados en `build/gui-rejected-T15-T16-20261106-130025`. Host y30checks CPU PASS en cartucho y laboratorio (pila ejercitada150/512B) y maqueta PASS (pila121/512B). FuseX no se ha abierto ni automatizado por el agente. HW PENDING.

Decisión posterior del usuario (2026-11-06), tras la auditoría Z80: «Sí, elimínala. Y todo lo demás, y usa esta auditoria shrink-z80 de Codex tambien [...] Quiero dejar Ouija limpia y al nivel del resto de mis aplicaciones. No te detengas hasta terminar con todo.» Autoriza T-18 en la rama `codex/z80-cleanup`, creada sobre el árbol T-17 de `codex/ui-editor` sin tocar ese checkout: se retira la paginación inerte del lobby del cliente (la maqueta la conserva) y se corrigen los cinco defectos de la auditoría de Codex y los hallazgos craft de la auditoría Z80.

Fecha de inicio: 2026-11-04.
Decisión T-19 (2026-11-06): aplicar el lote de hallazgos X-1..3, A-1..2, P-1 y C-1..7 aportado por el usuario; A-1 resuelto mediante «Añadir Olvidar contacto al menú». A-3 (un envío global) y P-2 (medidas físicas antes de optimizar selección/primera escritura) quedan como observaciones, sin cambios. Base `072305f`, rama de implementación `codex/ui-editor`. Original y disposición por hallazgo en [registro T-19](../work/external-audits/t19/registro.md).
Decisión T-20 del usuario (2026-11-07): «Vamos a usar esta fuente en OuijaZX. Además, quiero que sustituyas el badge de la derecha por este». Sustituye la fuente de64columnas por la de Bow Commander extraída del firmware Spectranext1.3-f844ddb7 y el badge del banner por el SCREEN$ aportado (`assets/badge-spectranext.scr`). Rama `codex/spectranext-font-badge` sobre `063c087`. Licencia de la fuente sin localizar: pendiente antes de redistribuir.

Stage: verify (M2/T-20: fuente de64columnas de Bow Commander y badge Spectranext sobre T-19). Demand: Standard; workflow Medium en el hilo principal.
Canonical dossier: `specs/ouijazx.md`.
Spec accepted: user para iniciar M1 y reutilizar la interfaz existente. Evidencia: «Empieza. PERO RECUERDA USAR LO QUE YA ESTÁ HECHO EN SPECTALZX Y SPECTRANEXT. --> NO EMPIECES DE CERO. Usa ya la interfaz común de todas mis aplicación (banner superior, logo, badge, sistema de notificación ikkle 4, etc....)», sesión del 2026-11-04. Los límites técnicos pendientes no se presentan como capacidades aceptadas.
Auto-advance milestones: no.
Revisión visual actual: maqueta TAP aceptada («Todo bien») e integración en el cliente autorizada («Impleméntalo, ya iremos después corrigiendo cosas»). T-13 implementado y verificado en host/CPU para cartucho y laboratorio. La prueba interactiva del cliente integrado queda en manos del usuario; no se ha tocado el escritorio. PNG y maqueta conservados como referencias históricas.
Estado: prototipo Python anterior rechazado como dependencia operativa. Sustitución autorizada por el usuario: «Pues ponte a resolver eso YA», tras identificar MATCH público y exigir conservar lobby/presencia. La evidencia M1 inferior es histórica y no acredita M2.

## 1. Intención y autorización

El usuario quiere una mensajería propia para el cartucho Spectranext, con la experiencia de un AOL/AIM antiguo. Sus aclaraciones son el contrato de producto:

> «La cosa es crear una mensajería propia para spctx».

> «Una aplicación que entrara en el lobby, mostrara los usuarios, el estado, etc».

Después solicitó un handoff que reuniera las ideas de Gemini y las del asistente, un repositorio remoto y un directorio en `C:\dev`. Eligió **OuijaZX** como nombre. Esa autorización inicial era documental. El encargo posterior «Empieza», con reutilización obligatoria de SpecTalkZX y Spectranext, autorizó comenzar el desarrollo local de M1; no autorizaba despliegues, publicación ni cambios en los proyectos de origen.

El 2026-11-05, «Pues haz todo y subelo a origin» autoriza crear el commit del trabajo existente, integrarlo en `main` y subirlo a `origin`. El repositorio continúa privado; no se crea una release ni se despliega un servicio. Se versionan fuentes, pruebas, herramientas, recursos, documentación y maqueta sin SDK. `build/`, las cuentas locales y el SDK externo siguen excluidos de Git.

El2026-11-06, «Haz commit, intégralo en main y súbelo a origin» autoriza publicar T-19 junto con los commits anteriores aún pendientes en `main`. Se conserva el changelog acumulativo y no se crea una release.

## 2. Concepto y primera versión propuesta

Al arrancar, el usuario entra con su identidad, ve a otros usuarios y sus estados, abre conversaciones privadas y recibe avisos sin perder lo que estaba haciendo. El lobby es persistente como experiencia: conversar no debe impedir que otros contactos lo encuentren o le escriban.

Alcance propuesto:

- Identidad de dispositivo persistente del cartucho y alias MATCH; sin atribuir autenticación al serial.
- Lobby actualizado y contactos favoritos.
- Disponible, ausente y ocupado; desconectado como estado observado por el servicio.
- Conversaciones privadas con varios contactos, aunque solo una se muestre en primer plano.
- Avisos de mensajes no leídos, cambio de conversación e historial reciente acotado.
- Desconexión y recuperación explícitas, sin mostrar un envío fallido como entregado.

Fuera del primer hito, salvo decisión posterior: grupos, adjuntos, voz, mensajes almacenados para usuarios desconectados, historial ilimitado, confirmaciones de lectura e indicador de escritura. Estos últimos siguen siendo ideas válidas de Gemini para una fase posterior.

Límites del prototipo medidos en build: ocho contactos, ocho borradores de 120 caracteres, 32 filas de historial por contacto y 16 filas visibles. ASCII imprimible; no se promete historial persistente ni texto Unicode.

## 3. Nombre e identidad visual

- Nombre aprobado: **OuijaZX**.
- Destino local solicitado: `C:\dev\OuijaZX`.
- Destino remoto previsto: cuenta `IgnacioMonge`, repositorio `OuijaZX`.
- Visibilidad inicial: privada, decisión operativa reversible.
- El usuario destacó la identidad Spectranext y propuso un fantasma estilizado. El nombre elegido posteriormente prevalece sobre los nombres anteriores con «Spectra».
- Dirección visual propuesta: fantasma geométrico, silueta reconocible a tamaño pequeño y posible forma de bocadillo. No existe un logo aprobado.
- El subtítulo puede explicar el destino: «Mensajería para Spectranext».
- Contrato visual obligatorio: reutilizar el banner superior, wordmark, cuatro temas y avisos Ikkle-4 de SpecTalkZX. Por decisión T-20, la fuente de64columnas es la de Bow Commander y el badge del tema1 es la franja Spectranext de `assets/badge-spectranext.scr`. No rediseñar la interfaz común sin decisión expresa. El wordmark ya dice `OUIJAZX`; la mascota fantasmal sigue pendiente y no condiciona este incremento.

### Propuesta de pantalla compartida

Petición actual: «Haz primero un mockup realista de la nueva distribución», después de exigir contactos y chat simultáneos, estados mediante iconos de color, sobres parpadeantes, `>` para mensajes entrantes, `<` para salientes y taboption no permanente.

[Mockup v1](mockups/split-view-v1.png), generado con `image_gen` a partir de la captura real de OuijaZX y la distribución de NetChessZX. [Prompt y referencias](mockups/split-view-v1.prompt.txt). Propuesta: panel izquierdo equivalente a20columnas y chat a44; contacto seleccionado resaltado; nombre del interlocutor en cabecera; tres filas de borrador a la derecha y barra inferior común. Taboption oculto en la vista habitual, invocable mediante EDIT. Los sobres se muestran en su fase encendida; la imagen estática no demuestra parpadeo.

Estado del PNG: **referencia histórica, no aceptada como entrega**. Afecta AC-P-02, AC-P-03 y AC-P-05. La imagen generada aproxima la estética existente: no es un framebuffer256×192 validado ni una captura del programa. HW N/A para esa imagen.

Revisión de entrega: «Quiero un tap que ver, no me valen las imagenes» autoriza T-12: maqueta Z80 separada, Spectrum48K, datos ficticios sin red, renderer/fuente/teclado/taboption existentes, selección de contactos, sobres que parpadean y borrador local. Superficie: fuente de maqueta bajo specs/mockups, tooling de build/prueba, TAP y documentación. No cambia el cliente M2 ni controla su sesión FuseX. Cierre: arranque del binario, geometría nativa, navegación/menú/parpadeo, integridad TAP y registro de memoria/hashes; HW PENDING. Rollback: retirar sólo estos archivos y la entrada documental, sin revertir trabajo previo.

Entrega actual: [OuijaZX-Mockup.tap](mockups/OuijaZX-Mockup.tap), fuente [split-view.c](mockups/split-view.c). Compilar con `tools/build_mockup.py` y comprobar con `tools/test_mockup.py`, usando el Python3 del host. Caps Shift+6/7 cambia contacto; Caps Shift+5/8 cambia página; escribir edita su borrador; Enter muestra el último envío local simulado; EDIT (Caps Shift+1) muestra taboption; BREAK lo oculta. En el menú,5/8 cambia grupo,6/7 cambia opción y Enter ejecuta. Delete (Caps Shift+0) borra; las letras O/P siguen disponibles para escribir. Cuatro temas y controles locales de estado/favorito/conexión para inspeccionar su representación; no hay tráfico ni ACK real. Reloj12:34 y24contactos ficticios permiten probar una página completa de18filas y otra parcial de6; esto no cambia el límite del cliente con red. La maqueta conserva un último envío por contacto; el historial circular real pertenece al cliente.

Correcciones visuales solicitadas: sin separador de guiones entre chat y entrada; fila2 reservada a taboption, sin contenido mientras está oculto salvo la línea blanca de1píxel bajo el banner; cabecera en fila3; contactos consecutivos en filas4..21. En fila22 aparecen flecha abajo sólo si hay otra página, flecha arriba sólo si hay una anterior y contador breve. Se conserva el comportamiento inspeccionado en NetManZX: izquierda/derecha salta página y selecciona su primer contacto, arriba/abajo recorre filas y cruza los límites de página, sin envolver en los extremos. La última página limpia las filas sobrantes y sólo parpadean los sobres visibles.

Revisión de renderizado de T-12: los mensajes se encadenan según su longitud, sin las filas fijas4/8/11/15 de la primera maqueta. Se mantiene el renderer/fuente de SpecTalkZX; el flujo se adapta al ancho de40caracteres del chat. Entrada y cursor usan atributo$0F: tinta blanca, papel azul oscuro, sin BRIGHT ni FLASH. La línea del banner se restaura al dibujar taboption, siguiendo `switcher_close` de SpecTalkZX; su color blanco se conserva también con el menú visible. No hay borrado de panel antes de cada carácter: cachés de texto, atributos de selección y estado de iconos limitan las escrituras a lo cambiado. Arranque y cambio real de tema son las únicas rutas de reconstrucción completa. Esta entrega era la maqueta; la integración posterior en el cliente se registra en T-13.

T-12 revisado: PASS TAP/checksums/loader/autoinicio, arranque CRT, bitmap/fuente nativos, flujo consecutivo, colores de entrada/cursor, línea blanca en cuatro temas y apertura/cierre de menú, lista compacta, paginación/límites/indicadores y limpieza de página parcial, decodificación de cursores/Delete/EDIT, borradores entre páginas, límite120caracteres, wrapping, limpieza de continuaciones antiguas y parpadeo limitado a sobres visibles. Las pruebas de escrituras en vídeo miden16stores por inserción/borrado normal,8por favorito,9por estado/conexión y0en reposo entre parpadeos, acciones sin efecto y repetición de tema/contenido. Selección, página y envío quedan confinados a sus zonas; no escriben banner, línea ni reloj. `build/mockup-tests.json` registra estas pruebas CPU y la sustitución de `frame_wait` por RET sólo durante llamadas directas; SP/IX/IY/IFF conservados y guardas intactas. `build/mockup-fusex-tests.json` registra el TAP observado en FuseX y la confirmación visual del usuario; perfil separado `build/mockup-profile-v3`. Los TAP y evidencias anteriores se conservan en `build/mockup-v1` y `build/mockup-v2`. No equivale a integración del cliente ni a HW.

Memoria de la maqueta aceptada (histórica): TAP14,675B; residente14,595B incluida BSS6,798B; ORG$5DC0, fin$96C3, margen24,125B hasta la referencia$F500 del cliente; SP$FF58, reserva512B, pila ejercitada117B, cero overlays y sin SDK externo. Frente a la revisión anterior: +1,275B de residente, incluidos862B de cachés y estado de dibujo para evitar repintados. Fuente/receta/artefactos conservados en `build/mockup-before-main/mockup-build.json`. TAP SHA256 `dda0c6d98b63f2a4d93262aa2312baf2ae0ba0480aa5c23cbb22113300fcea10`. **HW PENDING**, especialmente peor pila ROM/IRQ; las cifras de la maqueta no son las del cliente M2.

Preparación de `main` (2026-11-05), limpieza ASM T-14 y actualización Mockup 1 T-17 (2026-11-06): se regenera el TAP de maqueta con el layout Mockup 1 (barra superior permanente `CHAT  ESTAD RED   TEMA` en fila2 sin texto informativo fijo, cabeceras de sección en fila3 en `ikkle-4` con nombre del par e icono de estado alineados a la derecha sin texto redundante, reglas de1px en fila4 y divisor vertical equidistante en `x=76`, `y=26..165` sin tocar las líneas horizontales, `PAGE_ROWS=15` en filas5..19, paginación en fila20 en `ikkle-4`, chat en filas5..20, barra de estado SpecTalkZX en fila21 y editor de64columnas a ancho completo en filas22..23 con `theme_attrs[7]`) y atributos sin colisión `BRIGHT` en los cuatro temas. TAP15,044B; residente14,964B, BSS6,838B, fin$9834 y margen23,756B hasta$F500; ORG$5DC0, SP$FF58, pila reservada512B/ejercitada121B, cero overlays y sin SDK. `tools/test_mockup.py` PASS para TAP, arranque, controles, paneles, sobres, borradores, temas y escrituras de vídeo. SHA256 `08951d7df5f170339a84f33cf34c70a6eecdee2c1522ab72eeb3e265887577dd`; fuentes y artefactos en `build/mockup-build.json`, pruebas en `build/mockup-tests.json`. La maqueta histórica anterior y su evidencia FuseX quedan en `build/mockup-before-main`; no se atribuye esa prueba visual al TAP regenerado. HW PENDING.

Restricción operativa vigente: «No toques el escritorio sin mi permiso. Yo pruebo el FuseX». El usuario conserva las pruebas interactivas; no activar ventanas, lanzar sesiones ni enviar entradas de escritorio sin permiso explícito nuevo. No impide compilar ni ejecutar pruebas CPU sin interfaz de escritorio.

### Integración autorizada de la pantalla compartida

«Impleméntalo, ya iremos después corrigiendo cosas» autorizó T-13, y «El MOCKUP 1 es EXACTAMENTE lo que estaba buscando. Qué crack. Ponte con todo: 1, 2 y 3 (rendimiento)» autoriza T-17 sobre `codex/ui-editor`. Spec accepted: user; demanda Standard, workflow Medium; authorized primary-tree mutation en la rama codex existente. Superficie: `src/ui.c`, `src/ui_render.asm`, `src/app.h`, `src/app.c`, `src/history.c`, `src/match_api.c`, `specs/mockups/split-view.c`, `tools/build.py`, pruebas host/CPU, artefactos y documentación. Se conservan SDK, protocolo, ocho contactos, borradores120, historial32filas/contacto, ACK/reintentos y recepción en segundo plano. Sin cambios en proyectos de origen ni automatización de escritorio.

AC-P-02/03/05: contactos y conversación simultáneos en geometría Mockup 1; fila2 con barra superior de NetChessZX (`top_attr()` y línea blanca superior en `0x4040..0x405F`),4grupos `taboption` (`CHAT: NUEVO/FAVOR/BORRA/VIVO/OLVID`, `ESTAD: DISPO/AUSEN/OCUPA`, `RED: CONEC/DESCO`, `TEMA: UNO/DOS/TRES/ALTO`) siempre visibles a la izquierda (columnas1..23) sin texto informativo fijo y con avisos Ikkle deslizantes a la derecha cuando el menú está cerrado, limitados a las columnas25..63 (se muestran los últimos39caracteres de la cola); fila3 en `ikkle-4` con cabeceras `CONTACTOS   (n/8)` a la izquierda, indicadores `*` (favorito) y `^` (scroll) en `col64=22/24` y nombre del par alineado a la derecha (`col64=50..61`) junto al icono de estado en celda31, sin texto de estado redundante; fila4 con reglas horizontales de1px (`0x4180..0x4188`, `x=0..71` y `0x418A..0x419F`, `x=81..255`) y divisor vertical equidistante en celda9 (`x=76`, `y=26..165`, a4px de ambas líneas horizontales y a2px de las barras de filas2y21, sin tocar ninguna); contactos en filas5..19 (`LOBBY_ROWS=15`; los ocho contactos caben en una página, por lo que T-18 retiró la paginación del cliente y `src/ui.c` falla al compilar si `MAX_CONTACTS > LOBBY_ROWS`) y chat de16filas en filas5..20 (`columnas22..63`); barra de estado de SpecTalkZX en fila21 (`[Ignacio] [@Peer] [n ON]`, `[HH:MM]` y LED en celda31); editor de SpecTalkZX a ancho completo de64columnas en filas22..23 (`theme_attrs[7]`, prompt `> ` en `theme_attrs[6]`, cursor desplazable con `CS+5`/`CS+8`, inserción/borrado intermedio y subrayado en scanline7). Los envíos pendientes muestran `< ` en amarillo (sin carácter `?` transitorio) y pasan a `< ` en verde tras el ACK del destinatario (o `<!` en rojo si falla); el atributo de la celda del marcador se reescribe aunque los glifos coincidan, también al cambiar de contacto. Atajos directos fuera del menú: `CS+2` (`TAB`, respuesta rápida al último no leído o alternancia con conversación previa), `CS+3`/`SS+Q` (scroll arriba), `CS+4`/`SS+W` (scroll abajo) y `SS+I`/`SS+E` (volver a `VIVO`). AC-T-02/03: asignación XFS secuencial bajo demanda en `src/history.c` (`0` escrituras en `history_init`, `0` lecturas XFS en ranuras no escritas), envío HTTP coalescido en una sola llamada `spxn_send_all` y copia de cuerpo con `memcpy` por tramos en `src/match_api.c`, y actualización in-place de marcadores `<`/`<!` (`dirty_row`/`dirty_mark`) con `1` sola lectura XFS al recibir ACK o fallo de envío.

Verificación histórica (T-13..T-17): `tools/test_client.py` PASS (ACK, borradores con cursor intermedio `CS+5`/`CS+8`, respuesta rápida `TAB` y atajos directos de scroll, estados directos `DISPO`/`AUSEN`/`OCUPA`, límites, scroll incluso en el tope del anillo lleno, fallos XFS en cada fila al recibir y al enviar marcando `<!` la primera fila escrita, reanudación y ausencia de redibujado redundante en `app_peer` sin cambios); `tools/test_net.py` PASS (red normal/laboratorio con nombre fijo y con respaldo `SPXINFO_STRING_MATCH_NAME`/serial del cartucho, deduplicación del último mensaje reintentado tras reemparejar (T-17 con `prev_id`/`prev_tag`; sustituida en T-18 por la sesión del emisor), preservación de `<?` cuando expira el enlace tras haber emitido `'M'` por UDP y un `SELECT` posterior recibe `409`, liberación de `pair_slot` ante errores HTTP en `COMPLETE`, rotación de instancia al rechazar `PAIR`, HTTP/JSON coalescido en1envío y descartando entradas `peers` con nombre incompatible o convirtiendo errores HTTP 4xx/5xx sin JSON estricto en `MATCH_REPLY_ERROR`, y XFS secuencial bajo demanda con `0` escrituras iniciales). `tools/test_ui.py`:30comprobaciones PASS en ambos TAP enlazados, arranque CRT sin cartucho, teclado real (`Break`/`Edit`/`Tab`/`Scroll`/`Delete`/cursores), cuatro temas sin colisión `BRIGHT`, menú de4grupos/avisos, recepción en segundo plano, scroll acotado a filas5..20 y columnas físicas11..31, edición intermedia en borrador de64columnas (corrigiendo el truncamiento del byte alto `H` en SDCC al restar1a `c->draft + cur`), ACK in-place con1sola lectura XFS y errores de envío/XFS parcial. Registros de VRAM:16escrituras por insertar/borrar carácter al final,8por favorito,9por estado, parpadeo de sobre o presencia en segundo plano y0en300ticks de reposo o al repetir tema/contenido. Modelo Contact161B y ABI SP/IX/IY/IFF preservados; scroll probado con IFF0/1. Evidencia visual CPU en `build/ui-shared-lobby.png`, `ui-chat-unread.png`, `ui-chat-history.png`, `ui-shared-final.png` y `ui-theme-1..4.png`.

Verificación T-18: `tools/test_client.py`, `tools/test_net.py` (cuatro variantes de red, HTTP/JSON e historial) y `tools/test_ui.py` (31comprobaciones) PASS en ambos TAP; `tools/test_mockup.py` PASS con la maqueta regenerada (15,000B, −44B por el ASM compartido). Pruebas nuevas: entrega con sesión de emisor nueva aunque se repitan ID y texto, deduplicación conservada tras reemparejar y tras reconectar nosotros, rechazo de favoritos si slot0 no estaba disponible al cargarlos, favoritos sin conexión, fila de historial interrumpida a mitad o antes del byte de confirmación leída como no disponible, color del marcador al cambiar de contacto y avisos de62caracteres sin tocar las pestañas. Las pruebas de color y de historial fallan sobre el código T-17.

| Variante T-18 | TAP | Residente, incluida BSS | BSS | Final / margen hasta$F500 | Evidencia |
|---|---:|---:|---:|---|---|
| Laboratorio FuseX | 37,167B | 37,087B | 6,223B | $EE9F / 1,633B | `build/lab/build.json`, `build/lab/ui-tests.json` |
| Cartucho/STUN público | 36,847B | 36,767B | 6,221B | $ED5F / 1,953B | `build/native/build.json`, `build/native/ui-tests.json` |

Ambos: ORG$5DC0, SP$FF58, pila reservada512B/ejercitada144B, cero overlays; −732B de residente frente a T-17 (paginación inerte, validación repetida de serial, literales duplicados, rutinas ASM fusionadas y `LEAVE` sin uso) pese a las correcciones. `tools/archive.py <lab|native>` copia el conjunto completo (TAP, `CODE.bin`, mapa, `client_config.h`, `build.json`, `ui-tests.json`) sólo si `ui-tests.json` certifica los hashes del build y las fuentes no cambiaron, y comprueba cada hash archivado; así se corrigen los conjuntos T-17 cuyo mapa, `CODE.bin` y configuración eran anteriores a su TAP. La entrega T-18 conservó laboratorio como salida raíz; T-19 termina con nativa. SHA256 TAP laboratorio `8f2c83a2c8b268ca93f9cf8f33f200115f9719c36e89b1b07bbbd767c4d1f9ab`; cartucho `3033595dc448a82bc19240b2528f306e144100e0fbce94400367ab6b9ab776d8`. Los ocho contactos caben en una sola página: no se muestran flechas sin destino. **HW PENDING**; sin arranque de FuseX, tráfico externo ni automatización de escritorio en esta integración.

### Correcciones y simplificación T-19 (vigentes)

Base `072305f`, misma rama `codex/ui-editor`;13hallazgos aplicados (8literales,5adaptados) y2observaciones excluidas. El [registro](../work/external-audits/t19/registro.md) conserva original íntegro y disposición de cada ID; [verification.json](../work/external-audits/t19/verification.json) vincula fuentes, medidas y hashes. No se modifica el SDK ni la propuesta original.

- **OLVID** es la quinta opción de CHAT. Borra Contact, cursor y recepción parcial; limpia enlace, antigüedad y deduplicado del slot. Bloqueado si ese contacto espera ACK; un pendiente de otro contacto continúa. Cancela la transacción MATCH en curso para impedir que una respuesta antigua repueble la ranura; conserva otros UDP y reintenta COMPLETE ajeno. Favorito persistido conservado. Un anuncio posterior puede reincorporarlo: no bloquea identidades ni expulsa contactos automáticamente. Con la lista vacía vuelve al lobby. La maqueta fija sólo muestra «Solo en cliente».
- **BORRA** reinicia la recepción parcial: el reintento empieza por la primera fila. **Append** pasa la fila RAM con fastcall;0lecturas XFS adicionales por fila visible, frente a1antes. ACK mantiene1lectura de la fila afectada. No se cambia el coste de selección ni de primera asignación de ranuras altas (P-2).
- **Favoritos** completa141B con lecturas cortas. Error/EOF prematuro/longitud imposible bloquean escrituras. Apertura fallida permite escribir por decisión expresa: el firmware no distingue archivo ausente de EIO; un EIO de apertura puede permitir sobrescribir datos existentes. Un archivo completo inválido permite reparar.
- **Sesión de emisor** generada al transmitir el primer M con token real, una vez por conexión; reintentos estables. Helper de entropía compartido XOR+xorshift por byte, conservando orden de16bytes. Dos emparejamientos con semilla/ticks iguales y UUID distintos entregan ambos mensajes en las pruebas.
- **Simplificación**: codec hex/decimal compartido, reloj sólo en app y UI lectora, textos/campos MATCH sin consumidor retirados, presence-bit de initiator y JSON acotado conservados, validación UDP/UUID en sus fronteras. history_close queda sólo host; ancla Contact sigue161B; self_id/lab_mode, wrapper y alias sin uso retirados. true/false quedaron únicos después de C-3; no se crean constantes innecesarias. HTTP409 conserva su significado.
- **Archivo** sólo acepta lab/native y exige destino resuelto dentro de build. Copia6archivos a temporal, comprueba hashes y certificación CPU antes de rename; conserva el conjunto anterior ante fallos, incluso en backup recuperable si falla también rollback. No usa rmtree sobre el destino solicitado.

| Variante T-19 | TAP | Residente incluida BSS | BSS | Final | Margen hasta$F500 |
|---|---:|---:|---:|---|---:|
| Laboratorio | 36.209B | 36.129B | 6.160B | $EAE1 | 2.591B |
| Cartucho/nativa | 35.889B | 35.809B | 6.158B | $E9A1 | 2.911B |

Ahorro neto frente a T-18:958B de residente y63B BSS en cada variante (1.690B de residente respecto a T-17). Son medidas del conjunto final, incluidas las correcciones y OLVID; no se suman estimaciones de ahorros individuales. ORG$5DC0, SP$FF58, reserva de pila512B, ejercitada144B, cero overlays. Compilador zcc v24860-762578732c-20260630, sdcc_iy/startup31 y opt-code-size; receta exacta en build.json.

Host PASS: modelo,4configuraciones de red, HTTP/JSON, XFS y10pruebas de archivado. CPU PASS:34checks en cada TAP, SP/IX/IY/IFF,0escrituras VRAM en300ticks y cero lecturas de historial al añadir filas visibles. Maqueta PASS: TAP15.044B, residente14.964B, BSS6.838B, final$9834, margen23.756B, pila121/512B; copia versionada sincronizada. No se atribuye la prueba visual histórica al nuevo TAP.

Entregas verificadas: build/lab y build/native,6ficheros cada una; salida raíz **nativa**. Baseline T-18 en build/before-t19. TAP SHA256 lab `115c80ace2f9d9521aa3023fd51e805ce2f1b8aa1d888904f64f7ab35626f141`; nativo `8fcb306a7fd6f8a20e400bbec9b8ffa507915fb9c75ac02ed7369d9aa8428e74`; maqueta `996df96f6dda0dfe9ea83b2d4a81fede42631a78534fedb17a7230e9f0511cc1`. Manifiestos CPU, fuentes actuales, SDK y artefactos contrastados. **HW PENDING**: sin FuseX/escritorio, NAT público, peor pila ROM/IRQ/NMI ni persistencia física probados; CPU usa interceptores XFS y stubs de transporte/frame_wait. A-3 (un único envío global pendiente) permanece. No hay release estable. El2026-11-06 el usuario autorizó el commit de T-19, su integración en `main` y el push a `origin`.

### Fuente y badge T-20 (vigentes)

`assets/font64.bin` toma los códigos32..127, filas1..6, de la fuente 4×8 de Bow Commander (`/sys/browser.tap`, bloque `bow1`, desplazamiento `0x752`) en el formato empaquetado de SpecTalkZX: el renderer no cambia. `0`/`O`, `S`/`5` y `Z`/`2` comparten glifo y `\`, `^`, `` ` `` y `~` se dibujan como ✓, ↑, £ y `"`. Procedencia y hashes en [THIRD_PARTY.md](../THIRD_PARTY.md) y `assets/upstream.json`.

`draw_badge` sustituye a `draw_badge_dither`: dos bitmaps de celda alternos y diez atributos fijos (rojo, amarillo, verde y cian sobre papel negro); fila0 en celdas22..31 y fila1 en21..30. Sólo el tema1 lo dibuja, como antes; los temas2..4 no cambian. `tools/test_ui.py` compara bitmap y atributos con las filas13..14 de `assets/badge-spectranext.scr`.

| Variante T-20 | TAP | Residente incluida BSS | BSS | Final | Margen hasta$F500 |
|---|---:|---:|---:|---|---:|
| Laboratorio | 36.132B | 36.052B | 6.160B | $EA94 | 2.668B |
| Cartucho/nativa | 35.812B | 35.732B | 6.158B | $E954 | 2.988B |
| Maqueta | 14.967B | 14.887B | 6.838B | $97E7 | 23.833B |

−77B de residente frente a T-19 en cada TAP; BSS, pila reservada512B/ejercitada144B (maqueta121B) y cero overlays sin cambios. CPU PASS:34checks en cada variante y maqueta PASS. Host no repetido: no cambian modelo, red ni almacenamiento. TAP SHA256 lab `7ea3e00a087b5f2d6781060e689d0ac18d4bbf7e10f23a7d4827e2385b195ced`; nativo `56f2c5f0a86d7ecaef9c677b0f76d2f226b0943d30f6ba395cc7e8e440166310`; maqueta `26f657afbb19fde8cf27ebf2dda7748ddc05169eb311241684072ea6403cd3e6`. Builds del worktree de T-20 (`build/{lab,native}` con6ficheros cada uno; salida raíz nativa). **HW PENDING** y revisión en FuseX a cargo del usuario.


## SPEC REVISION M2 — infraestructura existente, sin servidor propio

Autorización explícita actual: resolver la dependencia del servidor propio mediante la infraestructura pública MATCH de Spectranext. Se preservan AC-P-01..05, interfaz común, estados, favoritos, borradores, historial y recepción mientras se conversa. No se modifica Spectranext, NetChessZX ni SpecTalkZX. Mutación: **authorized primary-tree mutation**, rama codex existente; commit, integración en `main` y push autorizados posteriormente en §1. Sin despliegue.

Hechos verificados: el controlador MATCH mantiene un único contexto/stream; liberarlo cierra el transporte. La API HTTP es independiente del tráfico UDP y permite iniciar una invocación nueva después de completar un par. `tools/match_live_probe.py` lo probó contra el endpoint público real: tres clientes, parejas AB/AC/BC, reanuncio de cada uno y listas finales completas, manteniendo tráfico entre las parejas anteriores. Todos los registros efímeros se retiraron con leave. `build/match-probe.json`: 27 POST200 y tráfico UDP bidireccional. El transporte UDP de esa prueba usa fixture loopback; **no prueba NAT público ni cartucho**.

Decisión implementable: mantener un socket UDP de aplicación (driver spxudp existente), STUN sobre ese mismo socket y HTTPS al MATCH público. Emparejar de forma secuencial para obtener los endpoints; conservar los enlaces de aplicación anteriores y reanunciar presencia mediante una nueva invocación. El controlador MATCH de un solo stream no se usa como propietario de estos enlaces. Sin MQTT ni otro broker nuevo.

Contrato: hasta ocho contactos; identificador del cartucho y nombre de MATCH como identidad de encaminamiento, sin atribuir autenticación al servicio. Peer UDP aceptado sólo desde endpoint seleccionado por API y con UUID de emparejamiento coincidente. ACKs vinculados a ese UUID y secuencia; borrador sólo se borra tras acuse del destinatario. UDP con reintento acotado, dedupe y keepalive; la API nunca se presenta como acuse de mensaje. Datos de lobby/presencia siguen llegando con el chat abierto. Estados personales viajan entre enlaces, ya que MATCH sólo anuncia nombres/seriales. Favoritos pasan a configuración local; no se reutilizan credenciales del antiguo servidor. Transporte P2P nativo sin afirmar cifrado o identidad autenticada que MATCH no aporta.

| Tarea | Superficie máxima | Criterios | Estado |
|---|---|---|---|
| T-05 SPIKE | tools/match_live_probe.py, build/match-probe* | API real permite reanunciar y conservar enlaces previos | DONE; fixture UDP local y API pública |
| T-06 IMPL | src/match_api.c/h, tests/test_match_api.c | HTTPS/HTTP/JSON acotados, errores y respuestas correctos | DONE; host HTTP/JSON y HTTPS FuseX |
| T-07 IMPL | src/app.c/h, src/net.c, preferencias locales, build y harness existentes | AC-P-01..04, AC-T-02..03 y ausencia de backend propio | DONE; integración y pruebas host |
| T-08 VERIFY | tests/tools/build, capturas y dossier | Tres clientes, interfaz preservada, memoria/ABI y correspondencia artefacto | DONE local del incremento previo; FuseX de ese binario PASS; HW PENDING |
| T-09 FIX | src/app.c/h, src/net.c, regresiones y documentación | Recepción sin duplicar filas tras fallo XFS, payload UDP completo válido e identidad de reintento HTTPS estable | DONE host/CPU/build; FuseX actual parcial; HW PENDING |
| T-10 FIX/VERIFY | src/match_api.c/h, tests/test_match_api.c, build, laboratorio y documentación | Reutilizar TLS con HTTP delimitado y reconectar ante cierre/error; repetir tres usuarios, presencia, chats y recuperación en FuseX con hashes actuales | Código y host/CPU/build DONE; lobby y chat Ada en FuseX actual PASS; resto manual pendiente, teclado cedido al usuario por petición expresa |
| T-11 DESIGN | specs/mockups, dossier, handoff y changelog | Propuesta inspeccionable de contactos y chat simultáneos, estados gráficos, sobres, marcadores direccionales y menú oculto | PNG histórico; entrega sustituida por T-12 a petición del usuario |
| T-12 MOCKUP | specs/mockups/split-view.c, tools/build_mockup.py, tools/test_mockup.py, TAP y documentación | Maqueta Z80 ejecutable con los recursos reales, selección, sobres y menú; sin backend | DONE TAP/CPU/FuseX y aceptación visual; HW PENDING |
| T-13 IMPL | src/app.c/h, src/ui.c/h, src/ui_render.asm, tests/tools, builds y documentación | Integrar pantalla compartida aprobada con tráfico, ACKs, historial y dibujo incremental | DONE host/CPU/build normal y laboratorio; FuseX manual/HW pendientes |
| T-14 FIX | src/app.c, src/match_api.c, src/net.c, src/ui_render.asm, src/ui.h, tests/tools, atribución y builds | Marcar `<!` envío con escritura XFS parcial, descartar peers con nombre incompatible sin rechazar el lobby, cubrir `MATCH_NAME` en host, deduplicar el último mensaje reintentado tras reemparejar, refrescar el tope del anillo en `scroll==16` y retirar ASM muerto | DONE host/CPU/build normal, laboratorio y maqueta; HW PENDING |
| T-17 IMPL/OPT | src/ui.c, src/ui_render.asm, src/app.c/h, src/history.c, src/match_api.c, specs/mockups/split-view.c, tools/tests, builds y documentación | Integrar Mockup 1 (Shatranj Split-View Coherente), editor de64columnas con cursor de SpecTalkZX, atajos directos (`TAB`, scroll) y optimizaciones XFS bajo demanda, HTTP coalescido y ACK in-place | DONE host/CPU/build normal, laboratorio y maqueta; HW PENDING |
| T-18 FIX/CRAFT | src/net.c, src/app.c, src/ui.c, src/history.c, src/match_api.c, src/ui_render.asm, tests/tools, tools/archive.py, tools/match_peers.py, maqueta y documentación | Identidad de entrega por sesión de emisor, color del marcador, historial sin filas mezcladas, favoritos sin conexión, avisos fuera de las pestañas, conjuntos archivados verificados; retirar paginación inerte, validación repetida, `LEAVE` y duplicados | DONE host/CPU/build normal, laboratorio y maqueta; HW PENDING |
| T-19 FIX/CRAFT | app/UI/net/parser/history, codec, archivo y pruebas/docs | Aplicar X-1..3, A-1..2, P-1 y C-1..7; OLVID por decisión expresa; A-3/P-2 excluidos | DONE host/CPU/build lab/native/maqueta; HW PENDING |
| T-20 IMPL | assets/font64.bin, assets/badge-spectranext.scr, src/ui_render.asm, src/ui.c/h, specs/mockups/split-view.c, tools/test_ui.py, maqueta y documentación | Fuente de64columnas de Bow Commander y badge Spectranext del diseño aportado | DONE CPU/build lab/native/maqueta; licencia de la fuente y HW PENDING |

Rollback: copia local del incremento anterior en build/before-match y cambios de esta rama; no borrar cuentas ni SQLite preexistentes. El servicio anterior queda fuera del arranque normal, no como dependencia oculta. La frontera antigua F500 no era un RX implantado: cualquier cambio de presupuesto se mide contra BSS, pila reservada y buffers reales, sin inventar memoria disponible.

La aprobación de M2 procede de la orden actual del usuario; no se rebaja presencia ni lobby para encajar en el único MATCH del controlador. El resultado sigue **HW PENDING** hasta prueba física.

## 4. Contrato de implementación M2

- **Descubrimiento:** HTTPS a `match.spectranext.net/match`, namespace `ouijazx.v1` por defecto. Serial de16hex y nombre MATCH del cartucho, o alias de compilación. No hay servidor OuijaZX, cuentas aprovisionadas ni tokens de acceso propios.
- **Presencia:** disponible/ausente/ocupado; anuncios del lobby y keepalives entre pares mantienen los estados con cualquier conversación abierta. El anuncio usa prefijo de estado en el nombre; el cliente lo retira al mostrarlo. Las ausencias de lista caducan a60s; los enlaces sin keepalive, a30s. MATCH no autentica esos estados ni las identidades.
- **Sesiones:** un socket UDP de aplicación permanece abierto. STUN usa ese mismo socket. La API permite emparejar secuencialmente, completar y reanunciar con una instancia nueva sin cerrar enlaces previos. Hasta ocho contactos; ningún relay alternativo.
- **Framing UDP:** `OZ1`, tipo, UUID de16bytes y secuencia little-endian de16bits (cabecera22B). H/R/K/P llevan estado; M lleva 4bytes de sesión del emisor y después ASCII imprimible1..120 (hasta146B); A, sin payload. Se valida cada byte del texto de M, incluido el tramo posterior a un posible NUL, antes de guardar o confirmar duplicados. Sólo se aceptan origen y UUID del emparejamiento seleccionado por API.
- **Identidad de entrega:** (sesión, ID) identifica cada mensaje. El ID crece en uno por mensaje dentro de una sesión de emisor y, al agotarse, obliga a reconectar. La sesión, distinta de cero, se sortea justo antes de transmitir el primer M tras conectar, con el enlace en stage2 y su UUID real, mezclando el instante y los bytes del UUID: el arranque desde cartucho puede repetir su temporización, así que no se sortea al conectar. El receptor guarda por contacto la última sesión e ID entregados, también entre reemparejamientos y reconexiones propias; misma sesión con ID menor o igual se confirma con A sin volver a guardar. Una sesión nueva entrega aunque repita ID y texto. Protocolo incompatible con builds anteriores a T-18; los peers de laboratorio (`tools/match_peers.py`) usan el mismo formato y deduplican por (sesión, ID), sin prueba de extremo a extremo en FuseX.
- **Entrega:** un envío pendiente global, reintentos acotados y timeout de30s nominales. `?` pendiente o desconocido, `+` recibido por el cliente destinatario tras guardar en su historial temporal, `!` fallo conocido antes de la entrega. El acuse debe coincidir con contacto, UUID, endpoint y secuencia. No implica lectura ni durabilidad tras apagar. Sin acuse, se conserva el borrador.
- **Almacenamiento:** ocho borradores de120caracteres en RAM. Historial circular32filas de64B por contacto en archivo temporal `/OUIJAZX.HST`, asignado secuencialmente bajo demanda en XFS. Cada fila se escribe con un byte inicial inválido y se confirma después escribiendo su primer byte real: una transferencia interrumpida deja la fila como «Historial no disponible», nunca texto nuevo mezclado con el anterior. Slot0 debe ser XFS local; no se promete que sea RAM física ni se ejecuta COMMIT explícito. Favoritos en `/OUIJAZX.FAV` mediante reemplazo atómico del SDK, también sin conexión; una escritura fallida revierte el cambio visible y, si slot0 no estaba disponible al cargarlos, se rechaza escribir para no reemplazar el archivo con una lista incompleta. Identidad procede del cartucho.
- **Recepción interrumpida:** 32B de avance en RAM para ocho contactos conservan secuencia, longitud y offset de la última fila completa. Un reintento reanuda el cuerpo sin repetir cabecera ni filas guardadas; cambio de sesión o desconexión descarta ese avance. ACK y aviso de no leído requieren mensaje completo. Mientras quedan filas pendientes se conserva el borrador y se pausa el envío a ese contacto para no intercalar mensajes; se puede esperar el reintento o reconectar. Lobby y otros contactos siguen activos. Las filas ya guardadas pueden verse antes de completar el mensaje; no se promete una transacción XFS ni recuperación tras apagar.
- **HTTP/JSON:** buffers acotados, hasta1536B de cuerpo y ocho peers, sin malloc. Content-Length/chunked/cierre, detección de truncado y errores; solicitud repetida conserva exactamente cuerpo, instancia e ID incluso si caduca su enlace durante la respuesta o el backoff. Si caduca antes de enviar HTTP, se abandona COMPLETE y se reanuncia presencia. `Connection: keep-alive` evita el defecto CLOSE_WAIT de FuseX0.8; T-10 añadió reutilización TCP para respuestas delimitadas, con cierre ante error, cierre remoto o framing incompatible.
- **Compatibilidad FuseX0.8:** en build de laboratorio se espera una respuesta DNS A por UDP antes de abrir HTTPS. El DNS offload del emulador omite su caché SNI; el procesador DNS UDP sí la rellena. Se valida origen, ID, pregunta y flags, con reintento acotado. No se modifica el SDK ni se desactiva TLS.
- **Bombeo/ABI:** driver foreground, singleton TCP y UDP de estado propio. Sin ISR/NMI. El hook de backpressure (`spxn_send_idle`) no vuelve a entrar en MATCH (fase2/3); sí puede procesar UDP, guardar historial, dibujar o cerrar el stream, y en ese caso el envío detenido falla con `SPXN_EBADSTATE`. Esa profundidad de pila anidada no está medida. Se mantienen los contratos callee/fastcall del SDK. Conexión TLS bloqueante según SDK; latencia y peor pila de ROM requieren prueba física.
- **Reutilización HTTPS:** una respuesta HTTP/1.1 delimitada por Content-Length, chunked o estado204 permite conservar el stream. HTTP/1.0, cierre remoto, cuerpo delimitado por cierre, errores o bytes inesperados lo cierran. Antes de reutilizar se comprueba POLL; un fallo de envío vuelve al reintento existente con cuerpo/instancia/ID intactos. No se atribuye asincronía a ROM CONNECT/SEND.
- **Reloj:** NTP en el mismo socket UDP, validando origen, nonce, modo, versión y stratum; desfase local fijado al compilar. Avance nominal50Hz entre muestras y `--:--` hasta tener una válida. NTP no está autenticado; no se simula RTC.
- **Confidencialidad:** HTTPS protege la consulta a MATCH según el soporte TLS del backend. P2P UDP nativo sin cifrado; no atribuir identidades autenticadas, relay NAT ni cifrado extremo a extremo. NAT real y hardware pendientes.

### Interfaz común

Banner, cuatro temas y notificaciones Ikkle-4 de SpecTalkZX; desde T-20, fuente de64columnas de Bow Commander y badge Spectranext en el tema1. Pantalla compartida aprobada (Mockup 1, Shatranj Split-View Coherente): barra superior en fila2 (`top_attr()` con línea blanca superior en scanline0, pestañas `CHAT  ESTAD RED   TEMA` fijas a la izquierda sin texto informativo y aviso Ikkle deslizante a la derecha), cabeceras de sección en fila3 en `ikkle-4` (`CONTACTOS   (n/8)` e icono/nombre/favorito/scroll del par activo alineado a la derecha), reglas horizontales de1px en fila4 (`x=0..71` y `x=81..255`) y divisor vertical equidistante en celda9 (`x=76`, `y=26..165`), lista izquierda compacta en filas5..19 (`LOBBY_ROWS=15`, paginación en fila20 en `ikkle-4` cuando proceda), chat derecho de16filas en filas5..20 (`columnas22..63`), barra de estado SpecTalkZX a ancho completo en fila21 y editor de64columnas a ancho completo en filas22..23 (`theme_attrs[7]` con prompt `> ` en `theme_attrs[6]`). Selección mediante atributos del contacto sin colisión `BRIGHT`, iconos de estado y sobres individuales. El scroll de SpecTalkZX se limita a las21celdas físicas del chat (`filas5..20`). Cachés por carácter y estado e invalidación puntual `dirty_row`/`dirty_mark` evitan repintar o releer XFS en contenido idéntico; reconstrucción completa sólo en arranque/cambio real de tema.

Opciones en el `taboption` real de NetChessZX, grupos `CHAT / ESTAD / RED / TEMA` en fila2; EDIT (CapsShift+1) abre,5/8 cambia grupo con cursor parcial XOR,6/7 recorre y Enter ejecuta (`CHAT: NUEVO/FAVOR/BORRA/VIVO/OLVID`, `ESTAD: DISPO/AUSEN/OCUPA`, `RED: CONEC/DESCO`, `TEMA: UNO/DOS/TRES/ALTO`). Fuera del menú, CapsShift+6/7 cambia conversación, CapsShift+5/8 mueve el cursor del borrador con inserción/borrado intermedio, `CS+2` (`TAB`) salta al último no leído o alterna con la conversación anterior, `CS+3`/`SS+Q` y `CS+4`/`SS+W` recorren el historial arriba/abajo y `SS+I`/`SS+E` vuelve a `VIVO`; letras y números son texto. El menú bombea red entre las cuatro fases del roll. Cambiar de conversación conserva borrador, posición de cursor, historial, posición de lectura y avisos. La barra21 conserva identidad/contexto/conectados en0..53, reloj55..61 e indicador62..63; los sobres pasan a cada contacto. No muestra narraciones de envío/recepción ni texto de chat. Los acuses sólo modifican in-place el marcador de la fila afectada y el borrador correspondiente. Los peers de laboratorio no hacen eco.

## 5. Reutilización prevista

De SpecTalkZX: renderizado de 64 columnas, entrada de texto, temas, avisos, reloj, recursos, overlays y conocimiento del backend de red/XFS. La reutilización necesita separar las dependencias de IRC y conservar los contratos de memoria, paginación e interrupciones.

La recepción por líneas es aprovechable, pero no sustituye el parser, el ciclo de sesión ni los caminos especiales como ABOUT: el backend actual todavía llama al parser IRC en ese camino.

La lista `friends` sigue nicks IRC; no es por sí sola una agenda de identidades autenticadas. Inbox guarda trece filas temporales de menciones de canal, se limpia al desconectar y no es un almacén de conversaciones privadas ni un buzón offline.

De NetChessZX/Shatranj: campos y caché del selector MATCH, cursor XOR, motor taboption y animación timer_roll, adaptados con atribución. No se incorpora el motor de ajedrez ni MATCH como identidad o relay.

La primera extracción incorpora código derivado GPL v2 de SpecTalkZX y la fuente Ikkle-4 atribuida a Jack Oatley. La revisión, segmentos exactos, hashes y adaptaciones están en [THIRD_PARTY.md](../THIRD_PARTY.md) y [assets/upstream.json](../assets/upstream.json). Se usa el checkout limpio `e569156`, disponible localmente, sin mover ni actualizar el origen.

Se reutiliza Spectranext como dependencia externa fijada a `766095a71b72f19ec0efd5635c3d150d6b6bdb83`; el build prepara sus archivos en `build/sdk` para no producir intermedios en el origen. No se ha localizado licencia del SDK: no inferirla y resolverla antes de redistribuir el binario enlazado. La reutilización local sí fue solicitada por el usuario.

La interfaz ejecuta el renderer real: las rutinas de banner/64 columnas/Ikkle-4 conservan sus instrucciones; el banner pasa de overlay a residente y omite la liberación RX que aquí no tiene propietario. La caché y el scratch de glifos pasan a BSS propia. El programa principal mantiene DI; `frame_wait` instala IY `$5C3A` durante la interrupción ROM y vuelve con DI. No se copian el SCU completo, IRC, UART, BPE, ayuda, globo, atlas o cargadores ajenos al incremento.

## 6. Evidencia y límites

Inspección del 2026-11-04. VERIFIED significa inspección de la fuente indicada, no ejecución del producto.

| ID | Afirmación | Clase | Ancla y límite |
|---|---|---|---|
| E1 | SpecTalkZX tiene UI, backend Spectranext y overlays reutilizables como base | VERIFIED | `SpecTalkZX-dev@16b18a5396b2c78366d80d327b370753a245a1f6`; renderer separado y scroll adaptado; ver manifiesto local |
| E2 | El último informe de Spectranext registra TAP 35002 B, BSS `$EE74`, 1676 B hasta el anillo y atlas 17153 B | VERIFIED como informe histórico | `work/external-audits/about-cadence-20261104/registro.md`; no es un build de OuijaZX ni prueba de RAM disponible para su diseño |
| E3 | MATCH de Shatranj abre una sesión entre pares y reutiliza DIRECT | VERIFIED | `netchesszx@067ef31050647c113ed7d29904699027652d8f3b`, `src/spectrum/overlay/direct_ovl.c`, `.mex/context/protocol-session.md` |
| E4 | La interfaz local MATCH tiene nueve slots y no expone estados personales | VERIFIED para la copia local inspeccionada | `C:/dev/SpectraNext/driver/spxmatch.h`, snapshot y comandos 16..20; revisión `766095a71b72f19ec0efd5635c3d150d6b6bdb83`; M2 usa su API pública; el controlador de stream único no posee los enlaces |
| E5 | Inbox es temporal, trece filas, y se vacía al desconectar | VERIFIED | `docs/inbox.md` e `include/inbox.h` de SpecTalkZX |
| E6 | El backend actual rechaza conexiones secure/TLS | VERIFIED | `src/net_spectranext.c:net_connect`; no implica que todas las opciones del firmware estén agotadas |
| E7 | El prototipo M1 utilizó un servicio propio | HISTORICAL, descartado como dependencia | La decisión actual M2 lo sustituye por MATCH público y UDP |
| E8 | Ahorro de 4–6 KB y «85 % terminado» | UNVERIFIED | Estimaciones de Gemini sin build comparativo ni cobertura de producto |
| E9 | Base visual de OuijaZX compilada y ejecutada en CPU Z80 | VERIFIED para este incremento; HW PENDING | `tools/build.py`, `tools/test_ui.py`, `build/build.json`, `build/ui-tests.json`; no acredita mensajería ni firmware |
| E10 | El driver Spectranext dispone de TLS con hostname y puerto 443 | VERIFIED en fuente | `SpectraNext@766095a:driver/spxtls.{h,c}` y `docs/sockets.md`; MATCH público probado desde host y candidato FuseX; build final pendiente de verificación |
| E11 | Banner, cuatro temas y avisos Ikkle-4 proceden de SpecTalkZX; fuente de64columnas de Bow Commander (firmware Spectranext1.3-f844ddb7) y badge del SCREEN$ del usuario | VERIFIED; licencia de la fuente sin localizar | `assets/upstream.json`, `THIRD_PARTY.md`, `src/ui_render.asm`, `src/ui.c`; píxeles y ABI comprobados en CPU |

Referencias fijadas:

- [SpecTalkZX: arquitectura](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/ARCHITECTURE.md).
- [Backend Spectranext](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/src/net_spectranext.c).
- [Informe de ABOUT y tamaños](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/work/external-audits/about-cadence-20261104/registro.md).
- [Contrato Inbox](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/docs/inbox.md).
- [Contrato del port Spectranext](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/specs/spectranext-port.md).
- [MATCH de Shatranj](https://github.com/IgnacioMonge/netchesszx/blob/067ef31050647c113ed7d29904699027652d8f3b/src/spectrum/overlay/direct_ovl.c).
- [Sesiones de Shatranj](https://github.com/IgnacioMonge/netchesszx/blob/067ef31050647c113ed7d29904699027652d8f3b/.mex/context/protocol-session.md).
- [IRCv3: indicador de escritura](https://ircv3.net/specs/client-tags/typing).

El checkout de SpecTalkZX consultado seguía en `e569156`, dos commits por detrás del remoto. Se inspeccionó la comparación remota: los archivos base usados aquí no cambiaban, salvo los ajustes de salida de Inbox y cadencia de ABOUT ya revisados. No se hizo pull ni se modificó ese proyecto.

## 7. Propuesta de Gemini: qué conservar y qué corregir

Original íntegro: [gemini-original.txt](../docs/sources/gemini-original.txt). Atribución: texto aportado por el usuario como resultado de su conversación con Gemini. Las rutas macOS del original son procedencia histórica, no instrucciones de este entorno. SHA256 del original: f0684679fef7249a84debd83248f9882a7846dec68f12ac4bf5fd6d604cb12b7.

| ID | Propuesta o afirmación | Disposición para OuijaZX |
|---|---|---|
| G1 | Reutilizar transporte y procesamiento por líneas | Adoptar como base de estudio; adaptar parser y sesión. No es un cambio transparente |
| G2 | Reutilizar UI, reloj, temas, entrada y overlays | Adoptar donde compense; comprobar acoplamientos y costes |
| G3 | MATCH aleatorio, por código o lobby | Conservar lobby/código como referencias. No afirmar que exista cola aleatoria ni relay multipar sin evidencia |
| G4 | Convertir friends en contactos/presencia | Adaptar: requiere identidad y estados nuevos, además de la presentación |
| G5 | ACK de entrega/lectura | Conservar; definir primero semántica. Lectura fuera del primer hito |
| G6 | Indicador «está escribiendo» | Conservar para después del primer hito; necesita caducidad y limitar frecuencia |
| G7 | Reutilizar Inbox para avisos | Adaptar; su capacidad, captura y vida actuales no cubren conversaciones ni mensajes offline |
| G8 | 85 % hecho, validado en hardware, ahorro 4–6 KB | No aceptar como mediciones. El prototipo posterior no demuestra esas estimaciones; hardware pendiente |
| G9 | Relay central sobre una conexión | Prototipo M1 histórico; sustituido por MATCH público y UDP directo en M2 |
| G10 | Funciones imposibles o engorrosas en IRC | Matizar: IRCv3 ya define, por ejemplo, typing. Elegir protocolo propio por alcance y control, no por esa supuesta imposibilidad |
| G11 | Producto independiente o híbrido | Producto independiente propuesto; el usuario confirmó mensajería propia y repositorio separado |

Cobertura de la evaluación inicial de Gemini: revisión conceptual e inspección de fuentes. La base visual construida después no demuestra sus estimaciones de ahorro, capacidad de mensajería o seguridad.

## 8. Criterios de aceptación y cobertura M2

| ID | Criterio | Evidencia actual | Estado |
|---|---|---|---|
| AC-P-01 | Tres identidades, altas/bajas y estados sin reiniciar | Modelo/CPU T-13: lista simultánea, selección y estado por celda; FuseX previo histórico | PASS host/CPU; FuseX integrado y HW PENDING |
| AC-P-02 | Conversar con B manteniendo presencia y enlaces de C | Recepción/presencia en segundo plano T-13 sin tocar chat activo; protocolo sin cambios | PASS host/CPU; FuseX integrado y HW PENDING |
| AC-P-03 | Cambiar conversación sin mezclar historial, borrador ni avisos | Host y CPU T-13: selección inmediata, historial/scroll por contacto, ACK y reanudación XFS | PASS host/CPU; FuseX integrado y HW PENDING |
| AC-P-04 | Identidad/favoritos tras reinicio; corte no inventa entrega | Serial del cartucho, pruebas XFS/reemplazo atómico/rollback y recibos UUID | PASS host; persistencia física pendiente |
| AC-P-05 | Banner, badge, temas, Ikkle y taboption común | Maqueta aceptada; integración CPU con cuatro temas, línea blanca, Ikkle/menú, reposo sin escrituras y badge T-20 igual píxel a píxel a `assets/badge-spectranext.scr` | PASS CPU; revisión manual del cliente integrado pendiente |
| AC-T-01 | Contrato explícito sin servidor propio | §4, fuentes y tooling; no AUTH/SQLite/servidor en arranque | IMPLEMENTED |
| AC-T-02 | Entradas inválidas/repetidas y recibos de otro origen/sesión | Parsers HTTP/JSON, STUN, UDP y NTP; fallos XFS, bytes no imprimibles, caducidad, cambio de sesión y reutilización/cierre/reconexión HTTP | PASS host, incluido DNS nativo/laboratorio |
| AC-T-03 | Memoria, ABI, I/O, correspondencia de fuentes/artefactos | T-19 normal/laboratorio con hashes, mapa y34checks CPU; pila144B en harness | PASS build/CPU; HW PENDING |
| AC-T-04 | Backend y servicio reales | T-10 histórico: lobby público, saludo/ACK Ada y mismo TCP443 durante253s; red no modificada en T-13 | T-19 NOT RUN en FuseX; NAT público/HW PENDING |

No confundir CPU con ROM real, la fixture STUN con NAT público ni un acuse temporal con almacenamiento duradero.

## 9. Hito actual

**M2 — MATCH público, lobby y conversaciones persistentes sin servidor OuijaZX.** T-19 aplica las correcciones y el menú OLVID con verificación host/CPU actual. Tareas T-05..10 de red y correcciones; T-11/12 de diseño y maqueta; T-13 integra la pantalla compartida mediante «Impleméntalo, ya iremos después corrigiendo cosas». T-09 fue autorizado el2026-11-05 mediante «Corrigelos» y T-10 mediante «Corrígelo». No requiere desplegar un servicio ni modificar los proyectos de origen. Menús y propietarios de pantalla quedan como registra T-13. Commit, integración en `main` y push autorizados en §1; no se crea una release.

El prototipo M1 con asyncio/SQLite fue evidencia local, no una versión publicada ni una dependencia vigente. Se conserva fuera del arranque normal en la copia local `build/before-match`; cuentas y SQLite anteriores no se borraron. Sus capturas y pruebas históricas no acreditan M2.

## 10. Evidencia M2 anterior a la pantalla compartida

Los registros de esta sección corresponden a T-05..10. Los artefactos vigentes de T-19 y sus límites están en «Integración autorizada de la pantalla compartida»; los PASS de FuseX inferiores no se trasladan al nuevo TAP.

- `build/match-probe.json`:27POST200 al MATCH público, parejas AB/AC/BC y reanuncio final de tres identidades, manteniendo tráfico entre enlaces previos. UDP fixture local, no NAT real.
- Tests host del cliente, HTTP/JSON, historial y UDP con fronteras SDK simuladas: ACK correcto, dedupe, pérdida/corte, rollback, parser y estado entre conversaciones. Regresiones T-09: fallos en cada fila con anillo vacío/lleno y wrapping por espacios, reintentos repetidos y cambio de sesión, todos los bytes fuera de ASCII32..126, y caducidad de enlace durante HTTP/backoff o antes de enviar COMPLETE.
- `build/ui-tests.json`: binario Z80 corregido enlazado,41checks con cuatro temas,16matrices de teclado/IFF, ABI, borradores, scroll, recepción en segundo plano, fallo XFS tras guardar parte del cuerpo y reset de recepción fastcall. Historial y transporte sustituidos en la frontera declarada; no son ROM física.
- Candidato aislado FuseX0.8: lobby público, saludo inicial de ambos peers, envío a Ada y Bruno con acuse y conversaciones separadas. Fuente oficial confirma defectos SNI y CLOSE_WAIT; se probaron los dos ejes antes de integrar compatibilidad.
- Artefacto previo a T-09: `build/match-fusex-tests.json`, capturas `match-lobby`, `match-ada`, `match-bruno`, `match-continuity`, `match-draft` y `match-menu`. Ada recibe1, Bruno2 y Ada3 con un único emparejamiento por contacto. El borrador de Bruno se conserva al volver; NTP sincroniza el reloj. El ensayo usó el TAP de ese incremento sin parches ni stubs RAM; build y evidencia conservados en `build/before-audit-fixes`. No acredita FuseX del binario corregido.
- T-10: prueba host reproduce el cierre innecesario antes del cambio y pasa después. Reutilización entre Content-Length, chunked y204; cierre explícito idempotente, HTTP/1.0, Connection:close, HUP simultáneo, socket obsoleto, datos inesperados y error de envío con identidad conservada. Revisión independiente estática sin hallazgos; no sustituye las ejecuciones.
- `build/match-current-fusex-tests.json`: binario actual sin parches RAM, lobby con ambos peers, saludo Ada y mensajes del usuario con ACK. Capturas `match-current-lobby.png` y `match-current-ada.png`; conexión TCP443 con mismo puerto65363 y fecha de creación, observada durante253s. La prueba de teclado pasó al usuario por petición expresa; no se automatizan cambios, cortes ni reinicios mientras la usa. Cobertura restante explícita, sin heredar el PASS completo del ensayo antiguo.

Orígenes Spectranext y SpecTalkZX intactos; NetChessZX contiene trabajo concurrente ajeno. Propuesta Gemini sin modificar. Sin versión estable publicada; changelog acumulativo bajo Unreleased. Licencia del SDK sin aclarar antes de redistribución. **HW PENDING**, incluida pila ROM/IRQ/NMI, comportamiento de almacenamiento físico y NAT público.

### Medidas y correspondencia de T-10 (históricas)

TAP **37,143B**; residente **37,063B** (incluye imagen BSS), BSS **6,566B**, final **$EE87**, margen **1,657B** hasta reserva **$F500**. ORG$5DC0, SP$FF58, pila reservada512B, cero overlays. Coste de T-09: +456B de residente, incluidos32B de avance de recepción; T-10: +144B, incluidos2B de estado HTTP. Historial16KB fuera del residente mediante XFS. Pila ejercitada de app/UI **151B**, sin atribuirla al peor caso ROM. **41checksCPU PASS**, cero escrituras de vídeo en300ticks de reposo. Tests host red nativa/laboratorio, HTTP/JSON e historial PASS; cliente sin cambios desde su PASS anterior. `git diff --check` requerido antes de entregar.

TAP SHA256 `bb93bbe6cf9400ae68c1c255deb166c09098758aa8c5dcacdeb187ded66312a2`; mapa `419231f8bc23eb6e9570948d6d674265ad33bda00ed8815e6b84969b3b4f754c`. `build/build.json`, `build/ui-tests.json`, el TAP cargado en el perfil FuseX y `build/match-current-fusex-tests.json` coinciden. `build/match-fusex-tests.json` conserva los hashes anteriores y queda como evidencia histórica; `build/before-tls-reuse` conserva el build T-09.

Compatibilidad contrastada en fuente oficial FuseX0.8, commit `8af56cc309c3376e2acaa9bbbe4a08a89e165ae9`: [DNS offload sin caché SNI](https://github.com/speccytools/fusex/blob/8af56cc309c3376e2acaa9bbbe4a08a89e165ae9/peripherals/nic/spectranext_controller.c#L327), [caché desde DNS UDP](https://github.com/speccytools/fusex/blob/8af56cc309c3376e2acaa9bbbe4a08a89e165ae9/peripherals/nic/dns_processor.c#L175) y [RECV excluye CLOSE_WAIT](https://github.com/speccytools/fusex/blob/8af56cc309c3376e2acaa9bbbe4a08a89e165ae9/peripherals/nic/w5100_socket.c#L549). Copia diagnóstica retirada; evidencia separada en `build/match-diagnosis`.

Límite restante: se evita CONNECT TLS en cada consulta mientras el servidor conserva el stream. La apertura inicial, las reconexiones y ROM SEND siguen pudiendo pausar el muestreo de teclado. No se afirma entrada asíncrona ni se habilitan interrupciones sobre el mapa del cartucho. Eliminar por completo ese bloqueo requiere una API cooperativa del backend; los proyectos de origen siguen fuera del ámbito de escritura.

### Cierre pendiente del plan

| Pendiente | Comprobación concreta para cerrarlo |
|---|---|
| Sesión FuseX integrada | Prueba a cargo del usuario: enviar a Ada, a Bruno y otra vez a Ada; conservar borradores al seleccionar con CapsShift+6/7; cambiar estado; usar RED/CONEC y verificar recuperación. Referir el hash del TAP T-19. No automatizar el escritorio sin nuevo permiso. |
| Aceptación visual integrada | La maqueta está aceptada. Usuario prueba el cliente integrado con tráfico, temas, menú y avisos. Mascota opcional fuera de este incremento. |
| Cartucho físico | Conectar un Spectranext accesible, arrancar el build normal, reiniciar y comprobar serial/favoritos; probar XFS y medir pila durante ROM/IRQ/NMI. Registrar firmware, mapa y hash del TAP probado. |
| NAT público | Dos extremos en redes distintas: descubrimiento, chat bidireccional, conservación de un enlace previo y recuperación tras corte. Registrar topología y resultado; la fixture local no lo demuestra. |
| Licencia SDK | Obtener del titular licencia o autorización de redistribución para los 17 archivos de la revisión fijada y enlazar la evidencia en THIRD_PARTY.md antes de distribuir. |
