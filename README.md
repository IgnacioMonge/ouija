# OuijaZX

Nombre oficial: **OUI-JA!**, el que muestra el banner. OuijaZX es el nombre de desarrollo: repositorio, binarios, ficheros y servicio MATCH lo conservan.

Mensajería para el cartucho **Spectranext** en un Spectrum48K. Usa el MATCH público de Spectranext para descubrir y emparejar contactos; los mensajes viajan por UDP entre los dispositivos. Mantiene enlaces anteriores y vuelve a anunciarse tras cada pareja, para conservar lobby y conversaciones. **No requiere desplegar un servidor OuijaZX.**

Una pantalla: contactos a la izquierda y conversación seleccionada a la derecha. Iconos de estado, corazones de favorito y sobres por contacto, entrada en negro con tinta blanca (tema 1) y dibujo incremental. Conserva banner, cuatro temas, avisos Ikkle-4, teclado y `taboption` de SpecTalkZX/NetChessZX; fuente de 64 columnas de Bow Commander y badge Spectranext. La interfaz está en inglés. Barra inferior con identidad, conversación, conectados, reloj e indicador. Ocho contactos, borrador de120caracteres e historial reciente de32filas por contacto.

## Compilar para uso normal

Windows, Python3, z88dk en PATH y checkout hermano SpectraNext en la revisión fijada:

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build.py --name Ignacio
```

El nombre es opcional: se toma del MATCH del cartucho. El serial del cartucho identifica al dispositivo. Servicio predeterminado `ouijazx.v1`, API `https://match.spectranext.net/match` y STUN público `stun.l.google.com:19302`. Se exige firmware con identidad MATCH. No hay cuentas ni tokens compilados.

`--service NOMBRE` separa un grupo compatible; `--utc-offset MINUTOS` configura el desfase del reloj NTP (predeterminado: desfase local al compilar). Historial temporal en XFS del cartucho, con caché en el Spectrum; slot0 debe ser XFS local. Favoritos guardados localmente con el helper atómico del SDK. Borradores en RAM. No hay buzón offline.

## Laboratorio de un PC

