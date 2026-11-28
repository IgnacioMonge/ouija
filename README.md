# OuijaZX

Nombre oficial: **OUI-JA!**, el que muestra el banner. OuijaZX es el nombre de desarrollo: repositorio, binarios, ficheros y servicio MATCH lo conservan.

Mensajería para el cartucho **Spectranext** en un Spectrum48K. Usa el MATCH público de Spectranext para descubrir y emparejar contactos; los mensajes viajan por UDP entre los dispositivos. Mantiene enlaces anteriores y vuelve a anunciarse tras cada pareja, para conservar lobby y conversaciones. **No requiere desplegar un servidor OuijaZX.**

Una pantalla: contactos a la izquierda y conversación seleccionada a la derecha. Iconos de estado, corazones de favorito y sobres por contacto, entrada en negro con tinta blanca (tema 1) y dibujo incremental. Conserva banner, cuatro temas, avisos Ikkle-4, teclado y `taboption` de SpecTalkZX/NetChessZX; fuente de 64 columnas de Bow Commander y badge Spectranext. La interfaz está en inglés. Barra inferior con identidad, conversación, conectados, reloj e indicador. Ocho contactos, borrador de120caracteres e historial reciente de32filas por contacto.

## Compilar para uso normal

Python 3.11, GNU make y z88dk en PATH. El checkout de SpectraNext debe contener la revisión `7b5440e` (API 0.15.0). Desde un worktree separado, indica su ubicación con `--spectranext`.

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build.py --name Ignacio
```

El nombre es opcional: se toma del MATCH del cartucho. El serial del cartucho identifica al dispositivo. Servicio predeterminado `ouijazx.v1`, API `https://match.spectranext.net/match` y STUN público `stun.l.google.com:19302`. Se exige firmware con identidad MATCH; referencia: `1.4-5217bab9`. No hay cuentas ni tokens compilados.

