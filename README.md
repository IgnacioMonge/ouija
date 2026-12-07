# OuijaZX

Nombre oficial: **OUI-JA!**, el que muestra el banner. OuijaZX es el nombre de desarrollo: repositorio, binarios, ficheros y servicio MATCH lo conservan.

Mensajería para el cartucho **Spectranext** en un Spectrum48K. Usa el MATCH público de Spectranext para descubrir y emparejar contactos; los mensajes viajan por UDP entre los dispositivos. Mantiene enlaces anteriores y vuelve a anunciarse tras cada pareja, para conservar lobby y conversaciones. **No requiere desplegar un servidor OuijaZX.**

La pantalla v40 muestra el chat a la izquierda y los contactos a la derecha. Bajo la «O» comienza el subtítulo «IS ANYONE THERE?» en Ikkle4. El estado y el reloj quedan a la derecha del logo. Debajo de los paneles queda el editor de dos líneas. EDIT muestra el menú Ikkle4 en la última fila. El cliente mantiene hasta 16 conversaciones con un borrador de 120 caracteres y 64 filas de historial por chat. La interfaz está en inglés.

## Compilar para uso normal

Para probar la compilación LAN de `main` en el cartucho, descarga [OuijaZX.tap](build/lan/OuijaZX.tap). En el TNFS de prueba de `192.168.0.211`, ejecuta `%load "ACABADO.zx"`. El arranque con `DEV.zx` carga el mismo TAP.

La compilación requiere Python 3.11, GNU make y z88dk en PATH. El checkout de SpectraNext debe contener el commit `7b5440e` del SDK 0.15.0. Usa `--spectranext RUTA` para indicar su ubicación.

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build.py --name Ignacio
```

El nombre es opcional: se toma del MATCH del cartucho. El serial del cartucho identifica al dispositivo. Servicio predeterminado `ouijazx.v1`, API `https://match.spectranext.net/match` y STUN público `stun.l.google.com:19302`. Se exige firmware con identidad MATCH; referencia: `1.4-5217bab9`. No hay cuentas ni tokens compilados.

`--service NOMBRE` separa un grupo compatible; `--utc-offset MINUTOS` configura el desfase del reloj NTP (predeterminado: desfase local al compilar). El historial de la sesión vive en la SRAM del cartucho: 12 chats abiertos de 128 filas cada uno. Se pierde al apagar o reiniciar. El cliente necesita 18 de las 20 páginas SRAM que el firmware 1.4 deja libres. El slot 0 debe ser XFS local. Amigos (favoritos) y bloqueados guardados en `/OUIJAZX.FAV` y `/OUIJAZX.BLK`, hasta 32 seriales por lista, mediante reemplazo atómico. Si aparece «List unverified. Reconnect to edit», reconecta desde STATUS para volver a leer el archivo. Borradores en RAM. No hay buzón offline.

El cliente reutiliza HTTPS entre respuestas HTTP/1.1 delimitadas, evitando abrir TLS en cada consulta del lobby. Cierra ante HTTP/1.0, cierre remoto, framing sin longitud, error o datos sobrantes; conserva la identidad de los reintentos. Drena la respuesta antes de cerrar para evitar la pérdida de bytes en CLOSE_WAIT. CONNECT/SEND del SDK siguen siendo bloqueantes, incluida la conexión inicial y las reconexiones.

## Probar en FuseX

