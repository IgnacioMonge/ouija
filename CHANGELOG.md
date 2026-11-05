# Changelog

Cambios relevantes de OuijaZX. El proyecto todavía no tiene una versión publicada.

## [Unreleased]

### Added

- Maqueta TAP interactiva de pantalla compartida: 24 contactos ficticios con paginación, chat lateral, estados gráficos, sobres parpadeantes, borradores separados y taboption oculto hasta EDIT. Renderer compartido actual, fuente y cuatro temas existentes; sin red ni SDK, con fuentes, build reproducible y pruebas del binario Z80.
- Concepto inicial de mensajería para Spectranext con lobby, presencia y conversaciones privadas.
- Handoff, dossier de producto, criterios propuestos y primeras tareas para continuar el desarrollo.
- Propuesta original de Gemini y referencias a las bases técnicas de SpecTalkZX y NetChessZX/Shatranj.
- Cliente Spectranext con lobby, estados, favoritos, ocho conversaciones, borradores separados, historial circular y scroll; banner, badge, cuatro temas, fuente y avisos Ikkle-4 de SpecTalkZX.
- Lector de teclado original de SpecTalkZX, con BREAK, cursores, borrado y repetición; barra inferior con identidad, conversación, conectados, reloj e indicador de conexión.
- Selector y `taboption` de NetChessZX con las acciones fuera del historial y la entrada; dibujo incremental y pantalla inactiva en reposo.
- Descubrimiento y emparejamiento mediante MATCH público de Spectranext, sin servidor OuijaZX: HTTPS para el lobby y enlaces UDP directos que se conservan al reanunciar presencia.
- Acuses del destinatario vinculados a UUID, endpoint y secuencia, deduplicado y reintento acotado; el borrador se conserva sin confirmación.
- Historial temporal en XFS y favoritos locales mediante reemplazo atómico del SDK; reloj NTP.
- Laboratorio con FuseX del backend Spectranext, API pública, dos peers sin eco y fixture STUN local reutilizada de NetChessZX.
- Build TAP con SDK externo fijado, registro de memoria/hashes, pruebas HTTP, almacenamiento, cliente, transporte y binario Z80; atribución y licencia del código derivado.

### Changed

- El cliente con red integra la pantalla compartida aprobada: contactos compactos, selección inmediata, sobres individuales, chat de40columnas y borrador de tres filas. Historial y acciones pasan a CHAT/YO/TEMA; letras y números quedan disponibles para escribir. Los avisos Ikkle usan la fila del menú mientras está oculto.
- El scroll y las actualizaciones del cliente quedan limitados al panel o carácter afectado; se conserva la lista durante recepción, scroll y cambio de chat. Entrantes `>`, salientes `<` y marcas breves de pendiente/fallo sustituyen las cabeceras de autor separadas. Se mantienen ACK, reintentos XFS, borradores e historial por contacto; builds de cartucho y laboratorio con pruebas CPU y memoria registradas.
- Dossier con contrato de mensajes, límites medidos y cobertura separada de CPU, laboratorio, TLS y hardware.
- Evidencia host/CPU de las variantes actuales de cartucho y laboratorio, separada de las pruebas históricas de FuseX con API pública; pendientes manuales y físicos explícitos.

### Fixed

- Cliente y maqueta encadenan los mensajes sin filas vacías artificiales, mantienen la entrada blanca sobre azul oscuro y conservan la línea blanca bajo el banner con taboption. El dibujo actualiza sólo los caracteres, atributos o iconos que cambian; reconstrucción completa únicamente al arrancar o cambiar de tema, con límites de escrituras de vídeo comprobados en Z80.
- Las consultas del lobby reutilizan HTTPS cuando el framing y el servidor lo permiten; evita repetir TLS en cada consulta y reconecta ante cierre, error o datos inesperados.
- Una recepción con escritura XFS fallida reanuda las filas pendientes sin duplicar las ya guardadas; el avance se descarta al cambiar de sesión.
- Los mensajes UDP rechazan NUL y cualquier byte no imprimible en todo el payload, antes de guardar o emitir un ACK.
- Caducar un enlace conserva cuerpo, instancia e ID de una petición HTTPS pendiente durante sus reintentos; antes de enviarla permite volver a anunciar presencia.
- Los peers de laboratorio confirman recepción sin generar eco; envío y recepción no sustituyen el contenido de la barra inferior.
- Recibos antiguos, de otro contacto o de un emparejamiento anterior no confirman mensajes nuevos; un fallo de selección pendiente no cancela el envío a otro contacto.
- Compatibilidad con los defectos de caché SNI y drenaje CLOSE_WAIT de FuseX 0.8, sin modificar el emulador ni desactivar TLS.
