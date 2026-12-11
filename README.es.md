<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**Mensajería instantánea para el ZX Spectrum.**<br>
Lobby, presencia en vivo y chats privados con un cartucho Spectranext.<br>
De Spectrum a Spectrum. Sin cuentas. Sin servidor propio que mantener.

[English](README.md) · **Español** · [Français](README.fr.md) · [Deutsch](README.de.md) · [Polski](README.pl.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="Un chat en OUIJA!: se escribe un mensaje, se envía, se confirma y llega la respuesta" width="768">

</div>

<br>

OUIJA! es el programa de mensajería que el Spectrum nunca tuvo: el aire de una lista de contactos de finales de los noventa, en 48K. Cargas un archivo de cinta y apareces en un lobby con todos los que han hecho lo mismo. Ves quién está, pides hablar con alguien y mantienes una docena de conversaciones a la vez.

El cartucho [Spectranext](https://docs.spectranext.net) pone el Wi-Fi y el TLS. Todo lo demás, desde el analizador HTTP hasta el último píxel, lo hace el Z80.

<div align="center">

[Recorrido](#recorrido) &nbsp;·&nbsp; [Inicio rápido](#inicio-rápido) &nbsp;·&nbsp; [Controles](#controles) &nbsp;·&nbsp; [Novedades](#novedades) &nbsp;·&nbsp; [Cómo funciona](#cómo-funciona) &nbsp;·&nbsp; [Compilar](#compilar-desde-el-código) &nbsp;·&nbsp; [Créditos](#créditos)

</div>

## De un vistazo

<table>
<tr>
<td width="33%" valign="top"><b>128 contactos</b><br>Un lobby ordenado en solicitudes, conectados, favoritos, el resto y bloqueados.</td>
<td width="33%" valign="top"><b>12 chats a la vez</b><br>Cada uno conserva su borrador, su cursor y 128 líneas de historial.</td>
<td width="33%" valign="top"><b>Primero, tu permiso</b><br>Nadie abre un chat contigo hasta que pulsas Y.</td>
</tr>
<tr>
<td valign="top"><b>Presencia</b><br>Disponible, ausente u ocupado, con una forma distinta además del color.</td>
<td valign="top"><b>4 temas</b><br>Se cambian en vivo: solo cambian los colores.</td>
<td valign="top"><b>Nada que alojar</b><br>El servicio público MATCH de Spectranext encuentra a la gente. Los mensajes viajan directamente entre las dos máquinas.</td>
</tr>
</table>

## Recorrido

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="El logo de neón se enciende y la bienvenida recorre los tres pasos de conexión" width="512"></td>
<td valign="middle"><b>Enciende y entra</b><br><br>El logo parpadea como un letrero de neón mientras se carga el programa. Luego, tres pasos y estás dentro: el cartucho se identifica, averigua su dirección pública y entra al lobby.<br><br>No hay que registrarse en nada. Tu identidad es el número de serie del cartucho y el nombre que le pusiste.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Un lobby que no se detiene</b><br><br>La gente aparece, cambia de estado y se va mientras lees o escribes. Los favoritos desconectados conservan su último nombre conocido, incluso después de apagar y volver a cargar OUIJA!.<br><br>El verde es disponible, el medio disco ausente, el disco con barra ocupado y el aro hueco desconectado. Un punto en la esquina señala un favorito, un sobre un mensaje sin leer y un aspa un contacto bloqueado.</td>
<td width="528"><img src="docs/img/lobby.png" alt="Lista de contactos desplazada hasta los grupos del lobby y de bloqueados" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="Una solicitud de chat de Iris que espera Y o N" width="512"></td>
<td valign="middle"><b>Nadie te habla sin permiso</b><br><br>Un desconocido no puede escribirte. Lo pide, su nombre sube al principio de la lista con un <code>!</code> y tú respondes <kbd>Y</kbd> o <kbd>N</kbd>.<br><br>El otro lado siempre se entera de lo ocurrido: aceptada, rechazada o sin respuesta tras un minuto.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Chats con memoria</b><br><br>Deja un chat a medio escribir, contesta a otra persona y vuelve: el borrador, el cursor y la línea que estabas leyendo siguen donde los dejaste.<br><br>Cada mensaje muestra su destino. <code>∧</code> sigue en camino, <code>&gt;</code> llegó y <code>!</code> falló; un mensaje fallido vuelve al editor.</td>
<td width="528"><img src="docs/img/chat.png" alt="Un chat abierto con Felissa y un borrador en el editor" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="Desplazamiento arriba y abajo por el historial del chat" width="512"></td>
<td valign="middle"><b>128 líneas atrás</b><br><br>Las flechas recorren el historial del chat abierto. Mientras se mueve, cuatro puntos en el marco indican por dónde vas.<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> vuelve al último mensaje.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Una tecla para todo lo demás</b><br><br><kbd>EDIT</kbd> abre un menú en la última línea: tu estado, el contacto seleccionado, la vista, el tema, los ajustes y la ayuda.<br><br>No estorba hasta que lo pides.</td>
<td width="528"><img src="docs/img/menu.png" alt="Menú inferior abierto en el grupo USER, con ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG, pestaña de ajustes" width="512"></td>
<td valign="middle"><b>Ajustes</b><br><br>La zona horaria, el tema, la presencia inicial y el filtro de contactos se aplican durante la sesión. <code>NAME</code> fija el nombre que ve el lobby. Para saltar la animación de entrada, pon <code>LOGO</code> en <code>OFF</code> y elige <code>SAVE</code>.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Sonidos</b><br><br>Avisos breves por el altavoz al conectar, al recibir una solicitud, cuando se conecta un favorito y con cada mensaje nuevo. Se apagan todos a la vez o uno a uno.</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG, pestaña de sonidos" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG, pestaña de amigos guardados" width="512"></td>
<td valign="middle"><b>Amigos y bloqueados</b><br><br>Hasta 32 de cada, guardados en el cartucho y gestionados desde un solo sitio, aunque no estén en el lobby.<br><br>Un contacto bloqueado sigue a la vista con un aspa, y no puede escribirte ni pedirte chat.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Ayuda a bordo</b><br><br>Las teclas que necesitas están a un menú de distancia, en la propia máquina.</td>
<td width="528"><img src="docs/img/help.png" alt="Panel HELP con las teclas principales" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="Panel ABOUT con la versión, los créditos, la licencia y la dirección del repositorio" width="512"></td>
<td valign="middle"><b>Créditos</b><br><br>La versión, los créditos, la licencia y la dirección de este repositorio.</td>
</tr>
</table>

### Temas

<div align="center">

<img src="docs/img/themes.png" alt="Una pantalla partida en cuatro bandas, una por tema" width="768">

<sub>Una pantalla, cuatro paletas: <b>SPCTNX</b>, <b>TERMNL</b>, <b>COMNDR</b> y <b>ALTOX</b>.</sub>

<br><br>

<img src="docs/img/themes.gif" alt="El mismo chat recorriendo los cuatro temas" width="512">

</div>

## Inicio rápido

**Qué necesitas**

- Un ZX Spectrum 48K, 128K, +2 o +3 con un cartucho Spectranext, configurado en tu Wi-Fi. El cartucho arranca cualquier modelo en modo 48K, que es todo lo que necesita OUIJA!.
- Firmware con identidad MATCH. La referencia es `1.4-5217bab9`.
- Nada más: el cartucho carga OUIJA! desde la web. `OuijaZX.tap` también está en la página de la [última versión publicada](https://github.com/IgnacioMonge/ouija/releases/latest), o puedes [compilarlo](#compilar-desde-el-código).

**Cárgalo**

En el menú de Spectranext, elige **Load Resource URL** e introduce una de estas direcciones:

- `https://ignaciomonge.github.io/ouija/` ejecuta OUIJA! directamente desde la web, sin instalar nada.
- `https://ignaciomonge.github.io/ouija/install/` instala OUIJA! en el almacenamiento del propio cartucho y lo arranca. Después, arranca `OUIJA.ZX` desde el almacenamiento local. Para actualizar, vuelve a cargar la dirección.

En los dos casos, tus amigos, bloqueos, ajustes y nombre se quedan en el cartucho. La [página de OUIJA!](https://ignaciomonge.github.io/ouija/) muestra los mismos pasos.

Si prefieres copiar el TAP a mano, pon `OuijaZX.tap` en el almacenamiento del propio cartucho. La documentación de Spectranext explica cómo, con su explorador de archivos web o con la herramienta `spx`: [sincronización con un ordenador](https://docs.spectranext.net/development/syncing-with-computer). Después, en el Spectrum:

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

También puedes cargarlo desde una carpeta de tu ordenador. Para eso hace falta un servidor TNFS en él, como `tnfsd`; consulta [cómo configurar los montajes](https://docs.spectranext.net/tutorials/setting-up-mounts).

```
%mount 3,"tnfs://<ip-de-tu-ordenador>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**Elige tu nombre en el lobby**

Abre `CONFIG > SETTINGS > NAME` y pulsa <kbd>ENTER</kbd>. Edita el nombre (hasta 12 caracteres) y pulsa <kbd>ENTER</kbd> para guardarlo o <kbd>BREAK</kbd> para cancelar. El cambio se anuncia al lobby de Ouija mientras sigues conectado. Para volver al nombre del cartucho, borra todos los caracteres y confirma con <kbd>ENTER</kbd>.

Si dos contactos tienen el mismo nombre, verás, por ejemplo, `ALEX·0A` y `ALEX·0B`. El mismo código identifica a cada uno en la lista, el aviso de solicitud y la cabecera del chat. También aparece si un contacto se llama igual que tú.

**Saluda**

1. Espera a los tres pasos de conexión. La cabecera pasa a `ONLINE` y tu nombre aparece bajo el logo.
2. Ve hasta un contacto con <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> y pulsa <kbd>ENTER</kbd>. La primera vez, eso envía una solicitud de chat.
3. Al abrir el chat, el título muestra los dos nombres, por ejemplo `IGNACIO & FELISSA`. Escribe y pulsa <kbd>ENTER</kbd>.

**Si no arranca**

| Mensaje | Qué hacer |
|---|---|
| `No Spectranext. Press ENTER to retry` | No se ha encontrado el cartucho. Revísalo y pulsa <kbd>ENTER</kbd>. |
| `No free SRAM. Power off and reload` | OUIJA! necesita 18 de las 20 páginas de memoria que el cartucho tiene libres tras un arranque en frío. Volver a cargarlo libera las páginas de la carga anterior, pero otro programa puede retener alguna. Apaga, enciende y cárgalo antes que nada. |
| `Firmware has no MATCH identity` | Actualiza el firmware del cartucho. |
| `Saved lists unreadable; retry ONLINE` | Amigos, bloqueos, ajustes y nombres guardados viven en el almacenamiento XFS del cartucho, slot 0 (`/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG`, `/OUIJAZX.NAM`, `/OZFR00.NAM`..`/OZFR1F.NAM`). Comprueba que el slot 0 esté disponible, o haz copia de seguridad y borra los archivos dañados, y elige `STATUS` > `ONLINE`. |

## Controles

En el 48K de teclas de goma, <kbd>EDIT</kbd> es <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>, las flechas <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> son <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>, <kbd>BREAK</kbd> es <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd> y <kbd>DELETE</kbd> es <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>. En la tabla, <kbd>CS</kbd> significa <kbd>CAPS SHIFT</kbd>.

| Tecla | En la lista de contactos | En el editor del chat |
|---|---|---|
| <kbd>EDIT</kbd> | Abre o cierra el menú | Abre o cierra el menú |
| <kbd>↑</kbd> <kbd>↓</kbd> | Mueve la selección | Recorre el historial del chat |
| <kbd>←</kbd> <kbd>→</kbd> | Avanza o retrocede una página | Mueve el cursor del borrador |
| <kbd>ENTER</kbd> | Abre el chat o envía la solicitud | Envía el mensaje. Con el borrador vacío, salta al último mensaje |
| <kbd>BREAK</kbd> | | Vuelve a la lista de contactos |
| <kbd>DELETE</kbd> | | Borra antes del cursor |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | Salta al último mensaje |
| <kbd>CS</kbd>+<kbd>2</kbd> | Salta a una solicitud pendiente. Si no hay ninguna, va al último contacto con mensajes sin leer o vuelve al chat anterior | Igual |
| <kbd>Y</kbd> / <kbd>N</kbd> | Acepta o rechaza la solicitud seleccionada | |

El historial también se recorre con <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> o <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd>, y <kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> o <kbd>E</kbd> vuelve al último mensaje.

### El menú

<kbd>EDIT</kbd> lo abre. <kbd>←</kbd> <kbd>→</kbd> cambian de grupo, <kbd>↑</kbd> <kbd>↓</kbd> recorren sus acciones, <kbd>ENTER</kbd> ejecuta la que se ve y <kbd>EDIT</kbd> o <kbd>BREAK</kbd> lo cierran.

| Grupo | Acciones |
|---|---|
| `STATUS` | `ONLINE` o `DISCNT`, `AWAY`, `BUSY` |
| `USER` | `ADDFAV` o `REMFAV`, `BLOCK` o `UNBLCK`, `FORGET`, `CLOSE`. Actúan sobre el contacto seleccionado. |
| `VIEW` | `ALL`, `FAVS` |
| `THEME` | `SPCTNX`, `TERMNL`, `COMNDR`, `ALTOX` |
| `CONFIG` | Ajustes, sonidos, amigos guardados y contactos bloqueados |
| `INFO` | `HELP`, `ABOUT` |

`CLOSE` libera un chat y descarta su historial y su borrador. `FORGET` además quita el contacto de tu lista. `BLOCK` deja el contacto a la vista y corta sus mensajes y solicitudes.

## Novedades

Cada versión tendrá aquí su apartado. La lista completa, en formato [Keep a Changelog](https://keepachangelog.com/es-ES/1.1.0/), está en el [changelog](CHANGELOG.md), en inglés.

### 1.0.0 · 2026-12-11

La primera versión publicada.

- **Lobby y presencia.** Hasta 128 contactos, agrupados y actualizados en vivo. Disponible, ausente y ocupado.
- **Solicitudes de chat.** Un chat solo empieza cuando ambos lados quieren. Las solicitudes esperan hasta un minuto y siempre reciben respuesta.
- **12 chats de 128 líneas.** El historial vive en la memoria del cartucho y cada chat recupera su borrador y su posición de lectura.
- **Amigos y bloqueados** guardados en el cartucho, 32 de cada.
- **Tu propio nombre.** Hasta 12 caracteres, se fija en CONFIG y se anuncia al lobby. El título del chat muestra los dos nombres.
- **Nombres repetidos, distinguidos.** Los contactos que comparten nombre llevan un distintivo como `ALEX·0A`.
- **CONFIG.** Zona horaria, estado inicial, filtro, tema, sonidos y logo de arranque opcional. Guarda los ajustes para la siguiente carga.
- **Arranque de neón.** El logo se enciende a destellos mientras se carga el cliente.
- **Sonidos.** Avisos por el altavoz para conexión, solicitudes, favoritos y mensajes.
- **Cuatro temas**, que se cambian en vivo.
- **Marca de scroll.** Cuatro puntos en el marco del chat indican tu posición mientras se mueve el historial.
- **Ayuda y créditos** en la propia máquina.

## Cómo funciona

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>servicio público")]
    A -->|"HTTPS: lobby, presencia, emparejamiento"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: mensajes, acuses, keep-alives"| B
```

Cada máquina se anuncia por HTTPS en el servicio público MATCH de Spectranext y lee quién más está. Cuando alguien solicita un chat, MATCH devuelve de inmediato a ambas partes la dirección IP pública y el puerto UDP de la otra (obtenidos con STUN) —antes del permiso con Y/N e incluso si quien llama está bloqueado—, mientras que el cliente solo abre el chat y acepta mensajes cuando pulsas Y. A partir de ahí los mensajes van directos de un Spectrum al otro por UDP, y cada uno se confirma con un acuse.

No existe un servidor OuijaZX. Eso lo mantiene sencillo, y marca los límites:

- **Sin cifrado entre pares y sin identidades verificadas.** MATCH encamina; no autentica. Un bloqueo frena las solicitudes normales, pero no a quien falsifique su número de serie, y un favorito suplantado puede sobrescribir su nombre en caché en XFS.
- **Hace falta una ruta UDP directa.** No hay relay. Dos máquinas detrás del mismo router solo se enlazan si el router admite UDP hairpin.
- **El historial dura lo que la sesión.** Vive en la RAM del cartucho y se pierde al apagar o reiniciar. Amigos, bloqueos, ajustes y nombres guardados sí persisten en el slot 0 de XFS.
- **Sin buzón offline.** Los dos lados deben estar conectados.
- **Puedes escribir 118 caracteres** entre las dos líneas del editor. Cuando se llenan, borra un carácter para hacer sitio. Los mensajes recibidos admiten hasta 120 caracteres. Los mensajes se muestran en mayúsculas y la interfaz está en inglés.

## Compilar desde el código

Necesitas Python 3.11, GNU make, [z88dk](https://github.com/z88dk/z88dk) en el `PATH` y un checkout del [SDK SpectraNext](https://github.com/IgnacioMonge/SpectraNext) que contenga el commit `7b5440e` (SDK 0.15.0).

```sh
python tools/build.py --spectranext ../SpectraNext
```

El resultado es `build/OuijaZX.tap`, el mismo archivo para el cartucho y para el emulador. `--name`, `--service`, `--stun`, `--stun-port` y `--utc-offset` lo personalizan.

La [guía de desarrollo](docs/desarrollo.md) explica el emulador FuseX parcheado, el ciclo de prueba sin teclear, los contactos de prueba y las suites.

## Documentación

| Documento | Qué cubre |
|---|---|
| [Changelog](CHANGELOG.md) | Lo que trae cada versión, en formato Keep a Changelog. En inglés. |
| [Guía de desarrollo](docs/desarrollo.md) | Compilación, emulador, ciclo de prueba y verificación. |
| [Dossier de producto](specs/ouijazx.md) | Requisitos, decisiones, medidas y cobertura. |
| [Notas del backend Spectranext](docs/spectranext-backend.md) | Qué hace el cartucho y qué llamadas bloquean. En inglés. |
| [Código de terceros](THIRD_PARTY.md) | Procedencia y licencias de los componentes reutilizados. |

## Créditos

OUIJA! se apoya en trabajo anterior:

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**: el renderizador de pantalla, la barra de avisos y el lector de teclado.
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**: el motor del menú inferior y el selector del lobby.
- **Bow Commander**, de Shrek / MB Maniax: la fuente de 64 columnas.
- **Ikkle-4**, de Jack Oatley: la fuente de 4 píxeles del menú y los avisos.
- **ZX0**, de Einar Saukas: la compresión del marco de pantalla y de los overlays de código.
- **Spectranext**: el cartucho, su firmware y su SDK, y el servicio público MATCH.
- **[FuseX](https://github.com/speccytools/fusex)**: el emulador usado en las pruebas.

Las revisiones, las licencias y lo que se adaptó están en [THIRD_PARTY.md](THIRD_PARTY.md).

## Licencia

Copyright © 2026 M. Ignacio Monge García.

OUIJA! es software libre bajo la [Licencia Pública General de GNU, versión 2](LICENSE) (GPL-2.0-only).

<div align="center">
<br>
<sub>OUIJA! es el nombre que muestra el banner. OuijaZX es el nombre de desarrollo, que usan los binarios y los archivos.</sub>
</div>