Se prueba el mismo `build/OuijaZX.tap` que va al cartucho. FuseX `1.10.0-fusex-0.8` resuelve los nombres del controlador Spectranext sin rellenar su caché SNI, y el HTTPS a MATCH falla en el emulador. Se corrige en el emulador, no en el cliente: `tools/build_fusex.py` aplica `tools/fusex/*.patch` a esa etiqueta y compila con MSYS2 UCRT64 (`C:\msys64`). Además instala en sus `roms/` la parte Z80 del firmware `1.4-5217bab9`, en lugar de la `1.2-f844ddb7` de esa versión; necesita que `tools/firmware_ref.py` de SpectraNext la haya desempaquetado. `--roms-only` no recompila.

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build_fusex.py
```

Resultado: `build/fusex/1.10.0-fusex-0.8-sni/fuse.exe`. Esta compilación no usa libxml2, zlib ni libpng: guarda `fuse.cfg` en INI y no hace capturas PNG. MATCH sólo intercambia direcciones públicas: dos extremos detrás del mismo NAT sólo se enlazan si el router reenvía UDP hairpin (el de la prueba del 2026-11-07 no lo hace).

### macOS

El mismo preparador compila el frontend **SDL2** de FuseX para la arquitectura del Mac. Usa Command Line Tools, sin necesitar Xcode completo. Conserva `/Applications/FuseX.app`; la aplicación preparada queda en `build/fusex/1.10.0-fusex-0.8-sni/FuseX.app`. Los menús del emulador son los de SDL2 (F1), no los de Cocoa. La fuente fijada conserva `1.10.0-fusex-0.2` en `--version`; el commit compilado es el de la etiqueta `1.10.0-fusex-0.8`.

Preparación desde la raíz del repositorio (Python 3.11 ya instalado):

```sh
HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1 brew install autoconf automake libtool pkg-config cmake sdl2
python3.11 -m venv build/venv
build/venv/bin/python -m pip install z80==1.2.0 Pillow==13.0.0 capstone==5.0.9
build/venv/bin/python tools/build.py
mkdir -p build/downloads
curl --fail --location --output build/downloads/beta-1.4-5217bab9-SPECTRAN.EXT https://ota.spectranext.net/beta-1.4-5217bab9-SPECTRAN.EXT
build/venv/bin/python ../SpectraNext/tools/firmware_ref.py build build/downloads/beta-1.4-5217bab9-SPECTRAN.EXT --out build/firmware/1.4-5217bab9
build/venv/bin/python tools/build_fusex.py --firmware-dir build/firmware/1.4-5217bab9
build/venv/bin/python tools/test_ui.py
build/venv/bin/python tools/test_saved_io.py
```

La imagen OTA fijada tiene SHA256 `5a8f5f415e7701220adda1213fb9c0d6f3aa78f33e8a31b478ba00f949b7e42e`; el preparador comprueba además los tres hashes de las ROM antes de instalarlas. El parche adicional `fusex-1.10-macos-sdl2-ui.patch` selecciona las funciones de menú y guardado por frontend (`UI_COCOA`), en vez de asumir Cocoa en todo macOS. No altera el cliente.

La app usa el perfil separado `build/fusex/1.10.0-fusex-0.8-sni/profile/fuse-emulator`: Spectrum 48K, 100 %, cartucho habilitado y sin guardar ajustes al cerrar. Si existe `build/OuijaZX.tap`, reutiliza `prepare_fusex_profile` de SpectraNext para preparar una ROM mutable local con autoboot y `xfs/{boot.zx,FUSEX.tap}` con ese TAP. Las ROM de referencia del bundle conservan sus hashes. Los favoritos e historiales de otras instalaciones no participan. Volver a ejecutar el preparador, o `--roms-only`, actualiza esa copia del TAP; no abre el emulador.

Para la prueba manual, abrir esa `FuseX.app`. La validación automática sólo ejecuta `--version`/`--help`, antes de inicializar vídeo. El arranque gráfico, TLS desde FuseX, mensajes reales y cartucho siguen pendientes del usuario.

## Ciclo de prueba sin teclear

`tools/devloop.py` evita escribir `%mount`/`%fs`/`%tapein` en cada prueba. TAP predeterminado: `build/OuijaZX.tap`; cualquier otro bajo `build/` (por ejemplo `build/contacts-demo/Contactos16.tap`) se pasa como argumento.

- **FuseX** (`tools/build_fusex.py` ya ejecutado): `python tools/devloop.py fusex [TAP]` copia el TAP al perfil propio del FuseX preparado (`xfs/FUSEX.tap`, `boot.zx`, ROM local con autoboot) y abre el emulador, que arranca el cliente sin entrada. Ese perfil tiene su propio XFS; no usa `%USERPROFILE%\xfs`.
- **Cartucho**: `python tools/devloop.py hw [TAP]` escribe `build/DEV.zx` (`%tapein` del TAP y `LOAD ""`) y sirve `build/` por TNFS (UDP 16384, `tnfsd` de `SpectraNext/tools/dev bootstrap-tnfs`). Una sola vez, con `--install-loader`, imprime los comandos que guardan `build/DEVBOOT.zx` como `boot.zx` del slot 0: espera 3 s, monta `tnfs://IP/` en el slot 3, lo selecciona y carga `DEV.zx`. Desde entonces cada prueba es compilar y reiniciar el Spectrum; cambiar de TAP sólo regenera `DEV.zx` en el host. El cliente selecciona el slot 0 para su XFS, así que cargar desde el slot 3 no lo altera. Sustituye un `boot.zx` previo del cartucho, y hay que repetir la instalación si cambia la IP del host (conviene una reserva DHCP). HW PENDING.
- **Contacto de prueba en la misma red**: `python tools/devpeer.py` publica el contacto ECHO en el MATCH público, responde STUN en UDP 3478 y contesta cada mensaje con `echo: TEXTO`. `--count N --name USR --port 16410 --stun-port 0` añade N contactos más (USR01…) con presencias variadas. El cliente debe compilarse con `tools/build.py --stun IP_DEL_HOST --stun-port 3478 --service ouijazx.dev`, para que ambos extremos anuncien su dirección LAN y no dependan del hairpin del router. MATCH, lobby, emparejamiento y mensajería OZ1 son reales; el paso por NAT no se prueba. Compilar sin esas opciones restaura el cliente normal. `python tools/devcrowd.py` sustituye a devpeer por nueve contactos con comportamientos distintos (eco, charla espontánea, solicitudes entrantes, rechazo, silencio, mensajes sin ACK, salidas del lobby, cambios de presencia y cuelgues); `--only` elige algunos y la ayuda del script describe cada uno.

