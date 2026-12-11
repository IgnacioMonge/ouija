<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**Instant messaging for the ZX Spectrum.**<br>
A lobby, live presence and private chats over a Spectranext cartridge.<br>
Peer to peer. No account. No server of your own to run.

**English** · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Polski](README.pl.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="A chat in OUIJA!: a message is typed, sent, acknowledged and answered" width="768">

</div>

<br>

OUIJA! is the instant messenger the Spectrum never had: the feel of a late-nineties buddy list, in 48K. Load one tape file and you land in a lobby with everyone else who did the same. See who is around, ask someone to chat, keep a dozen conversations going at once.

The [Spectranext](https://docs.spectranext.net) cartridge brings the Wi-Fi and the TLS. Everything else, from the HTTP parser to the last pixel, runs on the Z80.

<div align="center">

[Tour](#tour) &nbsp;·&nbsp; [Quick start](#quick-start) &nbsp;·&nbsp; [Controls](#controls) &nbsp;·&nbsp; [What's new](#whats-new) &nbsp;·&nbsp; [How it works](#how-it-works) &nbsp;·&nbsp; [Build](#build-from-source) &nbsp;·&nbsp; [Credits](#credits)

</div>

## At a glance

<table>
<tr>
<td width="33%" valign="top"><b>128 contacts</b><br>One lobby, sorted into requests, connected, favourites, everyone else and blocked.</td>
<td width="33%" valign="top"><b>12 chats at once</b><br>Each keeps its own draft, its cursor and 128 lines of history.</td>
<td width="33%" valign="top"><b>Consent first</b><br>Nobody opens a chat with you until you press Y.</td>
</tr>
<tr>
<td valign="top"><b>Presence</b><br>Online, away or busy, shown by shape as well as colour.</td>
<td valign="top"><b>4 themes</b><br>Switched live: only the colours change.</td>
<td valign="top"><b>Nothing to host</b><br>The public Spectranext MATCH service finds people. Messages travel directly between the two machines.</td>
</tr>
</table>

## Tour

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="The neon logo flickers on, then the welcome card walks through its three connection steps" width="512"></td>
<td valign="middle"><b>Switch on, join in</b><br><br>The logo flickers on like a neon sign while the program loads. Then three steps and you are in: the cartridge identifies itself, finds its public address and joins the lobby.<br><br>There is nothing to sign up for. Your identity is the cartridge's serial and the name you gave it.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>A lobby that keeps moving</b><br><br>People appear, change presence and leave while you read or type. Offline favourites keep their last known display name, even after you turn the Spectrum off and load OUIJA! again.<br><br>Green is online, a half disc is away, a barred disc is busy, a hollow ring is offline. A dot on the corner marks a favourite, an envelope an unread message and a cross a blocked contact.</td>
<td width="528"><img src="docs/img/lobby.png" alt="Contact list scrolled to the lobby and blocked groups" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="A chat request from Iris waiting for Y or N" width="512"></td>
<td valign="middle"><b>Nobody talks to you uninvited</b><br><br>A stranger cannot write to you. They ask, their name jumps to the top of the list with a <code>!</code>, and you answer <kbd>Y</kbd> or <kbd>N</kbd>.<br><br>The other side always learns what happened: accepted, rejected, or no answer after a minute.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Chats that remember</b><br><br>Leave a chat half-typed, answer someone else and come back: the draft, the cursor and the line you were reading are where you left them.<br><br>Every message shows its fate. <code>∧</code> is still on its way, <code>&gt;</code> was delivered and <code>!</code> failed, and a failed message goes back to the editor.</td>
<td width="528"><img src="docs/img/chat.png" alt="An open chat with Felissa and a draft in the editor" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="Scrolling up and down the chat history" width="512"></td>
<td valign="middle"><b>128 lines back</b><br><br>The arrow keys scroll the history of the open chat. While it moves, four dots on the frame show where you are.<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> returns to the latest message.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>One key for everything else</b><br><br><kbd>EDIT</kbd> opens a menu on the bottom line: your status, the selected contact, the view, the theme, the settings and the help.<br><br>It stays out of the way until you ask for it.</td>
<td width="528"><img src="docs/img/menu.png" alt="Bottom menu open on the USER group, showing ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG, settings tab" width="512"></td>
<td valign="middle"><b>Settings</b><br><br>Time zone, theme, startup presence and contact filter apply during the session. <code>NAME</code> sets the name the lobby sees. To skip the opening animation, set <code>LOGO</code> to <code>OFF</code> and choose <code>SAVE</code>.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Sounds</b><br><br>Short beeper cues for connecting, chat requests, a favourite coming online and new messages. Switch them all off, or one by one.</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG, sounds tab" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG, saved friends tab" width="512"></td>
<td valign="middle"><b>Friends and blocked</b><br><br>Up to 32 of each, saved on the cartridge and managed from one place, even when they are not in the lobby.<br><br>A blocked contact stays visible with a cross, and can neither write to you nor ask for a chat.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Help on board</b><br><br>The keys you need are one menu away, on the machine itself.</td>
<td width="528"><img src="docs/img/help.png" alt="HELP panel listing the main keys" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="ABOUT panel with the version, the credits, the licence and the repository address" width="512"></td>
<td valign="middle"><b>About</b><br><br>The version, the credits, the licence and the address of this repository.</td>
</tr>
</table>

### Themes

<div align="center">

<img src="docs/img/themes.png" alt="One screen split into four bands, one per theme" width="768">

<sub>One screen, four palettes: <b>SPCTNX</b>, <b>TERMNL</b>, <b>COMNDR</b> and <b>ALTOX</b>.</sub>

<br><br>

<img src="docs/img/themes.gif" alt="The same chat cycling through the four themes" width="512">

</div>

## Quick start

**You need**

- A ZX Spectrum 48K, 128K, +2 or +3 with a Spectranext cartridge, set up on your Wi-Fi. The cartridge starts every model in 48K mode, which is all OUIJA! needs.
- Firmware with a MATCH identity. The reference is `1.4-5217bab9`.
- Nothing else: the cartridge loads OUIJA! from the web. `OuijaZX.tap` is also on the [latest release](https://github.com/IgnacioMonge/ouija/releases/latest) page, or you can [build it](#build-from-source).

**Load it**

In the Spectranext menu, choose **Load Resource URL** and enter one of these addresses:

- `https://ignaciomonge.github.io/ouija/` runs OUIJA! straight from the web, without installing anything.
- `https://ignaciomonge.github.io/ouija/install/` installs OUIJA! in the cartridge's own storage and starts it. Afterwards, start `OUIJA.ZX` from local storage. To update, load the address again.

Either way, your friends, blocks, settings and name stay on the cartridge. The [OUIJA! page](https://ignaciomonge.github.io/ouija/) shows the same steps.

To copy the TAP by hand instead, put `OuijaZX.tap` on the cartridge's own storage. The Spectranext docs show how, with its web file browser or the `spx` tool: [syncing with a computer](https://docs.spectranext.net/development/syncing-with-computer). Then, on the Spectrum:

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

You can also load it from a folder on your computer. That needs a TNFS server running there, such as `tnfsd`; see [setting up mounts](https://docs.spectranext.net/tutorials/setting-up-mounts).

```
%mount 3,"tnfs://<your-computer-ip>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**Set your lobby name**

Open `CONFIG > SETTINGS > NAME` and press <kbd>ENTER</kbd>. Edit the name (up to 12 characters) and press <kbd>ENTER</kbd> to save or <kbd>BREAK</kbd> to cancel. OUIJA! announces the change in the lobby while you stay connected. To use the cartridge name again, clear the field and press <kbd>ENTER</kbd>.

If two contacts share a name, their rows show distinct badges, for example `ALEX·0A` and `ALEX·0B`. A contact who shares your own name also gets a badge. The same badge follows the contact into the request notice and chat title.

**Say hello**

1. Wait for the three connection steps. The header turns to `ONLINE` and your name appears below the logo.
2. Move to a contact with <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> and press <kbd>ENTER</kbd>. The first time, that sends a chat request.
3. When the chat opens, the title shows both names, such as `IGNACIO & FELISSA`. Type and press <kbd>ENTER</kbd>.

**If it does not start**

| Message | What to do |
|---|---|
| `No Spectranext. Press ENTER to retry` | The cartridge was not found. Check it and press <kbd>ENTER</kbd>. |
| `No free SRAM. Power off and reload` | OUIJA! needs 18 of the 20 memory pages the cartridge has free after a cold start. Loading it again frees the pages of the previous load, but another program may still hold some. Power-cycle and load it before anything else. |
| `Firmware has no MATCH identity` | Update the cartridge firmware. |
| `Saved lists unreadable; retry ONLINE` | Friends, blocks, settings and saved names live in the cartridge's slot 0 XFS (`/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG`, `/OUIJAZX.NAM`, `/OZFR00.NAM`..`/OZFR1F.NAM`). Check slot 0 is available, or back up and remove any corrupted file there, then choose `STATUS` > `ONLINE`. |

## Controls

On the rubber-key 48K, <kbd>EDIT</kbd> is <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>, the arrows <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> are <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>, <kbd>BREAK</kbd> is <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd> and <kbd>DELETE</kbd> is <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>. Below, <kbd>CS</kbd> stands for <kbd>CAPS SHIFT</kbd>.

| Key | In the contact list | In the chat editor |
|---|---|---|
| <kbd>EDIT</kbd> | Open or close the menu | Open or close the menu |
| <kbd>↑</kbd> <kbd>↓</kbd> | Move the selection | Scroll the chat history |
| <kbd>←</kbd> <kbd>→</kbd> | Page up or down | Move the cursor in your draft |
| <kbd>ENTER</kbd> | Open the chat, or send a chat request | Send the message. With an empty draft, jump to the latest message |
| <kbd>BREAK</kbd> | | Go back to the contact list |
| <kbd>DELETE</kbd> | | Delete before the cursor |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | Jump to the latest message |
| <kbd>CS</kbd>+<kbd>2</kbd> | Select a pending chat request. If none, jump to the last contact with unread messages or back to the previous chat | Same |
| <kbd>Y</kbd> / <kbd>N</kbd> | Accept or reject the selected chat request | |

The history also scrolls with <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> or <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd>, and <kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> or <kbd>E</kbd> returns to the latest message.

### The menu

<kbd>EDIT</kbd> opens it. <kbd>←</kbd> <kbd>→</kbd> change group, <kbd>↑</kbd> <kbd>↓</kbd> walk its actions, <kbd>ENTER</kbd> runs the one on screen, <kbd>EDIT</kbd> or <kbd>BREAK</kbd> closes it.

| Group | Actions |
|---|---|
| `STATUS` | `ONLINE` or `DISCNT`, `AWAY`, `BUSY` |
| `USER` | `ADDFAV` or `REMFAV`, `BLOCK` or `UNBLCK`, `FORGET`, `CLOSE`. They act on the selected contact. |
| `VIEW` | `ALL`, `FAVS` |
| `THEME` | `SPCTNX`, `TERMNL`, `COMNDR`, `ALTOX` |
| `CONFIG` | Settings, sounds, saved friends and blocked contacts |
| `INFO` | `HELP`, `ABOUT` |

`CLOSE` frees a chat and discards its history and draft. `FORGET` also drops the contact from your list. `BLOCK` keeps the contact visible and stops their messages and requests.

## What's new

Each release gets its own entry here. The full list, in [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) format, is in the [changelog](CHANGELOG.md).

### 1.0.0 · 2026-12-11

The first public release.

- **Lobby and presence.** Up to 128 contacts, grouped and updated live. Online, away and busy.
- **Chat requests.** A chat starts only when both sides agree. Requests wait up to a minute and always get an answer.
- **12 chats, 128 lines each.** History lives in the cartridge's memory and each chat restores its draft and reading position.
- **Friends and blocks** saved on the cartridge, 32 of each.
- **Your own name.** Up to 12 characters, set from CONFIG and announced to the lobby. The chat title shows both names.
- **Twin names told apart.** Contacts who share a name get a badge such as `ALEX·0A`.
- **CONFIG.** Time zone, startup presence, filter, theme, sounds and optional startup logo. Save settings to reuse them on the next launch.
- **Neon start-up.** The logo flickers on while the client loads.
- **Sounds.** Beeper cues for connection, requests, favourites and messages.
- **Four themes**, switched live.
- **Scroll mark.** Four dots on the chat frame show your position while the history moves.
- **Help and About** on the machine.

## How it works

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>public service")]
    A -->|"HTTPS: lobby, presence, pairing"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: messages, receipts, keep-alives"| B
```

Each machine announces itself to the public MATCH service of Spectranext over HTTPS and reads back who else is there. When someone requests a chat, MATCH immediately returns both peers' public IP addresses and UDP ports (found with STUN) — before any Y/N consent and even if the requester is blocked — while the client only opens the chat and accepts messages once you press Y. From then on, messages go straight from one Spectrum to the other over UDP, each confirmed by a receipt.

There is no OuijaZX server. That keeps it simple, and it sets the limits:

- **No encryption between peers, and no verified identities.** MATCH routes; it does not authenticate. Blocking stops normal requests, not someone who forges their serial, and a spoofed favourite can rewrite its cached name on XFS.
- **A direct UDP path is required.** There is no relay. Two machines behind the same router only connect if the router supports UDP hairpinning.
- **History lasts for the session.** It lives in the cartridge's RAM and is gone after a power-off or reset. Friends, blocks, settings and saved names persist in slot 0 XFS.
- **No offline mailbox.** Both sides must be online.
- **You can type 118 characters** across the two input lines. Once they are full, delete a character to make room. Incoming messages can contain up to 120 characters. Messages appear in capitals and the interface is in English.

## Build from source

You need Python 3.11, GNU make, [z88dk](https://github.com/z88dk/z88dk) on your `PATH` and a checkout of the [SpectraNext SDK](https://github.com/IgnacioMonge/SpectraNext) that contains commit `7b5440e` (SDK 0.15.0).

```sh
python tools/build.py --spectranext ../SpectraNext
```

The result is `build/OuijaZX.tap`, the same file for the cartridge and for the emulator. `--name`, `--service`, `--stun`, `--stun-port` and `--utc-offset` customise it.

The [development guide](docs/desarrollo.md) (in Spanish) covers the patched FuseX emulator, the no-typing test loop, the test peers and the test suites.

## Documentation

| Document | What it covers |
|---|---|
| [Changelog](CHANGELOG.md) | What each version brings, in Keep a Changelog format. |
| [Development guide](docs/desarrollo.md) | Build, emulator, test loop and verification. Spanish. |
| [Product dossier](specs/ouijazx.md) | Requirements, decisions, measurements and coverage. Spanish. |
| [Spectranext backend notes](docs/spectranext-backend.md) | What the cartridge does and which calls block. English. |
| [Third-party code](THIRD_PARTY.md) | Provenance and licences of reused components. Spanish. |

## Credits

OUIJA! stands on earlier work:

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**: the screen renderer, the notice bar and the keyboard reader.
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**: the bottom menu engine and the lobby picker.
- **Bow Commander** by Shrek / MB Maniax: the 64-column font.
- **Ikkle-4** by Jack Oatley: the 4-pixel font of the menu and the notices.
- **ZX0** by Einar Saukas: compression of the screen frame and the code overlays.
- **Spectranext**: the cartridge, its firmware and SDK, and the public MATCH service.
- **[FuseX](https://github.com/speccytools/fusex)**: the emulator used for testing.

Revisions, licences and what was adapted are in [THIRD_PARTY.md](THIRD_PARTY.md).

## License

Copyright © 2026 M. Ignacio Monge García.

OUIJA! is free software under the [GNU General Public License, version 2](LICENSE) (GPL-2.0-only).

<div align="center">
<br>
<sub>OUIJA! is the name on the banner. OuijaZX is the development name, used by the binaries and the files.</sub>
</div>
