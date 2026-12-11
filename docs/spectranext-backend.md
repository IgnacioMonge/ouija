# SpectraNext backend: what Ouija! relies on

What the cartridge does for the client, read from the SpectraNext tree (`docs/sockets.md`,
`docs/driver.md`, `docs/memory.md`, `docs/api.md`, firmware `1.4-5217bab9`), and where
`src/` uses each fact. Use it before changing the network or memory code.

## Who does what

| Work | Done by | Source |
| --- | --- | --- |
| TCP/IP, DNS, UDP | cartridge controller (RP2350 + network chip) | sockets.md, "Calls" |
| TLS 1.2: handshake, CA and SNI check, record layer | controller ("transparent TLS offload") | driver.md, `spxtls.c`; sockets.md, "Connect" |
| HTTP request and response | Z80, as plaintext on the TLS stream | `src/match_api.c` |
| JSON parsing of MATCH replies | Z80, streamed (`src/match_api.c`) | - |

The Z80 never sees ciphertext. `spxtls_connect(host)` runs `GETHOSTBYNAME` and then
`CONNECT` to port 443. The controller does the handshake after `CONNECT` returns, and a
`POLLHUP` before any data means the handshake or certificate check failed (driver.md, `spxtls.c`).

## Which ROM calls block

| Call | Blocks? | How Ouija! avoids it |
| --- | --- | --- |
| `POLLFD` | no: Z if idle, flags in C | sampled once a frame |
| `RECV`, `RECVFROM` | **yes, until data** | called only after `POLLIN` (`match_api.c` `drain_rx`, `net.c` `udp_poll`) |
| `SEND`, `SENDTO` | no: the controller copies asynchronously and always reports `$0800` free | `spxn_send_all(..., 50)`: its zero-send budget never runs on this firmware |
| `GETHOSTBYNAME` | yes, for the resolve | only when a connection is (re)opened |
| `CONNECT` (443) | returns before the TLS handshake ends | as above |
| `ACCEPT` | yes, with interrupts disabled and no timeout | not used |

Rules from sockets.md that constrain the design:

- Do not separate the resolve from the 443 connect, and do not connect to a cached IP. The
  hostname feeds SNI and certificate validation. So DNS cannot be moved out of
  `spxtls_connect`. Keep-alive (`Connection: keep-alive`, `match_api_start`) is what keeps it off
  the normal path. It runs only after a close or a failure.
- Every `HLCALL`/`IXCALL` pages the cartridge in and out. No call leaves it mapped.
- One TCP connection is the intended use. Sockets survive a return to BASIC, so close them.
- `spxmatch` (the firmware MATCH mailbox) does not block, but it returns at most 9 peers and
  needs a `SPXN_ROM_HELD` build. It does not fit a 128-user lobby, so Ouija! talks HTTP to MATCH.

## Where `src/` can still wait

1. `match_api_start`, on reconnect: `spxtls_connect` (DNS + CONNECT), then the request
   `SEND`, which is immediate.
2. `net_close` → `leave`: up to `POLL` frames for MATCH to confirm the leave. This is
   intentional, at exit only.

Everything else is polled once per frame from `net_poll`.

## Per-frame budget

A frame is about 69,888 T-states. The network itself is cheap. The cost is in what a reply
triggers:

- `match_api_poll` reads at most 64 B per call (`rx[64]`). A MATCH peer record is about 72 B,
  so the lobby arrives at about one peer per frame.
- `net_poll` hands at most `LOBBY_PEERS` (2) peers a frame to the application. The rest stay
  buffered in `match_api`, and the controller keeps the remainder of the stream.
- Lobby changes from the network set pending UI flags (`app.c` `later`). `app_pump` draws them
  once per frame with `app_flush`, however many rows changed.
- `draw_row` reads a contact's facts without the name (`view_status`). It reads the name from
  SRAM through `view_peer_label` when the row's slot, the names generation (`view_names`) or
  its paper changes. A one-byte name fingerprint skips unrelated slots. Matching fingerprints
  trigger a comparison of the two names as displayed. A cursor move repaints two rows.
  A blink repaints only the icons that change.

- While a key is down the lobby waits (`net_defer`, at most 100 frames in a row), as
  SpecTalkZX parses only when no key is pressed. UDP and chats still run every frame.
- The end-of-reply sweep visits only rows the reply left out (`contacts_next_missed`), and
  the display order rebuilds in two flat passes.
- A redraw that is not a full one draws at most one name a frame (about 30k T). The rest
  finish from `ui_tick` on the following frames.

read_key counts its auto-repeat in passes of the main loop, one per frame. So any pass that
overruns a frame slows the repeat. That is what made held keys stall every few seconds.

Measured on the emulator before these changes, with 31 peers: a presence change redrew the
lobby in about 240k T, a cursor move took about 154k T, and a blink took up to 105k T.

## Memory (cartridge SRAM)

See `src/memory.asm`, `src/memory_release.asm` and the `spectranext-paging` notes. In brief:
`RESERVEPAGE $3E9F` gives 4 KB pages, accessed through Page B (`$2000`–`$2FFF`) between
`PAGEIN $3FF9` and `PAGEOUT $007C`, with `PUSHPAGEB`/`POPPAGEB` under DI. `FREEPAGE $3EA2`
exists, and `src/memory_release.asm` (in the discardable `OuijaNeon` loader block) uses it on
boot to free prior `0x4F`-tagged pages when `RESERVEPAGE`'s routine matches verified firmwares
(`0.8`–`1.6`; `2.1` pending verification), leaving runtime code free of `FREEPAGE`. Only
`memory.c`/`memory.asm` (and boot-only `memory_release.asm`) touch paging (`tools/test_layers.py`).