El MATCH público requiere conectividad UDP entre los extremos. En una misma máquina se utiliza una fixture STUN local, como en los ensayos de NetChessZX; la API de descubrimiento sigue siendo la pública y la fixture no transporta mensajes.

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build.py --lab --name Ignacio --service ouijazx.lab.20261104
& 'C:/Program Files/Python311/python.exe' tools/run_lab.py
```

Abre FuseX 0.8 del backend Spectranext, la fixture STUN existente de NetChessZX y tres clientes UDP de control. Ada_lab y Bruno_lab sólo responden cuando les escribes. Carla_lab te escribe primero, espera 30 s y lo repite mientras no la aceptes, para probar las solicitudes. Los clientes confirman recepción y envían un saludo inicial; no hacen eco. Los PID quedan en `build/lab-session.json`. Cerrar FuseX no detiene los procesos Python de laboratorio; deben cerrarse antes de repetir. El arranque exige FuseX0.8 por su identidad MATCH; puede instalarse con el helper existente `NetChessZX/tools/fusex_ctl.py install`.

El build de laboratorio incorpora consulta DNS UDP previa para la caché SNI de FuseX0.8. El cliente reutiliza HTTPS entre respuestas HTTP/1.1 delimitadas, evitando abrir TLS en cada consulta del lobby. Cierra ante HTTP/1.0, cierre remoto, framing sin longitud, error o datos sobrantes; conserva la identidad de los reintentos. Drena la respuesta antes de cerrar para evitar la pérdida de bytes en CLOSE_WAIT. CONNECT/SEND del SDK siguen siendo bloqueantes, incluida la conexión inicial y las reconexiones.

## Manejo

La distribución aprobada ya está integrada en el cliente. Entregas locales: `build/lab/OuijaZX.tap` para el laboratorio FuseX existente y `build/native/OuijaZX.tap` para cartucho con STUN público. `build/OuijaZX.tap` conserva la variante nativa. Cada directorio contiene TAP, `CODE.bin`, mapa, configuración, `build.json` y `ui-tests.json`; un nuevo build sobrescribe la salida raíz. Para archivar una variante: `tools/build.py [--lab]`, `tools/test_ui.py` y `tools/archive.py <lab|native>`, que rechaza conjuntos incompletos o con hashes distintos. La [maqueta previa sin red](specs/mockups/OuijaZX-Mockup.tap) queda como referencia de diseño.

- **EDIT (Caps Shift+1):** abre/cierra `taboption`. **5/8:** grupo; **6/7:** opción; **Enter:** ejecutar.
- **Caps Shift+6/7:** cambia de contacto y muestra su chat al instante; los ocho contactos caben en una página. **Caps Shift+5/8:** mueve el cursor del borrador. **Caps Shift+2 (TAB):** salta al último contacto con mensajes sin leer o vuelve al anterior. **Caps Shift+3/4** o **Symbol Shift+Q/W:** historial arriba/abajo; **Symbol Shift+I/E:** vuelve al final.
- Escribir y **Enter** envía; **Delete (Caps Shift+0)** borra antes del cursor. Letras y números son texto. **BREAK** cierra el menú; ya no cambia de pantalla.
- Pestañas de 6 caracteres: **STATUS**, **USERS**, **THEME**, **CONFIG** y **ABOUT**. Las opciones dobles muestran la acción que harán según el estado; las etiquetas de cuatro letras van centradas. STATUS: **ONLINE**/**DISCNT** (con conexión y en ONLINE, desconecta), **AWAY** o **BUSY**; sin conexión, cualquiera de ellas conecta con ese estado. USERS actúa sobre el contacto seleccionado: **ADDFAV**/**REMFAV** lo marca o desmarca como favorito (corazón junto al sobre de su fila, rojo salvo en TERMNL y ALTOX, que usan la tinta del tema); **BLOCK**/**UNBLCK** lo bloquea o desbloquea; **FORGET** libera su ranura y descarta historial, borrador y recepción parcial (espera si hay un envío suyo pendiente de ACK; conserva el favorito guardado y los demás chats, y un anuncio nuevo puede reincorporarlo); **CLEAR** vacía su historial; **FAVS**/**ALL** alterna la lista sólo de favoritos, titulada `FAVOURITES (n/t)` y sin corazones (mientras está activa, la solicitud de alguien que no es favorito no se puede contestar). La maqueta fija muestra «Client only» en BLOCK, FORGET y FAVS. THEME: **SPCTNX**, **TERMNL**, **COMNDR** y **ALTOX**. CONFIG será la herramienta de configuración; ABOUT muestra autor y licencia. El último sin leer y volver al final del chat siguen en TAB y Symbol Shift+I/E.
- Nadie abre un chat contigo sin permiso. Se conectan sin preguntar tus favoritos, quien hayas aceptado y quien haya recibido un mensaje tuyo. Cualquier otro aparece como solicitud: sobre rojo parpadeante y el aviso «Chat request from …», repetido en cada intento y al abrir el contacto. Con el cursor sobre ese contacto, su chat no se abre: la fila de avisos pregunta «Accept chat request? Y/N». **Y** acepta y abre el chat, **N** lo rechaza (lo olvida esta vez) y **BREAK** vuelve al chat abierto; ninguna otra tecla actúa. Si aceptas o contestas mientras espera, llega su mensaje. Mientras suena, el lobby no se refresca y quien intente escribirte recibe «Contact busy». **BLOCK** guarda su identificador en `/OUIJAZX.BLK` (hasta 8): el contacto sigue en el lobby con un anillo tachado y conserva historial y borrador, pero no puede pedirte chat ni escribirte y su chat no se abre hasta **UNBLCK**. Se rechaza mientras ese contacto espera acuse. Sólo se puede desbloquear a quien aparece en el lobby.
- `>` entrante; `<` saliente en amarillo mientras espera el acuse y en verde al confirmarse; `<!` fallo. Al enviar, la línea de entrada se vacía. Si el envío falla, no llega el acuse en30s o se pierde la conexión, el texto vuelve a la línea salvo que ya hayas empezado otro borrador. Puedes escribir mientras uno espera acuse; el siguiente sale después. Emparejar en la API no confirma mensajes.
- Los avisos Ikkle aparecen en la fila 20, bajo el chat (columnas 22..63), como en SpecTalkZX y NetChessZX. La fila del menú sólo muestra las pestañas. Sobres, estados, reloj, escritura y selección actualizan sólo su zona; reconstrucción completa al arrancar o cambiar de tema.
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

HTTP/JSON y XFS tienen pruebas propias en `tests/test_match_api.c` y `tests/test_history.c`. `build/build.json` vincula fuentes, SDK y artefactos; `build/ui-tests.json` registra35comprobaciones CPU, límites de escrituras en vídeo y142B de pila ejercitada. Ambas variantes compilan y pasan esas pruebas. La nueva integración no se ha abierto ni automatizado en FuseX: el usuario controla el escritorio y las pruebas interactivas. `build/match-current-fusex-tests.json` y `build/match-probe.json` son evidencia histórica de la red anterior, no validación del nuevo TAP ni de NAT real.

MATCH aporta encaminamiento, no identidades autenticadas ni cifrado del tráfico P2P; un bloqueo no frena a quien falsifique su identificador. La ruta directa exige UDP accesible y no tiene relay de respaldo. **HW PENDING:** validación física, NAT público y peor caso de pila con ROM pendientes.

Decisiones/cobertura: [dossier](specs/ouijazx.md). Continuación: [HANDOFF.md](HANDOFF.md). Procedencia y licencia: [THIRD_PARTY.md](THIRD_PARTY.md).
