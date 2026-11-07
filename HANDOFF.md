# Continuación de OuijaZX

Fuente única: [specs/ouijazx.md](specs/ouijazx.md). Checkout `C:/dev/OuijaZX`; implementación en `codex/ui-editor`, base T-18 `072305f`. Destino de integración: `main` y `origin`. T-19 aplica el lote adjunto y la decisión expresa «Olvidar contacto». El usuario autorizó commit, integración en `main` y push a `origin` el2026-11-06. Sin release ni despliegue. El handoff anterior sobre el worktree de limpieza y T-17 sin integrar estaba obsoleto.

T-19: archivado restringido/transaccional, lectura completa de favoritos con bloqueo ante error, sesión de emisor creada con UUID real al transmitir, menú CHAT > OLVID, BORRA reinicia recepción parcial, append usa la fila RAM sin leer XFS, parser/helpers/reloj/restos simplificados. [Registro completo](work/external-audits/t19/registro.md): original íntegro, 15 IDs, disposición y cobertura. A-3 y P-2 siguen fuera de cambios.

OLVID borra historial lógico, borrador, recepción y enlace del contacto seleccionado; libera su ranura. Se bloquea mientras ese contacto espera ACK y conserva los demás chats. Mantiene el favorito persistido; un anuncio posterior puede reincorporar el contacto. No hay expulsión automática ni bloqueo permanente. La maqueta conserva sus24contactos ficticios y muestra «Solo en cliente».

T-20 (rama `codex/send-clears-input`): enviar vacía la línea de entrada; sin ACK, fallo o desconexión, el texto vuelve si no hay otro borrador. Prueba real del 2026-11-07: cartucho y FuseX en la misma LAN no se entregan mensajes porque el router no hace hairpin UDP; repetir con un extremo en otra red. Detalle y medidas en el dossier.

Favoritos: lectura corta se completa; error/EOF prematuro impide sobrescribir. Por decisión explícita, apertura fallida permite crear el archivo: el firmware no distingue ausencia de error EIO. Contenido completo inválido permite reparar. No confundir reemplazo atómico con persistencia física demostrada.

Verificación y medidas finales T-19: véase la sección correspondiente del dossier y los manifiestos `build/lab/{build,ui-tests}.json`, `build/native/{build,ui-tests}.json`. Copias anteriores: `build/before-t19/lab` y `native`. Cada variante entrega TAP, CODE.bin, mapa, configuración y ambos manifiestos. La salida raíz final es nativa; reconstruir/archivar con `tools/build.py [--lab]`, `tools/test_ui.py`, `tools/archive.py <lab|native>`.

Pruebas host: `tools/test_client.py`, `tools/test_net.py` (4configuraciones + HTTP/JSON + XFS), `tools/test_archive.py`. CPU: `tools/test_ui.py` en cada variante y `tools/test_mockup.py` tras regenerar maqueta. `git diff --check` antes de entregar. No ampliar pruebas tras cambios sólo documentales; los manifiestos vinculan fuentes y artefactos. No hay versión estable publicada ni tags; changelog acumulativo bajo Unreleased.

Restricción vigente: «No toques el escritorio sin mi permiso. Yo pruebo el FuseX». No se han abierto ventanas ni automatizado entradas. HW PENDING: cartucho, persistencia XFS, NAT público y peor pila ROM/IRQ/NMI. Las pruebas CPU interceptan XFS y sustituyen fronteras de red/frame_wait en RAM; no acreditan firmware. Las evidencias antiguas de FuseX no validan los TAP nuevos.

Producto: cartucho Spectranext en Spectrum48K, no Spectrum Next nativo. MATCH público HTTPS descubre/empareja; UDP mantiene enlaces y lobby/presencia. Ocho contactos, borradores120, historial32filas/contacto en XFS; sólo128B de buffers de historial en Spectrum. Se mantiene un único envío global pendiente. SDK externo fijado a `766095a71b72f19ec0efd5635c3d150d6b6bdb83`, sin modificar proyectos de origen ni propuesta Gemini. Licencia del SDK pendiente antes de redistribución. TLS del SDK aún puede pausar el muestreo de teclado.

Uso y controles: [README.md](README.md). T-17/18 y pruebas históricas: dossier. Fuente y evidencia del mockup aceptado anteriores permanecen en `build/mockup-before-main`; los intentos rechazados T-15/16 en `build/gui-rejected-T15-T16-20261106-130025`. No reintroducir eco de los peers.
