# Guía de desarrollo de OuijaZX

Compilación, emulador, ciclo de prueba y verificación. El uso del programa está en el [README](../README.es.md). Las decisiones y las medidas, en el [dossier](../specs/ouijazx.md).

## Compilar

Requisitos: Python 3.11, GNU make y z88dk en PATH. El checkout de SpectraNext debe contener el commit `7b5440e` del SDK 0.15.0; `--spectranext RUTA` indica su ubicación (por defecto, `../SpectraNext`).

```powershell
python tools/build.py
```

Resultado: `build/OuijaZX.tap`, para el cartucho y para FuseX. Un nuevo build lo sobrescribe.

| Opción | Efecto | Valor por defecto |
|---|---|---|
| `--name NOMBRE` | Nombre de partida si no hay alias en CONFIG, hasta 12 letras, dígitos o guiones bajos | El nombre MATCH del cartucho |
| `--service NOMBRE` | Separa un grupo de clientes compatibles | `ouijazx.v1` |
| `--stun HOST`, `--stun-port N` | Servidor STUN | `stun.l.google.com:19302` |
| `--utc-offset MINUTOS` | Desfase del reloj NTP en múltiplos de 60, de −720 a +840 | `0` (UTC+0). Cada usuario puede cambiarlo en `CONFIG > SETTINGS` y guardarlo con `SAVE`. |

El serial del cartucho identifica al dispositivo. La API de MATCH es `https://match.spectranext.net/match`. Se exige firmware con identidad MATCH; referencia: `1.4-5217bab9`. No hay cuentas ni tokens compilados.