`--service NOMBRE` separa un grupo compatible y `--utc-offset MINUTOS` configura el desfase del reloj NTP. El valor predeterminado es el desfase local al compilar. El slot 0 debe ser XFS local. Allí se guarda el historial temporal y hasta ocho seriales por lista en `/OUIJAZX.FAV` y `/OUIJAZX.BLK`. Ante el aviso «List unverified. Reconnect to edit», reconecta con STATUS para volver a leer la lista antes de editarla. Los borradores viven en RAM.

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
```

La imagen OTA fijada tiene SHA256 `5a8f5f415e7701220adda1213fb9c0d6f3aa78f33e8a31b478ba00f949b7e42e`; el preparador comprueba además los tres hashes de las ROM antes de instalarlas. El parche adicional `fusex-1.10-macos-sdl2-ui.patch` selecciona las funciones de menú y guardado por frontend (`UI_COCOA`), en vez de asumir Cocoa en todo macOS. No altera el cliente.

La app usa el perfil separado `build/fusex/1.10.0-fusex-0.8-sni/profile/fuse-emulator`: Spectrum 48K, 100 %, cartucho habilitado y sin guardar ajustes al cerrar. Si existe `build/OuijaZX.tap`, reutiliza `prepare_fusex_profile` de SpectraNext para preparar una ROM mutable local con autoboot y `xfs/{boot.zx,FUSEX.tap}` con ese TAP. Las ROM de referencia del bundle conservan sus hashes. Los favoritos e historiales de otras instalaciones no participan. Volver a ejecutar el preparador, o `--roms-only`, actualiza esa copia del TAP; no abre el emulador.

Para la prueba manual, abrir esa `FuseX.app`. La validación automática sólo ejecuta `--version`/`--help`, antes de inicializar vídeo. El arranque gráfico, TLS desde FuseX, mensajes reales y cartucho siguen pendientes del usuario.

## Manejo

La distribución aprobada ya está integrada en el cliente. `tools/build.py`, `tools/test_ui.py` y `tools/archive.py native` guardan en `build/native` el TAP, `CODE.bin`, mapa, configuración, manifiestos de compilación y pruebas y licencia de SpectraNext. El archivo verifica los hashes. Usa `build/native/OuijaZX.tap` para probar lobby, mensajes con ACK y persistencia de favoritos y bloqueos al reabrir el cliente en el cartucho. La [maqueta previa sin red](specs/mockups/OuijaZX-Mockup.tap) queda como referencia de diseño.

- **EDIT (Caps Shift+1):** abre/cierra `taboption`. **5/8:** grupo; **6/7:** opción; **Enter:** ejecutar.
- **Caps Shift+6/7:** mueve el cursor por la lista sin abrir nada; los ocho contactos caben en una página. **Enter** activa la fila del cursor: abre su chat o, si aún no está aceptado, envía la solicitud. **Caps Shift+5/8:** mueve el cursor del borrador. **Caps Shift+2 (TAB):** salta al último contacto con mensajes sin leer o vuelve al anterior. **Caps Shift+3/4** o **Symbol Shift+Q/W:** historial arriba/abajo; **Symbol Shift+I/E:** vuelve al final.
- Escribir y **Enter** envía al chat abierto; al teclear, el cursor de la lista vuelve a su fila. **Delete (Caps Shift+0)** borra antes del cursor. Letras y números son texto. **BREAK** cierra el menú; ya no cambia de pantalla.
- Pestañas de 6 caracteres: **STATUS**, **USERS**, **THEME**, **CONFIG** y **ABOUT**. Las opciones dobles muestran la acción que harán según el estado; las etiquetas de cuatro letras van centradas. STATUS: **ONLINE**/**DISCNT** (con conexión y en ONLINE, desconecta), **AWAY** o **BUSY**; sin conexión, cualquiera de ellas conecta con ese estado. USERS actúa sobre el contacto del cursor: **ADDFAV**/**REMFAV** lo marca o desmarca como favorito (corazón junto al sobre de su fila, rojo salvo en TERMNL y ALTOX, que usan la tinta del tema); **BLOCK**/**UNBLCK** lo bloquea o desbloquea; **FORGET** libera su ranura y descarta historial, borrador y recepción parcial (espera si hay un envío suyo pendiente de ACK; conserva el favorito guardado y los demás chats, y un anuncio nuevo puede reincorporarlo); **CLEAR** vacía su historial; **FAVS**/**ALL** alterna la lista sólo de favoritos, titulada `FAVOURITES (n/t)` y sin corazones (mientras está activa, la solicitud de alguien que no es favorito no se puede contestar). La maqueta fija muestra «Client only» en BLOCK, FORGET y FAVS. THEME: **SPCTNX**, **TERMNL**, **COMNDR** y **ALTOX**. CONFIG gestiona amigos y bloqueados guardados; ABOUT muestra autor y licencia. El último sin leer y volver al final del chat siguen en TAB y Symbol Shift+I/E.
- **CONFIG:** muestra amigos (favoritos guardados) y bloqueados, incluidos los ausentes, por serial completo y nombre si se conoce. **TAB** alterna las listas; **Caps Shift+6/7** selecciona; **Enter** quita el favorito o desbloquea; **BREAK** vuelve al chat conservando el borrador. El lobby y la recepción siguen activos. Las listas se cargan al intentar **ONLINE** y después pueden gestionarse sin conexión. Si no pueden leerse o están corruptas, la conexión se detiene y no se sobrescriben: restaura una copia válida o recupera el almacenamiento y reintenta ONLINE. Aceptar una solicitud con Y no añade un amigo permanente.
- ENTER, EDIT, TAB, BREAK y LIVE actúan una vez por pulsación; escribir, borrar y moverse conservan repetición. Soltar Shift antes de la tecla base de un atajo no escribe esa tecla. Los cambios de conexión cierran el menú STATUS; al reabrirlo muestra la acción vigente.
- Nadie abre un chat contigo sin permiso. Para hablar con alguien aún sin aceptar, pon el cursor en su fila y pulsa **Enter**: sólo se envía la solicitud, sin ningún mensaje, con el aviso «Chat request sent». Si acepta, «… accepted your request» y el chat se abre si el cursor sigue allí; si no, con otro **Enter**. Si rechaza, «… rejected your request»; si no contesta en 30 s, «… did not answer»; si MATCH no lo permite, «… is not available». Tus favoritos y quien hayas aceptado se abren al momento con **Enter**.
- Una solicitud recibida aparece con un sobre rojo parpadeante y el aviso «Chat request from …», repetido en cada intento. Con el cursor sobre ese contacto, su chat no se abre: la fila de avisos pregunta «Accept chat request? Y/N». **Y** acepta y abre el chat, **N** la rechaza, avisa a quien la pidió y deja su fila, y **BREAK** aparta el cursor sin contestar; ninguna otra tecla actúa. Si quien te escribe ya te tenía aceptado y había perdido el enlace, su mensaje llega al aceptar. Mientras suena, el lobby no se refresca y quien intente escribirte recibe «Contact busy» (o «… is not available», si pedía chat). **BLOCK** guarda su identificador en `/OUIJAZX.BLK` (hasta 8): el contacto sigue en el lobby con un anillo tachado y conserva historial y borrador, pero no puede pedirte chat ni escribirte y su chat no se puede abrir hasta **UNBLCK**. Se rechaza mientras ese contacto espera acuse. CONFIG permite desbloquear también a los ausentes.
- Triángulo sólido ▶ entrante; ◀ saliente en amarillo mientras espera el acuse y en verde al confirmarse; ◀ con `!` rojo indica fallo. Al enviar, la línea de entrada se vacía. Si el envío falla, no llega el acuse en30s o se pierde la conexión, el texto vuelve a la línea salvo que ya hayas empezado otro borrador. Puedes escribir mientras uno espera acuse; el siguiente sale después. Emparejar en la API no confirma mensajes.
- Los avisos Ikkle aparecen en la fila 20, bajo el chat (columnas 22..63), como en SpecTalkZX y NetChessZX; uno nuevo sustituye al anterior. La fila del menú sólo muestra las pestañas. Sobres, estados, reloj, escritura y selección actualizan sólo su zona; reconstrucción completa al arrancar o cambiar de tema.
- Si una recepción falla al guardar en XFS, reanuda las filas pendientes sin duplicarlas. Hasta completarla o reconectar se conserva el borrador y se pausa el envío a ese contacto; lobby y demás conversaciones siguen activos.

## Verificar

```powershell
& 'C:/Program Files/Python311/python.exe' tools/test_client.py
& 'C:/Program Files/Python311/python.exe' tools/test_net.py
& 'C:/Program Files/Python311/python.exe' tools/test_archive.py
& 'C:/Program Files/Python311/python.exe' tools/test_ui.py
& 'C:/Program Files/Python311/python.exe' tools/match_live_probe.py --self-test
git diff --check
```

HTTP/JSON y XFS tienen pruebas propias en `tests/test_match_api.c` y `tests/test_history.c`. `build/build.json` vincula fuentes, SDK y artefactos; `build/ui-tests.json` registra las comprobaciones CPU, los límites de escrituras en vídeo y la pila ejercitada del TAP que acompaña. La nueva integración no se ha abierto ni automatizado en FuseX: el usuario controla el escritorio y las pruebas interactivas. `build/match-current-fusex-tests.json` y `build/match-probe.json` son evidencia histórica de la red anterior, no validación del nuevo TAP ni de NAT real.

MATCH aporta encaminamiento, no identidades autenticadas ni cifrado del tráfico P2P; un bloqueo no frena a quien falsifique su identificador. La ruta directa exige UDP accesible y no tiene relay de respaldo. **HW PENDING:** validación física, NAT público y peor caso de pila con ROM pendientes.

Decisiones/cobertura: [dossier](specs/ouijazx.md). Continuación: [HANDOFF.md](HANDOFF.md). Procedencia y licencia: [THIRD_PARTY.md](THIRD_PARTY.md).
