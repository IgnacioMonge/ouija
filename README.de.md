<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**Instant Messaging für den ZX Spectrum.**<br>
Eine Lobby, Live-Präsenz und private Chats über eine Spectranext-Cartridge.<br>
Peer-to-Peer. Kein Konto. Kein eigener Server, den du betreiben musst.

[English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · **Deutsch** · [Polski](README.pl.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="Ein Chat in OUIJA!: Eine Nachricht wird getippt, gesendet, bestätigt und beantwortet" width="768">

</div>

<br>

OUIJA! ist der Instant Messenger, den der Spectrum nie hatte: das Gefühl einer Buddy-Liste der späten Neunziger, in 48K. Lade eine einzige Tape-Datei und du landest in einer Lobby mit allen anderen, die dasselbe getan haben. Sieh nach, wer da ist, bitte jemanden um einen Chat, führe ein Dutzend Unterhaltungen gleichzeitig.

Die Cartridge [Spectranext](https://docs.spectranext.net) bringt das WLAN und das TLS mit. Alles andere, vom HTTP-Parser bis zum letzten Pixel, läuft auf dem Z80.

<div align="center">

[Rundgang](#rundgang) &nbsp;·&nbsp; [Schnellstart](#schnellstart) &nbsp;·&nbsp; [Steuerung](#steuerung) &nbsp;·&nbsp; [Neuigkeiten](#neuigkeiten) &nbsp;·&nbsp; [Funktionsweise](#funktionsweise) &nbsp;·&nbsp; [Bauen](#aus-dem-quellcode-bauen) &nbsp;·&nbsp; [Danksagungen](#danksagungen)

</div>

## Auf einen Blick

<table>
<tr>
<td width="33%" valign="top"><b>128 Kontakte</b><br>Eine Lobby, sortiert nach Anfragen, Verbundenen, Favoriten, allen anderen und Blockierten.</td>
<td width="33%" valign="top"><b>12 Chats gleichzeitig</b><br>Jeder behält seinen eigenen Entwurf, seinen Cursor und 128 Zeilen Verlauf.</td>
<td width="33%" valign="top"><b>Zustimmung zuerst</b><br>Niemand öffnet einen Chat mit dir, bevor du Y drückst.</td>
</tr>
<tr>
<td valign="top"><b>Präsenz</b><br>Online, abwesend oder beschäftigt, erkennbar an der Form wie an der Farbe.</td>
<td valign="top"><b>4 Themes</b><br>Live umschaltbar: Nur die Farben ändern sich.</td>
<td valign="top"><b>Nichts zu hosten</b><br>Der öffentliche MATCH-Dienst von Spectranext findet die Leute. Nachrichten gehen direkt zwischen den beiden Rechnern hin und her.</td>
</tr>
</table>

## Rundgang

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="Das Neonlogo flackert auf, dann geht die Willkommenskarte ihre drei Verbindungsschritte durch" width="512"></td>
<td valign="middle"><b>Einschalten, mitmachen</b><br><br>Das Logo flackert wie eine Leuchtreklame auf, während das Programm lädt. Dann drei Schritte und du bist drin: Die Cartridge identifiziert sich, ermittelt ihre öffentliche Adresse und betritt die Lobby.<br><br>Es gibt nichts, wofür du dich registrieren musst. Deine Identität ist die Seriennummer der Cartridge und der Name, den du ihr gegeben hast.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Eine Lobby in Bewegung</b><br><br>Leute tauchen auf, ändern ihre Präsenz und gehen, während du liest oder tippst. Offline-Favoriten behalten ihren zuletzt bekannten Anzeigenamen, auch nachdem du den Spectrum ausgeschaltet und OUIJA! neu geladen hast.<br><br>Grün heißt online, eine halbe Scheibe abwesend, eine durchgestrichene Scheibe beschäftigt, ein hohler Ring offline. Ein Punkt in der Ecke markiert einen Favoriten, ein Umschlag eine ungelesene Nachricht und ein Kreuz einen blockierten Kontakt.</td>
<td width="528"><img src="docs/img/lobby.png" alt="Kontaktliste, bis zu den Gruppen Lobby und Blockiert gescrollt" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="Eine Chat-Anfrage von Iris, die auf Y oder N wartet" width="512"></td>
<td valign="middle"><b>Niemand spricht dich ungefragt an</b><br><br>Fremde können dir nicht schreiben. Sie fragen an, ihr Name springt mit einem <code>!</code> an den Anfang der Liste, und du antwortest mit <kbd>Y</kbd> oder <kbd>N</kbd>.<br><br>Die Gegenseite erfährt immer, was passiert ist: angenommen, abgelehnt oder keine Antwort nach einer Minute.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Chats mit Gedächtnis</b><br><br>Lass einen Chat halb getippt liegen, antworte jemand anderem und komm zurück: Entwurf, Cursor und die Zeile, die du gerade gelesen hast, sind dort, wo du sie gelassen hast.<br><br>Jede Nachricht zeigt, was aus ihr wurde. <code>∧</code> ist noch unterwegs, <code>&gt;</code> wurde zugestellt und <code>!</code> ist fehlgeschlagen, und eine fehlgeschlagene Nachricht kehrt in den Editor zurück.</td>
<td width="528"><img src="docs/img/chat.png" alt="Ein offener Chat mit Felissa und ein Entwurf im Editor" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="Der Chatverlauf wird nach oben und unten gescrollt" width="512"></td>
<td valign="middle"><b>128 Zeilen zurück</b><br><br>Die Pfeiltasten scrollen den Verlauf des offenen Chats. Während er sich bewegt, zeigen vier Punkte auf dem Rahmen, wo du bist.<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> springt zur neuesten Nachricht zurück.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Eine Taste für alles andere</b><br><br><kbd>EDIT</kbd> öffnet ein Menü in der untersten Zeile: dein Status, der ausgewählte Kontakt, die Ansicht, das Theme, die Einstellungen und die Hilfe.<br><br>Es bleibt aus dem Weg, bis du es aufrufst.</td>
<td width="528"><img src="docs/img/menu.png" alt="Unteres Menü in der Gruppe USER geöffnet, mit ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG, Reiter Einstellungen" width="512"></td>
<td valign="middle"><b>Einstellungen</b><br><br>Zeitzone, Theme, Präsenz beim Start und Kontaktfilter gelten während der Sitzung. <code>NAME</code> legt den Namen fest, den die Lobby sieht. Um die Startanimation zu überspringen, setze <code>LOGO</code> auf <code>OFF</code> und wähle <code>SAVE</code>.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Töne</b><br><br>Kurze Beeper-Signale beim Verbinden, bei Chat-Anfragen, wenn ein Favorit online kommt, und bei neuen Nachrichten. Schalte alle aus oder einzeln.</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG, Reiter Töne" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG, Reiter gespeicherte Freunde" width="512"></td>
<td valign="middle"><b>Freunde und Blockierte</b><br><br>Bis zu 32 von jeder Sorte, auf der Cartridge gespeichert und an einer Stelle verwaltet, auch wenn sie nicht in der Lobby sind.<br><br>Ein blockierter Kontakt bleibt mit einem Kreuz sichtbar und kann dir weder schreiben noch einen Chat anfragen.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Hilfe an Bord</b><br><br>Die Tasten, die du brauchst, sind nur ein Menü entfernt, auf dem Rechner selbst.</td>
<td width="528"><img src="docs/img/help.png" alt="HELP-Fenster mit den wichtigsten Tasten" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="ABOUT-Fenster mit Version, Credits, Lizenz und Adresse des Repositorys" width="512"></td>
<td valign="middle"><b>Info</b><br><br>Version, Credits, Lizenz und die Adresse dieses Repositorys.</td>
</tr>
</table>

### Themes

<div align="center">

<img src="docs/img/themes.png" alt="Ein Bildschirm, in vier Streifen geteilt, einer pro Theme" width="768">

<sub>Ein Bildschirm, vier Paletten: <b>SPCTNX</b>, <b>TERMNL</b>, <b>COMNDR</b> und <b>ALTOX</b>.</sub>

<br><br>

<img src="docs/img/themes.gif" alt="Derselbe Chat wechselt durch die vier Themes" width="512">

</div>

## Schnellstart

**Du brauchst**

- Einen ZX Spectrum 48K, 128K, +2 oder +3 mit einer Spectranext-Cartridge, eingerichtet für dein WLAN. Die Cartridge startet jedes Modell im 48K-Modus, und mehr braucht OUIJA! nicht.
- Eine Firmware mit MATCH-Identität. Die Referenz ist `1.4-5217bab9`.
- Sonst nichts: Die Cartridge lädt OUIJA! aus dem Web. `OuijaZX.tap` liegt auch auf der Seite des [neuesten Release](https://github.com/IgnacioMonge/ouija/releases/latest), oder du [baust die Datei selbst](#aus-dem-quellcode-bauen).

**Laden**

Wähle im Spectranext-Menü **Load Resource URL** und gib eine dieser Adressen ein:

- `https://ignaciomonge.github.io/ouija/` startet OUIJA! direkt aus dem Web, ohne etwas zu installieren.
- `https://ignaciomonge.github.io/ouija/install/` installiert OUIJA! im eigenen Speicher der Cartridge und startet es. Danach startest du `OUIJA.ZX` aus dem lokalen Speicher. Zum Aktualisieren lädst du die Adresse erneut.

In beiden Fällen bleiben Freunde, Blockierungen, Einstellungen und Name auf der Cartridge. Die [OUIJA!-Seite](https://ignaciomonge.github.io/ouija/) zeigt dieselben Schritte.

Wenn du das TAP lieber von Hand kopierst, lege `OuijaZX.tap` in den eigenen Speicher der Cartridge. Die Spectranext-Dokumentation zeigt, wie das geht, mit dem Web-Dateibrowser der Cartridge oder dem Werkzeug `spx`: [Synchronisieren mit einem Computer](https://docs.spectranext.net/development/syncing-with-computer). Dann auf dem Spectrum:

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

Du kannst die Datei auch aus einem Ordner auf deinem Computer laden. Dafür muss dort ein TNFS-Server laufen, etwa `tnfsd`; siehe [Mounts einrichten](https://docs.spectranext.net/tutorials/setting-up-mounts).

```
%mount 3,"tnfs://<ip-deines-computers>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**Deinen Lobby-Namen festlegen**

Öffne `CONFIG > SETTINGS > NAME` und drücke <kbd>ENTER</kbd>. Bearbeite den Namen (bis zu 12 Zeichen) und drücke <kbd>ENTER</kbd> zum Speichern oder <kbd>BREAK</kbd> zum Abbrechen. OUIJA! gibt die Änderung in der Lobby bekannt, während du verbunden bleibst. Um wieder den Namen der Cartridge zu verwenden, leere das Feld und drücke <kbd>ENTER</kbd>.

Wenn zwei Kontakte denselben Namen tragen, zeigen ihre Zeilen unterschiedliche Kürzel, zum Beispiel `ALEX·0A` und `ALEX·0B`. Ein Kontakt mit deinem eigenen Namen bekommt ebenfalls ein Kürzel. Dasselbe Kürzel begleitet den Kontakt in den Anfragehinweis und den Chat-Titel.

**Hallo sagen**

1. Warte die drei Verbindungsschritte ab. Die Kopfzeile wechselt zu `ONLINE` und dein Name erscheint unter dem Logo.
2. Gehe mit <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> zu einem Kontakt und drücke <kbd>ENTER</kbd>. Beim ersten Mal sendet das eine Chat-Anfrage.
3. Wenn der Chat aufgeht, zeigt der Titel beide Namen, etwa `IGNACIO & FELISSA`. Tippe und drücke <kbd>ENTER</kbd>.

**Wenn es nicht startet**

| Meldung | Was tun |
|---|---|
| `No Spectranext. Press ENTER to retry` | Die Cartridge wurde nicht gefunden. Prüfe sie und drücke <kbd>ENTER</kbd>. |
| `No free SRAM. Power off and reload` | OUIJA! braucht 18 der 20 Speicherseiten, die die Cartridge nach einem Kaltstart frei hat. Erneutes Laden gibt die Seiten des vorherigen Ladevorgangs frei, aber ein anderes Programm kann noch welche belegen. Schalte aus und wieder ein und lade es vor allem anderen. |
| `Firmware has no MATCH identity` | Aktualisiere die Firmware der Cartridge. |
| `Saved lists unreadable; retry ONLINE` | Freunde, Blockierungen, Einstellungen und gespeicherte Namen liegen im XFS-Speicher der Cartridge in Slot 0 (`/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG`, `/OUIJAZX.NAM`, `/OZFR00.NAM`..`/OZFR1F.NAM`). Prüfe, ob Slot 0 verfügbar ist, oder sichere und lösche beschädigte Dateien dort, und wähle dann `STATUS` > `ONLINE`. |

## Steuerung

Auf dem 48K mit Gummitastatur ist <kbd>EDIT</kbd> die Kombination <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>, die Pfeile <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> sind <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>, <kbd>BREAK</kbd> ist <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd> und <kbd>DELETE</kbd> ist <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>. Unten steht <kbd>CS</kbd> für <kbd>CAPS SHIFT</kbd>.

| Taste | In der Kontaktliste | Im Chat-Editor |
|---|---|---|
| <kbd>EDIT</kbd> | Menü öffnen oder schließen | Menü öffnen oder schließen |
| <kbd>↑</kbd> <kbd>↓</kbd> | Auswahl bewegen | Chatverlauf scrollen |
| <kbd>←</kbd> <kbd>→</kbd> | Seite hoch oder runter | Cursor im Entwurf bewegen |
| <kbd>ENTER</kbd> | Chat öffnen oder Chat-Anfrage senden | Nachricht senden. Bei leerem Entwurf zur neuesten Nachricht springen |
| <kbd>BREAK</kbd> | | Zurück zur Kontaktliste |
| <kbd>DELETE</kbd> | | Zeichen vor dem Cursor löschen |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | Zur neuesten Nachricht springen |
| <kbd>CS</kbd>+<kbd>2</kbd> | Zur offenen Chatanfrage springen, sonst zum letzten Kontakt mit ungelesenen Nachrichten oder zurück zum vorherigen Chat | Ebenso |
| <kbd>Y</kbd> / <kbd>N</kbd> | Ausgewählte Chat-Anfrage annehmen oder ablehnen | |

Der Verlauf scrollt auch mit <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> oder <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd>, und <kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> oder <kbd>E</kbd> springt zur neuesten Nachricht zurück.

### Das Menü

<kbd>EDIT</kbd> öffnet es. <kbd>←</kbd> <kbd>→</kbd> wechseln die Gruppe, <kbd>↑</kbd> <kbd>↓</kbd> gehen ihre Aktionen durch, <kbd>ENTER</kbd> führt die angezeigte aus, <kbd>EDIT</kbd> oder <kbd>BREAK</kbd> schließt es.

| Gruppe | Aktionen |
|---|---|
| `STATUS` | `ONLINE` oder `DISCNT`, `AWAY`, `BUSY` |
| `USER` | `ADDFAV` oder `REMFAV`, `BLOCK` oder `UNBLCK`, `FORGET`, `CLOSE`. Sie wirken auf den ausgewählten Kontakt. |
| `VIEW` | `ALL`, `FAVS` |
| `THEME` | `SPCTNX`, `TERMNL`, `COMNDR`, `ALTOX` |
| `CONFIG` | Einstellungen, Töne, gespeicherte Freunde und blockierte Kontakte |
| `INFO` | `HELP`, `ABOUT` |

`CLOSE` gibt einen Chat frei und verwirft seinen Verlauf und Entwurf. `FORGET` entfernt den Kontakt zusätzlich aus deiner Liste. `BLOCK` lässt den Kontakt sichtbar und stoppt seine Nachrichten und Anfragen.

## Neuigkeiten

Jedes Release bekommt hier einen eigenen Eintrag. Die vollständige Liste im Format [Keep a Changelog](https://keepachangelog.com/de/1.1.0/) steht im [Changelog](CHANGELOG.md) (auf Englisch).

### 1.0.0 · 2026-12-11

Die erste veröffentlichte Version.

- **Lobby und Präsenz.** Bis zu 128 Kontakte, gruppiert und live aktualisiert. Online, abwesend und beschäftigt.
- **Chat-Anfragen.** Ein Chat beginnt nur, wenn beide Seiten zustimmen. Anfragen warten bis zu einer Minute und bekommen immer eine Antwort.
- **12 Chats mit je 128 Zeilen.** Der Verlauf liegt im Speicher der Cartridge, und jeder Chat stellt seinen Entwurf und seine Leseposition wieder her.
- **Freunde und Blockierte** auf der Cartridge gespeichert, je 32.
- **Dein eigener Name.** Bis zu 12 Zeichen, in CONFIG festgelegt und der Lobby bekannt gegeben. Der Chat-Titel zeigt beide Namen.
- **Gleiche Namen unterscheidbar.** Kontakte mit gleichem Namen bekommen ein Kürzel wie `ALEX·0A`.
- **CONFIG.** Zeitzone, Präsenz beim Start, Filter, Theme, Töne und optionales Startlogo. Speichere die Einstellungen, um sie beim nächsten Start wiederzuverwenden.
- **Neon-Start.** Das Logo flackert auf, während der Client lädt.
- **Töne.** Beeper-Signale für Verbindung, Anfragen, Favoriten und Nachrichten.
- **Vier Themes**, live umschaltbar.
- **Scroll-Markierung.** Vier Punkte auf dem Chat-Rahmen zeigen deine Position, während sich der Verlauf bewegt.
- **Hilfe und Info** auf dem Rechner.

## Funktionsweise

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>öffentlicher Dienst")]
    A -->|"HTTPS: Lobby, Präsenz, Vermittlung"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: Nachrichten, Bestätigungen, Keep-alives"| B
```

Jeder Rechner meldet sich über HTTPS beim öffentlichen MATCH-Dienst von Spectranext an und liest zurück, wer sonst noch da ist. Sobald jemand einen Chat anfragt, gibt MATCH sofort beiden Seiten die öffentliche IP-Adresse und den UDP-Port der jeweils anderen zurück (ermittelt mit STUN) – noch vor einer Y/N-Zustimmung und selbst dann, wenn der Anfragende blockiert ist –, während der Client den Chat erst öffnet und Nachrichten annimmt, wenn du Y drückst. Ab dann gehen die Nachrichten direkt von einem Spectrum zum anderen über UDP, jede durch eine Empfangsbestätigung quittiert.

Es gibt keinen OuijaZX-Server. Das hält es einfach, und es setzt die Grenzen:

- **Keine Verschlüsselung zwischen den Peers und keine verifizierten Identitäten.** MATCH vermittelt nur; es authentifiziert nicht. Eine Blockierung stoppt normale Anfragen, hält aber niemanden auf, der seine Seriennummer fälscht, und ein gefälschter Favorit kann seinen zwischengespeicherten Namen im XFS überschreiben.
- **Ein direkter UDP-Pfad ist nötig.** Es gibt kein Relay. Zwei Rechner hinter demselben Router verbinden sich nur, wenn der Router UDP-Hairpinning unterstützt.
- **Der Verlauf hält nur für die Sitzung.** Er liegt im RAM der Cartridge und ist nach dem Ausschalten oder einem Reset weg. Freunde, Blockierungen, Einstellungen und gespeicherte Namen bleiben in Slot 0 des XFS erhalten.
- **Kein Offline-Postfach.** Beide Seiten müssen online sein.
- **Du kannst 118 Zeichen tippen**, verteilt auf die zwei Eingabezeilen. Sind sie voll, lösche ein Zeichen, um Platz zu schaffen. Eingehende Nachrichten können bis zu 120 Zeichen enthalten. Nachrichten erscheinen in Großbuchstaben, und die Oberfläche ist auf Englisch.

## Aus dem Quellcode bauen

Du brauchst Python 3.11, GNU make, [z88dk](https://github.com/z88dk/z88dk) in deinem `PATH` und einen Checkout des [SpectraNext SDK](https://github.com/IgnacioMonge/SpectraNext), der den Commit `7b5440e` (SDK 0.15.0) enthält.

```sh
python tools/build.py --spectranext ../SpectraNext
```

Das Ergebnis ist `build/OuijaZX.tap`, dieselbe Datei für die Cartridge und für den Emulator. `--name`, `--service`, `--stun`, `--stun-port` und `--utc-offset` passen sie an.

Der [Entwicklerleitfaden](docs/desarrollo.md) (auf Spanisch) behandelt den gepatchten FuseX-Emulator, die Testschleife ohne Tippen, die Test-Peers und die Testsuites.

## Dokumentation

| Dokument | Inhalt |
|---|---|
| [Changelog](CHANGELOG.md) | Was jede Version bringt, im Format Keep a Changelog. Englisch. |
| [Entwicklerleitfaden](docs/desarrollo.md) | Build, Emulator, Testschleife und Verifikation. Spanisch. |
| [Produktdossier](specs/ouijazx.md) | Anforderungen, Entscheidungen, Messungen und Abdeckung. Spanisch. |
| [Notizen zum Spectranext-Backend](docs/spectranext-backend.md) | Was die Cartridge tut und welche Aufrufe blockieren. Englisch. |
| [Code von Dritten](THIRD_PARTY.md) | Herkunft und Lizenzen wiederverwendeter Komponenten. Spanisch. |

## Danksagungen

OUIJA! baut auf früheren Arbeiten auf:

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**: der Bildschirm-Renderer, die Hinweisleiste und die Tastaturabfrage.
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**: die Engine des unteren Menüs und die Auswahl in der Lobby.
- **Bow Commander** von Shrek / MB Maniax: die Schrift mit 64 Spalten.
- **Ikkle-4** von Jack Oatley: die 4-Pixel-Schrift des Menüs und der Hinweise.
- **ZX0** von Einar Saukas: Kompression des Bildschirmrahmens und der Code-Overlays.
- **Spectranext**: die Cartridge, ihre Firmware und ihr SDK sowie der öffentliche MATCH-Dienst.
- **[FuseX](https://github.com/speccytools/fusex)**: der Emulator für die Tests.

Revisionen, Lizenzen und was angepasst wurde, stehen in [THIRD_PARTY.md](THIRD_PARTY.md).

## Lizenz

Copyright © 2026 M. Ignacio Monge García.

OUIJA! ist freie Software unter der [GNU General Public License, Version 2](LICENSE) (GPL-2.0-only).

<div align="center">
<br>
<sub>OUIJA! ist der Name auf dem Banner. OuijaZX ist der Entwicklungsname, den die Binärdateien und die Dateien verwenden.</sub>
</div>