El cliente necesita 18 de las 20 páginas SRAM que el firmware 1.4 deja libres y el slot 0 como XFS local. El historial de la sesión vive en la SRAM del cartucho: 12 chats de 128 filas, que se pierden al apagar o reiniciar. Amigos, bloqueados, ajustes y nombre local se guardan en `/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG` y `/OUIJAZX.NAM` mediante reemplazo atómico; las dos listas admiten hasta 32 seriales cada una. El nombre de cada favorito se guarda en `/OZFR00.NAM` a `/OZFR1F.NAM`, con el serial completo para validar a quién pertenece. [Mapa de memoria y medidas](../specs/ouijazx.md#32-capas-actuales-del-cliente).

El cliente reutiliza HTTPS entre respuestas HTTP/1.1 delimitadas, para no abrir TLS en cada consulta del lobby. Cierra ante HTTP/1.0, cierre remoto, framing sin longitud, error o datos sobrantes, y conserva la identidad de los reintentos. CONNECT y SEND del SDK son bloqueantes, incluidas la conexión inicial y las reconexiones. [Qué hace el cartucho y qué hace el Z80](spectranext-backend.md).

`tools/build.py`, `tools/test_ui.py` y `tools/archive.py native` guardan en `build/native` TAP, `CODE.bin`, mapa, configuración, `build.json` y `ui-tests.json`. El archivo rechaza conjuntos incompletos o con hashes distintos.

## Probar en FuseX

Se prueba el mismo `build/OuijaZX.tap` que va al cartucho. FuseX `1.10.0-fusex-0.8` resuelve los nombres del controlador Spectranext sin rellenar su caché SNI, y el HTTPS a MATCH falla en el emulador. Se corrige en el emulador, no en el cliente: `tools/build_fusex.py` aplica `tools/fusex/*.patch` a esa etiqueta y compila con MSYS2 UCRT64 (`C:\msys64`). Además instala en sus `roms/` la parte Z80 del firmware `1.4-5217bab9`, en lugar de la `1.2-f844ddb7` de esa versión; necesita que `tools/firmware_ref.py` de SpectraNext la haya desempaquetado. `--roms-only` no recompila.

```powershell
python tools/build_fusex.py
```

Resultado: `build/fusex/1.10.0-fusex-0.8-sni/fuse.exe`. Esta compilación no usa libxml2, zlib ni libpng: guarda `fuse.cfg` en INI y no hace capturas PNG. MATCH sólo intercambia direcciones públicas: dos extremos detrás del mismo NAT sólo se enlazan si el router reenvía UDP hairpin.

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

Para la prueba manual, abrir esa `FuseX.app`. La validación automática sólo ejecuta `--version`/`--help`, antes de inicializar vídeo.

## Ciclo de prueba sin teclear

`tools/devloop.py` evita escribir `%mount`/`%fs`/`%tapein` en cada prueba. TAP predeterminado: `build/OuijaZX.tap`; cualquier otro bajo `build/` se pasa como argumento.

- **FuseX** (`tools/build_fusex.py` ya ejecutado): `python tools/devloop.py fusex [TAP]` copia el TAP al perfil propio del FuseX preparado (`xfs/FUSEX.tap`, `boot.zx`, ROM local con autoboot) y abre el emulador, que arranca el cliente sin entrada. Ese perfil tiene su propio XFS; no usa `%USERPROFILE%\xfs`.
- **Cartucho**: `python tools/devloop.py hw [TAP]` escribe `build/DEV.zx` (`%tapein` y lector de bloques sobre borde negro para el TAP de OuijaZX, `LOAD ""` para otros TAP) y sirve `build/` por TNFS (UDP 16384, `tnfsd` de `SpectraNext/tools/dev bootstrap-tnfs`). Una sola vez, con `--install-loader`, imprime los comandos que guardan `build/DEVBOOT.zx` como `boot.zx` del slot 0: espera 3 s, monta `tnfs://IP/` en el slot 3, lo selecciona y carga `DEV.zx`. Desde entonces cada prueba es compilar y reiniciar el Spectrum; cambiar de TAP sólo regenera `DEV.zx` en el host. El cliente selecciona el slot 0 para su XFS, así que cargar desde el slot 3 no lo altera. Sustituye un `boot.zx` previo del cartucho, y hay que repetir la instalación si cambia la IP del host (conviene una reserva DHCP). HW PENDING.
- **Contacto de prueba en la misma red**: `python tools/devpeer.py` publica el contacto ECHO en el MATCH público, responde STUN en UDP 3478 y contesta cada mensaje con `echo: TEXTO`. `--count N --name USR --port 16410 --stun-port 0` añade N contactos más (USR01…) con presencias variadas. El cliente debe compilarse con `tools/build.py --stun IP_DEL_HOST --stun-port 3478 --service ouijazx.dev`, para que ambos extremos anuncien su dirección LAN y no dependan del hairpin del router. MATCH, lobby, emparejamiento y mensajería OZ1 son reales; el paso por NAT no se prueba. Compilar sin esas opciones restaura el cliente normal. `python tools/devcrowd.py` sustituye a devpeer por nueve contactos con comportamientos distintos (eco, charla espontánea, solicitudes entrantes, rechazo, silencio, mensajes sin ACK, salidas del lobby, cambios de presencia y cuelgues); `--only` elige algunos y la ayuda del script describe cada uno.

- Para probar solicitudes entrantes en un cartucho concreto, añade `--call-device SERIAL` a `tools/devcrowd.py`. Usa los 16 dígitos hexadecimales del serial MATCH. LLAMA espera a que ese dispositivo aparezca en el lobby, aunque otro contacto tenga el mismo nombre.

## Verificar

```powershell
python tools/test_layers.py --require-sdk --cartridge
python tools/test_client.py
python tools/test_net.py
python tools/test_build.py
python tools/test_renderer.py --compare-client
python tools/test_v40.py
python tools/test_ui.py
python tools/test_saved_io.py
python tools/test_chat_pages.py
python tools/test_archive.py
git diff --check
```

Los pasos y las revisiones fijadas para reproducir los TAP de contactos, CONFIG y la maqueta T-25 figuran en la [guía de maquetas](../specs/mockups/README.md).

Las suites de `tools/` que cargan el cliente (`test_ui.py`, `test_saved_io.py`, `test_chat_pages.py`, `test_v40.py` y `test_resident_ops.py`) ejecutan el binario Z80 enlazado, no un redibujado en el host. Las pruebas de `tests/*.c` se compilan en el host con el gemelo C de cada módulo (`OUIJA_HOST`), no con el ensamblador que ejecuta el cliente: así cubren `tests/test_match_api.c` el analizador de HTTP/JSON y `tests/test_history.c` las filas del historial. El ensamblador de esos dos módulos lo ejecutan `match_api_test` y las pruebas de historial de `tools/test_ui.py`, y `tools/test_chat_pages.py`. `build/build.json` vincula fuentes, SDK y artefactos; `build/ui-tests.json` registra las comprobaciones CPU, los límites de escrituras en vídeo y la pila ejercitada del TAP que acompaña.

MATCH aporta encaminamiento, no identidades autenticadas ni cifrado del tráfico P2P; un bloqueo no frena a quien falsifique su identificador. La ruta directa exige UDP accesible y no tiene relay de respaldo. **HW PENDING:** validación física del build actual, NAT público y peor caso de pila con ROM.

## Capturas del README

`tools/screenshots.py` genera el logo, las capturas y los GIF de `docs/img` desde el mismo binario Z80, con la escena de `tools/test_v40.py`. No abre el emulador. Requiere el build en `build/`.

```powershell
python tools/screenshots.py
```

Las capturas que acompañan a un texto se exportan a 2× y las de ancho completo a 3×: GitHub no escala pixel art sin emborronarlo.

## Publicar en Spectranext

`packaging/spectranext/installer.json` describe el recurso: identificador `OUIJA`, versión, firmware mínimo, pantalla de carga (`loading.png`, el último destello del arranque) y el TAP público, que se instala como `OUIJA.TAP`. La versión debe coincidir con `OUIJA_VERSION`.

```powershell
python tools/pages.py --spectranext ../SpectraNext
```

El script toma `build/native/OuijaZX.tap`, así que antes hay que ejecutar `tools/build.py` y `tools/archive.py native`. Deja en `build/pages` el sitio de GitHub Pages:

- **Raíz.** Es un recurso de carga directa: un `boot.zx` remoto que hace `%tapein "OUIJA.TAP"` y `LOAD ""` desde el montaje, junto con `OUIJA.TAP`, `index.txt` y `package.json` (`tools/package_resource.py` del SDK). La página de aterrizaje (`packaging/pages/index.html`) sustituye al `index.html` que genera el SDK.
- **`install/`.** Es el instalador guiado del SDK (`tools/build_installer.py`). Copia `OUIJA.TAP`, `OUIJA.ZX` y `OUIJA.VER` al slot 0 y no toca `/OUIJAZX.*` ni `boot.zx`. Antes de arrancar el programa libera las páginas de SRAM en las que preparó el paquete. `build/installer-preview.png` muestra la pantalla con el panel del instalador.

El script se niega a seguir si `build/native/build.json` no es del perfil público y de la versión actual. Añade `LICENSE` y `SpectraNext-LICENSE.txt` a la raíz y a `install/`, fuera de `index.txt`. El contenido de `build/pages` se publica en la rama `gh-pages`. Direcciones: `https://ignaciomonge.github.io/ouija/` y `https://ignaciomonge.github.io/ouija/install/`.

## Más documentación

- [Dossier de producto](../specs/ouijazx.md): requisitos, decisiones, medidas y cobertura.
- [Continuación](../HANDOFF.md): estado de cada incremento.
- [Backend Spectranext](spectranext-backend.md): qué hace el cartucho y qué llamadas bloquean.
- [Procedencia y licencias](../THIRD_PARTY.md).
- [Changelog](../CHANGELOG.md).