## Manejo

Si al arrancar falta el cartucho o no hay 18 páginas SRAM libres, el cliente muestra el motivo. Pulsa **ENTER** para reintentar cuando esté disponible.

Al conectar, el panel de chat presenta **OUI-JA!**, el crédito de autor y el paso en curso. **CHECKING** comprueba identidad y almacenamiento, **ADDRESS** obtiene la dirección pública con STUN y **JOINING** entra al lobby por HTTPS. Si hace falta otro intento, aparece **RETRYING**. Cuando MATCH confirma la sesión, se retira la bienvenida y la cabecera muestra ONLINE, AWAY o BUSY. Si MATCH falla con un chat directo abierto, se puede seguir conversando por ese enlace.

El cliente arranca con la pantalla v40 de 256×192 del tema SPCTNX. El logo, los marcos y los rótulos fijos proceden de la [referencia visual v40](assets/ui-v40.screen). Entrega local: `build/OuijaZX.tap`, para cartucho y FuseX; un nuevo build la sobrescribe. `tools/build.py`, `tools/test_ui.py` y `tools/archive.py native` guardan en `build/native` TAP, `CODE.bin`, mapa, configuración, `build.json` y `ui-tests.json`; el archivo rechaza conjuntos incompletos o con hashes distintos. La [maqueta previa sin red](specs/mockups/OuijaZX-Mockup.tap) queda como referencia de diseño.

