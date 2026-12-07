# Spectranext: SRAM pages, paging cost, interrupts, 128K host (firmware 1.4-5217bab9)

Read-only static audit, 2026-12-07. Tags: **PROVEN-FW** (firmware Z80 code, disassembled),
**PROVEN-FX** (FuseX source), **LIKELY** (strong static inference), **UNVERIFIED** (needs
hardware or an emulator run). Nothing about the real CPLD/RP2350 is PROVEN here.

## 0. Evidence base

| Item | Path | SHA-256 |
| --- | --- | --- |
| Z80 flash 1.4 (32 x 4 KiB) | `C:/dev/SpectraNext/build/firmware/1.4-5217bab9/z80/flash.bin` | `28b8635603a9f6424e00cbf6ab04d594160915a8089f14b14a05c461300ad918` |
| page 00 (fixed at `$0000`) | `.../1.4-5217bab9/z80/page00.bin` (+ `page00.asm`) | `85fb28be5632e4dbbaafca21eb2db8f937fd1bc12d8bde16b790be7b1dc7f12c` |
| page 02 utility ROM (NMI menu) | `page02_spectranet_utility_rom.bin` | `4ec32386...b6a9ad` |
| page 03 TNFS (+ jump-table image) | `page03_tnfs_1_00.bin` | `054082cc...9c25` |
| page 04 VFS BASIC ext. | `page04_vfs_basic_extensions.bin` | `825ea26f...1dcf` |
| page 05 esxDOS shim | `page05_esxdos_shim_0_01.bin` | `d919b31c...5a92` |
| page 09 snapshot manager | `page09_snapshot_manager_1_0.bin` | `80945444...6c8d` |
| page 0A Spectranext module | `page0a_spectranext_module.bin` | `38f0de06...616b` |
| page 0D native esxDOS FS | `page0d_native_esxdos_filesystem.bin` | `3df476e9...399c` |
| page 0F matchmaking | `page0f_connection_matchmaking.bin` | `d4e78b1d...618b` |
| FuseX 0.8 source (commit `8af56cc3`, = `build_fusex.py` COMMIT) | `C:/dev/OuijaZX/build/respaldo-worktrees/confirm-origin-updated-35412e/build/fusex-src/1.10.0-fusex-0.8/` | git HEAD `8af56cc309c3376e2acaa9bbbe4a08a89e165ae9` |

Flash offset of an address: page 00 → offset = address; module page p (org `$2000`) →
`p*$1000 + (addr-$2000)`.

`spectranet.rom` for 1.4: **no file on disk has SHA `28b86356...`**. `C:/dev/OuijaZX/tools/build_fusex.py:27,68`
pins `spectranet.rom` = `1.4-5217bab9/z80/flash.bin` (that hash) and writes it into
`build/fusex/1.10.0-fusex-0.8-sni/roms/`, which does not exist on this machine. The ROM present in
`C:/dev/OuijaZX/build/fusex/1.10.0-fusex-0.8/roms/spectranet.rom` is `bfb75a9b...` (stock 0.8, not 1.4).
`SpectraNext/build/fusex-review/candidate-z80/roms/spectranet.rom` = 1.6 flash (`e74194e3...`),
`.../portable/roms/` = 1.5 flash (`2f36aa34...`). All analysis below is on 1.4 `flash.bin`;
1.5/1.6 checked where stated (page 00 code shifted by -6 bytes, bodies identical).

Jump table: built at boot by `$0147`: `ld a,$03 / call $0F3E (SETPAGEA)` then
`ldir $1F00→$3E00, $F8` and `$1FF8→$3FF8, 8` (page00 `$01AB–$01C4`). Source = flash page 3
offset `$0F00` (flash `0x3F00`: `c3 c7 05 ...`; `0x3FF8`: `f7 c9 c3 8c 0f c3 97 0f`). **PROVEN-FW.**
Relevant entries: `RESERVEPAGE $3E9F → jp $0D31`, `FREEPAGE $3EA2 → jp $0D48`,
`SETPAGEB $3E36 → jp $0F49`, `PUSHPAGEB $3E87 → jp $0F70`, `POPPAGEB $3E8A → jp $0F7F`,
`$3FF9` = `c9` (RET), `$007C` = `c9` (RET, preceded by `ei` at `$007B`).

