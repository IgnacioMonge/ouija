# Changelog

Notable changes to OUIJA! (development name OuijaZX). The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added

- Load OUIJA! from the Spectranext menu with **Load Resource URL**: `https://ignaciomonge.github.io/ouija/` runs it from the web, and `https://ignaciomonge.github.io/ouija/install/` installs it in the cartridge's slot 0 and starts it, after which `OUIJA.ZX` starts it from local storage. The [project page](https://ignaciomonge.github.io/ouija/) shows both options, and the quick start in every README now begins with them. `tools/pages.py` stages the site from the archived public TAP with the Spectranext SDK's resource and installer tools.

## [1.0.0] - 2026-12-11

The first public release. Chat between two different networks was tested with an earlier build: FuseX on a home network and a real cartridge on a phone hotspot saw each other in the lobby and exchanged messages in both directions. This release build, and recent changes such as the neon start-up, editing the name in CONFIG and reloading without a power cycle, still await a test on real hardware. The measurements of each build and the test coverage are in the [dossier](specs/ouijazx.md#326-medidas-y-verificación).

### Added

- **Lobby and presence**
  - Your lobby name appears under the logo. An open chat shows both names, joined by the Spectrum ROM's `&`. The title names the open conversation while you browse other contacts.
  - Lobby of up to 128 contacts over Spectranext's public MATCH service, with no OUIJA! server. The list refreshes every second.
  - `REQUESTS`, `CONNECTED`, `FAVORITES`, `LOBBY` and `BLOCKED` groups inside the list, with a count of connected contacts: those shown over the total. Saved favourites and blocked contacts appear even when offline.
  - `ONLINE`, `AWAY`, `BUSY` and `OFFLINE` presence, with an icon of a different shape for each in all four themes. Changing presence does not stall the interface.
  - `STATUS > DISCNT` keeps its question open even when a message arrives and hides the input caret while active. Only Y ends the session and tells the linked contacts and MATCH. Any other key cancels and is swallowed until released. A link with no answer drops after 15 s.
  - While connecting, the chat area shows the real progress: identity, storage, public address, MATCH registration and retries. The presence indicator shows only the state. A temporary lobby failure keeps the links already open.
- **Chat requests**
  - When a nick matches another contact's or yours, the row, the request notice, the background unread notice and the chat header tell the contact apart with a middle dot (`·`) and two hex digits. The mark goes away once the nick is unique.
  - ENTER on a contact sends a request, with no message. On an offline contact it opens nothing and says "NAME is offline"; a chat already open with them can still be read, including after unblocking a non-favourite. The sender sees whether it was accepted, declined, the contact was unavailable or, after 60 s, there was no answer without marking an online peer offline or resetting unrelated outgoing requests when closing another chat.
  - The receiver sees the contact under `REQUESTS` and answers with Y or N. Accepting a non-favourite requester under `VIEW > FAVS` returns to `VIEW > ALL` so the active chat stays listed, and blocking one moves the cursor cleanly. While NAME is being edited, letters go to the draft. Closing CONFIG brings the question back if the selected contact is still waiting. Unanswered, the request is withdrawn after 55 s. A contact already accepted links without asking again. Only fully established links deliver messages.
- **Chats and history**
  - 12 chats open at once, with 128 history rows each. The history lives in the cartridge's SRAM and is lost on power-off or reset.
  - The editor shows the whole draft on two lines of 58 and 60 characters. When they are full, it keeps the text and the cursor even if you try to insert in the middle. Messages of up to 120 characters from earlier clients are received. Messages are shown in capitals. Each chat keeps its history, reading position, draft and cursor.
  - A send shows `∧` while it waits for the acknowledgement, `>` once confirmed and `!` if it fails. If no acknowledgement arrives, the text goes back to the editor unless there is already another draft. A retry does not duplicate the message at the other end.
  - Editor with a movable cursor, insertion and deletion in the middle of the text, and CAPS SHIFT+2 to select a pending request. It keeps the current request selected. With no pending requests, it opens the last contact with unread messages or returns to the previous chat.
  - The history scrolls with ↑/↓ from the editor, with CAPS SHIFT+3/4 or with SYMBOL SHIFT+Q/W. While reading earlier messages, press ENTER with an empty draft to return to the latest message. This clears the open chat's unread mark. Sending a message, CAPS SHIFT+ENTER and SYMBOL SHIFT+I/E also return to the latest message. If a message arrives while you read further up, you keep your place and the footer shows the sender's name.
  - Scroll mark: four dots on the right-hand line of the chat frame show the position while the history moves.
  - `USER > CLOSE` frees a chat and `USER > FORGET` also removes the contact from the list.
- **Friends and blocked**
  - During a chat, a notice tells you when the other person adds you to favourites. An existing favourite stays silent when the chat reconnects.
  - Closing, forgetting or blocking a linked contact sends the same neutral notice to the other person. Their history stays readable and their lobby still shows your presence.
  - Favourites and blocked contacts saved on the cartridge, up to 32 in each list, by atomic replacement. If a list cannot be read, the client keeps the file, says "Saved lists unreadable; retry ONLINE" and does not enter the lobby.
  - The lobby and `CONFIG > FRIENDS` remember each favourite's last saved name. FRIENDS also shows it after FORGET or DISCNT. A write error is retried on the favourite's next announcement. Favourites saved by earlier versions learn their name the next time they appear.
  - `USER > BLOCK` stops the contact's messages and requests and keeps them in view, with their history and draft. MATCH does not authenticate identifiers: a block does not stop someone who forges theirs.
- **CONFIG**
  - Four tabs: `SETTINGS`, `SOUNDS`, `FRIENDS` and `BLOCKED`.
  - `SETTINGS` sets the time zone (UTC-12 to UTC+14), the theme, the startup presence and the list filter. All values start in the same column. The `LOGO` setting controls the animation on the next load. `SAVE` stores the settings on the cartridge. The theme and filter it shows are the ones in use, also when they were changed from the `THEME` and `VIEW` menus.
  - `NAME` saves your own OUIJA! name of up to 12 characters. ENTER confirms, BREAK cancels and saving an empty or all-space field brings back the cartridge's name. While editing, two help lines under `SERVICE` explain how to bring back the name and how to save or cancel. Typing and deleting update only the `NAME` row, and saving refreshes the header and lobby immediately. The lobby gets the change on the next announcement, with chats still open.
  - After an error saving NAME, favourite names or settings, the client checks the published file and validates `OZC2` timezone/flag fields. If that read cannot be verified either, it keeps the edit and allows a retry. The ALL/FAVS filter stays on after going offline and back ONLINE.
  - `SOUNDS` switches the beeper cues on, all together or by category: connecting and disconnecting, incoming request, favourite coming online and new message.
  - `FRIENDS` and `BLOCKED` browse the saved lists, absent contacts included, and remove entries.
- **Interface**
  - Shared screen: the chat and its editor on the left, the contact list on the right and the NTP clock in the header. The lobby keeps running while you read or type.
  - Four themes (`SPCTNX`, `TERMNL`, `COMNDR` and `ALTOX`) that switch live and keep the screen's content.
  - Bottom menu on EDIT: `STATUS`, `USER`, `VIEW`, `THEME`, `CONFIG` and `INFO`, hiding the editor caret while open. `HELP` aligns the shortcuts with the separators. `ABOUT` shows the credits and the repository address, `github.com/IgnacioMonge/ouija`. `CAPS SHIFT+9` is ignored rather than acting as left arrow.
  - 64-column text and panel scrolling in assembler, derived from SpecTalkZX: a chat row redraws only the bytes that change and the panels scroll without moving the frame ([§32.9 of the dossier](specs/ouijazx.md#329-render-de-texto-y-scroll-frente-a-spectalkzx)).
  - The chat footer shows the action available and resets the display timer when the same notice repeats. Pending questions can be read at any time. A shine, white in Spectranext, Terminal and Commander and black in Alto, runs over the letters on the fixed background. MATCH queries are served between passes and the UDP chat stays active. The interface is in English.
- **Network and start-up**
  - When loading over TNFS with `DEV.zx`, the border and paper turn black before the TAP opens. Each flash changes the logo's BRIGHT. On the last one "IS ANYONE THERE?" appears and the logo stays on screen while the client loads. The version `1.0.0` sits under the A in the application banner. With `LOGO` set to `OFF` and saved, the animation is skipped. When loading ends, the client opens at once and connects to the lobby if the startup presence allows it.
  - Discovery over HTTPS in MATCH, public address through STUN and direct UDP messages between the two Spectrums, each with its acknowledgement. There is no relay, no encryption between peers and no verified identities.
  - Lobby queries reuse the HTTPS connection, ignore unknown HTTP headers of 128 bytes or more, close raw responses promptly on `POLLIN | POLLHUP`, and reconnect after a close, an error or unexpected data. The clock keeps counting the frames spent waiting on MATCH and UDP.
  - Start-up needs slot 0 as local XFS and 18 of the 20 SRAM pages that firmware 1.4 leaves free. If it cannot find the cartridge or there is no free SRAM, it stops with a notice instead of carrying on.
  - Loading OUIJA! again without a power cycle first frees the SRAM pages of the previous load, at no cost in resident memory. It does so only on firmware whose page table has been checked (0.8 to 1.6) and never touches other programs' pages ([§36 of the dossier](specs/ouijazx.md#36-recarga-sin-apagar-el-cartucho)).
- **Development and documentation**
  - The revised [temporary room proposal](specs/ouijazx.md#42-salas-temporales-por-invitación) describes a three-person prototype, consent before disclosing the guest list, ordered delivery and cartridge tests for simultaneous UDP senders. It records which receive behavior is confirmed in firmware 2.1 and what still needs testing before adding a fourth participant.
  - The linked Z80 tests exercise a new MATCH pairing over a live chat. The standalone renderer fixture supplies contact labels for its full-screen comparisons with the client.
  - README in [English](README.md), [Spanish](README.es.md), [French](README.fr.md), [German](README.de.md), [Polish](README.pl.md), [Simplified Chinese](README.zh-CN.md) and [Japanese](README.ja.md), with `GPL-2.0-only` licensing, accurate MATCH IP disclosure timing on chat requests, slot 0 XFS recovery filenames, screenshots, quick start, name editing from CONFIG, controls and what's new per version. `tools/screenshots.py` generates the images from the Z80 binary, the start-up animation included.
  - [Development guide](docs/desarrollo.md), in Spanish: build, FuseX, test cycle and verification.
  - `tools/build.py` builds the TAP with the pinned SpectraNext SDK 0.15.0 and records memory and hashes in `build/build.json`. It fails if a memory-map value stops matching between C and assembler.
  - The TAP loader copies assets and overlays into cartridge SRAM before reading the notice catalogue. This lets resident code grow to the stack boundary while keeping the 512-byte stack reserve.
  - The build checks source hashes from resource generation to packaging. The Z80 tests take the service and the time offset from the manifest. The clock starts at UTC+0 until changed in `SETTINGS`; `--utc-offset` builds with another whole hour between −12 and +14.
  - The host tests and the linked Z80 tests also cover the three optimised routines for history, UDP destination and nonce. The cartridge model includes the firmware's page table, `RESERVEPAGE` and `FREEPAGE`, and checks reloading without a power cycle. `tools/test_layers.py` checks the isolation between layers and `tools/archive.py native` requires tests of the same build.
  - The contacts and CONFIG demos are rebuilt with their historical ABI. The T-25 mockup is checked byte for byte against the versioned TAP. [Reproducing the mockups](specs/mockups/README.md).
  - The client uses inline assembler for much of the MATCH parser and the key handling. Modules that are also built on the host keep their C version for the tests. `work/asm-leaves/run.py` compares the screen and state of the Z80 binary with those of a reference build, which is not versioned. Its mutations invert conditional jumps or put a `RET` at a function's entry and record whether any differential notices; [§32.8 of the dossier](specs/ouijazx.md#328-hojas-en-ensamblador) details the ones not detected and what that operator does not cover.
  - `tools/build_fusex.py` prepares FuseX `1.10.0-fusex-0.8` on Windows or macOS with the patches in `tools/fusex` and firmware `1.4-5217bab9`, to test the same TAP that goes to the cartridge.
  - `tools/devloop.py` loads the TAP in FuseX or on the cartridge without typing. `tools/devpeer.py` and `tools/devcrowd.py` publish test contacts on the local network. In `devcrowd.py`, `--call-device SERIAL` limits LLAMA's requests to the given cartridge.
  - [Product dossier](specs/ouijazx.md), in Spanish, with requirements, decisions and measurements, and [provenance and licences](THIRD_PARTY.md) of the code derived from SpecTalkZX and Shatranj (NetChessZX), the Bow Commander and Ikkle-4 fonts and ZX0.

[Unreleased]: https://github.com/IgnacioMonge/ouija/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/IgnacioMonge/ouija/releases/tag/v1.0.0