- **EDIT (Caps Shift+1)** abre el menú con **STATUS** seleccionado. **5/8** o **←/→** cambian de grupo. **6/7** o **↓/↑** recorren sus acciones. **Enter** abre el grupo o ejecuta la acción visible. **EDIT** y **BREAK** cierran el menú.
- **Caps Shift+6/7:** baja/sube una fila. El directorio admite 128 contactos y tiene 12 filas de pantalla. Los rótulos **CONNECTED**, **FAVORITES**, **LOBBY** y **BLOCKED** aparecen cuando hay personas en ese grupo. Una línea continua de un píxel va de cada título al borde derecho del panel. El siguiente grupo empieza directamente con su título. El pie queda libre hasta que abres el menú con EDIT. CONNECTED indica un enlace UDP confirmado. Cada persona aparece una vez y un bloqueo tiene prioridad. Las flechas saltan los rótulos y el contador solo cuenta personas. Puedes mantener 12 chats abiertos. Al desplazarte, el chat abierto conserva su posición. **Enter** activa la fila del cursor: abre su chat o, si aún no está aceptado, envía la solicitud. **Caps Shift+5/8:** mueve el cursor del borrador. **Caps Shift+2 (TAB):** salta al último contacto con mensajes sin leer o vuelve al anterior. **Caps Shift+3/4** o **Symbol Shift+Q/W:** historial arriba/abajo; **Symbol Shift+I/E:** vuelve al final.
- En el editor, **Enter** envía y **Delete (Caps Shift+0)** borra antes del cursor. Pulsa **BREAK (Caps Shift+Espacio)** para volver a los contactos. Desaparece el cursor de escritura. Elige otra fila con **Caps Shift+6/7** y pulsa **Enter**. Cada chat abierto recupera sus mensajes, el punto del historial que estabas leyendo, el borrador y la posición del cursor. **Enter** sobre la misma fila vuelve a editar el borrador. Los mensajes entrantes siguen llegando durante la selección.
- El menú inferior usa Ikkle4. **STATUS** ofrece ONLINE/DISCNT, AWAY y BUSY. **USER** actúa sobre el contacto seleccionado con ADDFAV/REMFAV, BLOCK/UNBLCK, FORGET, CLOSE y FAVS/ALL. **CLOSE** libera el chat seleccionado y descarta su historial y borrador. **FORGET** retira además el contacto del directorio y conserva su preferencia guardada. **THEME** elige SPCTNX, TERMNL (verde sobre negro), COMNDR (azul con barras cian y blancas) o ALTOX (negro sobre blanco). **CONFIG** gestiona favoritos y bloqueados. **HELP** muestra los atajos en la barra de avisos y **ABOUT** muestra autor y licencia.
- **CONFIG:** muestra amigos (favoritos guardados) y bloqueados, incluidos los ausentes, por serial completo y nombre si se conoce. **TAB** alterna las listas; **Caps Shift+6/7** selecciona; **Enter** quita el favorito o desbloquea; **BREAK** vuelve al chat conservando el borrador. El lobby y la recepción siguen activos. Las listas se cargan al intentar **ONLINE**. Los favoritos y bloqueados guardados también aparecen en el panel de contactos cuando están desconectados. Si aún no se conoce el apodo, la fila enseña el inicio del serial y CONFIG muestra sus 16 dígitos. Si no pueden leerse o están corruptas, la conexión se detiene y no se sobrescriben: restaura una copia válida o recupera el almacenamiento y reintenta ONLINE. Aceptar una solicitud con Y no añade un amigo permanente.
- ENTER, EDIT, TAB, BREAK y LIVE actúan una vez por pulsación; escribir, borrar y moverse conservan repetición. Soltar Shift antes de la tecla base de un atajo no escribe esa tecla. Los cambios de conexión cierran el menú STATUS; al reabrirlo, STATUS ofrece las acciones de la conexión actual.
- Nadie abre un chat contigo sin permiso. Para hablar con alguien aún sin aceptar, pon el cursor en su fila y pulsa **Enter**: sólo se envía la solicitud, sin ningún mensaje, con el aviso «Chat request sent». Si acepta, «… accepted your request» y el chat se abre si el cursor sigue allí; si no, con otro **Enter**. Si rechaza, «… rejected your request»; si no contesta en 30 s, «… did not answer»; si MATCH no lo permite, «… is not available». Tus favoritos y quien hayas aceptado se abren al momento con **Enter**.
- Una solicitud entrante se indica con un icono de interrogación junto al contacto. En el aviso, el icono acompaña al apodo. Cuando seleccionas al remitente, el icono y las teclas **Y/N** permiten responder. **Y** acepta y abre el chat, **N** la rechaza, avisa a quien la pidió y deja su fila, y **BREAK** aparta el cursor sin contestar; ninguna otra tecla actúa. Si quien te escribe ya te tenía aceptado y había perdido el enlace, su mensaje llega al aceptar. Mientras suena, el lobby no se refresca y quien intente escribirte recibe «Contact busy» (o «… is not available», si pedía chat). **BLOCK** guarda su identificador en `/OUIJAZX.BLK` (hasta 32): el contacto sigue en el lobby con un aspa y conserva historial y borrador, pero no puede pedirte chat ni escribirte y su chat no se puede abrir hasta **UNBLCK**. Tras desbloquearlo, **Enter** permite volver a abrir el chat o solicitar conversación, según su estado. Se rechaza mientras ese contacto espera acuse. CONFIG permite desbloquear también a los ausentes.
- En el chat, el nombre del contacto y `<` preceden al texto recibido. `YOU >` identifica el envío confirmado, `YOU ?` el pendiente y `YOU !` el fallo. Las continuaciones empiezan un carácter dentro del margen. Al enviar se vacía el editor. Si el envío falla, caduca el acuse o se pierde la conexión, se recupera el texto cuando el borrador sigue vacío. El editor conserva los 120 caracteres por contacto, incluidas mayúsculas y minúsculas. La pantalla muestra BOWL en mayúsculas. El historial guarda el texto en mayúsculas, y `` ` { | } ~ `` como `@ [ \ ] ^`.
- El extremo derecho de la barra inferior del chat indica cómo reconectar, seleccionar un contacto o enviar desde el editor. Los avisos temporales ocupan esa barra y una solicitud seleccionada mantiene **Y/N** en primer plano. El pie del directorio muestra el número de contactos visibles sobre el total y las flechas de desplazamiento. Con FAVS activo, el numerador cuenta los favoritos visibles.
- Cada contacto tiene un icono de hasta 5 × 5 píxeles. En contactos ordinarios, el aro indica **disponible**, la media luna **ausente**, la raya **ocupado** y el aro pequeño **desconectado**. Los favoritos llevan una estrella cuyos trazos se acortan con esos estados. Una interrogación señala una solicitud tanto en el directorio como en el aviso. El sobre indica mensajes sin leer y el aspa identifica un bloqueo. La selección conserva su fondo cuando parpadea el sobre.
- Si una recepción falla al guardar en XFS, reanuda las filas pendientes sin duplicarlas. Hasta completarla o reconectar se conserva el borrador y se pausa el envío a ese contacto; lobby y demás conversaciones siguen activos.

## Verificar

```powershell
& 'C:/Program Files/Python311/python.exe' tools/test_client.py
& 'C:/Program Files/Python311/python.exe' tools/test_net.py
& 'C:/Program Files/Python311/python.exe' tools/test_archive.py
& 'C:/Program Files/Python311/python.exe' tools/test_ui.py
& 'C:/Program Files/Python311/python.exe' tools/test_saved_io.py
& 'C:/Program Files/Python311/python.exe' tools/match_live_probe.py --self-test
git diff --check
```

HTTP/JSON y XFS tienen pruebas propias en `tests/test_match_api.c` y `tests/test_history.c`. `build/build.json` vincula fuentes, SDK y artefactos; `build/ui-tests.json` registra las comprobaciones CPU, los límites de escrituras en vídeo y la pila ejercitada del TAP que acompaña. La nueva integración no se ha abierto ni automatizado en FuseX: el usuario controla el escritorio y las pruebas interactivas. `build/match-current-fusex-tests.json` y `build/match-probe.json` son evidencia histórica de la red anterior, no validación del nuevo TAP ni de NAT real.

MATCH aporta encaminamiento, no identidades autenticadas ni cifrado del tráfico P2P; un bloqueo no frena a quien falsifique su identificador. La ruta directa exige UDP accesible y no tiene relay de respaldo. **HW PENDING:** validación física, NAT público y peor caso de pila con ROM pendientes.

Decisiones/cobertura: [dossier](specs/ouijazx.md). Continuación: [HANDOFF.md](HANDOFF.md). Procedencia y licencia: [THIRD_PARTY.md](THIRD_PARTY.md).