## 1. SRAM page inventory

### 1.1 Allocator — PROVEN-FW (page00 `$0D31`, same body at `$0D2B` in 1.5/1.6)

```
0D31 06 17     ld b,$17        7    ; 23 slots
0D33 21 D4 3F  ld hl,$3FD4    10    ; table in fixed SRAM page $C0
0D36 08        ex af,af'       4    ; owner tag -> A'   (clobbers caller's AF')
0D37 7E        ld a,(hl)       7
0D38 A7        and a           4
0D39 28 05     jr z,$0D40    12/7   ; zero byte = free
0D3B 2C        inc l           4
0D3C 10 F9     djnz $0D37    13/8
0D3E 37        scf             4    ; none left: carry
0D3F C9        ret            10
0D40 08        ex af,af'       4
0D41 77        ld (hl),a       7    ; store tag (tag 0 = never reserved)
0D42 7D        ld a,l          4
0D43 D6 D4     sub $D4         7
0D45 C6 C1     add a,$C1       7    ; page = $C1 + index, carry clear
0D47 C9        ret            10
FREEPAGE:
0D48 21 D4 3F  ld hl,$3FD4 / 0D4B sub $C1 / add a,l / ld l,a / ld (hl),0 / ret   ; no range check
```

- Table: `$3FD4–$3FEA` (23 bytes, one per page). Hand-out range **`$C1–$D7`**, first free from
  the bottom. Free = byte `0`. Clobbers A, F, B, HL, **AF'**. **PROVEN-FW.**
- `FREEPAGE` with A outside `$C1–$D7` writes a zero somewhere in `$3F00–$3FFF` (sysvars). **PROVEN-FW.**
- Table cleared on every cart reset: `$0147: ld hl,$3000 / ld de,$3001 / ld bc,$0FFF / ld (hl),l / ldir`
  zeroes all of page `$C0` (`$3000–$3FFF`). Reached from `$0000: di / jp $00EE → call $0147`. **PROVEN-FW.**
  An alternate entry `$0004 → $0117` skips re-init when a magic word at `$3C18/$3C1A`
  (`$53A7/$D91C`) is intact; who jumps there is **UNVERIFIED**.

### 1.2 Pages outside the allocator (fixed uses) — PROVEN-FW unless noted

| Page | Use | Evidence |
| --- | --- | --- |
| `$C0` | fixed at `$3000`: sysvars, jump table, stacks (`$38F6`, `$38FE`) | `$0147`; FuseX `spectranet.c:488,504,640` |
| `$D8` | not handed out; use **UNVERIFIED** (`$D8` stored as data at page05 `$218A`) | |
| `$D9` | esxDOS shim workspace: `ld a,$D9 / call PUSHPAGEA` | page05 `$20BB` |
| `$DA–$DB` | NMI-menu screen save (`$4000–$4FFF`→`$DA`, `$5000–$5AFF`→`$DB`), also snapshot manager | page02 `$2238–$2262` save, `$2263–$2283` restore; page09 `$24E5,$24F8` |
| `$DC–$DF` | configuration flash rewrite | page02 `$26EE…`, page08 `$25AF–$25EE` |

