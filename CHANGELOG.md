# Changelog

Cambios relevantes de OuijaZX. El formato sigue [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/). El proyecto todavía no tiene una versión publicada: `Unreleased` describe la primera, tal como está hoy.

## [Unreleased]

El desplazamiento del chat al enviar y el aviso al recibir durante la lectura están comprobados en el cartucho. El usuario también confirmó en el cartucho que el reflejo avanza con más fluidez. El arranque de neón, el reflejo negro de Alto, la edición del nombre en CONFIG, el nombre de los favoritos desconectados, el nuevo límite del editor y la cabecera con los dos nombres esperan prueba física. Las medidas de cada build y la cobertura de las pruebas están en el [dossier](specs/ouijazx.md#326-medidas-y-verificación).

### Added

- **Lobby y presencia**
  - Bajo el logo aparece tu nombre en el lobby. Al abrir un chat se ven ambos nombres, separados por el `&` de la ROM del Spectrum. El título identifica la conversación abierta mientras recorres otros contactos.
  - Lobby de hasta 128 contactos sobre el servicio público MATCH de Spectranext, sin servidor OuijaZX. La lista se renueva cada segundo.
  - Grupos `REQUESTS`, `CONNECTED`, `FAVORITES`, `LOBBY` y `BLOCKED` dentro de la lista, con un contador de los contactos conectados: los que se ven sobre el total. Los favoritos y los bloqueados guardados aparecen aunque estén desconectados.
  - Presencia `ONLINE`, `AWAY`, `BUSY` y `OFFLINE`, con un icono de forma distinta para cada una en los cuatro temas. Cambiar de estado no detiene la interfaz.
  - `STATUS > DISCNT` mantiene la pregunta pendiente aunque llegue un mensaje. Solo Y cierra la sesión y avisa a los contactos enlazados y a MATCH. Cualquier otra tecla cancela y se consume hasta soltarla. Un enlace sin respuesta cae a los 15 s.
  - Al conectar, el área del chat muestra el progreso real: identidad, almacenamiento, dirección pública, alta en MATCH y reintentos. El indicador de presencia muestra solo el estado. Un fallo temporal del lobby conserva los enlaces ya abiertos.
- **Solicitudes de chat**
  - Cuando un nick coincide con el de otro contacto o con el tuyo, la fila, el aviso de solicitud y la cabecera del chat identifican al contacto con un punto medio (`·`) y dos dígitos hexadecimales. La marca desaparece al quedar un único nick.
  - ENTER sobre un contacto envía una solicitud, sin mensaje. Sobre un contacto desconectado no abre nada y avisa con «NOMBRE is offline»; un chat ya abierto con él se sigue pudiendo leer. Quien la pide ve si se aceptó, se rechazó, el contacto no está disponible o, a los 60 s, no hubo respuesta.
  - Quien la recibe ve al contacto en `REQUESTS` y responde con Y o N. Durante la edición de NAME, las letras siguen en el borrador. Al cerrar CONFIG vuelve la pregunta si el contacto seleccionado sigue esperando. Sin respuesta, la solicitud se retira a los 55 s. Un contacto ya aceptado enlaza sin volver a preguntar.
- **Chats e historial**
  - 12 chats abiertos a la vez, con 128 filas de historial cada uno. El historial vive en la SRAM del cartucho y se pierde al apagar o reiniciar.
  - El editor muestra todo el borrador en dos líneas de 58 y 60 caracteres. Al llenarlas, conserva el texto y el cursor aunque se intente insertar en medio. La recepción admite mensajes de hasta 120 caracteres de clientes anteriores. Los mensajes se muestran en mayúsculas. Cada chat conserva su historial, su posición de lectura, su borrador y su cursor.
  - Un envío muestra `∧` mientras espera el acuse, `>` cuando se confirma y `!` si falla. Si no llega el acuse, el texto vuelve al editor salvo que ya haya otro borrador. Un reintento no duplica el mensaje en el destino.
  - Editor con cursor desplazable, inserción y borrado en mitad del texto, y respuesta rápida con CAPS SHIFT+2 al último contacto con mensajes sin leer.
  - El historial se recorre con ↑/↓ desde el editor, con CAPS SHIFT+3/4 o con SYMBOL SHIFT+Q/W. Enviar devuelve el chat al último mensaje, igual que CAPS SHIFT+ENTER o SYMBOL SHIFT+I/E. Si llega un mensaje mientras lees más arriba, conservas la posición y el pie muestra el nombre del remitente.
  - Marca de scroll: cuatro puntos en la línea derecha del marco del chat señalan la posición mientras el historial se mueve.
  - `USER > CLOSE` libera un chat y `USER > FORGET` quita además el contacto de la lista.
- **Amigos y bloqueados**
  - Favoritos y bloqueados guardados en el cartucho, hasta 32 de cada lista, mediante reemplazo atómico. Si una lista no se puede leer, el cliente conserva el archivo, avisa con «Saved lists unreadable; retry ONLINE» y no entra en el lobby.
  - El lobby y `CONFIG > FRIENDS` recuerdan el último nombre guardado de cada favorito. FRIENDS lo muestra también tras FORGET o DISCNT. Un error de escritura se reintenta con el próximo anuncio del favorito. Los favoritos guardados con versiones anteriores aprenden el nombre en su próxima aparición.
  - `USER > BLOCK` corta los mensajes y las solicitudes del contacto y lo deja a la vista, con su historial y su borrador. MATCH no autentica identificadores: un bloqueo no frena a quien falsifique el suyo.
- **CONFIG**
  - Cuatro pestañas: `SETTINGS`, `SOUNDS`, `FRIENDS` y `BLOCKED`.
  - `SETTINGS` ajusta la zona horaria (UTC-12 a UTC+14), el tema, el estado inicial y el filtro de la lista. Todos los valores empiezan en la misma columna. El ajuste `LOGO` controla la animación en la siguiente carga. `SAVE` guarda los ajustes en el cartucho. El tema y el filtro que muestra son los que están en uso, también si se cambiaron desde los menús `THEME` y `VIEW`.
  - `NAME` permite guardar un nombre propio de Ouija de hasta 12 caracteres. ENTER confirma, BREAK cancela y guardar el campo vacío recupera el nombre del cartucho. Al editar, dos líneas de ayuda bajo `SERVICE` explican cómo recuperar el nombre y cómo guardar o cancelar. Escribir y borrar solo actualizan la fila `NAME`. El lobby recibe el cambio en el siguiente anuncio, con los chats abiertos.
  - Tras un error al guardar NAME o los ajustes, el cliente comprueba el archivo publicado. Si la lectura tampoco se puede verificar, conserva la edición y permite reintentar. El filtro ALL/FAVS sigue activo al desconectar y volver a ONLINE.
  - `SOUNDS` activa, juntos o por categoría, los avisos del altavoz: conexión y desconexión, solicitud entrante, favorito que se conecta y mensaje nuevo.
  - `FRIENDS` y `BLOCKED` recorren las listas guardadas, también los contactos ausentes, y permiten quitar entradas.
- **Interfaz**
  - Pantalla compartida: el chat y su editor a la izquierda, la lista de contactos a la derecha y el reloj NTP en la cabecera. El lobby sigue activo mientras se lee o se escribe.
  - Cuatro temas (`SPCTNX`, `TERMNL`, `COMNDR` y `ALTOX`) que se cambian en vivo y conservan el contenido de la pantalla.
  - Menú inferior con EDIT: `STATUS`, `USER`, `VIEW`, `THEME`, `CONFIG` e `INFO`. `HELP` alinea los atajos con los separadores. `ABOUT` muestra los créditos y la dirección del repositorio, `github.com/IgnacioMonge/ouija`.
  - Texto de 64 columnas y scroll de los paneles en ensamblador, derivados de SpecTalkZX: una fila de chat solo redibuja los bytes que cambian y los paneles se desplazan sin mover el marco ([§32.9 del dossier](specs/ouijazx.md#329-render-de-texto-y-scroll-frente-a-spectalkzx)).
  - El pie del chat muestra la acción disponible. Las preguntas pendientes se leen en todo momento. Un reflejo blanco en Spectranext, Terminal y Commander, y negro en Alto, recorre las letras sobre el fondo fijo. Las consultas de MATCH se atienden entre pasadas y el chat por UDP sigue activo. La interfaz está en inglés.
- **Red y arranque**
  - Al cargar por TNFS con `DEV.zx`, el borde y el papel pasan a negro antes de abrir el TAP. Cada destello cambia el BRIGHT del logo. En el último aparece «IS ANYONE THERE?» y el logo permanece en pantalla mientras se carga el cliente. La versión `1.0.0dev` figura bajo la A en el banner de la aplicación. Con `LOGO` en `OFF` y guardado se omite la animación. Al terminar la carga se abre el cliente inmediatamente y conecta al lobby si el estado inicial lo permite.
  - Descubrimiento por HTTPS en MATCH, dirección pública por STUN y mensajes directos por UDP entre los dos Spectrum, cada uno con su acuse. No hay relay, cifrado entre pares ni identidades verificadas.
  - Las consultas del lobby reutilizan la conexión HTTPS y reconectan ante un cierre, un error o datos inesperados. El reloj sigue contando los fotogramas de espera de MATCH y UDP.
  - El arranque necesita el slot 0 como XFS local y 18 de las 20 páginas SRAM que deja libres el firmware 1.4. Si no encuentra el cartucho o no hay SRAM libre, se detiene con un aviso en lugar de continuar.
- **Desarrollo y documentación**
  - README en [inglés](README.md), [español](README.es.md), [francés](README.fr.md), [alemán](README.de.md), [polaco](README.pl.md), [chino simplificado](README.zh-CN.md) y [japonés](README.ja.md), con logo para página clara u oscura, capturas, inicio rápido, edición del nombre desde CONFIG, controles y novedades por versión. `tools/screenshots.py` genera desde el binario Z80 las imágenes, incluida la animación de arranque.
  - [Guía de desarrollo](docs/desarrollo.md): compilación, FuseX, ciclo de prueba y verificación.
  - `tools/build.py` compila el TAP con el SDK SpectraNext 0.15.0 fijado y registra memoria y hashes en `build/build.json`. Falla si un valor del mapa de memoria deja de coincidir entre C y ensamblador.
  - La compilación comprueba los hashes de las fuentes desde la generación de recursos hasta el empaquetado. Las pruebas Z80 toman del manifiesto el servicio y el desfase horario. El perfil admite horas UTC enteras entre −12 y +14.
  - Las pruebas de host y del Z80 enlazado cubren también las tres rutinas optimizadas de historial, destino UDP y nonce. `tools/test_layers.py` comprueba el aislamiento entre las capas y `tools/archive.py native` exige pruebas del mismo build.
  - Las demos de contactos y CONFIG se reconstruyen con su ABI histórica. La maqueta T-25 se comprueba byte a byte contra el TAP versionado. [Reproducción de las maquetas](specs/mockups/README.md).
  - El cliente usa ensamblador en línea para gran parte del analizador de MATCH y del manejo de teclas. Los módulos que también se compilan en host conservan su versión C para las pruebas. `work/asm-leaves/run.py` compara la pantalla y el estado del binario Z80 con los de un build de referencia, que no está versionado. Sus mutaciones invierten saltos condicionales o ponen un `RET` en la entrada de una función y anotan si algún diferencial lo nota; [§32.8 del dossier](specs/ouijazx.md#328-hojas-en-ensamblador) detalla las que no se detectan y lo que ese operador no cubre.
  - `tools/build_fusex.py` prepara FuseX `1.10.0-fusex-0.8` en Windows o macOS con los parches de `tools/fusex` y el firmware `1.4-5217bab9`, para probar el mismo TAP que va al cartucho.
  - `tools/devloop.py` carga el TAP en FuseX o en el cartucho sin teclear. `tools/devpeer.py` y `tools/devcrowd.py` publican contactos de prueba en la red local. En `devcrowd.py`, `--call-device SERIAL` limita las solicitudes de LLAMA al cartucho indicado.
  - [Dossier de producto](specs/ouijazx.md) con requisitos, decisiones y medidas, y [procedencia y licencias](THIRD_PARTY.md) del código derivado de SpecTalkZX y NetChessZX, las fuentes Bow Commander e Ikkle-4 y ZX0.

[Unreleased]: https://github.com/IgnacioMonge/ouija/commits/main/