**Contradictions with docs:** `SpectraNext/docs/memory.md:137-139` and the vendor page
(docs.spectranext.net/development/memory, fetched 2026-12-07: "0xC1-0xC2: Frame buffer copy
during NMI events", "0xC3 available developer RAM") do not match 1.4 code: the NMI save uses
`$DA/$DB`, and `$C1–$C3` are handed out by `RESERVEPAGE` at boot (below).

### 1.3 Boot-time reservations — PROVEN-FW (static); count LIKELY

Module init loop `$01E6`: for flash page b = 2…$1E: `SETPAGEB b`; if `($2000)=$AA` record ID at
`$3FB4+`, then call init vector `($2002)` unless high byte `$FF`. Init vectors (1.4, same in 1.6):

| Page | Module | Init | Reserves? |
| --- | --- | --- | --- |
| 03 | TNFS | `$2053`: `call $27E8 / ld a,($3F07) / call RESERVEPAGE` (`$2059`), keeps it (stored at `$3900+8*3`) | **yes, 1** |
| 04 | VFS BASIC ext. | `$26F2` (port writes, ADDBASICEXT) | no |
| 06 | Streams | `$2013` (ADDBASICEXT only); `RESERVEPAGE` at `$221B` is reached only via `call c,$221B` from stream-open paths (`$228B,$23C4,$241E,$27A6,$284C`) | lazy |
| 08 | Configuration | `$27F7` | no |
| 09 | Snapshot manager | `$25ED: call $2600` → `RESERVEPAGE` (`$2603`), keeps it | **yes, 1** |
| 0A | Spectranext module | `$202A … call $2070`: reserve (tag `$D7`) then `FREEPAGE` (`$2076/$2088`) | net 0 |
| 0B | XFS | `$204F` = `ret` | no |
| 0C | Launcher | none; temp reserve/free at `$2F49/$2FA4` when used | net 0 |
| 0D | Native esxDOS FS | `$204F: ld a,($3F07) / call RESERVEPAGE` (`$2052`), keeps it | **yes, 1** |
| 0E | Settings | `$2013` = `ret` | no |
| 02, 05, 07, 0F | — | `$FFFF` | no |

These six call sites are the only `RESERVEPAGE` callers in all 1.4 Z80 pages and the controller
page (grep of every `*.asm`; also no other code addresses `$3FD4–$3FEA`). Loop order gives TNFS→`$C1`,
snapshot→`$C2`, esxDOS FS→`$C3`.

**Result:** 23 allocatable pages; after a cold cart boot on 1.4, **20 free for an application:
`$C4–$D7`** (LIKELY: static path; assumes each init runs and nothing outside the Z80, e.g. the
RP2350, writes the table). Fewer if the user opened BASIC streams (lazy reserve) before loading.
OuijaZX implication: `REGIONS = 24` (8 required + 16 optional, `src/memory.asm:19`) cannot all be
satisfied; at most 12 optional history pages. OuijaZX never calls `FREEPAGE`, so a re-run without
a cart reset finds its own `$4F`-tagged pages still taken.

### 1.4 SRAM initial contents

- FuseX: `$C0–$DF` = 32 pages, `SPECTRANET_RAM_LENGTH 0x20000` at `SPECTRANET_RAM_BASE 0xc0`
  (`spectranet.c:73-74`; the comment at `:623` saying `0xff` is wrong). Allocated once with
  `memory_pool_allocate_persistent` → `libspectrum_new0` → calloc (`memory_pages.c:281`,
  `libspectrum/memory.c:68`): **zeroed at first activation, never cleared on reset**; included in
  snapshots. **PROVEN-FX.**
- Real cartridge: SRAM is emulated by the RP2350; power-on contents of `$C1–$DF` **UNVERIFIED**
  (console has `erase-mem <page>`; no boot clear found in Z80 code). Only page `$C0` is cleared by Z80 code.

## 2. Paging cost (nominal Z80 T-states, uncontended)

The cart maps `$0000–$3FFF` uncontended (FuseX `page->contended = 0`); port `$013B` is neither
ULA (A0=1) nor high-byte contended. Stack accesses are uncontended only if SP ≥ `$8000`.
Real-cart wait states: **UNVERIFIED**.

Mechanism — FuseX: page-in on M1 **begin** at `$0008` or `$3FF8–$3FFF` (`spectranet.c:361`), so
the opcode at `$3FF9` is fetched from the cart (`C9`); page-out on M1 **end** at `$007C`
(`:375`), so `C9` is also fetched from the cart. **PROVEN-FX.** Real CPLD timing **UNVERIFIED**;
note the host ROM byte at `$007C`: 48K/128-1/+3-3 = `C9`, 128-0 = `C1`, +3-0 = `F6`
(FuseX `roms/*.rom`), so keep the 48 BASIC ROM selected.

| Call | Instructions (T) | Total incl. CALL |
| --- | --- | --- |
| `call PAGEIN` | call 17, `ret` at `$3FF9` 10 | **27** |
| `call PAGEOUT` | call 17, `ret` at `$007C` 10 | **27** |
| `SETPAGEB $3E36` | call 17, jp 10; `$0F49`: push bc 11, ld bc,$013B 10, ld ($3F07),a 13, out (c),a 12, pop bc 10, ret 10 (=66) | **93** |
| `PUSHPAGEB $3E87` | call 17, jp 10; `$0F70`: ld ($3F88),hl 16, ld hl,($3F07) 16, ex (sp),hl 19, push hl 11, call $0F49 17 + 66, ld hl,($3F88) 16, ret 10 | **198** |
| `POPPAGEB $3E8A` | call 17, jp 10; `$0F7F`: ld ($3F88),hl 16, pop hl 10, ex (sp),hl 19, ld a,l 4, call $0F49 17 + 66, ld hl,($3F88) 16, ret 10 | **185** |
| `FREEPAGE $3EA2` | call 17, jp 10, ld hl 10, sub 7, add a,l 4, ld l,a 4, ld (hl),0 10, ret 10 | **72** |

OuijaZX per-copy ROM-side overhead (`call PAGEIN; …; call PUSHPAGEB; …; call POPPAGEB; call PAGEOUT`):
**27 + 198 + 185 + 27 = 437 T** (≈125 µs at 3.5 MHz, 0.63 % of a 69 888 T frame). PROVEN-FW (arithmetic on
standard timings). Side effects: PUSHPAGEB preserves A, BC, HL, F; POPPAGEB returns A = restored page,
preserves BC, HL, F. Both use the scratch word `$3F88` (shared with PUSHPAGEA/POPPAGEA/HLCALL/IXCALL),
so they are not reentrant. Note `PUSHPAGEB` stores the 16-bit word at `$3F07` (live Page B is the
low byte) — the doc's `v_pgb = $3F06` is one lower than the code.

`RESERVEPAGE` (CALL+JP included): success at slot k (0-based) = **110 + 35k T**; first free slot
after boot (k=3, `$C4`) = 215 T; last slot (k=22, `$D7`) = **880 T (worst case)**; full table
(carry) = 48 + 22·35 + 30 + 14 = **862 T**. Plus PAGEIN/PAGEOUT = +54 T.

## 3. Interrupt constraints

- `$0038` in cart page 00: `push hl / ld hl,($3FF1) / inc hl / ld ($3FF1),hl / pop hl / ei / reti`
  (1.4 `$0038–$0042`; identical in 1.6). **PROVEN-FW.** An IM1 interrupt while the cart is in
  runs this 16-bit tick instead of the Spectrum ISR: no `FRAMES` update, no keyboard scan, no crash.
  The firmware itself runs `ei / halt` while paged in (TNFS init `$2827`). So "must DI" is a
  convention of `docs/memory.md:52`, not a crash rule under IM1 with this firmware. Real reasons to keep DI:
  (a) an IM2 ISR in RAM would run with `$0000–$3FFF` = cart and Page B remapped, and any cart call
  or `PAGEOUT` inside it unpages under the foreground; (b) `$3F88` scratch is not reentrant;
  (c) FuseX with an active downstream automap device (DivMMC) hands `$0038` to the downstream ROM
  and aborts unless the ISR ends `EI; RET` (`spectranet.c:348-356`, `:380-395`): the 48K ROM ISR
  would then run with the application's IY. Hardware behaviour of (c) **UNVERIFIED**.
- Nothing in pages 00/01 (socket/paging library) reads `$3FF1`, executes `HALT` or `EI` (only `$0041`,
  `$007B`, `$00EB`, `$0C33` EXIT_SUCCESS; `$0B78` is data after `RST $10`). The routines OuijaZX calls
  contain no `EI`. Networking runs on the RP2350/ESP32 (W5100 emulation); the Z80 interrupt is not part
  of it. **PROVEN-FW** for the Z80 side; module UIs (TNFS, config, matchmaking, …) do use `HALT`.
- **NMI (Magic button) is a real hazard inside the window. PROVEN-FW:** `$0066` saves SP to `$38FE`,
  switches to `$38F6`; non-trap path `$00BB: ld a,($3FF6) / call SETPAGEB` (`$3FF6` = 2 from init
  `$019E`) with no save of the old Page B; the menu (page02 `$2194`) sets Page A to `$DA/$DB` and does
  not restore it; exit `$00DC: ld sp,($38FE) / push hl / ld hl,$007C / ex (sp),hl / … / retn` always
  returns through `$007C`, i.e. **cart paged out**, Page A=`$DB`, Page B=`$02`, regardless of the
  state at NMI time. Inside OuijaZX's window this means: the LDIR continues against the 48K ROM at
  `$2000` (silent corruption / lost writes) and `call POPPAGEB` executes font bytes at `$3E8A` (crash).
  DI does not mask NMI. FuseX suppresses NMI only between NMI and RETN (`nmi_flipflop`,
  `spectranet.c:311`, `z80.c:278`). Hardware suppression **UNVERIFIED**. The programmable trap, in
  FuseX, fires only if the cart is out or PC ≥ `$4000` (`spectranet.c:364-367`).

## 4. 128K host

(a) **Boot write, PROVEN-FW (1.4, 1.5, 1.6 byte-identical, flash page 4 offset `$06F2`:
`01fd1f3e04ed79067f3e10ed79`):** VFS module init `$26F2`, called from the `$01E6` boot loop:
```
26F2 ld bc,$1FFD / ld a,$04 / out (c),a   ; +2A/+3: bit2=1 (ROM high), normal paging
26F9 ld b,$7F    / ld a,$10 / out (c),a   ; $7FFD = %0001_0000
```
`$7FFD=$10`: bank 0 at `$C000`, normal screen (bank 5), ROM 1 = **48 BASIC**, **bit 5 = 0: paging
NOT locked**. Then `$0102: SETPAGEB 3 / call $2912` arms a trap at 48K-ROM address `$1296`
(`SETTRAP` data `$2918`: flag `$FF`, handler `$28D4`, return `$1299`, trap `$1296`) and `$010D–$0114`
jumps to host `$0000` through `PAGEOUT`. That is the "USR 0" state, not the 128 BASIC `SPECTRUM`
(locked) state. No other boot-time `$7FFD`/`$1FFD` write exists in 1.4 or 1.6 Z80 code (all `ld bc,$xxFD`, `ld b,$7F`, `ld b,$1F` hits classified; the others are loop counters or `$7FFE` keyboard reads).
Other writers: NMI menu (page02 `$21C8` force screen bit 3=0, `$222D` restore), `F_detectpages`
(page02 `$23C8–$24AD`), matchmaking module (page0F `$202D`, `$2865`, `$2885–$2965`, same logic),
snapshot loader (page09). Every one restores a saved value.

(b) **Banking after load.** Static evidence it works:
- The detection routine records ROM bit (from `$0008` signature: `$2A`→`$10`, `$FB`→`$00`, `$C3`, `$50`),
  bank (writes a 22-byte signature at `$C000`, cycles banks 0–7) and screen bit (CTRLREG bit 4 =
  snooped `$7FFD` bit 3, FuseX `spectranet.c:814-820`) into `$3FEE`, and writes it back. It cannot
  restore bit 5 or `$1FFD`; it temporarily overwrites `$8000–$81FF` (saved to `$3002`, restored) and
  22 bytes at `$C000` of the current bank (restored). **PROVEN-FW.** So `memory.md:157-161`
  ("only detects") is wrong for 1.4.
- Pages 00/01 and the controller page contain no absolute reference to `$C000–$FFFF` (grep);
  caller buffers are used through the current mapping. **LIKELY** (computed addresses not excluded).
- Vendor-shipped `/sys/SPXBR128.TAP` (1.4 romfs, SHA `80643a54...`) loader:
  `30 OUT 32765,16 / 40 LOAD "" CODE 49152 / 45 OUT 32765,20 / 46 LOAD … / 47 OUT 32765,22 / 48 LOAD …`,
  bank switch routine `$BB0F–$BB22` (`(shadow AND $F8) OR bank → $7FFD`, shadow at `$BB5C`, base `$10`),
  and its FS module (`$6400`) calls `PAGEIN`, `MOUNT`, `OPENDIR`, `READ`, `STAT`… **LIKELY** that
  `$7FFD` banking plus the jump table is a supported combination.
Conflicts to respect: keep `$7FFD` bit 4 = 1 (and `$1FFD` bit 2 = 1 on +2A/+3) — `CALLBAS`
(`RST $10`→`$0217`), the `RST $08` page-in trap, the boot trap at `$1296`, and real-HW `$007C`
page-out (ROM 0 has `POP BC` there) all assume the 48 BASIC ROM; do not set bit 5 if the NMI menu or
matchmaking must later restore a different bank; buffers passed to cart calls must be in the bank
mapped at call time; `$8000–$81FF` is borrowed only during NMI/matchmaking detection.
Hardware: **UNVERIFIED** (no test run).

(c) `identity.md:25` / `README.md:25` "48K mode": introduced in commit `546d90e` (2026-08-17)
with no cited source; the two vendor pages fetched do not state it. The firmware evidence means
"48 BASIC ROM selected, paging unlocked" (`$7FFD=$10`, `$1FFD=$04`), not "paging locked".

(d) FuseX 0.8: Spectranet is `PERIPH_PRESENT_OPTIONAL` in `base_peripherals()`
(`machines_periph.c:190`), used by 48K, 128K, +2 (`machines_periph_128`), +2A/+3/+3e
(`machines_periph_plus3`), Pentagon/Scorpion and Timex. `spec128_memoryport_write` is stock
(`machines/spec128.c:126-132`: ignore if locked, lock = bit 5); `spectranet.c` never writes or
filters `$7FFD`; its ROMCS overlay replaces `$0000–$3FFF` whatever ROM is selected. **PROVEN-FX.**

(e) Not run (static only). Minimal settling test (128K or +2 with Spectranext, loaded after cart boot;
results stored in bank 2 so they survive):
```
    di
    ld   bc,$7FFD
    ld   a,$10 : out (c),a      ; bank 0
    ld   a,$5A : ld ($C000),a
    ld   a,$13 : out (c),a      ; bank 3, ROM1, unlocked
    ld   a,$A5 : ld ($C000),a
    call $3FF9                  ; PAGEIN
    ld   a,$C4 : call $3E87     ; PUSHPAGEB (any reserved page)
    ld   hl,$C000 : ld de,$2000 : ld bc,1 : ldir      ; bank 3 -> SRAM
    ld   hl,$2000 : ld de,$C001 : ld bc,1 : ldir      ; SRAM -> bank 3
    call $3E8A : call $007C     ; POPPAGEB, PAGEOUT
    ld   a,($C001) : ld ($8000),a   ; expect $A5
    ld   a,$10 : out (c),a
    ld   a,($C000) : ld ($8001),a   ; expect $5A
```
Then repeat with a socket call (`POLLALL` via `HLCALL`) while bank 3 is mapped, and press Magic
with bank 3 + shadow screen selected to check the restore. For section 1, count pages: `PAGEIN`, loop
`ld a,$4F / call $3E9F` until carry, `FREEPAGE` each, `PAGEOUT` (expect 20 on 1.4 after cold boot).
For NMI-in-window, the RP2350 console command `nmi` can inject the NMI during a tight copy loop.
