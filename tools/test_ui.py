"""Exercise the linked Z80 UI, not a host redraw. Requires installed z80 and Pillow."""
import json
import re
import struct
from pathlib import Path

from PIL import Image
import cold
import cart_sram  # noqa: F401  (Memoria's cartridge calls, emulated for every machine below)
import z80

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols

BUILD = ROOT / "build"
STACK_FLOOR = STACK_TOP - STACK_BYTES
TABLE = symbols(BUILD / "OuijaZX.map")
PANEL_SERVICE = json.loads((BUILD / "build.json").read_text())["service"].upper()[:28]
# The staged assets, overlays and cold page carried by the shipped TAP (tools/cold.py).
_TAP = cold._blocks((BUILD / "OuijaZX.tap").read_bytes())
assert len(_TAP) == 10
STAGE = _TAP[7][1:-1]
_stage_lengths = struct.unpack_from("<4H", STAGE, 0)
_stage_pos = 8
ASSETS = STAGE[_stage_pos:_stage_pos + _stage_lengths[0]]
_stage_pos += _stage_lengths[0]
OVERLAYS = []
for _ovl_len in _stage_lengths[1:]:
    OVERLAYS.append(STAGE[_stage_pos:_stage_pos + _ovl_len])
    _stage_pos += _ovl_len
assert _stage_pos == len(STAGE), "TAP stage payload length mismatch"
COLD = _TAP[9][1:-1]
assert COLD == cold.messages_block(), "TAP cold block differs from tools/cold.py"
assert ASSETS == cold.assets_block(BUILD), "TAP assets block differs from tools/cold.py"
assert _TAP[6][:2] == b"\0\3" and _TAP[6][14:16] == TABLE["__BSS_head"].to_bytes(2, "little")
assert _TAP[8][:2] == b"\0\3" and _TAP[8][14:16] == cold.COLD_LOAD.to_bytes(2, "little")
assert len(COLD) <= 4096 and len(ASSETS) <= 4096
assert all(len(ovl) <= 3840 for ovl in OVERLAYS)
assert _TAP[5][1:-1] == (BUILD / "OuijaZX_CODE.bin").read_bytes()
# Layer state is private: these are the addresses of its fields in the linked image.
CHAT, PEER = 6, 19  # resident ConversationState, ContactProfile sizes
RECORD, DRAFT = 21, 121  # SRAM records: serial + name per contact, draft per chat (memory_map.h)
# Memoria regions: the page's index in memory_pages and the region's offset in it (memory_map.h)
DIRECTORY, LISTS, COLD_PAGE, ASSETS_PAGE, DRAFTS, OVERLAY_PAGES = (0, 0), (0, 2688), (1, 0), (2, 0), (2, 1016), 3
PAGES, STAGED = 6, 4  # the shared pages and how many of them the loader fills; one history page per chat follows
CONTACTS, CHATS, ROWS = 128, 12, 128  # directory slots, chats, history rows per chat
LINE = 43  # HISTORY_LINE_BYTES: a history row as a string
NEEDED = PAGES - STAGED + CHATS  # pages memory_boot reserves
CHAT_ROWS = 12
LIST = 4 + 32 * 8 + 1  # SAVED_LIST_BYTES: magic, 32 binary serials, XOR
UNREAD, DRAFT_LEN, CURSOR, COUNT, HEAD, SCROLL = range(6)  # ConversationState fields
for _offset, _field in enumerate(("connected", "selected", "view", "saved_list", "saved_index",
                                  "clock_valid", "clock_hour", "clock_minute", "clock_second",
                                  "lobby_phase", "roster_focus")):
    TABLE["_" + _field] = TABLE["_app_facts"] + _offset


def facts(machine, slot):
    """Contactos' resident byte: known 1, online 2, state <<2, favourite 16, trust <<5."""
    return machine.memory[TABLE["_facts"] + slot]


def trust(machine, slot):
    return facts(machine, slot) >> 5 & 3


def page(machine, number):
    return machine.page(machine.memory[TABLE["_memory_pages"] + number])


def region(machine, where):
    return page(machine, where[0])[where[1]:]


def sram_write(machine, where, offset, data):
    page = machine.memory[TABLE["_memory_pages"] + where[0]]
    offset += where[1]
    assert page != machine.page_b, "a test writes SRAM only while Memoria has it unmapped"
    old = machine.sram[page]
    machine.sram[page] = old[:offset] + bytes(data) + old[offset + len(data):]


def chat_index(machine, slot):
    """The chat a directory slot owns (owner = slot + 1), or None."""
    owners = bytes(machine.memory[TABLE["_owners"]:TABLE["_owners"] + CHATS])
    return owners.index(slot + 1) if slot + 1 in owners else None


def chat_at(machine, slot, offset):
    """A resident ConversationState field; offset is one of UNREAD..SCROLL."""
    index = chat_index(machine, slot)
    assert index is not None, ("no chat", slot)
    return TABLE["_conversation_states"] + CHAT * index + offset


FONT = (ROOT / "assets/font64.bin").read_bytes()


def screen_address(x, y):
    return 0x4000 + ((y & 0xC0) << 5) + ((y & 7) << 8) + ((y & 0x38) << 2) + x // 8


def call(machine, name, arg=0, *, iff=0, stack_args=b""):
    machine.set_memory_block(0x1000, b"\xcd" + TABLE[name].to_bytes(2, "little"))
    machine.pc, machine.sp = 0x1000, (STACK_TOP - len(stack_args)) & 0xFFFF
    if stack_args:
        machine.set_memory_block(machine.sp, stack_args)
    machine.ix, machine.iy = 0x1234, 0x5678
    machine.hl = arg
    machine.iff1 = machine.iff2 = iff
    machine.ticks_to_stop = 5_000_000
    while True:
        events = machine.run()
        assert not events & machine._TICKS_LIMIT_HIT, (name, hex(machine.pc))
        if events & machine._BREAKPOINT_HIT:
            if machine.pc in getattr(machine, "sdk_stubs", {}):
                action, drop = machine.sdk_stubs[machine.pc]
                target = int.from_bytes(machine.memory[machine.sp:machine.sp + 2], "little")
                action()
                machine.sp += drop
                machine.pc = target
                continue
            elif machine.pc == TABLE["_history_read"]:
                machine.history_reads += 1
                machine.set_memory_block(0x2300, machine.history_rows.get(machine.hl, bytes(LINE)))
                machine.hl = 0x2300
            elif machine.pc == TABLE["_history_write"]:
                args = bytes(machine.memory[machine.sp + 2:machine.sp + 6])
                index, pointer = struct.unpack("<HH", args)
                text = bytes(machine.memory[pointer:pointer + LINE]).split(b"\0", 1)[0]
                assert index < CHATS * ROWS and len(text) < LINE
                machine.history_writes += 1
                if machine.history_writes == machine.history_fail_at:
                    machine.hl = 0
                else:
                    machine.history_rows[index] = text.ljust(LINE, b"\0")
                    machine.hl = 1
            else:
                assert machine.pc == 0x1003
                break
            target = int.from_bytes(machine.memory[machine.sp:machine.sp + 2], "little")
            machine.sp += 6 if machine.pc == TABLE["_history_write"] else 2
            machine.pc = target
    assert (machine.sp, machine.ix, machine.iy, machine.iff1, machine.iff2) == (STACK_TOP & 0xFFFF, 0x1234, 0x5678, iff, iff), name


def text_reference(text, x, y, scale=1):
    pixels = {}
    for i, char in enumerate(text):
        packed = FONT[(ord(char) - 32) * 3:(ord(char) - 32) * 3 + 3]
        rows = [0, *(n for byte in packed for n in (byte >> 4, byte & 15)), 0]
        for row, bits in enumerate(rows):
            for repeat in range(scale):
                for bit in range(4):
                    pixels[x + i * 4 + bit, y + row * scale + repeat] = (bits >> (3 - bit)) & 1
    return pixels


def expect_pixels(machine, pixels):
    for (x, y), expected in pixels.items():
        actual = (machine.memory[screen_address(x, y)] >> (7 - x % 8)) & 1
        assert actual == expected, (x, y, actual, expected)


def snapshot(machine, name):
    screen = bytes(machine.memory[0x4000:0x5B00])
    (BUILD / (name + ".scr")).write_bytes(screen)
    pixels = []
    for y in range(192):
        for x in range(256):
            attr = screen[6144 + (y // 8) * 32 + x // 8]
            bit = (machine.memory[screen_address(x, y)] >> (7 - x % 8)) & 1
            colour = attr & 7 if bit else (attr >> 3) & 7
            level = 255 if attr & 64 else 192
            pixels.append(tuple(level if colour & c else 0 for c in (2, 4, 1)))
    image = Image.new("RGB", (256, 192))
    image.putdata(pixels)
    image.resize((1024, 768), Image.Resampling.NEAREST).save(BUILD / (name + ".png"))


def load_client(machine):
    """CODE.bin as the TAP loads it, plus the zeroed BSS its skipped CRT would leave."""
    machine.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
    machine.set_memory_block(TABLE["__BSS_head"], bytes(TABLE["__BSS_UNINITIALIZED_head"] - TABLE["__BSS_head"]))


def stage_client(machine, zero_bss=True):
    """Stage assets and overlays from OuijaStg at __BSS_head via BASIC's _memory_stage, then leave COLD above BSS."""
    bss_start, bss_end = TABLE["__BSS_head"], TABLE["__BSS_UNINITIALIZED_head"]
    machine.set_memory_block(bss_start, STAGE)
    save = bytes(machine.memory[TABLE["_net_cartridge"]:TABLE["_net_cartridge"] + 3])
    machine.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
    call(machine, "_memory_stage")
    machine.set_memory_block(TABLE["_net_cartridge"], save)
    if zero_bss:
        machine.set_memory_block(bss_start, bytes(bss_end - bss_start))
    machine.set_memory_block(cold.COLD_LOAD, COLD)


def boot():
    """Real CRT/main: loaded errors preserve the loader block and retry only on ENTER."""
    def start(present, available):
        m = z80.Z80Machine()
        m.set_memory_block(0x4000, b"\xA5" * (65536 - 0x4000))
        m.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
        m.set_memory_block(0x4000, bytes(6912))
        if present:
            m.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
            # BASIC stages four pages, loads COLD, then hands off to the CRT.
            m.set_breakpoint(0x1003)
            stage_client(m, zero_bss=False)
            m.clear_breakpoint(0x1003)
        else:
            m.set_memory_block(cold.COLD_LOAD, COLD)
        m.leave(available)
        m.set_input_callback(lambda port: 0xFF)
        m.pc, m.sp = TABLE["__crt_org_code"], STACK_TOP & 0xFFFF
        m.iff1 = m.iff2 = 0
        for symbol in ("_main", "_frame_wait", "_app_init", "_app_connect", "_app_pump"):
            m.set_breakpoint(TABLE[symbol])
        return m

    def until(m, symbol):
        m.ticks_to_stop = 5_000_000
        while True:
            events = m.run()
            assert not events & m._TICKS_LIMIT_HIT, ("boot timeout", hex(m.pc))
            if not events & m._BREAKPOINT_HIT:
                continue
            if m.pc == TABLE["_main"]:
                assert not any(m.memory[TABLE["__BSS_head"]:TABLE["__BSS_UNINITIALIZED_head"]]), "BSS not zeroed"
                m.clear_breakpoint(TABLE["_main"])
            else:
                assert m.pc == TABLE[symbol], ("unexpected boot call", hex(m.pc), symbol)
                return

    def finish_wait(m):
        # Return from the frame boundary without running a ROM ISR absent in this fixture.
        m.pc = int.from_bytes(m.memory[m.sp:m.sp + 2], "little")
        m.sp += 2

    for present, available in ((False, 0), *((True, n) for n in (0, 1, PAGES - STAGED, NEEDED - 1, NEEDED))):
        m = start(present, available)
        payload = bytes(m.memory[cold.COLD_LOAD:cold.COLD_LOAD + len(COLD)])
        staged = STAGED if present else 0
        assert len(m.sram) == m.sram_copies == staged
        if available < NEEDED:
            until(m, "_frame_wait")
            assert len(m.sram) == staged + available
            assert m.sram_copies == staged, "boot failure mapped SRAM"
            reason = "No free SRAM. Power off and reload" if present else "No Spectranext. Press ENTER to retry"
            expect_ikkle(m, reason, 0, 22)
            columns = (len(reason) + 1) // 2
            assert bytes(m.memory[0x5800 + 22 * 32:0x5800 + 22 * 32 + columns]) == b"\x47" * columns, "error text is invisible"
            for _ in range(3):
                assert bytes(m.memory[cold.COLD_LOAD:cold.COLD_LOAD + len(COLD)]) == payload, "error destroyed retry payload"
                held = len(m.sram)
                finish_wait(m); until(m, "_frame_wait")
                assert len(m.sram) == held and m.sram_copies == staged, "startup retried without ENTER"
            # Cartridge inserted / page availability restored, followed by one ENTER.
            m.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
            m.set_input_callback(lambda port: 0xFE if port & 0x40FF == 0x00FE else 0xFF)  # row 6, ENTER
            m.release()
            finish_wait(m)
            if not present:
                # Nothing staged the assets and overlays, and OuijaStg is gone: blank pages must
                # not pass for them, so this load can only be repeated.
                until(m, "_frame_wait")
                assert len(m.sram) == PAGES - STAGED and m.sram_copies == 0, "boot accepted unstaged overlay pages"
                expect_ikkle(m, "No free SRAM. Power off and reload", 0, 22)
                continue
        until(m, "_app_init")
        assert len(m.sram) == PAGES + CHATS and m.sram_copies == STAGED + 1, "boot did not copy cold data exactly once"
        assert bytes(m.memory[cold.COLD_LOAD:cold.COLD_LOAD + len(COLD)]) == payload, "drawing preceded cold copy"
        assert bytes(region(m, COLD_PAGE)[:len(COLD)]) == payload
        m.clear_breakpoint(TABLE["_app_init"])
        until(m, "_app_connect")
        assert bytes(region(m, COLD_PAGE)[:len(COLD)]) == payload, "UI damaged cold SRAM"
        assert any(m.memory[0x4000:0x4800]), "normal UI did not render"
        assert m.memory[TABLE["_connected"]] == 0
        assert cstring(bytes(m.memory[TABLE["_clock_cache"]:TABLE["_clock_cache"] + 8])) == b"--:--:--"

    # The staged pages hold what the loader put there, and BSS no longer holds OuijaStg.
    m = start(True, NEEDED)
    payload = bytes(m.memory[cold.COLD_LOAD:cold.COLD_LOAD + len(COLD)])
    until(m, "_app_init")
    assert bytes(m.memory[TABLE["__BSS_head"]:TABLE["__BSS_head"] + 8]) == bytes(8)
    assert len(m.sram) == PAGES + CHATS and m.sram_copies == STAGED + 1, "memory_boot did not keep pre-staged pages"
    assert bytes(region(m, ASSETS_PAGE))[:len(ASSETS)] == ASSETS
    for i, name in enumerate(("match", "saved", "panels")):
        raw = (BUILD / f"ovl_{name}.bin").read_bytes()
        assert bytes(page(m, OVERLAY_PAGES + i))[:len(raw)] == raw
        assert bytes(page(m, OVERLAY_PAGES + i))[3840:3842] == len(raw).to_bytes(2, "little"), "the page lacks its overlay's length"
    assert bytes(region(m, COLD_PAGE)[:len(COLD)]) == payload
    m.clear_breakpoint(TABLE["_app_init"])
    until(m, "_app_connect")
    assert bytes(region(m, COLD_PAGE)[:len(COLD)]) == payload and bytes(region(m, ASSETS_PAGE))[:len(ASSETS)] == ASSETS

    # The shared copy gate independently rejects every unreserved region.
    m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003)
    m.set_memory_block(0x2200, b"KEEP")
    for number in range(PAGES + CHATS):
        for operation in ("_memory_read", "_memory_write"):
            call(m, operation, stack_args=struct.pack("<BHHH", number, 0, 0x2200, 4))
            assert bytes(m.memory[0x2200:0x2204]) == b"KEEP" and m.sram_copies == 0


def ready(machine):
    machine.set_memory_block(0x2200, b"Ignacio\0")
    if not machine.memory[TABLE["_name"]]:  # stand in for the identification step before MATCH
        call(machine, "_net_set_alias", 0x2200)
    call(machine, "_app_ready", 0x2200)


def peer(machine, slot, name, state=0, favorite=0):
    serial = f"{slot + 10:016x}"
    machine.set_memory_block(0x2200, serial.encode("ascii") + b"\0")
    machine.set_memory_block(0x2220, name.encode("ascii") + b"\0")
    machine.set_memory_block(TABLE["_saved_is_favorite"], bytes((0x2E, favorite, 0xC9)))
    call(machine, "_app_peer", stack_args=struct.pack("<HHB", 0x2200, 0x2220, 1))
    assert machine.hl & 255 == slot
    peer_state(machine, slot, state)


def peer_state(machine, slot, state, online=1):
    call(machine, "_app_peer_state", stack_args=bytes((slot, state, online)))
    call(machine, "_app_flush")  # network news draws once per frame, in app_pump
    settle_lobby(machine)


def settle_lobby(machine):
    """The frames a lobby redraw spreads over: one name a frame, finished from ui_tick."""
    for _ in range(16):
        if not machine.memory[TABLE["_lobby_pending"]]:
            return
        call(machine, "_ui_tick")
    raise AssertionError("lobby redraw did not finish within 16 frames")


def link(machine, slot):
    """What a completed pairing does: the link takes a chat, then accepts."""
    call(machine, "_app_link_allowed", slot)
    assert machine.hl & 255 == 1, ("no free chat", slot)
    call(machine, "_app_linked", slot)


def receive(machine, slot, seq, text):
    """A message only arrives over a link, and a link holds a chat."""
    call(machine, "_app_link_allowed", slot)
    assert machine.hl & 255 == 1, ("no free chat", slot)
    encoded = text.encode("ascii")
    assert 1 <= len(encoded) <= 120
    machine.set_memory_block(0x2200, encoded + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", slot, seq, 0x2200))
    assert machine.hl & 255 == 1


def receipt(machine, slot, seq):
    call(machine, "_app_receipt", stack_args=struct.pack("<BH", slot, seq))


def clock(machine, hour, minute, second):
    call(machine, "_app_time", stack_args=bytes((hour, minute, second)))


def rolling(machine):
    return machine.memory[TABLE["taboption_roll"] + 1]


def key(machine, value, *, frame="_taboption_tick", raw=False):
    """One key, then the frames a label roll needs: the main loop ticks it once a frame."""
    mem = machine.memory
    if not raw and value in (10, 11) and not mem[TABLE["_ui_menu_visible"]] and not mem[TABLE["_saved_list"]]             and mem[TABLE["_view"]] < 128 and mem[TABLE["_selected"]] == mem[TABLE["_view"]]             and not mem[TABLE["_roster_focus"]]:
        call(machine, "_app_key", 3)  # up/down scroll the open chat's editor: the list needs BREAK first
    call(machine, "_app_key", ord(value) if isinstance(value, str) else value)
    for _ in range(8):
        if not rolling(machine):
            return
        call(machine, frame)
    raise AssertionError("taboption roll did not finish within eight frames")


def physical(machine, *pressed):
    """One keyboard scan and its app dispatch, using active-low ULA rows."""

    def port_value(port):
        value = 255
        if port & 255 == 254:
            for row, bit in pressed:
                if not (port >> 8) & (1 << row):
                    value &= ~(1 << bit)
        return value

    machine.set_input_callback(port_value)
    call(machine, "_read_key")
    value = machine.l
    if value:
        key(machine, value, raw=True)  # the real keys: up/down in the editor scroll
    return value


def rows(machine, first, last):
    """Independent Spectrum geometry, bitmap and attributes, inclusive row range."""
    return bytes(machine.memory[screen_address(x * 8, y)]
                 for y in range(first * 8, (last + 1) * 8) for x in range(32)) + bytes(
                     machine.memory[0x5800 + first * 32:0x5800 + (last + 1) * 32])


def contact(machine, slot, offset, size=1):
    """The 161-byte T-46 record, rebuilt from where each part lives now: Contactos' resident
    facts byte and SRAM record (serial, name), Conversaciones' resident state and SRAM (or
    cached) draft. Layout: id 2, name 13, online, state, favourite; unread, draft 121,
    draft_len, history count, head, scroll; serial text 17. Trust and cursor are left out."""
    f = facts(machine, slot)
    record = region(machine, DIRECTORY)[slot * RECORD:(slot + 1) * RECORD] if f & 1 else bytes(RECORD)
    peer_part = ((slot + 1) if f & 1 else 0).to_bytes(2, "little") + record[8:] + bytes(
        (f >> 1 & 1, f >> 2 & 3, f >> 4 & 1))
    index = chat_index(machine, slot)
    if index is None:
        state, text = bytes(CHAT), b""
    else:
        state = bytes(machine.memory[TABLE["_conversation_states"] + CHAT * index:][:CHAT])
        if machine.memory[TABLE["_draft_chat"]] == index:
            draft = cold._slot("LOW_RAM_DRAFT")  # the printer buffer: no map symbol
            text = bytes(machine.memory[draft:draft + state[DRAFT_LEN]])
        else:
            text = region(machine, DRAFTS)[index * DRAFT:index * DRAFT + state[DRAFT_LEN]]
    serial = record[:8].hex().encode() + b"\0" if f & 1 else bytes(17)
    full = (peer_part + state[UNREAD:UNREAD + 1] + text.ljust(DRAFT, b"\0") + state[DRAFT_LEN:DRAFT_LEN + 1]
            + state[COUNT:SCROLL + 1] + serial)
    assert len(full) == 161
    return full[offset:offset + size]


def cstring(data):
    return data.split(b"\0")[0]


def history(machine, slot):
    count, head = contact(machine, slot, 141, 2)
    base = (chat_index(machine, slot) or 0) * ROWS
    return [cstring(machine.history_rows.get(base + ((head + n) % ROWS), bytes(LINE)))
            for n in range(count)]


def envelope(machine, slot=1):
    return bytes(machine.memory[screen_address(64, (5 + slot) * 8 + scan)] for scan in range(8))


def status_clock_addresses():
    return cells(2, 2, 27, 31)


def expect_ikkle(machine, message, col=None, row=2, inverse=False, scan=2):
    message = message.upper()
    x = (64 - len(message)) * 4 if col is None else col * 4
    x += row == 2  # T-27: taboption text sits one pixel right of its cells
    font = TABLE["_ikkle_packed"]
    expected = {}
    for i, char in enumerate(message):
        code = ord(char)
        glyph = 68 if code == 127 else code - (64 if code >= 128 else 32)
        at = font + glyph * 2
        packed = machine.memory[at:at + 2]
        for y, bits in enumerate(n for byte in packed for n in (byte >> 4, byte & 15)):
            for bit in range(4):
                expected[x + i * 4 + bit, row * 8 + scan + y] = ((bits >> (3 - bit)) & 1) ^ inverse
    expect_pixels(machine, expected)


def menu_open(machine, tab):
    key(machine, 7)  # Spectrum EDIT: Caps Shift + 1.
    assert machine.memory[TABLE["_ui_menu_visible"]] == 1
    for _ in range(6):
        if machine.memory[TABLE["_ui_menu_focus"]] == tab:
            return
        key(machine, "8")
    raise AssertionError("taboption did not focus requested group")


def menu_choose(machine, tab, item):
    menu_open(machine, tab)
    if tab != 4:  # CONFIG is the only direct tab.
        key(machine, 13)  # Reveal the first action of the selected group.
    for _ in range(item):
        key(machine, "6")
    key(machine, 13)
    assert machine.memory[TABLE["_ui_menu_visible"]] == 0


def keyboard_tests(machine):
    """Drive the actual keyboard reader through independent active-low ULA ports."""
    assert TABLE["_in_inkey"] == TABLE["asm_in_inkey"]
    assert TABLE["_read_key"] - TABLE["ik_keytable"] == 120, "keyboard translation table must contain 120 bytes"
    assert TABLE["_repeat_timer"] == TABLE["_last_k"] + 1
    assert TABLE["_debounce_zero"] == TABLE["_last_k"] + 2
    assert TABLE["_last_d"] == TABLE["_last_k"] + 3 and TABLE["_under_k"] == TABLE["_last_k"] + 4
    assert TABLE["_under_c"] == TABLE["_last_k"] + 5

    def pressed(keys):
        matrix = [0xFF] * 8
        for row, bit in keys:
            matrix[row] &= ~(1 << bit)

        def port_value(port):
            value = 0xFF
            if port & 255 == 0xFE:
                for row in range(8):
                    if not (port >> 8) & (1 << row):
                        value &= matrix[row]
            return value

        machine.set_input_callback(port_value)

    cases = [
        ("no key", (), 0), ("Caps Shift only", ((0, 0),), 0),
        ("Symbol Shift only", ((7, 1),), 0),
        ("a", ((1, 0),), ord("a")), ("z", ((0, 1),), ord("z")),
        ("Enter", ((6, 0),), 13),
        ("CS+Space Break", ((0, 0), (7, 0)), 3),
        ("CS+1 Edit", ((0, 0), (3, 0)), 7),
        ("CS+2 Tab", ((0, 0), (3, 1)), 6),
        ("CS+3 ScrollUp", ((0, 0), (3, 2)), 128),
        ("CS+4 ScrollDown", ((0, 0), (3, 3)), 129),
        ("CS+0 Delete", ((0, 0), (4, 0)), 12),
        ("CS+9 Graph", ((0, 0), (4, 1)), 0),
        ("CS+6 Down", ((0, 0), (4, 4)), 10),
        ("CS+7 Up", ((0, 0), (4, 3)), 11),
        ("CS+8 Right", ((0, 0), (4, 2)), 9),
        ("CS+5 Left", ((0, 0), (3, 4)), 8),
        ("SS+p quote", ((7, 1), (5, 0)), ord('"')),
        ("CS+a uppercase", ((0, 0), (1, 0)), ord("A")),
        ("both shifts ignored", ((0, 0), (7, 1), (1, 0)), 0),
    ]
    for name, keys, expected in cases:
        pressed(keys)
        for iff in (0, 1):
            call(machine, "_in_inkey", iff=iff)
            assert machine.hl == expected, (name, machine.hl, expected)

    def read(*keys):
        pressed(keys)
        call(machine, "_read_key")
        return machine.hl & 255

    machine.set_memory_block(TABLE["_last_k"], bytes(6))
    assert read((0, 0), (4, 1)) == 0, "CS+9 Graph must return 0"
    assert read((0, 0), (1, 0)) == ord("A")
    assert read((1, 0)) == 0, "releasing Shift repeated the letter"
    assert read() == 0
    assert read((1, 0)) == ord("a")
    assert read((0, 0), (4, 0)) == 12
    for _ in range(40):
        assert read((4, 0)) == 0, "releasing Delete's Shift emitted a stray zero"
    read()
    for _ in range(8): read()
    assert read((4, 0)) == ord("0")

    shortcuts = [((0, 0), (3, bit)) for bit in range(5)] + [((0, 0), (4, bit)) for bit in (0, 2, 3, 4)]
    shortcuts += [((0, 0), (7, 0)), ((7, 1), (2, 0)), ((7, 1), (2, 1)), ((7, 1), (2, 2)), ((7, 1), (5, 2))]
    shortcuts += [((0, 0), (6, 0))]
    for modifier, base in shortcuts:
        machine.set_memory_block(TABLE["_last_k"], bytes(6))
        assert read(modifier, base)
        assert read((0, 0), (7, 1), base) == 0
        for _ in range(40): assert read(base) == 0, ("shortcut release typed", modifier, base)
        for _ in range(9): read()
        assert read(base), ("released base stayed blocked", base)
    # ENTER and CS+ENTER are one physical key: Caps Shift coming or going over a held ENTER types nothing.
    for first, rest in [(((0, 0), (6, 0)), [((6, 0),)]), (((6, 0),), [((0, 0), (6, 0)), ((6, 0),), ((0, 0), (6, 0))]),
                        (((0, 0), (6, 0)), [((0, 0), (7, 1), (6, 0)), ((7, 1), (6, 0)), ((6, 0),)])]:
        machine.set_memory_block(TABLE["_last_k"], bytes(6))
        assert read(*first) in (13, 134)
        for keys in rest:
            for _ in range(3): assert read(*keys) == 0, ("held ENTER typed again", first, keys)
    CS, SS, A, Q, P, TWO, FIVE, ZERO, ENTER = (0, 0), (7, 1), (1, 0), (2, 0), (5, 0), (3, 1), (3, 4), (4, 0), (6, 0)

    def reset():
        machine.set_memory_block(TABLE["_last_k"], bytes(6))

    # A modifier coming or going over a held key types no text and no ENTER, however long the key
    # was held: the repeat that was running must not fire the other code either.
    for held in (1, 30):
        for first, then in [((SS, P), (P,)), ((SS, TWO), (TWO,)), ((CS, A), (A,)), ((A,), (CS, A)), ((P,), (SS, P)),
                            ((CS, FIVE), (FIVE,)), ((CS, ZERO), (ZERO,)), ((SS, ENTER), (CS, ENTER)),
                            ((ENTER,), (CS, ENTER))]:
            reset()
            assert read(*first), first
            for _ in range(held): read(*first)
            for _ in range(40): assert read(*then) == 0, ("a modifier change typed", first, then, held)
        # A shortcut made over a held key still acts, and then owns the key like any other.
        for base, code in ((ZERO, 12), (FIVE, 8)):
            reset()
            assert read(base)
            for _ in range(held): read(base)
            assert read(CS, base) == code, ("Caps Shift over a held key lost its shortcut", base)
            for _ in range(40): assert read(base) == 0, ("shortcut release typed", base)
    # 0 inside the window that follows DELETE waits for it and then types once.
    reset()
    assert read(CS, ZERO) == 12 and read() == 0
    typed = [read(ZERO) for _ in range(12)]
    assert typed[0] == 0 and typed.count(ord("0")) == 1, typed
    # A key that stays down under another one was typed already: uncovering it types nothing.
    for held in (1, 30):
        reset()
        assert read(Q) == ord("q") and read(Q, A) == ord("a")
        for _ in range(held): read(Q, A)
        for _ in range(15): assert read(Q) == 0, ("the uncovered key typed again", held)
        assert ord("q") in [read(Q) for _ in range(10)], "the uncovered key lost its repeat"
        reset()
        assert read(CS, ENTER) == 134 and read(CS, ENTER, FIVE) == 8
        for _ in range(held): read(CS, ENTER, FIVE)
        for _ in range(40): assert read(CS, ENTER) == 0, ("the uncovered ENTER typed again", held)
    # An uncovered key takes back the code it had: an arrow whose Caps Shift went with the other
    # arrow stays silent, and a held DELETE goes on repeating without deleting once more.
    SIX, SEVEN = (4, 4), (4, 3)
    reset()
    assert read(CS, SIX) == 10 and read(CS, SIX, SEVEN) == 11
    for _ in range(40): assert read(SIX) == 0, "an uncovered arrow typed its digit"
    reset()
    assert read(CS, ZERO) == 12 and read(CS, ZERO, FIVE) == 8
    for _ in range(15): assert read(CS, ZERO) == 0, "the uncovered DELETE deleted again"
    assert 12 in [read(CS, ZERO) for _ in range(10)], "the uncovered DELETE lost its repeat"
    # That rule loses no keystroke: overlapped typing in both scan orders, and a covered key that
    # goes up and comes down again.
    for keys, expected in (([(Q,), (Q, A), (A,), ()], "qa"), ([(A,), (A, Q), (Q,), ()], "aq"),
                           ([(Q,), (Q, A), (A,), (A, Q), (Q,)], "qaq"),
                           ([(A,), (A, Q), (Q,), (Q, A), (A, Q), (Q,)], "aqa")):
        reset()
        typed = bytes(code for code in (read(*k) for k in keys) if code)
        assert typed == expected.encode(), (keys, typed)
    reset()
    assert read((0, 0), (3, 2)) == 128 and read((0, 0), (4, 3)) == 11, "Caps Shift+3 hid the Caps Shift+7 after it"
    for keys, expected in [(((6, 0),), 13), (((0, 0), (3, 0)), 7), (((0, 0), (3, 1)), 6),
                           (((0, 0), (7, 0)), 3), (((7, 1), (5, 2)), 130), (((7, 1), (2, 2)), 133)]:
        machine.set_memory_block(TABLE["_last_k"], bytes(6))
        assert read(*keys) == expected
        for _ in range(40): assert read(*keys) == 0, ("transition repeated", expected)
    for keys in [((0, 0), (4, 4)), ((0, 0), (3, 2)), ((7, 1), (2, 1))]:
        machine.set_memory_block(TABLE["_last_k"], bytes(6))
        first = read(*keys)
        assert first and first in [read(*keys) for _ in range(25)], "navigation lost repeat"

    machine.set_memory_block(TABLE["_last_k"], bytes(6))
    assert read((1, 0)) == ord("a")
    for _ in range(20):
        assert read((1, 0)) == 0
    assert read((1, 0)) == ord("a")
    for _ in range(3):
        assert read((1, 0)) == 0
    assert read((1, 0)) == ord("a")
    assert read((0, 0), (4, 0)) == 12
    for _ in range(12):
        assert read((0, 0), (4, 0)) == 0
    assert read((0, 0), (4, 0)) == 12
    assert read((0, 0), (4, 0)) == 0
    assert read((0, 0), (4, 0)) == 12
    machine.set_input_callback(lambda port: 0xFF)
    machine.set_memory_block(TABLE["_last_k"], bytes(6))
    return ["raw keyboard ULA ports: Break/Edit/Tab/Scroll/Delete/arrows/quote/letters", "raw keyboard preserves ABI with IFF enabled and disabled", "Shift-release suppression", "shortcut base suppressed until physical release, including both shifts", "transition keys never repeat; navigation, text and Delete still repeat",
            "a modifier over a held key types no text and no second ENTER; Caps Shift over a held 0 or 5 still acts",
            "a key uncovered by the release of another types nothing, and overlapped typing loses no key"]


def cells(first_row, last_row, first_col=0, last_col=32):
    return {screen_address(x * 8, y) for y in range(first_row * 8, (last_row + 1) * 8)
            for x in range(first_col, last_col)} | {
                0x5800 + row * 32 + x for row in range(first_row, last_row + 1) for x in range(first_col, last_col)}


def expect_separator(machine, hidden=False):
    # The white line at y=16: white paper, or white ink; ALTOX adds its black line at y=15.
    white_ink = machine.memory[0x5840] & 7 == 7
    assert all(machine.memory[0x4040 + cell] == (0xFF if white_ink else 0) for cell in range(32)), "banner line y=16"
    assert machine.memory[TABLE["_current_theme"]] != 4 or all(machine.memory[0x4720 + cell] == 0xFF for cell in range(32)), "banner line y=15"
    if hidden:
        for tab, name in enumerate(("STATUS", "USERS ", "THEME ", "CONFIG", "ABOUT ")):
            expect_ikkle(machine, name, tab * 8, 2)
        assert not any(machine.memory[screen_address(x, y)] for x in range(188, 256) for y in range(18, 22))


def scroll_test():
    # The ASM cache must match ui.c's chat_cache[CHAT_ROWS][CHAT_WIDTH + 3]: mark, text, kind.
    assert TABLE["_last_k"] - TABLE["_chat_cache"] == 12 * 43, "chat cache size"
    cache_at = TABLE["_chat_cache"]
    # rows = 0 scrolls one row towards older rows (down); 1..5 move the panel up that many
    # rows at once, as a message of several rows does (T-36).
    for rows_up in (0, 1, 3, 6):
        for iff in (0, 1):
            machine = z80.Z80Machine()
            load_client(machine)
            screen = bytes((i * 13 + i // 256) & 255 for i in range(0x1B00))
            machine.set_memory_block(0x4000, screen)
            cache = bytes((i * 7 + 1) & 255 for i in range(12 * 43))
            machine.set_memory_block(cache_at, cache)
            machine.set_breakpoint(0x1003)
            call(machine, "_scroll_main_zone", rows_up, iff=iff)
            assert machine.hl & 255 == (12 - rows_up if rows_up else 0), "first entering chat row"
            # Rows move up rows_up rows (towards older: one down); entering rows keep their pixels.
            step = rows_up or -1
            expected = bytearray(screen)
            for row in range(5, 17):
                if not 5 <= row + step <= 16:
                    continue
                for col in range(1, 22):
                    for scan in range(8):
                        at = screen_address(col * 8, row * 8 + scan) - 0x4000
                        expected[at] = screen[screen_address(col * 8, (row + step) * 8 + scan) - 0x4000]
                    expected[0x1800 + row * 32 + col] = screen[0x1800 + (row + step) * 32 + col]
            assert bytes(machine.memory[0x4000:0x5B00]) == expected, "scroll copied outside the chat or skipped a Spectrum third"
            rows = [cache[r * 43:(r + 1) * 43] for r in range(12)]
            moved = rows[step:] + rows[12 - step:] if rows_up else rows[:1] + rows[:-1]
            assert bytes(machine.memory[cache_at:cache_at + 12 * 43]) == b"".join(moved), "chat cache did not follow the panel"


def lobby_scroll_test():
    """Compare both directions to an independent copy of the full ULA screen."""
    m = stubbed_client()
    screen = bytes((i * 29 + i // 256) & 255 for i in range(6912))
    for step in (-1, 1):
        expected = bytearray(screen)
        for row in range(5, 17):
            if not 5 <= row + step <= 16:
                continue
            for scan in range(8):
                dst = screen_address(192, row * 8 + scan) - 0x4000
                src = screen_address(192, (row + step) * 8 + scan) - 0x4000
                expected[dst:dst + 7] = screen[src:src + 7]
            dst = 6144 + 32 * row + 24
            src = dst + 32 * step
            expected[dst:dst + 7] = screen[src:src + 7]
        for iff in (0, 1):
            m.set_memory_block(0x4000, screen)
            call(m, "_scroll_lobby_pixels", int(step > 0), iff=iff)
            assert bytes(m.memory[0x4000:0x5B00]) == expected, ("lobby scroll", step, iff)


def scroll_mark_test():
    """The scroll mark (user decisions 2026-12-07): while the user scrolls the chat, four black
    dots two scanlines apart on its right frame line (x = 181), at y0, y0 + 2, y0 + 4 and
    y0 + 6 with y0 = 33 + 102 * top // last as in the approved mockup; 45 frames after the last
    scroll the line is whole again. Bitmap only. The corners (y = 32 and 143), the contacts
    frame and any move that is not the user's chat scroll show none."""
    track = range(32, 144)  # the straight line and both corners

    def lines(m):
        """Both right frame lines with their corners, and the attributes of their cells."""
        return (bytes(m.memory[screen_address(22 * 8, y)] for y in track),
                bytes(m.memory[screen_address(31 * 8, y)] for y in track),
                bytes(m.memory[0x5800 + row * 32 + col] for row in range(4, 18) for col in (22, 31)))

    def dotted(whole, top, last):
        chat = bytearray(whole[0])
        y0 = 33 + 102 * top // last
        for y in (y0, y0 + 2, y0 + 4, y0 + 6):
            assert 33 <= y <= 142 and chat[y - track[0]] & 4, "the mark cuts the straight line only"
            chat[y - track[0]] &= ~4
        return (bytes(chat),) + whole[1:]

    def frames(m, count):
        for _ in range(count):
            call(m, "_ui_tick")

    m = stubbed_client(); call(m, "_app_init"); ready(m)
    for slot in range(20):
        peer(m, slot, f"PEER{slot:02d}")
    settle_lobby(m)
    whole = lines(m)
    assert all(b & 4 for b in whole[0][1:-1]) and all(b & 0x10 for b in whole[1][1:-1])

    # The contacts window scrolls to its end and back: no mark anywhere.
    tops = set()
    for code in [10] * 24 + [11] * 24:
        key(m, code); settle_lobby(m)
        tops.add(m.memory[TABLE["_lobby_top"]])
        assert lines(m) == whole, "the roster shows no mark"
    assert len(tops) > 2, "the roster must have scrolled"

    # Chat: 20 one-row messages, twelve visible. Incoming rows move the text without a mark.
    slot = m.memory[TABLE["_selected"]]
    key(m, 13); link(m, slot)
    assert m.memory[TABLE["_view"]] == slot and not m.memory[TABLE["_roster_focus"]]
    for seq in range(20):
        receive(m, slot, seq + 1, f"LINE {seq}")
        assert lines(m) == whole, "an incoming message shows no mark"
    settle_lobby(m)
    assert m.memory[chat_at(m, slot, COUNT)] == 20 and lines(m) == whole
    for scroll in range(1, 9):
        key(m, 128)
        assert m.memory[chat_at(m, slot, SCROLL)] == scroll
        assert lines(m) == dotted(whole, 8 - scroll, 8), ("chat mark", scroll)
    key(m, 128)
    assert m.memory[chat_at(m, slot, SCROLL)] == 8, "top of the history"
    frames(m, 44)
    assert lines(m) == dotted(whole, 0, 8), "the mark stays 45 frames after the last scroll"
    frames(m, 1)
    assert lines(m) == whole
    for scroll in range(7, -1, -1):
        key(m, 129)
        assert lines(m) == dotted(whole, 8 - scroll, 8), ("chat mark down", scroll)
    frames(m, 45)
    assert lines(m) == whole
    receive(m, slot, 21, "LINE 20")
    assert m.memory[chat_at(m, slot, COUNT)] == 21 and lines(m) == whole, "new row at the newest end"
    # A full redraw repaints the frame; the pending expiry then leaves the line whole.
    key(m, 128)
    assert lines(m) == dotted(whole, 8, 9)
    call(m, "_ui_render", 16); frames(m, 45)
    assert lines(m) == whole
    # Another chat or a panel repaints the whole chat: the mark goes at once.
    key(m, 128); key(m, 3); key(m, 10)
    assert lines(m) == dotted(whole, 7, 9), "the chat is still on screen"
    other = m.memory[TABLE["_selected"]]
    key(m, 13); link(m, other)
    assert m.memory[TABLE["_view"]] == other != slot and lines(m) == whole, "another chat"
    key(m, 3); key(m, 11); key(m, 13)
    assert m.memory[TABLE["_view"]] == slot and m.memory[chat_at(m, slot, SCROLL)] == 2
    key(m, 129)
    assert lines(m) == dotted(whole, 8, 9)
    menu_choose(m, 4, 0)
    assert m.memory[TABLE["_saved_list"]] == 5 and lines(m) == whole, "a panel"
    key(m, 3); frames(m, 45)
    assert not m.memory[TABLE["_saved_list"]] and lines(m) == whole
    # LIVE repaints the whole chat at its newest row: no mark is left behind.
    key(m, 128)
    assert m.memory[chat_at(m, slot, SCROLL)] == 2 and lines(m) == dotted(whole, 7, 9)
    key(m, 134)
    assert not m.memory[chat_at(m, slot, SCROLL)] and lines(m) == whole, "LIVE"
    # The routine itself, every place of every history length, 12 rows on screen.
    worst = places = 0
    for last in range(1, ROWS - 12 + 1):
        for top in range(last + 1):
            m.set_memory_block(0x1010, bytes((0, 0, 0, last + 12, 0, last - top)))
            call(m, "_scroll_mark_chat", 0x1010)
            worst = max(worst, 5_000_000 - m.ticks_to_stop)
            places += 1
            assert lines(m) == dotted(whole, top, last), ("place", top, last)
    frames(m, 45)
    assert lines(m) == whole and 1_500 < worst < 2_100, worst
    print(f"PASS: scroll mark, {places} places to the pixel, worst scroll {worst} T")


def stubbed_client():
    """The linked client with XFS intercepted, the network stubbed in emulator RAM and its SRAM
    pages reserved and cold/assets/overlays staged, matching loader + memory_boot."""
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    stage_client(machine)
    call(machine, "_memory_boot")
    assert machine.hl & 255 == 1
    machine.history_rows = {}
    machine.history_reads = machine.history_writes = machine.history_fail_at = 0
    machine.set_breakpoint(TABLE["_history_read"]); machine.set_breakpoint(TABLE["_history_write"])
    machine.set_memory_block(TABLE["_net_send_message"], b"\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_saved_set_favorite"], b"\xC1\xD1\x33\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_saved_set_blocked"], b"\xC1\xD1\x33\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_state"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_net_request"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_hold"], b"\x2E\x00\xC9")
    for symbol in ("_net_cancel_send", "_net_close", "_net_forget", "_net_block", "_net_reject", "_frame_wait"):
        machine.set_memory_block(TABLE[symbol], b"\xC9")
    machine.set_memory_block(TABLE["_poll_frame"], b"\x21\x00\x21\x34\xC9")
    machine.set_memory_block(TABLE["_net_identify"], bytes.fromhex("210024c9"))  # borrowed boot scratch
    machine.set_memory_block(TABLE["_saved_load_all"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_saved_load_config"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_saved_load_name"], bytes.fromhex("210000c9"))
    machine.set_memory_block(TABLE["_saved_friend_name"], bytes.fromhex("210000c9"))
    machine.set_memory_block(TABLE["_saved_store_friend"], bytes.fromhex("c1d1d1c52e01c9"))
    machine.set_memory_block(TABLE["_saved_store_name"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_saved_save_config"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_net_connect"], b"\x21\x01\x21\x34\xC9")
    return machine


def navigation_saved_test():
    def setup():
        m = stubbed_client()
        call(m, "_app_init"); ready(m)
        peer(m, 0, "Ada", favorite=1); peer(m, 1, "Bob", favorite=1); key(m, 13)
        for c in "draft": key(m, c)
        m.set_memory_block(TABLE["_net_send_message"], b"\x21\x02\x21\x34\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
        return m

    m = setup(); menu_open(m, 3); key(m, "6")
    for _ in range(30): physical(m, (6, 0))
    assert not m.memory[0x2102] and cstring(contact(m, 0, 19, 121)) == b"draft", "held menu Enter sent a draft"
    m = setup(); key(m, 10); key(m, 13); key(m, "b"); key(m, 11); key(m, 13); key(m, 10)
    for _ in range(30): physical(m, (6, 0))
    assert m.memory[TABLE["_view"]] == 1 and not m.memory[0x2102] and cstring(contact(m, 1, 19, 121)) == b"b"
    m = setup(); physical(m, (0, 0), (4, 4))
    for _ in range(30): physical(m, (4, 4))
    assert m.memory[TABLE["_selected"]] == 0 and cstring(contact(m, 0, 19, 121)) == b"draft"  # held CS+6 scrolls the editor
    physical(m); physical(m, (4, 4))
    assert cstring(contact(m, 0, 19, 121)) == b"draft6"
    m = setup(); menu_open(m, 0); assert cstring(bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12])) == b"DISCNT"
    call(m, "_app_disconnect", 0); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); assert bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12]) == b"ONLINE"
    ready(m); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); assert bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12]) == b"DISCNT"

    m = setup()
    m.set_memory_block(STACK_FLOOR, b"\xA5" * STACK_BYTES)
    free = TABLE["__BSS_END_tail"]
    m.set_memory_block(free, b"\xA7" * (STACK_FLOOR - free))
    for i in range(2, 16): peer(m, i, "Peer_%d" % i)
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    for at, magic, first in ((0, b"OZF2", 10), (LIST, b"OZB2", 100)):
        data = bytearray(LIST); data[:4] = magic
        for i in range(8): data[4 + i * 8:12 + i * 8] = (first + i).to_bytes(8, "big")
        for byte in data[:LIST - 1]: data[LIST - 1] ^= byte
        sram_write(m, LISTS, at, data)
    atomic = symbols(BUILD / "ovl_saved.map")["_spxf_replace_atomic"]
    atomic_status = [0]
    unlink = symbols(BUILD / "ovl_saved.map")["_spxf_unlink"]
    m.sdk_stubs = {atomic: (lambda: setattr(m, "hl", atomic_status[0]), 10),
                   TABLE["_spxf_select_slot"]: (lambda: setattr(m, "hl", 0), 2),
                   unlink: (lambda: setattr(m, "hl", 0), 2)}
    for address in m.sdk_stubs: m.set_breakpoint(address)
    menu_choose(m, 4, 0)
    assert m.memory[TABLE["_saved_list"]] == 5 and m.memory[TABLE["_saved_index"]] == 0
    key(m, 6)
    assert m.memory[TABLE["_saved_list"]] == 6 and m.memory[TABLE["_saved_index"]] == 0
    key(m, 6)
    assert m.memory[TABLE["_saved_list"]] == 1 and m.memory[TABLE["_saved_index"]] == 0
    # A saved serial a known contact holds shows its name after the ID (slots 0 and 1 hold 10, 11).
    expect_pixels(m, text_reference("000000000000000A ADA", 20, 48))
    expect_pixels(m, text_reference("000000000000000B BOB", 20, 56))
    screen = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
    assert bytes(m.memory[0x4000:0x5B00]) == screen, "saved view differs from full redraw"
    snapshot(m, "ui-saved-friends")
    for _ in range(30): physical(m, (6, 0))
    assert not any(region(m, LISTS)[4:12]) and any(region(m, LISTS)[12:20])
    assert not m.memory[0x2102] and m.memory[TABLE["_saved_index"]] == 1
    before = region(m, LISTS)[:LIST]
    # A failed atomic write reads the unchanged file back through the real saved.c loader.
    xfs = {"at": 0, "reads": 0}

    def word(at):
        return int.from_bytes(m.memory[at:at + 2], "little")

    def ok():
        m.hl = 0

    def open_saved():
        path = word(m.sp + 2)
        assert cstring(bytes(m.memory[path:path + 32])) == b"/OUIJAZX.FAV"
        xfs["at"] = 0
        m.hl = 1

    def read_saved():
        assert m.memory[m.sp + 2] == 1
        target, size = word(m.sp + 3), word(m.sp + 5)
        chunk = before[xfs["at"]:xfs["at"] + min(size, 17)]
        m.set_memory_block(target, chunk)
        xfs["at"] += len(chunk); xfs["reads"] += 1
        m.hl = len(chunk)

    m.sdk_stubs = {atomic: (lambda: setattr(m, "hl", atomic_status[0]), 10), unlink: (ok, 2),
                   TABLE["_spxf_select_slot"]: (ok, 2), TABLE["_spxn_rom_error_clear"]: (ok, 2),
                   TABLE["_spxf_open"]: (open_saved, 8), TABLE["_spxf_read"]: (read_saved, 7),
                   TABLE["_spxf_close"]: (ok, 2)}
    for address in m.sdk_stubs: m.set_breakpoint(address)
    atomic_status[0] = 0xFFFF
    key(m, 13)
    assert region(m, LISTS)[:LIST] == before, "failed save changed list"
    assert xfs["at"] == LIST and xfs["reads"] > 1 and m.memory[TABLE["_lists_ready"]] == 1
    atomic_status[0] = 0
    key(m, 13)
    assert not any(region(m, LISTS)[12:20]), "retry did not remove the unchanged saved entry"
    assert region(m, LISTS)[20:LIST - 1] == before[20:LIST - 1], "retry changed another entry"
    key(m, 6); assert m.memory[TABLE["_saved_list"]] == 2
    key(m, 13); assert not any(region(m, LISTS)[LIST + 4:LIST + 12])
    chat_cells = sorted(cells(5, 16, 1, 22))
    before = bytes(m.memory[a] for a in chat_cells)
    receive(m, 0, 45, "received behind saved lists")
    assert contact(m, 0, 18) == b"\x01" and bytes(m.memory[a] for a in chat_cells) == before
    key(m, 3)
    assert not m.memory[TABLE["_saved_list"]] and cstring(contact(m, 0, 19, 121)) == b"draft"
    assert contact(m, 0, 18) == b"\0"
    call(m, "_app_disconnect", 0); call(m, "_app_menu_config"); key(m, 6); key(m, 6); key(m, 13)
    assert not any(region(m, LISTS)[20:28]), "offline remove failed with sixteen occupied contact slots"
    key(m, 3); m.set_memory_block(TABLE["_lists_ready"], b"\0\0"); call(m, "_app_menu_config"); key(m, 6); key(m, 6)
    expect_pixels(m, text_reference("LIST UNAVAILABLE; RECONNECT", 12, 48))
    assert m.memory[TABLE["_saved_index"]] == 255
    assert bytes(m.memory[free:STACK_FLOOR]) == b"\xA7" * (STACK_FLOOR - free), "saved manager wrote past BSS"
    # 32 entries: eight rows follow the selection, and the footer rows stay the footer.
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    data = bytearray(LIST); data[:4] = b"OZF2"
    for i in range(32): data[4 + i * 8:12 + i * 8] = (100 + i).to_bytes(8, "big")
    for byte in data[:LIST - 1]: data[LIST - 1] ^= byte
    sram_write(m, LISTS, 0, data)
    key(m, 3); call(m, "_app_menu_config"); key(m, 6); key(m, 6)
    m.memory[TABLE["_saved_index"]] = 31; call(m, "_ui_render", 16)
    expect_pixels(m, text_reference("> %016X" % 131, 12, 104))
    expect_pixels(m, text_reference("%016X" % 124, 20, 48))
    assert all(m.memory[screen_address(x, y)] == 0 for x in range(8, 176, 8) for y in range(14 * 8, 15 * 8))
    icol = lambda text: 3 + (41 - len(text)) // 2
    keys_hint = "\x80\x81 SELECT   ENTER REMOVE"
    tab_hint = "\x82 SOUNDS   \x83 BLOCKED  BREAK: CHAT"
    expect_ikkle(m, keys_hint, icol(keys_hint), 15)
    assert all(m.memory[0x5800 + 15 * 32 + c] == 0x46 for c in range(1, 22))
    expect_ikkle(m, tab_hint, icol(tab_hint), 16)
    assert all(m.memory[0x5800 + 16 * 32 + c] == 0x46 for c in range(1, 22))
    touched = [i for i, byte in enumerate(m.memory[STACK_FLOOR:STACK_TOP]) if byte != 0xA5]
    navigation_saved_test.stack = STACK_BYTES - min(touched)
    assert navigation_saved_test.stack < STACK_BYTES
    return ["held Enter cannot cross menu/list into sending; shortcut release never edits a draft",
            "connection transitions close stale STATUS menus",
            "CONFIG manages all saved entries offline with full live slots, atomic rollback and background unread"]


def back_to_chat(machine, slot):
    """After answering from the list, the cursor returns to the open chat and ENTER resumes its editor."""
    for k in (11,) * 4 + (10,) * 8:
        if machine.memory[TABLE["_selected"]] == slot:
            break
        key(machine, k)
    assert machine.memory[TABLE["_selected"]] == slot
    key(machine, 13)
    assert not machine.memory[TABLE["_roster_focus"]]


def confirmation_key_test():
    """A held printable confirmation belongs only to the context it confirmed."""
    for action, base, char in (
        ("accept", (5, 4), b"y"),
        ("reject", (7, 3), b"n"),
        ("menu", (7, 0), b" "),
    ):
        m = stubbed_client()
        call(m, "_app_init")
        ready(m)
        peer(m, 0, "Ada", favorite=int(action != "accept"))
        before = b""
        if action == "accept":
            call(m, "_app_request", 0)
            assert trust(m, 0) == 1 and m.memory[TABLE["_view"]] == 255
        else:
            key(m, 13)
            for c in "draft":
                key(m, c)
            before = b"draft"
            if action == "reject":
                peer(m, 1, "Bob")
                call(m, "_app_request", 1)
                key(m, 11)  # REQUESTS leads
                assert trust(m, 1) == 1 and m.memory[TABLE["_selected"]] == 1
            else:
                menu_open(m, 1)
                key(m, 13)
                assert facts(m, 0) & 16
        assert physical(m, base) == char[0], action
        if action == "accept":
            assert trust(m, 0) == 2 and m.memory[TABLE["_view"]] == 0, (
                "Y did not accept/open chat"
            )
            # A second request can arrive before Y is released. N must work independently.
            peer(m, 1, "Bob")
            call(m, "_app_request", 1)
            key(m, 11)  # REQUESTS leads
            assert physical(m, base, (7, 3)) == ord("n") and trust(m, 1) == 0
        elif action == "reject":
            assert trust(m, 1) == 0 and m.memory[TABLE["_view"]] == 0, (
                "N did not reject/retain chat"
            )
        else:
            assert not m.memory[TABLE["_ui_menu_visible"]] and not facts(m, 0) & 16, (
                "SPACE did not apply menu action"
            )
        for modifiers in ((), ((0, 0),), ((7, 1),), ((0, 0), (7, 1)), ()):
            for _ in range(40):
                physical(m, base, *modifiers)
            assert cstring(contact(m, 0, 19, 121)) == before, (
                action,
                "held confirmation entered draft",
                modifiers,
            )
        physical(m)
        if action != "menu":
            back_to_chat(m, 0)  # Y/N was answered from the list; the draft waits in the chat's editor
        assert physical(m, base) == char[0], (action, "repress stayed suppressed")
        assert cstring(contact(m, 0, 19, 121)) == before + char
        for _ in range(30):
            physical(m, base)
        draft = cstring(contact(m, 0, 19, 121))
        assert draft.startswith(before + char * 2) and not draft[len(before) :].strip(
            char
        ), (action, draft)
    return [
        "physical Y/N/SPACE confirms once without leaking into drafts through hold/modifier changes; released keys type and repeat normally"
    ]


def lobby_rows(machine):
    """Independent display contract: five nonempty groups, REQUESTS (heading CONTACTS + 4) first,
    names only in the cursor walk. FAVS still lists requesters, who answer on their row."""
    groups = [[] for _ in range(5)]
    for slot in range(CONTACTS):
        f = facts(machine, slot)
        trust = f >> 5 & 3
        if not f & 1 or (machine.memory[TABLE["_favorites_only"]] and not f & 16 and trust != 1):
            continue
        g = 3 if trust == 3 else 4 if trust == 1 else 0 if f & 128 else 1 if f & 16 else 2
        groups[g].append(slot)
    for g in (1, 2):
        groups[g].sort(key=lambda slot: (not bool(facts(machine, slot) & 2), slot))
    return [row for g in (4, 0, 1, 2, 3) if groups[g] for row in [CONTACTS + g, *groups[g]]]


def full_roster_test():
    """All 64 arrivals stay inside the panel, its heading row 4 and its footer."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine)
    allowed = cells(4, 16, 24, 31) | cells(18, 18, 24, 31)
    writes, counts = [], {}

    def record(address, value):
        writes.append(address); machine.memory[address] = value

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK)
    machine.set_write_callback(record)
    for slot in range(CONTACTS):
        writes.clear()
        peer(machine, slot, f"Peer_{slot:02d}")
        # The first contact replaces the empty-lobby hint; later arrivals only change the roster.
        changed = allowed | cells(18, 18, 1, 22) if slot == 0 else allowed  # footer runs over the arrow cells
        assert set(writes) <= changed, ("roster arrival outside panel", slot, set(writes) - changed)
        counts[f"roster arrival {slot + 1}"] = len(writes)
    assert bytes(machine.memory[TABLE["_count_cache"]:TABLE["_count_cache"] + 8]) == b"(12/%d)" % CONTACTS
    # The LOBBY heading moves to row 4: twelve contacts below it.
    assert machine.memory[TABLE["_lobby_arrows"]] == 2 and machine.memory[TABLE["_lobby_top"]] == 1
    assert machine.memory[TABLE["_selected"]] == 0 and machine.memory[TABLE["_view"]] == 255
    writes.clear(); call(machine, "_ui_render", 1)
    assert not writes, "unchanged full roster repainted VRAM"
    counts["roster unchanged"] = len(writes)
    # An unchanged redraw and a blink read no names from SRAM.
    copies = machine.sram_copies
    call(machine, "_ui_render", 1)
    for _ in range(25): call(machine, "_ui_tick")
    assert machine.sram_copies == copies, ("unchanged rows read SRAM", machine.sram_copies - copies)
    # A cursor move repaints the two rows whose paper changes and reads only their names.
    writes.clear(); copies = machine.sram_copies
    key(machine, 10)
    assert machine.memory[TABLE["_selected"]] == 1
    assert set(writes) <= cells(5, 6, 24, 31), ("cursor move outside its two rows", set(writes) - cells(5, 6, 24, 31))
    assert machine.sram_copies - copies <= 2, ("cursor move read SRAM", machine.sram_copies - copies)
    counts["cursor move"] = len(writes)
    # Right/left page twelve rows while no chat is open; the list follows the cursor.
    key(machine, 9)
    assert machine.memory[TABLE["_selected"]] == 13 and machine.memory[TABLE["_lobby_top"]] == 3
    key(machine, 9); key(machine, 8)
    assert machine.memory[TABLE["_selected"]] == 13
    key(machine, 8); key(machine, 8)
    assert machine.memory[TABLE["_selected"]] == 0 and machine.memory[TABLE["_lobby_top"]] == 1
    key(machine, 8)
    assert machine.memory[TABLE["_selected"]] == 0
    settle_lobby(machine)
    writes.clear()

    def directory_state():
        return (bytes(machine.memory[TABLE["_facts"]:TABLE["_facts"] + CONTACTS]), region(machine, DIRECTORY),
                bytes(machine.memory[TABLE["_conversation_states"]:TABLE["_conversation_states"] + CHATS * CHAT]))
    before = directory_state()
    machine.set_memory_block(0x2200, b"000000000000ffff\0")
    machine.set_memory_block(0x2220, b"Overflow\0")
    call(machine, "_app_peer", stack_args=struct.pack("<HHB", 0x2200, 0x2220, 1))
    assert machine.hl & 255 == CONTACTS and not writes
    assert directory_state() == before

    # The last chat, held by the highest slot, owns the last history keys.
    for slot in range(CHATS - 1):
        call(machine, "_app_link_allowed", slot); assert machine.hl & 255 == 1
    receive(machine, CONTACTS - 1, 1, "High row 1")
    assert set(writes) <= cells(18, 18, 1, 22), "background message wrote outside the notice"
    assert cstring(bytes(machine.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"New message from Peer_127"
    writes.clear()
    for seq in range(2, ROWS + 1): receive(machine, CONTACTS - 1, seq, f"High row {seq}")
    assert chat_index(machine, CONTACTS - 1) == CHATS - 1
    assert sorted(machine.history_rows) == list(range((CHATS - 1) * ROWS, CHATS * ROWS))
    assert history(machine, CONTACTS - 1)[-1] == b"> HIGH ROW %d" % ROWS
    assert contact(machine, CONTACTS - 1, 141) == bytes((ROWS,)) and contact(machine, CHATS - 1, 141) == b"\0"
    call(machine, "_app_link_allowed", CHATS - 1); assert machine.hl & 255 == 0, "a chat past MAX_CHATS opened"
    assert not writes, "offscreen background history repainted the visible panel"
    counts["roster offscreen history, last chat"] = len(writes)
    return counts


def draft_cursor_test():
    """Read the insertion cursor pixels on both half-cell parities, not just its model bit."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada_lab", favorite=1); key(machine, 13)
    key(machine, "a"); key(machine, "b")
    cache = TABLE["_input_cache"]

    def expect(pressed, text, cursor, drawn):
        key(machine, pressed)
        assert bytes(machine.memory[cache:cache + 4]) == bytes(drawn), (pressed, drawn)
        pixels = text_reference(text.upper().ljust(4), 16, 160)
        for x in range(16 + cursor * 4, 19 + cursor * 4):
            for y in range(161, 167): pixels[x, y] ^= 1
        expect_pixels(machine, pixels)

    expect(8, "ab", 1, (0x41, 0xC2, 0x20, 0x20))
    expect(8, "ab", 0, (0xC1, 0x42, 0x20, 0x20))
    expect(9, "ab", 1, (0x41, 0xC2, 0x20, 0x20))
    expect("x", "axb", 2, (0x41, 0x58, 0xC2, 0x20))
    expect(9, "axb", 3, (0x41, 0x58, 0x42, 0xA0))


def chat_focus_restore_test():
    """Physical BREAK/ENTER alternates retained chats, their viewports and insertion carets."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); peer(m, 1, "Bob", favorite=1)
    key(m, 13); link(m, 0)
    panel_addresses = sorted(cells(5, 16, 1, 22))
    editor_addresses = sorted(cells(20, 21, 1, 31))
    cache = TABLE["_input_cache"]

    def screen(addresses):
        return bytes(m.memory[a] for a in addresses)

    def press(expected, *keys):
        for _ in range(9): physical(m)
        assert physical(m, *keys) == expected, ("physical focus key", expected, keys)
        for _ in range(9): physical(m)

    def state(slot):
        return (cstring(contact(m, slot, 19, 121)), m.memory[chat_at(m, slot, CURSOR)],
                m.memory[chat_at(m, slot, SCROLL)])

    def point_at(slot):
        if m.memory[TABLE["_selected"]] != slot:
            key(m, 10 if slot else 11)
        assert m.memory[TABLE["_selected"]] == slot

    def leave(slot):
        panel, editor, before = screen(panel_addresses), screen(editor_addresses), state(slot)
        press(3, (0, 0), (7, 0))  # Caps Shift + Space, the actual Spectrum BREAK.
        assert m.memory[TABLE["_roster_focus"]] and m.memory[TABLE["_view"]] == slot
        assert screen(panel_addresses) == panel and state(slot) == before
        assert screen(editor_addresses) != editor, "BREAK did not remove the insertion caret"
        assert all(value < 128 for value in m.memory[cache:cache + 118]), "roster still has an input caret"
        hidden = screen(editor_addresses)
        for value in ("x", " ", 12): key(m, value)
        assert state(slot) == before and screen(editor_addresses) == hidden, "roster edited the retained draft"
        return panel, editor, before

    for seq in range(1, 25): receive(m, 0, seq, f"Ada row {seq:02d}")
    for _ in range(4): key(m, 128)
    for char in "0123456789" * 12: key(m, char)
    for _ in range(10): key(m, 8)
    ada_panel, ada_editor, ada_state = leave(0)
    assert ada_state[1:] == (108, 4)
    # ENTER on the same row restores the editor, without dispatching its existing draft.
    m.set_memory_block(0x2102, bytes(2))
    m.set_memory_block(TABLE["_net_send_message"], b"\x21\x02\x21\x34\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
    m.set_memory_block(TABLE["_net_request"], b"\x21\x03\x21\x34\x2E\x01\xC9")
    press(13, (6, 0))
    assert not m.memory[TABLE["_roster_focus"]] and bytes(m.memory[0x2102:0x2104]) == bytes(2)
    assert screen(panel_addresses) == ada_panel and screen(editor_addresses) == ada_editor and state(0) == ada_state
    leave(0); point_at(1); press(13, (6, 0)); link(m, 1)
    assert m.memory[TABLE["_view"]] == 1 and not m.memory[TABLE["_roster_focus"]]
    for seq in range(1, 19): receive(m, 1, seq, f"Bob row {seq:02d}")
    for _ in range(2): key(m, 128)
    bob_draft = "bob draft " + "abcdefghij" * 9
    for char in bob_draft: key(m, char)
    for _ in range(len(bob_draft) - 51): key(m, 8)
    bob_panel, bob_editor, bob_state = screen(panel_addresses), screen(editor_addresses), state(1)
    assert bob_state[1:] == (51, 2)
    requests = m.memory[0x2103]
    # A background append advances Ada's anchor but cannot change Bob's visible pane.
    receive(m, 0, 25, "Ada arrives while Bob is open")
    assert screen(panel_addresses) == bob_panel and screen(editor_addresses) == bob_editor and state(1) == bob_state
    assert m.memory[chat_at(m, 0, UNREAD)] == 1 and state(0)[2] == ada_state[2] + 1
    leave(1); point_at(0); press(13, (6, 0))
    assert m.memory[TABLE["_view"]] == 0 and not m.memory[TABLE["_roster_focus"]]
    assert screen(panel_addresses) == ada_panel, "background receive moved the anchored chat pixels"
    assert screen(editor_addresses) == ada_editor and state(0)[:2] == ada_state[:2], "Ada editor/cursor changed after Bob"
    leave(0); point_at(1); press(13, (6, 0))
    assert m.memory[TABLE["_view"]] == 1 and not m.memory[TABLE["_roster_focus"]]
    assert screen(panel_addresses) == bob_panel and screen(editor_addresses) == bob_editor and state(1) == bob_state
    assert not m.memory[0x2102] and m.memory[0x2103] == (requests + 2) & 255, "restoring focus sent a draft or requested the same chat"
    return ["physical BREAK/ENTER alternates two chats with exact pane/editor pixels, per-chat drafts/cursors and anchored history across background receive"]


def long_draft_test():
    """A full draft remains visible and bounded, including insertions away from the end."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada", favorite=1); key(m, 13)
    text = "".join(chr(65 + i % 26) for i in range(118))
    for ch in text[:-1]: key(m, ch)

    def verify(expected, cursor, split):
        assert cstring(contact(m, 0, 19, 121)) == expected.encode()
        assert m.memory[chat_at(m, 0, CURSOR)] == cursor
        bitmap = text_reference(expected[:split].ljust(58), 16, 160)
        bitmap.update(text_reference(expected[split:].ljust(60), 8, 168))
        x, y = (16 + 4 * cursor, 160) if cursor < split else (8 + 4 * (cursor - split), 168)
        for dy in range(1, 7):
            bitmap[248, 168 + dy] = 0
            bitmap[251, 168 + dy] = 1  # right edge of the frame
            for dx in range(1 if x == 248 else 3):
                bitmap[x + dx, y + dy] ^= 1
        expect_pixels(m, bitmap)
        before = rows(m, 20, 21)
        call(m, "_ui_render", 16)
        assert rows(m, 20, 21) == before

    def timed(value):
        key(m, value)
        assert 5_000_000 - m.ticks_to_stop < 15_000

    timed(text[-1]); verify(text, 118, 58)
    for _ in range(25): call(m, "_ui_tick")
    expect_pixels(m, {(x, y): int(x == 251) for x in (248, 251) for y in range(169, 175)})
    for _ in range(25): call(m, "_ui_tick")
    key(m, "!"); verify(text, 118, 58)
    timed(8); verify(text, 117, 58)
    for _ in range(59): key(m, 8)
    key(m, " "); verify(text, 58, 58)
    key(m, 12); verify(text[:57] + text[58:], 57, 58)
    key(m, " "); verify(text[:57] + " " + text[58:], 58, 58)
    for _ in range(58): key(m, 8)
    key(m, "!"); verify(text[:57] + " " + text[58:], 0, 58)
    timed(9)

    # A short first word would push the tail offscreen if the wrap never changed.
    for _ in range(117): key(m, 9)
    for _ in range(118): key(m, 12)
    text = "WORD " + "X" * 59
    for ch in text: key(m, ch)
    verify(text, 64, 5)
    key(m, "Y"); verify(text + "Y", 65, 5)
    key(m, "Z"); verify(text + "YZ", 66, 58)


def draft_wrap_cursor_test():
    """A space just after column 58 must not hide the insertion cursor."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada", favorite=1); key(machine, 13)
    draft = "a" * 58 + " " + "b" * 20
    for ch in draft:
        key(machine, ch)
    for _ in range(len(draft) - 56):
        key(machine, 8)
    for direction, positions in ((9, (57, 58, 59)), (8, (59, 58, 57))):
        if direction == 8:
            key(machine, 9)
        for cursor in positions:
            key(machine, direction)
            assert machine.memory[chat_at(machine, 0, CURSOR)] == cursor
            expected = text_reference(draft[:58].upper(), 16, 160)
            expected.update(text_reference(draft[58:].upper().ljust(60), 8, 168))
            x, y = (16 + cursor * 4, 160) if cursor < 58 else (8 + (cursor - 58) * 4, 168)
            for dx in range(3):
                for dy in range(1, 7):
                    expected[x + dx, y + dy] ^= 1
            expect_pixels(machine, expected)
            before = rows(machine, 20, 21)
            call(machine, "_ui_render", 16)
            assert rows(machine, 20, 21) == before, (direction, cursor, "wrap redraw")


def history_wrap_test():
    """Real history rows: the last key lands at the end of the last chat's page, KEYS is refused, and
    scrolling a full ring reads each entering row from the chat's page."""
    keys = CHATS * ROWS
    last = keys - 1
    row, buffer = cold._slot("LOW_RAM_ROW"), 0x5D10  # below the origin: no map symbols; the buffer is free RAM there
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    stage_client(machine)
    call(machine, "_memory_boot")
    assert machine.hl & 255 == 1 and len(machine.sram) == PAGES + CHATS

    def write(key, text):
        machine.set_memory_block(buffer, text + b"\0")
        call(machine, "_history_write", stack_args=struct.pack("<HH", key, buffer))
        return machine.hl & 255

    assert write(last, b"> High row") == 1
    record = page(machine, PAGES + CHATS - 1)[(ROWS - 1) * 32:]
    assert len(record) == 32 and record[0] == ord(">") and record[1] == 8, "the last row is not the page's last record"
    call(machine, "_history_read", last)
    assert machine.hl == row and cstring(bytes(machine.memory[row:row + LINE])) == b"> HIGH ROW"
    before = dict(machine.sram)
    assert write(keys, b"> High row") == 0, "row KEYS was written"
    call(machine, "_history_read", keys)
    assert machine.hl == 0 and machine.sram == before, "row KEYS reached a page"

    # Drive real scroll keys through an accepted chat, independent of the cartridge files.
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada")
    call(machine, "_contacts_answer", stack_args=bytes((0, 1)))
    call(machine, "_app_key", 13)
    for index in range(ROWS):
        assert write(index, b"> row %d" % index) == 1
    machine.memory[chat_at(machine, 0, COUNT)] = ROWS  # full ring
    for step in range(1, 13):
        copies = machine.sram_copies
        call(machine, "_app_key", 128)
        assert machine.memory[chat_at(machine, 0, SCROLL)] == step
        # One window for the entering row; leaving the latest row also reads its footer notice from the cold page.
        assert machine.sram_copies == copies + 1 + (step == 1), ("SRAM copies for one entering row", step)
        assert cstring(bytes(machine.memory[row:row + LINE])) == b"> ROW %d" % (ROWS - CHAT_ROWS - step)


def folded_arrival_test():
    """A row arrives drawn as its 6-bit history copy redraws: ` { | } ~ fold on the way in."""
    machine = stubbed_client()
    machine.clear_breakpoint(TABLE["_history_read"]); machine.clear_breakpoint(TABLE["_history_write"])
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada")
    call(machine, "_app_key", 13); link(machine, 0)
    receive(machine, 0, 1, "ab`{|}~cd")
    call(machine, "_app_flush"); settle_lobby(machine)
    arrived = bytes(machine.memory[0x4000:0x5B00])
    call(machine, "_ui_render", 16); settle_lobby(machine)
    assert arrived == bytes(machine.memory[0x4000:0x5B00]), "a folded character changed on redraw"


def covered_chat_test():
    """A chat that closes under a panel draws no chat: the panel stays and the overlay in use is not replaced."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada")
    call(m, "_app_key", 13); link(m, 0)
    assert m.memory[TABLE["_view"]] == 0
    call(m, "_contacts_toggle_favorites")  # under FAVS a non-favourite is listed only while it asks
    call(m, "_app_request", 0)
    menu_choose(m, 5, 0)  # HELP covers the chat
    assert m.memory[TABLE["_saved_list"]] == 3 and m.memory[TABLE["_view"]] == 0
    call(m, "_match_api_request_buffer")  # MATCH takes the overlay slot, as it does during a request
    assert m.memory[TABLE["_overlay_current"]] == 0
    call(m, "_app_request_gone", 0)
    assert m.memory[TABLE["_view"]] == 255, "the chat that left the list stayed open"
    assert m.memory[TABLE["_overlay_current"]] == 0, "closing a covered chat replaced the overlay in use"


def session_settings_test():
    """CONFIG shows the theme and the filter in use, whichever menu set them, and holds them unsaved."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada")
    cfg = TABLE["_app_facts"] + 12  # cfg_theme, cfg_startup, cfg_filter, cfg_dirty
    menu_choose(m, 4, 0)
    assert m.memory[TABLE["_saved_list"]] == 5 and (m.memory[cfg], m.memory[cfg + 2], m.memory[cfg + 3]) == (1, 0, 0)
    key(m, 3)
    menu_choose(m, 3, 1)  # THEME > 2
    call(m, "_app_action", 9)  # VIEW > FAVS
    assert m.memory[TABLE["_current_theme"]] == 2
    menu_choose(m, 4, 0)
    assert (m.memory[cfg], m.memory[cfg + 2], m.memory[cfg + 3]) == (2, 1, 1), "CONFIG shows a theme or a filter that is not in use"
    key(m, 10); key(m, 13)  # THEME steps from the one in use
    assert m.memory[cfg] == 3 and m.memory[TABLE["_current_theme"]] == 3
    # A user-confirmed DISCNT clears the directory; the live filter survives it and ONLINE.
    for saved in (False, True):
        m = stubbed_client()
        call(m, "_app_init")
        if saved:
            m.memory[TABLE["_cfg"] + 4] = 1
        call(m, "_app_connect"); ready(m)
        if not saved: call(m, "_app_action", 9)
        menu_choose(m, 0, 0); key(m, "y")
        call(m, "_contacts_filtered")
        assert m.l == 1 and not m.memory[TABLE["_connected"]]
        call(m, "_app_connect")
        call(m, "_contacts_filtered")
        assert m.l == 1

    call(m, "_app_time", stack_args=bytes((23, 59, 59)))
    for _ in range(49): call(m, "_app_idle")
    call(m, "_app_tick")
    assert bytes(m.memory[TABLE["_clock_hour"]:TABLE["_clock_second"] + 1]) == bytes(3)


def offline_rows_test():
    """ENTER on an offline row opens nothing and says so; the counter leaves offline rows out."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada"); peer(m, 1, "Bob", favorite=1)
    count = lambda: bytes(m.memory[TABLE["_count_cache"]:TABLE["_count_cache"] + 8])
    assert count() == b"(02/02) ", count()
    peer_state(m, 1, 0, 0)
    assert count() == b"(01/01) ", count()
    m.memory[TABLE["_selected"]] = 1
    key(m, 13)
    assert m.memory[TABLE["_view"]] == 255, "ENTER opened a chat with an offline contact"
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Bob is offline"
    call(m, "_app_disconnect", 0)
    assert count() == b"(00/00) ", count()


DISCONNECT_QUESTION = "DISCONNECT? Y=YES, OTHER KEYS CANCEL"


def send_while_scrolled_test():
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); key(m, 13); link(m, 0)
    for seq in range(1, CHAT_ROWS + 5):
        receive(m, 0, seq, f"Line {seq}")
    key(m, 11, raw=True)
    chat_area = sorted(cells(5, 16, 1, 22))
    reading = bytes(m.memory[a] for a in chat_area)
    receive(m, 0, 40, "Two rows: " + "x" * 40)
    for _ in range(8):
        call(m, "_ui_tick")
    expect_footer(m, "NEW MESSAGE FROM ADA", False)
    assert bytes(m.memory[a] for a in chat_area) == reading

    for ch in "here":
        key(m, ch)
    physical(m, (6, 0)); physical(m)  # ENTER
    assert not m.memory[chat_at(m, 0, SCROLL)] and not m.memory[chat_at(m, 0, UNREAD)]
    bottom = 16 * 8
    expect_pixels(m, text_reference("YOU ", 12, bottom))
    expect_pixels(m, text_reference(" HERE", 32, bottom))
    # Three ink pixels form an upward chevron in column 7. Check the actual bitmap.
    chevron = (0, 0, 0, 4, 10, 0, 0, 0)
    expect_pixels(m, {(28 + x, bottom + y): (bits >> (3 - x)) & 1
                      for y, bits in enumerate(chevron) for x in range(4)})
    key(m, 11, raw=True)  # reading again before the ACK arrives
    reading = bytes(m.memory[a] for a in chat_area)
    receipt(m, 0, 1)
    assert m.memory[chat_at(m, 0, SCROLL)] and bytes(m.memory[a] for a in chat_area) == reading
    key(m, 10, raw=True)
    expect_pixels(m, text_reference("YOU > HERE", 12, bottom))
    key(m, 11, raw=True)
    assert m.memory[chat_at(m, 0, SCROLL)] and not m.memory[chat_at(m, 0, UNREAD)]
    physical(m, (6, 0)); physical(m)
    assert not m.memory[chat_at(m, 0, SCROLL)]
    expect_pixels(m, text_reference("YOU > HERE", 12, bottom))
    peer(m, 1, "Bob")
    key(m, 11, raw=True)
    receive(m, 1, 1, "Other chat")
    receive(m, 0, 41, "Latest")
    assert m.memory[chat_at(m, 0, SCROLL)] and m.memory[chat_at(m, 0, UNREAD)]
    physical(m, (6, 0)); physical(m)
    assert not m.memory[chat_at(m, 0, SCROLL)] and not m.memory[chat_at(m, 0, UNREAD)]
    assert m.memory[chat_at(m, 1, UNREAD)]
    expect_pixels(m, text_reference("ADA < LATEST", 12, bottom))
    return ["ENTER returns a scrolled chat to the new outgoing row with an upward chevron; incoming text and late ACK keep the reading position, and the footer names the sender",
            "Empty ENTER returns to the latest row with or without unread messages and keeps another chat unread"]


def disconnect_any_key_test():
    m = stubbed_client()
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada", favorite=1); key(m, 13)
    for ch in "draft":
        key(m, ch)
    for keys in (((1, 0),), ((7, 0),), ((6, 0),), ((0, 0), (3, 0)), ((0, 0), (4, 3)),
                 ((0, 0), (4, 0)), ((7, 1), (5, 0))):
        menu_choose(m, 0, 0)
        assert not physical(m) and m.memory[TABLE["_confirm_disconnect"]]
        assert physical(m, *keys)
        for _ in range(35):
            physical(m, *keys)
        assert m.memory[TABLE["_connected"]] and not m.memory[TABLE["_confirm_disconnect"]]
        assert not m.memory[TABLE["_ui_menu_visible"]] and not m.memory[TABLE["_roster_focus"]]
        assert cstring(contact(m, 0, 19, 121)) == b"draft"
        assert m.memory[chat_at(m, 0, CURSOR)] == 5
        physical(m)
    menu_choose(m, 0, 0)
    physical(m, (1, 0))  # Keep A held while a later matrix row types P.
    assert physical(m, (1, 0), (5, 0)) == ord("p")
    physical(m)
    assert cstring(contact(m, 0, 19, 121)) == b"draftp"
    return ["DISCNT consumes any cancelling key until release, including text, editing chords and ENTER"]


def disconnect_prompt_test():
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); peer(m, 1, "Bob")
    key(m, 13); key(m, "a")
    menu_choose(m, 0, 0)
    expect_footer(m, DISCONNECT_QUESTION, pinned=True)
    receive(m, 1, 1, "Hello")
    assert history(m, 1), "incoming chat was lost during confirmation"
    call(m, "_ui_render", 16)
    expect_footer(m, DISCONNECT_QUESTION, pinned=True)
    for _ in range(275):
        call(m, "_app_pump")
    expect_footer(m, DISCONNECT_QUESTION, pinned=True)
    physical(m, (0, 0), (7, 0)); physical(m)  # BREAK cancels
    assert m.memory[TABLE["_connected"]] and m.memory[TABLE["_view"]] == 0
    physical(m, (1, 0)); physical(m)
    assert cstring(contact(m, 0, 19, 121)) == b"aa"
    key(m, 3); key(m, 10, raw=True)
    assert m.memory[TABLE["_selected"]] == 1
    menu_choose(m, 0, 0)
    call(m, "_app_request", 1)
    expect_footer(m, DISCONNECT_QUESTION, pinned=True)
    physical(m, (7, 3)); physical(m)  # N cancels DISCNT; Bob still needs his own answer
    expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", pinned=True)
    call(m, "_app_request_gone", 1)
    menu_choose(m, 0, 0)
    call(m, "_app_disconnect", 0)  # transport loss cancels the pending answer
    assert not m.memory[TABLE["_notice_glyph"]]
    menu_choose(m, 0, 0)
    assert m.memory[0x2101] == 1
    ready(m)
    menu_choose(m, 0, 0)
    for _ in range(25):
        call(m, "_app_pump")
    expect_footer(m, DISCONNECT_QUESTION, pinned=True)
    physical(m, (5, 4)); physical(m)  # Y closes this session
    assert not m.memory[TABLE["_connected"]] and m.memory[TABLE["_view"]] == 255
    menu_choose(m, 0, 0)
    assert m.memory[0x2101] == 2
    ready(m); peer(m, 0, "Ada", favorite=1); key(m, 13)
    physical(m, (1, 0))
    assert cstring(contact(m, 0, 19, 121)) == b"a"
    return ["DISCNT keeps its question through incoming chat, redraw and notice expiry; BREAK restores editing and navigation, N restores a pending chat question, loss permits reconnect"]


def match_api_test():
    """The parser as linked: SDCC's code, recursion and stack, over a stubbed driver."""
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    stage_client(machine)
    call(machine, "_memory_boot")
    machine.set_memory_block(0x2000, b"{}\0safe\0")
    wire = {"data": b"", "at": 0, "eof_flags": 0}

    def word(at):
        return machine.memory[at] | machine.memory[at + 1] << 8

    def text(at, size=64):
        return bytes(machine.memory[at:at + size]).split(b"\0")[0]

    def poll():
        machine.hl = 4 if wire["at"] < len(wire["data"]) else wire["eof_flags"]  # SPXN_POLLIN

    def recv():
        chunk = wire["data"][wire["at"]:wire["at"] + min(64, word(machine.sp + 4))]
        machine.set_memory_block(word(machine.sp + 2), chunk)
        wire["at"] += len(chunk)
        machine.hl = len(chunk)

    def succeed():
        machine.hl = 0

    stubs = {TABLE["_spxn_poll"]: (poll, 2), TABLE["_spxn_recv"]: (recv, 6), TABLE["_spxn_close"]: (succeed, 2),
             TABLE["_spxtls_connect"]: (succeed, 2), TABLE["_spxn_send_all"]: (succeed, 8)}
    for address in stubs:
        machine.set_breakpoint(address)

    def run(name, stack_args=b""):
        machine.set_memory_block(0x1000, b"\xcd" + TABLE[name].to_bytes(2, "little"))
        machine.pc, machine.sp = 0x1000, (STACK_TOP - len(stack_args)) & 0xFFFF
        if stack_args:
            machine.set_memory_block(machine.sp, stack_args)
        machine.ix, machine.iy = 0x1234, 0x5678
        machine.ticks_to_stop = 5_000_000
        while True:
            events = machine.run()
            assert not events & machine._TICKS_LIMIT_HIT, (name, hex(machine.pc))
            if events & machine._BREAKPOINT_HIT:
                if machine.pc == 0x1003:
                    break
                action, drop = stubs[machine.pc]
                target = word(machine.sp)
                action()
                machine.sp += drop
                machine.pc = target
        assert (machine.ix, machine.iy) == (0x1234, 0x5678), name
        return machine.l

    def poll_reply(timings=None):
        for _ in range(20000):
            result = run("_match_api_poll")
            if timings is not None:
                timings.append(5_000_000 - machine.ticks_to_stop)
            if result and result != 2:  # a streamed PEER is provisional, not the terminal reply
                run("_match_api_reply")
                return result, machine.hl
        raise AssertionError("no reply")

    def lobby(body):
        """Streamed rows as (device, name), then the final result."""
        run("_match_api_close")
        wire["data"], wire["at"] = b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s" % (len(body), body), 0
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        rows = []
        for _ in range(20000):
            result = run("_match_api_poll")
            if result == 2:
                run("_match_api_reply")
                rows.append((text(machine.hl + DEVICE), text(machine.hl + NAME)))
            elif result:
                run("_match_api_reply")
                return rows, result, machine.hl
        raise AssertionError("no reply")

    def http(body, status=b"200 OK", timings=None):
        run("_match_api_close")
        wire["data"], wire["at"] = b"HTTP/1.1 %s\r\nContent-Length: %d\r\n\r\n%s" % (status, len(body), body), 0
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        return poll_reply(timings)

    DEVICE, NAME = 49, 66  # MatchReply: status, type, count, pair{connection[37], endpoint[8]}, device, name
    machine.set_memory_block(STACK_FLOOR, b"\xA5" * STACK_BYTES)
    connection = b"12345678-abcd-4567-8910-123456789abc"
    pair = (b'{"connection":"%s","initiator":"0123456789abcdef","peer":{"device":"fedcba9876543210",'
            b'"name":"0|Ada_lab","address":{%%s"ip":"192.0.2.42","port":65535}}}' % connection)
    result, reply = http(pair % b"")
    assert result == 1 and word(reply) == 200 and machine.memory[reply + 2] == 2
    assert text(reply + DEVICE) == b"fedcba9876543210" and text(reply + NAME) == b"0|Ada_lab" and text(reply + 4) == connection
    assert list(machine.memory[reply + 41:reply + 45]) == [192, 0, 2, 42] and word(reply + 45) == 65535
    timings = []
    result, reply = http(b"{}" + b" " * 254, timings=timings)
    wire_bytes = len(wire["data"])
    assert result == 1 and len(timings) == (wire_bytes + 127) // 128, ("ready MATCH stream", timings)
    # The lobby streams: 80 rows with the longest names MATCH accepts (5.6 KB) all arrive.
    names = [b"0|" + (b"U%02d" % i) * 7 for i in range(80)]
    rows = b",".join(b'{"device":"%016x","name":"%s","address":{"ip":"192.0.2.1","port":1}}' % (i + 10, n)
                     for i, n in enumerate(names))
    got, result, reply = lobby(b'{"peers":[%s]}' % rows)
    assert result == 1 and machine.memory[reply + 2] == 1 and machine.memory[reply + 3] == 80, (result, len(got))
    assert got == [(b"%016x" % (i + 10), n) for i, n in enumerate(names)]
    result, reply = http(b'{"error":"peer_busy"}', b"409 Conflict")
    assert result == 1 and word(reply) == 409 and machine.memory[reply + 2] == 4
    # 255 is -1: a late error invalidates even the peers already delivered by the stream.
    minimum_rows = b'{"device":"000000000000000a","name":"Ada"}'
    provisional = [(b"000000000000000a", b"Ada")]
    for body, expected in ((b'{"peers":[],}', []), (b'{"peers":[{}]}', []),
                           (b'{"peers":[%s]}false' % minimum_rows, provisional),
                           (b'{"peers":[%s,{"device":"ffffffffffffffff","unknown":[1,]}]}' % minimum_rows, provisional),
                           (pair % b'"x":' + b"[" * 8 + b"0" + b"]" * 8 + b",", [])):
        got, result, reply = lobby(body)
        assert got == expected, (body, got)
        assert result == 255 and machine.memory[reply + 3] == 0, body
    deepest = pair % (b'"x":' + b'{"a":' * 7 + b"0" + b"}" * 7 + b",")  # objects take the most stack
    result, reply = http(deepest)
    assert result == 1 and machine.memory[reply + 2] == 2
    run("_match_api_close")
    wire["data"], wire["at"] = b"HTTP/1.1 200 OK\r\n\r\n" + b" " * 1537, 0
    assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
    assert poll_reply()[0] == 255
    wire["data"], wire["at"] = b"", 0
    assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 43)) == 0
    assert run("_match_api_poll") == 0
    wire["data"] = b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}"
    result, reply = poll_reply()
    assert result == 1 and machine.memory[reply + 2] == 3, "overflow poisoned the next HTTP response"
    # A chunk size that would wrap 16 bits is refused, not read as a smaller one.
    for body, expected in ((b"2\r\n{}\r\n0\r\n\r\n", 1), (b"00000002\r\n{}\r\n0\r\n\r\n", 1), (b"2\r\n{}\r\n10000\r\n\r\n", 255),
                           (b"100002\r\n{}\r\n0\r\n\r\n", 255), (b"8000\r\n{}\r\n0\r\n\r\n", 255)):
        run("_match_api_close")
        wire["data"], wire["at"] = b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" + body, 0
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        assert poll_reply()[0] == expected, ("chunk size", body)
    # A-06: ignored HTTP headers > 127 bytes do not break subsequent headers or body.
    run("_match_api_close")
    wire["data"], wire["at"] = b"HTTP/1.1 200 OK\r\nX-Ignored: " + b"x" * 160 + b"\r\nContent-Length: 2\r\n\r\n{}", 0
    assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
    result, reply = poll_reply()
    assert result == 1 and word(reply) == 200 and machine.memory[reply + 2] == 3
    # A-07: POLLIN | POLLHUP with spxn_recv == 0 finishes raw-until-close and fails truncated Content-Length.
    wire["eof_flags"] = 6  # SPXN_POLLIN | SPXN_POLLHUP
    for wire_data, expected_result, expected_type in (
        (b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n{}", 1, 3),
        (b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + b" " * 40 + b"{}", 1, 3),
        (b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n{}", 255, 4),
    ):
        run("_match_api_close")
        wire["data"], wire["at"] = wire_data, 0
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        result, reply = poll_reply()
        assert result == expected_result and machine.memory[reply + 2] == expected_type, (wire_data, result)
    wire["eof_flags"] = 0
    touched = [i for i, byte in enumerate(machine.memory[STACK_FLOOR:STACK_TOP]) if byte != 0xA5]
    stack = STACK_BYTES - min(touched)
    assert stack < 256, ("parser stack", stack)
    return stack, {"wire_bytes": wire_bytes, "pumps": len(timings),
                   "first_poll_t_states": timings[0], "peak_poll_t_states": max(timings)}


def codec_test():
    """hex_value on every byte, decimal_digits across the range and day_time on edges and a
    sample against the T-35 / and % formula, in the linked Z80 code."""
    machine = stubbed_client()
    for value in range(256):
        call(machine, "_hex_value", value)
        char = chr(value)
        expected = int(char, 16) if char in "0123456789abcdefABCDEF" else 255
        assert machine.hl & 255 == expected, ("hex_value", value)
    for value in [*range(0, 1100), *range(1100, 65536, 97), 9999, 10000, 59999, 65534, 65535]:
        machine.set_memory_block(0x2200, b"#" * 8)
        call(machine, "_decimal_digits", stack_args=struct.pack("<HH", 0x2201, value))
        text = str(value).encode()
        assert machine.hl == 0x2201 + len(text), ("decimal_digits end", value)
        assert bytes(machine.memory[0x2200:0x2208]) == b"#" + text + b"\0" + b"#" * (6 - len(text)), value
    state = 2463534242
    sample = [0, 1, 3, 4, 127, 128, 86399, 86400, 65535, 65536, 0x7FFFFF, 0x800000, 0xFFFFFFFF, 0xFFFFFFFC, 2085978496]
    while len(sample) < 400:
        state ^= (state << 13) & 0xFFFFFFFF; state ^= state >> 17; state ^= (state << 5) & 0xFFFFFFFF
        sample.append(state)
    for offset in (-720, 0, 345, 840):
        for seconds in sample:
            call(machine, "_day_time", stack_args=struct.pack("<IHH", seconds, offset * 15 % 21600, 0x2300))
            wall = (seconds % 86400 + 86400 + offset * 60) % 86400
            expected = bytes((wall // 3600, wall // 60 % 60, wall % 60))
            assert bytes(machine.memory[0x2300:0x2303]) == expected, ("day_time", seconds, offset)
    # codec.asm's serial_pack and serial_text: exactly 16 lowercase digits, then NUL.
    for text in ["0123456789abcdef", "fedcba9876543210", "0" * 16, "f" * 16, *(f"{state * k & (2**64 - 1):016x}" for k in range(1, 40))]:
        machine.set_memory_block(0x2200, text.encode() + b"\0"); machine.set_memory_block(0x2280, b"\xEE" * 9)
        call(machine, "_serial_pack", stack_args=struct.pack("<HH", 0x2200, 0x2280))
        assert machine.hl & 255 == 1 and bytes(machine.memory[0x2280:0x2289]) == bytes.fromhex(text) + b"\xEE", text
        machine.set_memory_block(0x2300, b"#" * 18)
        call(machine, "_serial_text", stack_args=struct.pack("<HH", 0x2280, 0x2300))
        assert bytes(machine.memory[0x2300:0x2312]) == text.encode() + b"\0#", text
    for text in [b"0123456789abcdeF", b"0123456789ABCDEF", b"0123456789abcde", b"0123456789abcdef0",
                 b"0123456789abcdeg", b"/123456789abcdef", b":123456789abcdef", b"`123456789abcdef", b""]:
        machine.set_memory_block(0x2200, text + b"\0")
        call(machine, "_serial_pack", stack_args=struct.pack("<HH", 0x2200, 0x2280))
        assert machine.hl & 255 == 0, text
    call(machine, "_serial_pack", stack_args=struct.pack("<HH", 0, 0x2280)); assert machine.hl & 255 == 0


def renamed_history_test():
    """A longer current nickname cannot truncate an already stored full first row."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "A", favorite=1); key(machine, 13)
    receive(machine, 0, 1, "x" * 37)
    assert history(machine, 0) == [b"> " + b"X" * 37]
    receive(machine, 0, 2, "Hello")
    peer(machine, 0, "Z123456789ab", favorite=1)
    cache = TABLE["_chat_cache"]
    expected = b"Z < " + b"X" * 37
    assert bytes(machine.memory[cache + 43:cache + 84]).rstrip() == b"Z123456789AB < HELLO"
    assert bytes(machine.memory[cache:cache + 41]) == expected
    pixels = sorted(a for a in cells(5, 5, 1, 22) if a < 0x5800)
    before = bytes(machine.memory[a] for a in pixels)
    reads = machine.history_reads
    call(machine, "_ui_key", ord("3"))
    assert machine.history_reads == reads, "renamed chat theme change read history"
    assert bytes(machine.memory[a] for a in pixels) == before
    assert bytes(machine.memory[cache:cache + 41]) == expected
    call(machine, "_ui_render", 16)
    assert bytes(machine.memory[cache:cache + 41]) == expected


def overlay_switch_test():
    """Switching between OVL_PANELS, OVL_MATCH and OVL_SAVED preserves _ovl_match_bss and pixels."""
    m = stubbed_client()
    code = (BUILD / "OuijaZX_CODE.bin").read_bytes()
    addr = TABLE["_saved_load_all"]
    m.set_memory_block(addr, code[addr - TABLE["__crt_org_code"]:addr - TABLE["__crt_org_code"] + 8])
    m.sdk_stubs = {
        TABLE["_spxf_select_slot"]: (lambda: setattr(m, "hl", 0), 2),
        TABLE["_spxn_rom_error_clear"]: (lambda: setattr(m, "hl", 0), 2),
        TABLE["_spxf_open"]: (lambda: setattr(m, "hl", 0xFFFF), 8),
        TABLE["_spxn_rom_error"]: (lambda: setattr(m, "hl", 2), 2),
    }
    for stub_addr in m.sdk_stubs:
        m.set_breakpoint(stub_addr)
    call(m, "_app_init"); ready(m)
    assert m.memory[TABLE["_overlay_current"]] == 0xFF
    match, saved, panels = ((BUILD / f"ovl_{name}.bin").read_bytes() for name in ("match", "saved", "panels"))

    def slot(start, end):
        return bytes(m.memory[TABLE["_overlay_slot"] + start:TABLE["_overlay_slot"] + end])

    tail = slot(len(panels), 3840)  # Scratch can still contain boot-catalogue bytes.
    menu_choose(m, 5, 0)
    assert m.memory[TABLE["_overlay_current"]] == 2
    assert slot(0, 3840) == panels + tail, "the copy ran past the overlay"
    expect_pixels(m, text_reference("EDIT         OPEN OR CLOSE MENU", 16, 48))

    tail = slot(len(match), 3840)
    call(m, "_match_api_request_buffer")
    assert slot(0, 3840) == match + tail
    assert m.memory[TABLE["_overlay_current"]] == 0
    req = m.hl
    assert TABLE["_ovl_match_bss"] <= req < TABLE["_ovl_match_bss"] + 768
    m.set_memory_block(req, b"MATCH_PERSIST")

    tail = slot(len(saved), 3840)
    call(m, "_saved_load_all")
    assert (m.l, m.memory[TABLE["_overlay_current"]]) == (1, 1)
    # A switch copies the overlay's own bytes: what the longer one left after them stays.
    assert slot(0, 3840) == saved + tail

    tail = slot(len(match), 3840)
    call(m, "_match_api_request_buffer")
    assert slot(0, 3840) == match + tail
    assert m.memory[TABLE["_overlay_current"]] == 0 and m.hl == req
    assert bytes(m.memory[req:req + 13]) == b"MATCH_PERSIST", "overlay swap corrupted _ovl_match_bss"
    call(m, "_match_api_reply")
    assert m.memory[TABLE["_overlay_current"]] == 0

    tail = slot(len(panels), 3840)
    call(m, "_app_key", 6)  # Help -> About reloads OVL_PANELS and draws the About card
    assert m.memory[TABLE["_overlay_current"]] == 2 and m.memory[TABLE["_saved_list"]] == 4
    assert slot(0, 3840) == panels + tail
    expect_pixels(m, text_reference("APP MESSENGER FOR SPECTRANEXT", (3 + (41 - 29) // 2) * 4, 56))


def title_reference(local, peer_name=None):
    text = local + ("   " + peer_name if peer_name else "")
    result = text_reference(text.upper().ljust(27), 8, 24)
    if peer_name:
        # Original 48K character 38, centered in a 12-pixel gap.
        x = 8 + len(local) * 4 + 2
        for y, bits in enumerate(bytes.fromhex("10 28 10 2a 44 3a"), 25):
            for i in range(8):
                result[x + i, y] = (bits >> (7 - i)) & 1
    return result


def duplicate_nick_test():
    from test_v40 import row_slot
    m = stubbed_client()
    call(m, "_app_init"); ready(m)

    def shown(slot, text):
        settle_lobby(m)
        row = 5 + [row_slot(m, i) for i in range(12)].index(slot)
        expect_pixels(m, text_reference(text.ljust(12), 200, row * 8))

    peer(m, 0, "Alex")
    shown(0, "ALEX")
    peer(m, 1, "aLeX ")
    shown(0, "ALEX\x7f0A"); shown(1, "ALEX\x7f0B")
    key(m, 10)
    assert m.memory[TABLE["_selected"]] == 1
    # Observe the slot passed by ENTER through the normal application entry.
    m.set_memory_block(TABLE["_net_request"], bytes.fromhex("7d3200212e01c9"))
    m.memory[0x2100] = 255
    key(m, 13)
    assert m.memory[0x2100] == 1
    call(m, "_peer_serial", 1)
    assert bytes(m.memory[m.hl:m.hl + 16]) == b"000000000000000b"
    link(m, 1)
    expect_pixels(m, title_reference("Ignacio", "ALEX\x7f0B"))
    call(m, "_app_request", 0)
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Alex\x7f0A wants to chat"
    for _ in range(8): call(m, "_ui_tick")
    expect_footer(m, "ALEX\x7f0A WANTS TO CHAT")
    tag = TABLE["_ikkle_packed"] + 68 * 2
    assert bytes(m.memory[tag:tag + 2]) == bytes.fromhex("0200")
    peer(m, 0, "Ada")
    shown(0, "ADA"); shown(1, "ALEX")
    expect_pixels(m, title_reference("Ignacio", "ALEX"))
    peer(m, 0, "Ignacio")
    shown(0, "IGNACIO\x7f0A")
    m.set_memory_block(0x2400, b"Alex" + bytes(1))
    call(m, "_app_store_name", 0x2400)
    call(m, "_ui_render", 3)
    shown(0, "IGNACIO"); shown(1, "ALEX\x7f0B")
    peer(m, 0, "LongNickname"); peer(m, 1, "LONGNICKNAME")
    shown(0, "LONGNICKN\x7f0A"); shown(1, "LONGNICKN\x7f0B")
    call(m, "_contacts_forget", 0)
    call(m, "_ui_render", 3)
    shown(1, "LONGNICKNAME")
    peer(m, 1, "Alex"); peer(m, 0, "ALEX"); peer(m, 2, "Alex.0A")
    shown(0, "ALEX\x7f0A"); shown(2, "ALEX.0A")
    assert FONT[-3:] == bytes.fromhex("000400")
    assert all(FONT[-3:] != FONT[i:i + 3] for i in range(0, len(FONT) - 3, 3))
    return ["duplicate nicks: distinct lobby pixels, selected request serial, request notice and chat title; local name, rename, forgetting and 12-column limit"]


def chat_title_test():
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    original_banner = rows(m, 0, 2)
    expect_pixels(m, title_reference("Ignacio"))
    local, remote = "ABCDEFGHIJKL", "ZYXWVUTSRQPO"
    m.set_memory_block(0x2400, local.encode() + b"\0")
    call(m, "_net_set_alias", 0x2400)
    peer(m, 0, remote, favorite=1); key(m, 13); link(m, 0)
    expect_pixels(m, title_reference(local, remote))
    peer(m, 1, "Bea"); key(m, 3); key(m, 10)
    assert m.memory[TABLE["_selected"]] == 1 and m.memory[TABLE["_view"]] == 0
    expect_pixels(m, title_reference(local, remote))
    key(m, 13); link(m, 1)
    expect_pixels(m, title_reference(local, "Bea"))
    peer(m, 1, "Jo")
    expect_pixels(m, title_reference(local, "Jo"))
    menu_choose(m, 4, 0)
    expect_pixels(m, text_reference("SETTINGS".ljust(27), 8, 24))
    key(m, 3)
    expect_pixels(m, title_reference(local, "Jo"))
    call(m, "_app_action", 7)  # CLOSE returns to the lobby
    expect_pixels(m, title_reference(local))
    assert rows(m, 0, 2) == original_banner
    return ["local name in lobby, both names with the ROM ampersand in the open chat; selection, rename, panels and close"]


def settings_name_test():
    """The real name editor keeps pending settings, requests and retryable edits intact."""
    m = stubbed_client()
    stores, requests = [], []
    fail = [False]
    m.set_memory_block(TABLE["_name"], b"Ignacio\0".ljust(13, b"\0"))

    def store():
        text = cstring(bytes(m.memory[m.hl:m.hl + 14]))
        assert len(text) <= 12 and b'"' not in text and b"\\" not in text
        stores.append(text)
        if not fail[0]:
            m.set_memory_block(TABLE["_name"], (text or b"CartName").ljust(13, b"\0"))
        m.hl = 0 if fail[0] else 1

    m.sdk_stubs = {
        TABLE["_app_store_name"]: (store, 2),
        TABLE["_net_request"]: (lambda: (requests.append(m.l), setattr(m, "hl", 1)), 2),
    }
    for addr in m.sdk_stubs:
        m.set_breakpoint(addr)
    call(m, "_app_init"); ready(m); peer(m, 0, "Ada")
    menu_choose(m, 4, 0)
    expect_pixels(m, text_reference("UTC+01", 64, 40))
    expect_pixels(m, text_reference("SPCTNX", 64, 48))
    expect_pixels(m, text_reference("ONLINE", 64, 56))
    expect_pixels(m, text_reference("ALL", 64, 64))
    expect_pixels(m, text_reference("ON", 64, 72))
    expect_pixels(m, text_reference("IGNACIO", 64, 80))
    expect_pixels(m, text_reference(PANEL_SERVICE, 64, 104))
    key(m, 13)  # pending timezone change
    for _ in range(5): key(m, 10)
    expect_pixels(m, text_reference("> NAME      IGNACIO", 16, 80))
    key(m, 13)
    expect_pixels(m, text_reference("IGNACIO_", 64, 80))
    for text, row, scan in (("LEAVE EMPTY TO USE CARTRIDGE NAME", 15, 3),
                            ("ENTER: SAVE   BREAK: CANCEL", 16, 1)):
        expect_ikkle(m, text, (41 - len(text)) // 2 + 3, row, scan=scan)
    expect_pixels(m, {(x, y): 0 for x in range(16, 168) for y in range(112, 120)})
    m.set_memory_block(0x2400, b"Active notice\0")
    call(m, "_ui_notify_now", 0x2400)
    writes = set()

    def record(address, value):
        if 0x4000 <= address < 0x5b00:
            writes.add(address)
        m.memory[address] = value

    m.mark_addrs(0x4000, 0x1B00, m.WRITE_MARK)
    m.set_write_callback(record)
    for code, value in ((ord("X"), "IGNACIOX_"), (12, "IGNACIO_")):
        writes.clear()
        call(m, "_app_key", code)
        assert writes and writes <= cells(10, 10, 1, 22), "NAME edited outside its row"
        expect_pixels(m, text_reference(value, 64, 80))
    m.unmark_addrs(0x4000, 0x1B00, m.WRITE_MARK)
    key(m, "X"); key(m, 3)
    assert not stores and m.memory[TABLE["_saved_list"]] == 5 and not m.memory[TABLE["_app_facts"] + 17]
    expect_pixels(m, text_reference("IGNACIO", 64, 80))
    key(m, 13)
    for _ in range(7): key(m, 12, raw=True)
    for k in (34, 92, 127, 7, 9): key(m, k, raw=True)
    expect_pixels(m, text_reference("_", 64, 80))
    assert m.memory[TABLE["_app_facts"] + 17] == 1 and m.memory[TABLE["_saved_list"]] == 5
    call(m, "_app_request", 0)
    assert not m.memory[TABLE["_ask_on"]] & 1
    key(m, "y")
    assert not requests
    expect_pixels(m, text_reference("Y_", 64, 80))
    key(m, 12, raw=True)
    for ch in "ABCDEFGHIJKLM": key(m, ch)
    expect_pixels(m, text_reference("ABCDEFGHIJKL_", 64, 80))
    assert m.memory[TABLE["_app_facts"] + 17] == 13
    fail[0] = True; key(m, 13)
    assert stores == [b"ABCDEFGHIJKL"] and m.memory[TABLE["_app_facts"] + 17] == 13
    expect_pixels(m, text_reference("ABCDEFGHIJKL_", 64, 80))
    fail[0] = False; key(m, 13)
    assert stores == [b"ABCDEFGHIJKL"] * 2 and not m.memory[TABLE["_app_facts"] + 17]
    assert m.memory[TABLE["_app_facts"] + 15], "saving a name cleared pending SETTINGS"
    expect_pixels(m, text_reference("> NAME      ABCDEFGHIJKL", 16, 80))
    key(m, 13)
    for _ in range(12): key(m, 12, raw=True)
    key(m, 13)
    assert stores[-1] == b"" and not m.memory[TABLE["_app_facts"] + 17]
    expect_pixels(m, text_reference("CARTNAME", 64, 80))
    key(m, 13); key(m, 27, raw=True)
    assert m.memory[TABLE["_saved_list"]] == 5 and not m.memory[TABLE["_app_facts"] + 17]
    key(m, 10)
    assert m.memory[TABLE["_saved_index"]] == 6
    expect_pixels(m, text_reference("> SAVE", 16, 88))
    key(m, 13)
    assert m.memory[TABLE["_saved_index"]] == 5 and not m.memory[TABLE["_app_facts"] + 15]
    key(m, 3)
    assert m.memory[TABLE["_ask_on"]] & 1
    key(m, 7)
    assert m.memory[TABLE["_ui_menu_visible"]] and not m.memory[TABLE["_ask_on"]] & 1
    key(m, "y")
    assert not requests
    key(m, 7)
    assert m.memory[TABLE["_ask_on"]] & 1
    key(m, "y")
    assert requests == [0] and not m.memory[TABLE["_ask_on"]] & 1
    return ["SETTINGS: aligned values, two compact NAME hints, typing and Delete only write the NAME row, bounded ASCII input, cancel/retry/empty alias and independent saves"]


def sound_settings_test():
    """Verify beeper cues, border bits, 4-tab CONFIG (SETTINGS + SOUNDS + SAVE + BREAK revert), BUSY, and OVL_MATCH reentrancy."""
    m = stubbed_client()
    fe_writes = []
    m.set_output_callback(lambda port, val: fe_writes.append(val) if (port & 0xFF) == 0xFE else None)
    save_calls = []
    call(m, "_saved_config")
    cfg_addr = m.hl
    m.sdk_stubs = {
        TABLE["_saved_save_config"]: (lambda: (
            save_calls.append(bytes(m.memory[m.hl:m.hl + 6])),
            m.set_memory_block(cfg_addr, bytes(m.memory[m.hl:m.hl + 6])),
            setattr(m, "hl", 1),
        ), 2),
    }
    m.set_breakpoint(TABLE["_saved_save_config"])
    call(m, "_app_init"); ready(m)
    for event in range(5):
        fe_writes.clear()
        call(m, "_sound_play", event, iff=event & 1)
        assert fe_writes and any(v & 0x10 for v in fe_writes)
        assert all((v & 7) == 0 for v in fe_writes), ("border changed in theme 1", fe_writes)
        assert (fe_writes[-1] & 0x10) == 0, "speaker bit stayed high"

    call(m, "_ui_key", ord("4"))  # ALTOX sets border 7
    fe_writes.clear()
    call(m, "_sound_play", 2)
    assert fe_writes and all((v & 7) == 7 for v in fe_writes) and (fe_writes[-1] & 0x10) == 0
    call(m, "_ui_key", ord("1"))

    # SETTINGS tab: TIMEZONE, THEME, STARTUP, FILTER, LOGO, NAME, SERVICE + conditional SAVE.
    menu_choose(m, 4, 0)
    assert m.memory[TABLE["_saved_list"]] == 5 and m.memory[TABLE["_saved_index"]] == 0
    expect_pixels(m, text_reference("> TIMEZONE  UTC+01", 16, 40))
    expect_pixels(m, text_reference("  LOGO      ON", 16, 72))
    expect_pixels(m, text_reference("  SERVICE   " + PANEL_SERVICE, 16, 104))
    key(m, 13)  # UTC+01 -> UTC+02; makes cfg_dirty -> reveals SAVE at display row 6
    expect_pixels(m, text_reference("> TIMEZONE  UTC+02", 16, 40))
    expect_pixels(m, text_reference("  SAVE", 16, 88))
    assert not save_calls
    key(m, 10); key(m, 13)  # THEME -> TERMNL live preview
    assert m.memory[TABLE["_current_theme"]] == 2
    key(m, 3)  # BREAK keeps TERMNL and UTC+02 for the session, unsaved (user decision 2026-12-07)
    assert m.memory[TABLE["_current_theme"]] == 2 and not save_calls
    menu_choose(m, 4, 0)
    expect_pixels(m, text_reference("> TIMEZONE  UTC+02", 16, 40))
    expect_pixels(m, text_reference("  SAVE", 16, 88))

    # SOUNDS tab: toggle cues without XFS write until SAVE; SOUNDS is on exactly when a category is
    key(m, 6)
    assert m.memory[TABLE["_saved_list"]] == 6 and m.memory[TABLE["_saved_index"]] == 0
    expect_pixels(m, text_reference("> SOUNDS            ON", 16, 40))
    key(m, 10)
    fe_writes.clear()
    key(m, 13)  # turn off CONNECT / DISCNT
    assert not fe_writes and not save_calls
    expect_pixels(m, text_reference("> CONNECT / DISCNT  OFF", 16, 48))
    call(m, "_sound_play", 0); assert not fe_writes
    call(m, "_sound_play", 4); assert fe_writes

    key(m, 11); fe_writes.clear(); key(m, 13)  # SOUNDS off switches every category off
    assert not fe_writes
    expect_pixels(m, text_reference("> SOUNDS            OFF", 16, 40))
    expect_pixels(m, text_reference("  NEW MESSAGES      OFF", 16, 72))
    for event in range(5):
        call(m, "_sound_play", event)
    assert not fe_writes

    key(m, 10); key(m, 10); key(m, 13)  # CHAT REQUESTS on switches SOUNDS on and previews
    assert fe_writes and (fe_writes[-1] & 0x10) == 0
    expect_pixels(m, text_reference("  SOUNDS            ON", 16, 40))
    expect_pixels(m, text_reference("> CHAT REQUESTS     ON", 16, 56))
    expect_pixels(m, text_reference("  NEW MESSAGES      OFF", 16, 72))
    key(m, 13)  # the last category off switches SOUNDS off
    expect_pixels(m, text_reference("  SOUNDS            OFF", 16, 40))
    fe_writes.clear(); key(m, 11); key(m, 11); key(m, 13)  # SOUNDS on restores every category and previews
    assert fe_writes and (fe_writes[-1] & 0x10) == 0 and not save_calls
    call(m, "_ui_render", 16)
    expect_pixels(m, text_reference("  NEW MESSAGES      ON", 16, 72))

    # Persist the session values via the SAVE row in SETTINGS (UTC+02, TERMNL; one XFS call)
    key(m, 8); key(m, 10); key(m, 10); key(m, 10); key(m, 10)
    key(m, 13)  # LOGO OFF stays in RAM until SAVE
    expect_pixels(m, text_reference("> LOGO      OFF", 16, 72))
    assert not save_calls
    key(m, 3); menu_choose(m, 4, 0)
    expect_pixels(m, text_reference("  LOGO      OFF", 16, 72))
    for _ in range(6):
        key(m, 10)
    key(m, 13)
    assert len(save_calls) == 1 and save_calls[0] == bytes([0x1F, 2, 2, 0, 0, 1])
    assert m.memory[TABLE["_saved_index"]] == 5
    key(m, 11)  # NAME precedes SAVE; return to LOGO
    key(m, 13)  # saved OFF -> ON is an unsaved change too
    expect_pixels(m, text_reference("> LOGO      ON", 16, 72))
    assert m.memory[TABLE["_app_facts"] + 15]
    key(m, 3)
    call(m, "_ui_key", ord("1"))

    # STATUS > BUSY with active peer link + net_poll must not hang
    peer(m, 0, "Ada"); key(m, 13)
    menu_choose(m, 0, 2)
    call(m, "_contacts_local"); assert m.l == 2
    call(m, "_app_pump"); call(m, "_app_pump")
    expect_pixels(m, {k: v for k, v in text_reference("    BUSY", 52 * 4, 7).items() if k[1] >= 8})

    # Overlay reentrancy guard: incoming UDP message during spxn_send_idle with CONFIG open keeps OVL_MATCH active
    menu_choose(m, 4, 0)
    assert m.memory[TABLE["_saved_list"]] == 5 and m.memory[TABLE["_overlay_current"]] == 2
    m.set_memory_block(TABLE["_spxtls_connect"], bytes.fromhex("210000c9"))
    m.set_breakpoint(TABLE["_spxn_send_all"])
    idle_ran = [False]

    def on_send_idle():
        if not idle_ran[0]:
            idle_ran[0] = True
            saved_sp = m.sp
            saved_pc = m.pc
            saved_ix = m.ix
            saved_iy = m.iy
            saved_ticks = m.ticks_to_stop
            saved_halted = getattr(m, "halted", False)
            saved_stub = bytes(m.memory[0x1000:0x1010])
            saved_stack = bytes(m.memory[saved_sp:STACK_TOP])
            assert m.memory[TABLE["_overlay_current"]] == 0
            call(m, "_app_receive", stack_args=struct.pack("<BHH", 0, 99, 0x2400))
            assert m.memory[TABLE["_overlay_current"]] == 0, "OVL_MATCH was overwritten during CONFIG send_idle"
            m.set_memory_block(0x1000, saved_stub)
            m.set_memory_block(saved_sp, saved_stack)
            m.pc, m.sp, m.ix, m.iy = saved_pc, saved_sp, saved_ix, saved_iy
            m.ticks_to_stop = saved_ticks
            if hasattr(m, "halted"):
                m.halted = saved_halted
        m.hl = 0

    m.sdk_stubs[TABLE["_spxn_send_all"]] = (on_send_idle, 8)
    m.set_memory_block(0x2400, b"idle msg\0")
    m.set_memory_block(0x2300, b'{"service":"s","device":"0","address":{"ip":"1.2.3.4","port":1}}\0')
    m.set_memory_block(0x2380, b"inst1\0")
    args = struct.pack("<HHH", 0x2300, 0x2380, 1)
    m.set_memory_block(0x1000, b"\xcd" + TABLE["_match_api_start"].to_bytes(2, "little"))
    m.pc, m.sp = 0x1000, (STACK_TOP - len(args)) & 0xFFFF
    m.set_memory_block(m.sp, args)
    m.ix, m.iy, m.ticks_to_stop = 0x1234, 0x5678, 5_000_000
    while True:
        ev = m.run()
        assert not ev & m._TICKS_LIMIT_HIT
        if ev & m._BREAKPOINT_HIT:
            if m.pc == 0x1003:
                break
            action, drop = m.sdk_stubs[m.pc]
            ret_to = m.memory[m.sp] | (m.memory[m.sp + 1] << 8)
            action()
            m.sp += drop
            m.pc = ret_to
    assert m.l == 0 and idle_ran[0] and (m.sp, m.ix, m.iy) == ((STACK_TOP - len(args)) & 0xFFFF, 0x1234, 0x5678)
    assert m.memory[TABLE["_overlay_current"]] == 0, "OVL_MATCH was overwritten during CONFIG send_idle"
    return ["1-bit beeper, 4-tab CONFIG (SETTINGS/SOUNDS + SAVE/BREAK), BUSY and overlay reentrancy guard"]


def menu_focus_test():
    """Moving between root tabs must never highlight a third tab, even briefly."""
    machine = stubbed_client()
    call(machine, "_app_init")
    ready(machine)
    rail = cells(23, 23)
    changes = []

    def record(address, value):
        if machine.memory[address] != value:
            changes.append((address, value))
        machine.memory[address] = value

    for address in rail:
        machine.mark_addrs(address, 1, machine.WRITE_MARK)
    machine.set_write_callback(record)
    for theme in "1234":
        call(machine, "_ui_key", ord(theme))
        menu_open(machine, 0)
        for direction in ("8", "5"):
            for _ in range(6):
                old = machine.memory[TABLE["_ui_menu_focus"]]
                changes.clear()
                key(machine, direction)
                new = machine.memory[TABLE["_ui_menu_focus"]]
                assert new == (old + (1 if direction == "8" else -1)) % 6
                moving = cells(23, 23, 1 + 5 * old, 6 + 5 * old)
                moving |= cells(23, 23, 1 + 5 * new, 6 + 5 * new)
                assert changes and all(a in moving and v == machine.memory[a] for a, v in changes), (
                    "transient menu highlight", theme, old, new, changes)
        key(machine, 3)


def menu_pixels_test():
    """Selected tabs actually roll their action text into the bottom rail."""
    machine = stubbed_client()
    call(machine, "_app_init")
    ready(machine)
    peer(machine, 0, "Ada", favorite=0)
    from test_v40 import pixels, open_menu_pixels

    def rail():
        return pixels(bytes(machine.memory[0x4000:0x5B00]))[184 * 256 :]

    root = open_menu_pixels((ROOT / "assets/ui-v40.screen").read_bytes())
    assert not any(rail()), "menu visible before EDIT"
    menu_open(machine, 0)
    assert rail() == root, "EDIT must show the v40 labels with STATUS selected"
    key(machine, "7")
    expect_ikkle(machine, " BUSY ", 4, 23, scan=2)
    key(machine, "6")
    expect_ikkle(machine, "DISCNT", 4, 23, scan=2)
    key(machine, "8")
    # Focus ink is the bar's paper, so the cursor lines read as cyan (user decision 2026-12-07).
    assert bytes(machine.memory[0x5AE6:0x5AEB]) == bytes([0x4D]) * 5, (
        "USER is not highlighted"
    )
    call(machine, "_app_key", 13)
    assert rolling(machine), "the label roll must be asynchronous, one phase per frame"
    pumps = machine.memory[0x2100]
    while rolling(machine):
        call(machine, "_app_pump")
    assert machine.memory[0x2100] != pumps, "menu roll frames did not pump network"
    expect_ikkle(machine, "ADDFAV", 14, 23, scan=2)
    active = rail()
    call(machine, "_ui_render", 16)
    assert rail() == active, "redraw lost the current action"
    assert (
        machine.memory[TABLE["_ui_menu_focus"]] == 1
        and machine.memory[TABLE["_ui_menu_visible"]] == 1
    )
    key(machine, 7)
    assert not any(rail()), "EDIT must conceal the whole row"
    key(machine, 7)
    assert machine.memory[TABLE["_ui_menu_focus"]] == 0 and rail() == root
    key(machine, "5")
    assert machine.memory[TABLE["_ui_menu_focus"]] == 5
    key(machine, 3)
    assert not any(rail()), "BREAK must conceal the whole row"


def connection_card_test():
    m = stubbed_client()
    call(m, "_app_init")
    expect_ikkle(m, "OFFLINE. STATUS > ONLINE RETRIES".rjust(40), 3, 18)
    # The first frame must already be readable when the cartridge identity call begins.
    def identify():
        expect_pixels(m, text_reference(f"OUIJA! V{cold.version().upper()}", 16, 56))
        expect_pixels(m, text_reference("1/3  CHECKING IDENTITY AND LISTS", 16, 96))
        m.hl = 0x2400
    m.sdk_stubs = {TABLE["_net_identify"]: (identify, 2)}
    m.set_breakpoint(TABLE["_net_identify"])
    call(m, "_app_connect")
    phases = ("1/3  CHECKING IDENTITY AND LISTS", "2/3  FINDING PUBLIC ADDRESS",
              "3/3  JOINING THE LOBBY", "RETRYING LOBBY CONNECTION")
    for phase, text in enumerate(phases, 1):
        if phase != 1:
            call(m, "_app_lobby_phase", phase)
        expect_pixels(m, text_reference(f"OUIJA! V{cold.version().upper()}", 16, 56))
        # The lines under the name start in its column (user decision 2026-12-08).
        expect_pixels(m, text_reference("SPECTRANEXT MESSENGER", 16, 64))
        expect_pixels(m, text_reference("(C) 2026 M. IGNACIO MONGE GARCIA", 16, 72))
        expect_pixels(m, text_reference(text.ljust(32), 16, 96))
        assert m.memory[TABLE["_status_led"]] == 3, "the header shows a connection step as a state"
        expect_ikkle(m, "CONNECTING. EDIT OPENS MENU".rjust(40), 3, 18)
        if phase == 3:
            snapshot(m, "ui-lobby-joining")
    m.set_memory_block(0x2400, b"No MATCH reply; retrying" + bytes(1))
    call(m, "_app_disconnect", 0x2400)
    for _ in range(8):
        call(m, "_ui_tick")
    expect_ikkle(m, "NO MATCH REPLY; RETRYING".rjust(40), 3, 18)
    call(m, "_app_connect")
    ready(m)
    for _ in range(250):
        call(m, "_ui_tick")
    expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(40), 3, 18)
    call(m, "_app_lobby_phase", 4)  # MATCH can drop after accepting an empty lobby.
    expect_ikkle(m, "CONNECTING. EDIT OPENS MENU".rjust(40), 3, 18)
    ready(m)
    expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(40), 3, 18)
    for row in (7, 8, 9, 12):
        expect_pixels(m, text_reference(" " * 34, 20, row * 8))
    peer(m, 0, "Ada", favorite=1)
    expect_ikkle(m, "\x80\x81 SELECT. EDIT OPENS MENU".rjust(40), 3, 18)
    key(m, 13)
    for char in "private draft":
        key(m, char)
    expect_ikkle(m, "ENTER SENDS. BREAK CONTACTS".rjust(40), 3, 18)
    panel = rows(m, 5, 16)
    draft = rows(m, 20, 21)
    reads = m.history_reads
    call(m, "_app_lobby_phase", 4)
    assert rows(m, 5, 16) == panel and rows(m, 20, 21) == draft and m.history_reads == reads
    return ["connection card follows checking/STUN/MATCH/retry, clears on ready, preserves live chat; footer follows context and errors"]


def footer_glyph(m, cell):
    return bytes(m.memory[screen_address(cell * 8, 144 + y)] for y in range(8))


def expect_footer(m, text, request=True, *, pinned=False):
    """Only a background request notice has a marker. Pending questions stay legible."""
    from test_v40 import REQUEST_MARKER as question
    start = 43 - len(text)
    cell = (start - 2) >> 1 if request and not pinned else 0
    expect_ikkle(m, text, start, 18)
    expect_pixels(m, {(x, y): 0 for x in range(12, start * 4) for y in range(144, 152) if x >> 3 != cell})
    assert m.memory[TABLE["_notice_glyph"]] == cell, ("glyph cell", text, cell)
    assert not any(attr & 128 for attr in m.memory[0x5A40:0x5A60]), ("footer FLASH", text)
    if cell:
        # The glyph follows the list's blink phase and keeps the bar's base colours.
        assert footer_glyph(m, cell) == (question if m.memory[TABLE["_blink_on"]] else bytes(8)), ("glyph phase", text)
        assert m.memory[0x5A40 + cell] == (m.memory[0x5A40 + 19] & 127), ("glyph attribute", text)
    return cell


def request_notice_test():
    """A background request marks its alias, and selecting it replaces the marker with the question."""
    m = stubbed_client(); call(m, "_app_init"); ready(m)
    peer(m, 0, "Alice", favorite=1); peer(m, 1, "Bob")
    from test_v40 import row_slot
    def ticks(n):
        for _ in range(n): call(m, "_ui_tick")
    def toggle():
        phase = m.memory[TABLE["_blink_on"]]
        for _ in range(25):
            ticks(1)
            if m.memory[TABLE["_blink_on"]] != phase: return
        raise AssertionError("blink did not toggle")
    def same_redraw():
        settle_lobby(m)
        before = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
        assert bytes(m.memory[0x4000:0x5B00]) == before, "request footer redraw differs"
    def in_step(cell):
        # The footer glyph and Bob's lobby mark share one phase.
        row = 5 + [row_slot(m, i) for i in range(12)].index(1)
        assert footer_glyph(m, cell) == bytes(m.memory[screen_address(192, row * 8 + y)] for y in range(8))
    key(m, 7)
    menu = tuple(m.memory[TABLE["_ui_menu_" + part]] for part in ("visible", "focus", "item"))
    call(m, "_app_request", 1); ticks(8)
    assert tuple(m.memory[TABLE["_ui_menu_" + part]] for part in ("visible", "focus", "item")) == menu
    key(m, 7)
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Bob wants to chat"
    assert expect_footer(m, "BOB WANTS TO CHAT") == 12
    for _ in range(2):
        toggle(); expect_footer(m, "BOB WANTS TO CHAT"); in_step(12); same_redraw()
    m.set_memory_block(0x2200, b"Bob wants to chat\0")
    before = bytes(m.memory[0x4000:0x5B00])
    timer = m.memory[TABLE["_notif_timeout"]]
    assert 0 < timer < 250
    call(m, "_ui_request", 0x2200)
    assert bytes(m.memory[0x4000:0x5B00]) == before, "repeated request repainted"
    assert m.memory[TABLE["_notif_timeout"]] == 250
    key(m, 11)  # REQUESTS leads: Bob is above Alice
    assert expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", pinned=True) == 0
    ticks(250)
    for _ in range(2):
        toggle(); expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", pinned=True); same_redraw()
    key(m, "n"); ticks(8)
    expect_footer(m, "REQUEST REJECTED", False)
    key(m, 11); call(m, "_app_request", 1); ticks(8)
    expect_footer(m, "BOB WANTS TO CHAT")
    ticks(250)
    assert not m.memory[TABLE["_notice_glyph"]] and not any(footer_glyph(m, 12)[y] for y in (0, 1, 6, 7)), \
        "unselected request glyph did not expire"
    expect_ikkle(m, "\x80\x81 SELECT. EDIT OPENS MENU".rjust(40), 3, 18)
    same_redraw()
    call(m, "_ui_request", 0x2200); ticks(8)
    # The same alias used as an ordinary notice must release the icon cell too.
    call(m, "_ui_notify", 0x2200); ticks(8)
    expect_footer(m, "BOB WANTS TO CHAT", False)
    # From one character to the 38 that fit: the glyph always sits just left of the text.
    for alias, cell in (("X", 20), ("Al", 19), ("Bob wants to chat", 12), ("A" * 33, 4),
                        ("A long request alias for scrolling", 3), ("A long request alias for scrolling!!!!!", 1)):
        m.set_memory_block(0x2240, alias.encode() + b"\0")
        call(m, "_ui_request", 0x2240); ticks(8)
        assert expect_footer(m, alias[:38]) == cell, alias
        toggle(); expect_footer(m, alias[:38])
    # The slide grows a prefix from the right edge; the glyph walks left ahead of it.
    message = "Enters from the right edge"
    m.set_memory_block(0x2280, message.encode() + b"\0")
    for request in (False, True):
        call(m, "_ui_request" if request else "_ui_notify", 0x2280)
        for shown in (0, 6, 12, 18, 24, 26):
            expect_footer(m, message[:shown], request); ticks(1)
    call(m, "_ui_notify_now", 0x2240)
    expect_footer(m, "A long request alias for scrolling!!!!!", False)
    for theme in (2, 3, 4, 1):
        call(m, "_ui_request", 0x2200); ticks(8)
        call(m, "_ui_key", ord(str(theme)))
        expect_footer(m, "BOB WANTS TO CHAT"); same_redraw()
        toggle(); expect_footer(m, "BOB WANTS TO CHAT"); same_redraw()
        m.set_memory_block(0x2220, b"Other notice\0"); call(m, "_ui_notify", 0x2220); ticks(8)
        expect_footer(m, "OTHER NOTICE", False); same_redraw()
    assert not m.memory[TABLE["_ui_menu_visible"]]
    return ["request footer: right-aligned alias with the glyph just left of 1..38 characters, blink in step with the list, "
            "right-edge slide, repeat preservation, expiry/rejection/ordinary-notice cleanup and four-theme redraw equivalence"]


def neon_loader_test():
    from test_v40 import pixels
    from functools import reduce
    from operator import xor

    origin = TABLE["__crt_org_code"]
    assert all(reduce(xor, block) == 0 for block in _TAP)
    assert _TAP[2][2:12].rstrip() == b"OuijaNeon"
    assert int.from_bytes(_TAP[2][14:16], "little") == origin
    program = _TAP[1][1:-1]
    end = 4 + int.from_bytes(program[2:4], "little")
    assert program[:2] == b"\0\1" and program[4] == 0xEA  # never execute the REM as BASIC
    assert program[end:end+2] == b"\0\x0a" and program[end+4:].startswith(cold.BLACK_SCREEN)
    usr = bytes((cold.RANDOMIZE, cold.USR))
    read, run = usr + b"l", usr + cold._number(origin)
    stage = usr + b"(l+" + cold._number(2) + b")"
    assert program[end+4:].split(b":")[-7:] == [read, run, read, read, stage, read, run + b"\r"]
    reader = program[5:end-1]
    reader_addr = 0x5D10  # relocated along with PROG
    # Exercise both tape positions: BASIC has consumed its own pair, or DEV has just opened the TAP.
    for blocks, trap, present, available in (
        (_TAP[2:], 8, True, 20), (_TAP, 8, True, 20), (_TAP[2:], 0, True, 20),
        (_TAP[2:], 8, True, 1), (_TAP[2:], 8, False, 0),
    ):
        tape = iter(blocks)
        m = z80.Z80Machine()
        m.leave(available)
        initial = (0x80 if present else 0) | trap
        control = initial
        def port_out(port, value):
            nonlocal control
            if port == 0x033B:
                control = value
        m.set_input_callback(lambda port: (control ^ (0x80 if present else 0)) if port == 0x033B else 0xff)
        m.set_output_callback(port_out)
        m.set_memory_block(reader_addr, reader)
        m.set_breakpoint(0x055E)             # after the ROM's white OUT ($FE),A
        m.set_breakpoint(0x1000)
        for header, data in zip(_TAP[2::2], _TAP[3::2]):
            m.set_memory_block(0x5FF0, b"\x00\x10")
            m.pc, m.sp = reader_addr, 0x5FF0
            while m.pc != 0x1000:
                m.ticks_to_stop = 69888
                assert m.run() & m._BREAKPOINT_HIT
                if m.pc == 0x055E:
                    assert control == initial, "last read lost the original tape trap"
                    block = next(tape)
                    assert m.alt_af >> 8 == block[0] and m.alt_af & 1 and m.de == len(block) - 2
                    m.set_memory_block(m.ix, block[1:-1])
                    m.ix += m.de
                    m.de, m.f = 0, 1
                    m.pc = int.from_bytes(m.memory[m.sp:m.sp+2], "little")
                    m.sp += 2
            dest = int.from_bytes(header[14:16], "little")
            assert bytes(m.memory[dest:dest+len(data)-2]) == data[1:-1]
            assert m.sp == 0x5FF2 and m.bc == 0
            if header[2:12].rstrip() == b"OuijaStg":
                m.pc, m.sp = reader_addr + 2, 0x5FF0
                m.ix, m.iy, m.alt_hl = 0x1234, 0x5C3A, 0x2758
                m.iff1 = m.iff2 = 1
                m.ticks_to_stop = 5_000_000
                while m.pc != 0x1000:
                    assert not m.run() & m._TICKS_LIMIT_HIT, hex(m.pc)
                assert (m.ix, m.iy, m.alt_hl, m.sp, m.iff1) == (0x1234, 0x5C3A, 0x2758, 0x5FF2, 1)
                assert not m.paged_in and not m.page_stack and len(m.sram) == min(available, STAGED)
        assert next(tape, None) is None
        if available >= STAGED:
            assert bytes(region(m, ASSETS_PAGE)[:len(ASSETS)]) == ASSETS
            for i, name in enumerate(("match", "saved", "panels")):
                overlay = (BUILD / f"ovl_{name}.bin").read_bytes()
                assert bytes(page(m, OVERLAY_PAGES + i)[:len(overlay)]) == overlay
    # A missing next block returns BASIC's tape error, never a jump into partial data.
    m.pc, m.sp = reader_addr, 0x5FF0
    m.ticks_to_stop = 69888
    assert m.run() & m._BREAKPOINT_HIT and m.pc == 0x055E
    m.pc = int.from_bytes(m.memory[m.sp:m.sp+2], "little")
    m.sp += 2
    m.f &= ~1
    m.set_breakpoint(8)
    assert m.run() & m._BREAKPOINT_HIT and m.pc == 8
    assert m.memory[int.from_bytes(m.memory[m.sp:m.sp+2], "little")] == 0x1A
    # Compare every pixel of each pulse with the approved mark, including its cyan and yellow dots.
    from test_v40 import design_with_subtitle
    from v40_assets import ikkle_font

    def centred(reference):
        frame = bytearray(256 * 192)
        for y in range(24):
            start = (88 + y) * 256 + 64
            frame[start:start + 128] = reference[y * 256 + 8:y * 256 + 136]
        return frame

    reference = (ROOT / "assets/ui-v40.screen").read_bytes()
    bright = centred(pixels(reference))
    banner = design_with_subtitle(reference, ikkle_font())
    raw = pixels(reference)
    for y in range(18, 22):
        banner[y * 256 + 88:y * 256 + 120] = raw[y * 256 + 88:y * 256 + 120]
    captioned = centred(banner)
    dim = bytes(value & 7 for value in bright)
    dim_captioned = bytes(value & 7 for value in captioned)
    dark = bytes(len(bright))
    m = z80.Z80Machine()
    m.set_memory_block(origin, _TAP[3][1:-1])
    m.set_memory_block(0x0038, b"\xfb\xc9")  # EI; RET for each ROM frame
    m.set_memory_block(0x5FF0, b"\x00\x10")
    m.pc, m.sp, m.iy = origin, 0x5FF0, 0x5C3A
    m.set_breakpoint(0x1000)
    for expected in [dim] * 3 + [bright] * 3 + [dark] * 3 + [dim] * 2 + [bright] * 6 + [dark] * 4 + [dim_captioned] * 2:
        m.ticks_to_stop = 69888
        m.run()
        assert m.halted and pixels(m.memory[0x4000:0x5B00]) == expected
        assert all(bool(m.memory[0x5968 + row * 32 + col] & 64) == (expected is bright)
                   for row in range(3) for col in range(16))
        assert m.on_handle_active_int()
    m.ticks_to_stop = 69888
    m.run()
    assert m.pc == 0x1000 and m.sp == 0x5FF2 and m.iy == 0x5C3A and not m.sram
    screen = bytes(m.memory[0x4000:0x5B00])
    assert pixels(screen) == captioned
    neon_handoff_test(screen)
    boot_logo_preference_test()
    return ["TAP stages before reading the catalogue and restores virtual/physical tape on full or partial reservation",
            "TAP pulses all 48 BRIGHT attributes, adds only the subtitle on the last ignition",
            "Lobby renders the saved theme and applies online/offline startup before the first frame wait",
            "TAP reads slot 0 with the tape trap suspended; saved OFF skips all pixels and pulses"]


def neon_cfg(flags, magic=b"OZC2", tz=1):
    """/OUIJAZX.CFG as saved_config writes it; flags bit 5 skips the logo."""
    from functools import reduce
    from operator import xor

    content = magic + bytes((31, tz, flags))
    return content + bytes((reduce(xor, content),))


def run_neon(m, data, fault=""):
    """BASIC's USR into the TAP's first CODE block, with the cartridge present and data as slot 0's
    /OUIJAZX.CFG (None: no file). Stops at its return or at the logo's first HALT."""
    origin = TABLE["__crt_org_code"]
    m.set_memory_block(origin, _TAP[3][1:-1])
    m.pc, m.sp, m.ix, m.iy, m.alt_hl = origin, 0x5FF0, 0x1234, 0x5C3A, 0x2758
    m.set_memory_block(m.sp, b"\x00\x10")
    for addr in (0x3FFD, 0x3FFA, 0x1000):
        m.set_breakpoint(addr)
    trap = 0 if fault == "physical tape" else 8
    control = 0x80 | trap
    def port_out(port, value):
        nonlocal control
        if port == 0x033B:
            control = value
    m.set_input_callback(lambda port: control ^ 0x80 if port == 0x033B else 0xff)
    m.set_output_callback(port_out)
    pos = opened = closed = 0
    while True:
        m.ticks_to_stop = 69888
        events = m.run()
        if m.halted or m.pc == 0x1000:
            break
        if not events & m._BREAKPOINT_HIT:
            assert not events & m._TICKS_LIMIT_HIT
            continue
        assert not m.iff1 and control == 0x80
        m.f &= ~1
        if m.pc == 0x3ffd:
            assert (m.ix, m.de, m.bc) == (0x3eb1, 1, 0)
            assert bytes(m.memory[m.hl:m.hl + 15]) == b"0:/OUIJAZX.CFG\0"
            opened += 1
            if data is None: m.f |= 1
            m.a = 3
        elif m.hl == 0x3ec9:
            assert m.a == 3 and m.bc == 9 - pos
            if fault == "read" or pos == len(data):
                m.f |= 1
                m.a = 3 if fault == "read" else 0x21
            else:
                part = data[pos:pos + (2 if fault == "short" else m.bc)]
                m.set_memory_block(m.de, part)
                m.bc = len(part)
                pos += len(part)
        else:
            assert m.hl == 0x3ed2 and m.a == 3
            closed += 1
            if fault == "close": m.f |= 1
        m.ix, m.iy, m.alt_hl = 0, 0, 0
        m.pc = int.from_bytes(m.memory[m.sp:m.sp + 2], "little")
        m.sp += 2
    for addr in (0x3FFD, 0x3FFA, 0x1000):
        m.clear_breakpoint(addr)
    assert opened == 1 and closed == int(data is not None)
    assert control == 0x80 | trap and (m.ix, m.iy, m.alt_hl) == (0x1234, 0x5C3A, 0x2758)
    assert not m.paged_in and not m.page_stack


def boot_logo_preference_test():
    cfg = neon_cfg
    for data, skip, fault in (
        (cfg(0x20), True, ""), (cfg(0x3f), True, "short"), (cfg(0), False, ""),
        (cfg(0x20, b"OZC1"), False, ""), (cfg(0x20, b"OZC9"), False, ""),
        (cfg(0x60), False, ""), (cfg(0x20, tz=15), False, ""),
        (cfg(0x20)[:-1] + b"\0", False, ""), (cfg(0x20) + b"x", False, ""),
        (cfg(0x20)[:-1], False, ""), (None, False, ""), (cfg(0x20), False, "read"),
        (cfg(0x20), False, "close"), (cfg(0x20), True, "physical tape"),
    ):
        m = z80.Z80Machine()
        run_neon(m, data, fault)
        # Only the firmware holds pages, and nothing under the client's tag: nothing is freed.
        assert not m.frees and bytes(m.owners) == bytes(cart_sram.FIRMWARE_TAGS) + bytes(20)
        if skip:
            assert m.pc == 0x1000 and not m.halted
            assert not any(m.memory[0x4000:0x5b00])
        else:
            assert m.halted and any(m.memory[0x4000:0x5800])


def neon_handoff_test(screen):
    for offline, skip in ((False, False), (True, False), (False, True), (True, True)):
        m = stubbed_client()
        call(m, "_saved_config")
        m.set_memory_block(m.hl, bytes((31, 1, 4, 3 if offline else 0, 0, int(skip))))
        m.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
        initial = bytes(len(screen)) if skip else screen
        m.set_memory_block(0x4000, initial)
        m.set_breakpoint(TABLE["_frame_wait"])
        m.pc, m.sp = TABLE["_main"], 0xfffe
        borders = []
        m.set_output_callback(lambda port, a: borders.append(a & 7) if port & 255 == 254 else None)
        while True:
            m.ticks_to_stop = 5_000_000
            events = m.run()
            assert not events & m._TICKS_LIMIT_HIT, hex(m.pc)
            if events & m._BREAKPOINT_HIT:
                break
        assert m.pc == TABLE["_frame_wait"]
        assert m.memory[0x2101] == int(not offline) and m.memory[0x2100] == 0
        assert bytes(m.memory[0x4000:0x5B00]) != initial and borders[-1] == 7


def reflection_poll_test():
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    code = (BUILD / "OuijaZX_CODE.bin").read_bytes()
    addr = TABLE["_poll_frame"]
    m.set_memory_block(addr, code[addr - 0x6000:addr - 0x6000 + 5])
    m.memory[TABLE["_active"]] = 1
    m.memory[TABLE["_phase"]] = 2  # A MATCH reply awaits a poll.
    m.set_memory_block(TABLE["_udp_poll"], bytes.fromhex("21002134c9"))  # count peer polls
    m.set_memory_block(TABLE["_match_api_poll"], bytes.fromhex("c30022"))
    # Count MATCH reads, spend >2 PAL frames in the driver, then return 'still pending'.
    m.set_memory_block(0x2200, bytes.fromhex("21012134017c15 0b78b120fb 210000c9"))
    m.memory[0x2100] = m.memory[0x2101] = 0
    call(m, "_ui_ask", 5)
    first = (43 - len(DISCONNECT_QUESTION)) // 2
    for frame in range(1, 151):
        old = m.memory[0x2101]
        call(m, "_app_pump")
        elapsed = 5_000_000 - (m.ticks_to_stop & 0xFFFFFF)
        cell = first + frame % 128 // 2
        expected = bytes(0x6f if col == cell else 0x69 for col in range(1, 22))
        assert bytes(m.memory[0x5a41:0x5a56]) == expected
        assert m.memory[0x2100] == frame, "reflection skipped UDP"
        assert m.memory[0x2101] - old == int(cell >= 22), ("MATCH stalled a visible step", frame)
        if cell < 22:
            assert 0 < elapsed < 69_888, ("visible step exceeded a PAL frame", frame, elapsed)
        else:
            assert elapsed > 2 * 69_888, ("slow MATCH fixture returned early", frame, elapsed)
    return ["slow MATCH polls run between reflection passes; UDP runs on every foreground frame"]


def question_reflection_test():
    from v40_assets import PALETTES
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    highlight_inks = (7, 7, 7, 0)
    for theme in (2, 3, 4, 1):
        for mode, text in ((5, DISCONNECT_QUESTION), (1, "ACCEPT CHAT REQUEST? Y/N")):
            call(m, "_ui_ask", mode)
            first = (43 - len(text)) // 2
            for tick in range(133):  # cross the pause and the start of the second sweep
                if tick:
                    call(m, "_app_pump")
                if tick == 6:
                    call(m, "_ui_ask", mode)
                if tick == 9:
                    call(m, "_ui_key", ord(str(theme)))
                if tick == 14:
                    call(m, "_ui_render", 16)
                expect_footer(m, text, pinned=True)
                active_theme = m.memory[TABLE["_current_theme"]] - 1
                base = PALETTES[active_theme][8]
                light = (base & 0xF8) | highlight_inks[active_theme]
                assert light != base and (light & 0xF8) == (base & 0xF8)
                cell = first + (tick % 128) // 2
                expected = bytes(light if col == cell else base for col in range(1, 22))
                assert bytes(m.memory[0x5A41:0x5A56]) == expected, (theme, text, tick)
        # Clear an active highlight even when the ordinary notice has identical letters.
        m.set_memory_block(0x2200, b"Accept chat request? Y/N\0")
        call(m, "_ui_notify_now", 0x2200)
        call(m, "_ui_ask", 0)
        for _ in range(50):
            call(m, "_app_pump")
            expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", False)
            assert bytes(m.memory[0x5A41:0x5A56]) == bytes([base]) * 21
    return ["pending questions stay legible while one ink highlight sweeps left to right, pauses and repeats in four themes, including theme and question changes mid-sweep"]


def request_notice_cache_test():
    """Only the old and new ink cells can be touched as background notices slide or expire."""
    m = stubbed_client()
    call(m, "_app_init")
    ready(m)
    settle_lobby(m)
    writes = []

    def record(address, value):
        writes.append(address)
        m.memory[address] = value

    m.mark_addrs(0x4000, 0x1B00, m.WRITE_MARK)
    m.set_write_callback(record)

    def redraw():
        before = bytes(m.memory[0x4000:0x5B00])
        call(m, "_ui_render", 16)
        assert bytes(m.memory[0x4000:0x5B00]) == before, (
            "cached request differs from full redraw"
        )

    first = (43 - len("ACCEPT CHAT REQUEST? Y/N")) // 2
    for theme in (1, 2, 3, 4):
        call(m, "_ui_key", ord(str(theme)))
        call(m, "_ui_ask", 1)
        expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", pinned=True)
        for request in (False, True):
            m.set_memory_block(0x2200, b"Long notification under the prompt\0")
            writes.clear()
            call(m, "_ui_request" if request else "_ui_notify", 0x2200)
            assert not writes, "hidden notice repainted the selected request"
            for tick in range(250):
                writes.clear()
                call(m, "_app_pump")
                phase = (250 * int(request) + tick + 1) % 128
                expected = []
                if phase % 2 == 0:
                    old = first + ((phase - 1) % 128) // 2
                    new = first + phase // 2
                    expected = [0x5A40 + col for col in (old, new) if col < 22]
                assert writes == expected, ("unexpected reflection writes", theme, request, tick, writes)
            assert m.memory[TABLE["_ask_on"]] == 1, (
                "expired request flag survived under Y/N"
            )
            expect_footer(m, "ACCEPT CHAT REQUEST? Y/N", pinned=True)
            redraw()
        call(m, "_ui_ask", 0)
        m.set_memory_block(0x2200, b"A long request alias for scrolling\0")
        call(m, "_ui_request", 0x2200)
        for shown in (6, 12, 18, 24, 30, 34):
            writes.clear()
            call(m, "_app_pump")
            assert set(writes) <= cells(18, 18, 1, 22), "request slide wrote outside the notice"
            expect_footer(m, "A long request alias for scrolling"[:shown])
            redraw()
        writes.clear()
        call(m, "_ui_request", 0x2200)
        assert not writes and m.memory[TABLE["_notif_timeout"]] == 250, "repeated request repainted ULA or kept old timer"
        for _ in range(244):
            call(m, "_app_pump")
        assert m.memory[TABLE["_notif_timeout"]] == 6 and m.memory[TABLE["_ask_on"]] == 2
        for _ in range(6):
            call(m, "_app_pump")
        assert m.memory[TABLE["_ask_on"]] == 0, (
            "expired unselected request flag survived"
        )
        assert not any(footer_glyph(m, 1)) and not m.memory[TABLE["_notice_glyph"]]
        expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(40), 3, 18)
        writes.clear()
        for _ in range(50):
            call(m, "_app_pump")
        assert not writes, "idle footer without a glyph wrote ULA"
        redraw()
    return [
        "request cache: at most two attribute writes per reflection step through slides/expiry, "
        "cleared request state, idle zero writes and full redraw in four themes"
    ]


def request_notice_length_test():
    m = stubbed_client()
    m.memory[TABLE["_ask_on"]] = 1  # The selected question uses the full footer.
    m.memory[TABLE["_notice_width"]] = 40  # arrows hidden while a request is shown
    for text in (b"", b"Y", b"Y/N", b"YES/NO", b"X" * 39, b"X" * 40, b"X" * 41):
        m.set_memory_block(0x2200, text + b"\0" + b"POISON" * 7)
        m.set_memory_block(TABLE["_chat_text"], b"!" * 42)
        call(m, "_compose_notice", 0x2200)
        shown = text[:40]
        assert m.hl & 255 == 0, ("unexpected question marker", text)
        actual = cstring(
            bytes(m.memory[TABLE["_chat_text"] : TABLE["_chat_text"] + 42])
        )
        assert actual == shown.rjust(40), (
            "request keys ignored NUL, footer width or right alignment",
            text,
            actual,
        )
        end = TABLE["_chat_text"] + len(actual) + 1
        assert bytes(m.memory[end : TABLE["_chat_text"] + 42]) == b"!" * (
            41 - len(actual)
        ), "request keys copied beyond NUL"
    return [
        "request key text: empty, short, current, longer and overlong strings respect NUL, 40-column limit and right alignment"
    ]


def caret_overlay_test():
    """The insertion caret hides while the menu or a Y/N question is active, and restores on close."""
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); key(m, 13)
    key(m, "a"); key(m, "b")
    cache = TABLE["_input_cache"]

    def expect_caret(visible):
        if visible:
            assert m.memory[cache + 2] == 0xA0, "caret missing from input cache"
        else:
            assert all(v < 128 for v in m.memory[cache:cache + 118]), "caret remained in input cache"
        expected = text_reference("AB ", 16, 160)
        if visible:
            for dx in range(3):
                for dy in range(1, 7):
                    expected[24 + dx, 160 + dy] ^= 1
        expect_pixels(m, expected)

    expect_caret(True)
    key(m, 7)
    assert m.memory[TABLE["_ui_menu_visible"]] == 1
    expect_caret(False)
    frozen = rows(m, 20, 21)
    for _ in range(50):
        call(m, "_ui_tick")
    assert rows(m, 20, 21) == frozen
    expect_caret(False)
    key(m, 3)
    assert not m.memory[TABLE["_ui_menu_visible"]]
    expect_caret(True)

    # Closing the menu via an action that does not pass UI_INPUT restores the caret immediately.
    for tab, item in ((0, 1), (0, 0), (3, 1), (3, 0)):
        menu_open(m, tab)
        expect_caret(False)
        key(m, 13)
        for _ in range(item):
            key(m, "6")
        key(m, 13)
        expect_caret(True)

    # Opening and closing with EDIT also toggles the caret immediately.
    key(m, 7); expect_caret(False)
    key(m, 7); expect_caret(True)

    # UI_ASK_DISCONNECT hides the caret immediately, suppresses blink updates, and restores on cancel.
    menu_choose(m, 0, 0)
    assert m.memory[TABLE["_ask_on"]] == 5
    expect_caret(False)
    frozen = rows(m, 20, 21)
    for _ in range(50):
        call(m, "_app_pump")
    assert rows(m, 20, 21) == frozen
    expect_caret(False)
    key(m, "n")
    assert not (m.memory[TABLE["_ask_on"]] & 1)
    expect_caret(True)
    return ["caret hides immediately while menu or UI_ASK_DISCONNECT is active, stays off across blinks and restores on close"]


def favs_filter_requests_test():
    """VIEW > FAVS keeps requests actionable: Y on non-favourite switches to ALL and BLOCK settles off them."""
    # A-03: VIEW > FAVS + Y on non-favourite requester switches back to ALL and keeps the chat listed.
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); peer(m, 1, "Bruno", favorite=0)
    menu_choose(m, 2, 1)  # VIEW > FAVS
    assert m.memory[TABLE["_favorites_only"]] == 1
    assert [s for s in lobby_rows(m) if s < CONTACTS] == [0]
    call(m, "_app_request", 1)
    assert [s for s in lobby_rows(m) if s < CONTACTS] == [1, 0]
    key(m, 11)
    assert m.memory[TABLE["_selected"]] == 1 and (m.memory[TABLE["_ask_on"]] & 1)
    key(m, "y")
    assert m.memory[TABLE["_favorites_only"]] == 0
    assert trust(m, 1) == 2 and m.memory[TABLE["_view"]] == 1 and m.memory[TABLE["_selected"]] == 1
    assert not (m.memory[TABLE["_ask_on"]] & 1)
    assert [s for s in lobby_rows(m) if s < CONTACTS] == [0, 1]
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Chat request accepted"
    settle_lobby(m)
    before = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
    assert bytes(m.memory[0x4000:0x5B00]) == before

    # Accepting a favourite requester keeps VIEW > FAVS active.
    menu_choose(m, 2, 1)
    assert m.memory[TABLE["_favorites_only"]] == 1
    call(m, "_app_request", 0)
    assert m.memory[TABLE["_selected"]] == 0 and (m.memory[TABLE["_ask_on"]] & 1)
    key(m, "y")
    assert m.memory[TABLE["_favorites_only"]] == 1 and m.memory[TABLE["_view"]] == 0 and trust(m, 0) == 2

    # A-08: BLOCK under VIEW > FAVS settles cursor off unlisted non-favourite targets.
    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Ada", favorite=1); peer(m, 1, "Bruno", favorite=0)
    menu_choose(m, 2, 1)  # VIEW > FAVS
    call(m, "_app_request", 1)
    key(m, 11)
    assert m.memory[TABLE["_selected"]] == 1 and (m.memory[TABLE["_ask_on"]] & 1)
    menu_choose(m, 1, 1)  # USER > BLOCK
    assert trust(m, 1) == 3 and m.memory[TABLE["_selected"]] == 0 and not (m.memory[TABLE["_ask_on"]] & 1)
    assert [s for s in lobby_rows(m) if s < CONTACTS] == [0]
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Blocked (USER > UNBLCK)"
    settle_lobby(m)
    before = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
    assert bytes(m.memory[0x4000:0x5B00]) == before

    # Blocking the only visible contact under VIEW > FAVS resets selection to VIEW_LOBBY.
    menu_choose(m, 1, 0)  # USER > REMFAV on Ada
    assert m.memory[TABLE["_selected"]] == 255
    peer(m, 2, "Carla", favorite=0); call(m, "_app_request", 2)
    key(m, 10)
    assert m.memory[TABLE["_selected"]] == 2 and (m.memory[TABLE["_ask_on"]] & 1)
    menu_choose(m, 1, 1)  # USER > BLOCK on Carla
    assert trust(m, 2) == 3 and m.memory[TABLE["_selected"]] == 255 and not (m.memory[TABLE["_ask_on"]] & 1)
    assert not [s for s in lobby_rows(m) if s < CONTACTS]
    return ["VIEW > FAVS keeps requests actionable: Y on non-favourite switches to ALL and BLOCK settles off unlisted contacts"]


def main():
    from test_v40 import check_v40, pixels
    from test_resident_ops import check_resident_ops
    from test_chat_pages import reload, rows, short, MISMATCH

    report = json.loads((BUILD / "build.json").read_text())
    check_resident_ops(stubbed_client(), TABLE, call)
    for name, digest in report["source_sha256"].items():
        assert sha256(ROOT / name) == digest, ("stale source", name)
    for name, digest in report["artifact_sha256"].items():
        assert sha256(BUILD / name) == digest, ("stale artifact", name)
    layout = stubbed_client()
    call(layout, "_memory_init"); assert layout.hl & 255 == 1 and len(layout.sram) == PAGES + CHATS
    for slot in range(CONTACTS):
        call(layout, "_contacts_profile", slot)
        assert layout.hl == TABLE["_shown"], ("ContactProfile is the expanded copy", slot)
        call(layout, "_conversation_state", slot)
        assert layout.hl == TABLE["_no_chat"], ("a slot without a chat reads the empty state", slot)
    for index in range(CHATS):  # chats follow opening order, whatever the slot
        call(layout, "_conversation_open", CONTACTS - 1 - 7 * index); assert layout.hl & 255 == 1
    call(layout, "_conversation_open", 1); assert layout.hl & 255 == 0, "a chat past MAX_CHATS opened"
    for index in range(CHATS):
        call(layout, "_conversation_state", CONTACTS - 1 - 7 * index)
        assert layout.hl == TABLE["_conversation_states"] + CHAT * index, ("ConversationState ABI", index)
    for part in ("visible", "focus", "item"):
        assert TABLE[f"taboption_{part}_addr"] == TABLE[f"_ui_menu_{part}"]
    assert TABLE["taboption_cache"] == TABLE["timer_roll_buffer"] + 5
    assert TABLE["timer_roll_font"] == TABLE["ikkle_packed"]
    assert TABLE["_frame_wait"] == TABLE["frame_wait_plain"]
    assert TABLE["_rom_frames"] == 0x5C78, "udp_send must read FRAMES"
    boot(); overlay_switch_test(); scroll_test(); lobby_scroll_test(); scroll_mark_test(); draft_cursor_test(); long_draft_test(); draft_wrap_cursor_test(); history_wrap_test(); folded_arrival_test(); covered_chat_test(); session_settings_test(); offline_rows_test(); codec_test(); renamed_history_test(); menu_focus_test(); menu_pixels_test()
    roster_counts = full_roster_test()
    parser_stack, match_timing = match_api_test()
    checks = neon_loader_test() + send_while_scrolled_test() + reflection_poll_test() + question_reflection_test() + disconnect_any_key_test() + disconnect_prompt_test() + connection_card_test() + chat_focus_restore_test() + check_v40() + chat_title_test() + duplicate_nick_test() + settings_name_test() + sound_settings_test() + request_notice_test() + request_notice_cache_test() + request_notice_length_test() + caret_overlay_test() + favs_filter_requests_test()
    rows(); short(PAGES + CHATS - 1); short(PAGES); reload(); reload(MISMATCH)
    checks += [f"{CHATS} chats of {ROWS} packed rows in their own SRAM pages with no XFS call, delivery/recycle and reconnect; a cartridge short of its {PAGES + CHATS} pages refuses to start, also when loaded again, and keeps what it holds for the retry",
               f"loading again without a power cycle frees the earlier load's {PAGES + CHATS} pages through FREEPAGE, starts on them and surfaces none of their rows or lists; another program's pages stay, and a firmware whose RESERVEPAGE differs frees nothing"]
    machine = stubbed_client()
    machine.set_memory_block(STACK_FLOOR, b"\xA5" * STACK_BYTES)
    free = TABLE["__BSS_END_tail"]
    machine.set_memory_block(free, b"\xA7" * (STACK_FLOOR - free))
    writes, write_counts = [], roster_counts
    chat = cells(5, 16, 1, 22)
    lobby = cells(4, 16, 24, 31)  # row 4 holds the heading above the window
    editor = cells(20, 21, 1, 31) | {screen_address(248, y) for y in range(169, 175)}
    notice = cells(18, 18, 1, 22)
    rail = cells(23, 23)
    top = cells(1, 2, 26, 31)
    context = cells(3, 3, 1, 22)
    count = cells(18, 18, 24, 31)
    # The scroll mark: bitmap only, the chat's frame line beside text rows 5..16.
    chat_mark = {screen_address(22 * 8, y) for y in range(33, 143)}

    def mark_gone():
        for _ in range(45): call(machine, "_scroll_mark_tick")

    def record_write(address, value):
        writes.append(address); machine.memory[address] = value

    def measured(label, action, allowed, maximum=None):
        writes.clear(); action()
        assert set(writes) <= allowed, (label, "outside changed zone", set(writes) - allowed)
        if maximum is not None: assert len(writes) <= maximum, (label, len(writes), maximum)
        write_counts[label] = len(writes)

    reference = stubbed_client()

    def same_as_redraw(label):
        # Keep the live client's caches across checks, as in a real session.
        reference.set_memory_block(0, bytes(machine.memory))
        reference.sram = dict(machine.sram)
        reference.history_rows = machine.history_rows
        call(reference, "_ui_render", 16)
        screen = bytes(machine.memory[0x4000:0x5B00])
        diff = [hex(0x4000 + i) for i, value in enumerate(reference.memory[0x4000:0x5B00]) if value != screen[i]]
        assert not diff, (label, "differs from a full redraw", diff[:8])

    def tick(n):
        for _ in range(n): call(machine, "_ui_tick")

    def point_at(slot):
        # CONNECTED can move a name across groups; reach it through the real arrow handler.
        for _ in range(CONTACTS):
            selected = machine.memory[TABLE["_selected"]]
            if selected == slot:
                return
            names = [s for s in lobby_rows(machine) if s < CONTACTS]
            key(machine, 11 if names.index(selected) > names.index(slot) else 10)
        raise AssertionError(("name unreachable", slot))

    def theme_marks(label):
        for theme in "31":
            reads = machine.history_reads
            measured(f"theme marks {label}", lambda: call(machine, "_ui_key", ord(theme)), cells(0, 23))
            assert machine.history_reads == reads, (label, "theme change read history")
            same_as_redraw(f"theme {theme} marks {label}")

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK); machine.set_write_callback(record_write)
    call(machine, "_app_init")
    checks += keyboard_tests(machine) + navigation_saved_test() + confirmation_key_test()
    measured("no contacts", lambda: [key(machine, k) for k in (10, 11, 13)], set(), 0)
    ready(machine); peer(machine, 0, "Ada_lab", favorite=1); peer(machine, 1, "Ben_lab", state=1)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 0
    key(machine, 13)
    assert machine.memory[TABLE["_view"]] == machine.memory[TABLE["_selected"]] == 0
    measured("clock", lambda: clock(machine, 12, 34, 10), status_clock_addresses())
    measured("clock seconds", lambda: clock(machine, 12, 34, 11), cells(2, 2, 30, 31), 20)
    measured("clock repeated", lambda: clock(machine, 12, 34, 11), set(), 0)
    for args in ((24, 0, 0), (12, 60, 0), (12, 34, 60)):
        measured(str(args), lambda: clock(machine, *args), set(), 0)
    measured("clock tick", lambda: [call(machine, "_app_tick") for _ in range(50)], cells(2, 2, 30, 31), 20)
    assert machine.memory[TABLE["_clock_second"]] == 12
    machine.memory[TABLE["_clock_valid"]] = 0
    call(machine, "_ui_render", 2)
    checks += ["CRT boot: visible loaded errors, ENTER retry, partial SRAM reservations and cold payload preserved; unreserved copies rejected",
               "clock seconds advance every 50 ticks, touch changed digits only, reject invalid samples",
               "linked codec byte/range/time checks and MATCH parser malformed/overflow/nesting checks",
               f"{CONTACTS}-contact/{CHATS}-chat SRAM layout and roster arrivals stay inside twelve rows and footer; a chat past the limit does not open",
               "real history rows: the last key ends the last chat's page, a key past it is refused and a full ring scrolls each entering row from the chat's page",
               "overlay switches between panels, MATCH and saved keep the MATCH BSS and the pixels",
               "scroll mark: four dots on the chat frame while the user scrolls",
               "draft cursor pixels on both half-cell parities; a full 118-character draft stays visible and rejects overflow at any insertion point; a space after column 58 keeps the cursor",
               "a row arrives drawn as its 6-bit history copy redraws",
               "a chat that closes under a panel keeps the panel and the overlay in use",
               "CONFIG shows the theme and the filter in use, whichever menu set them",
               "ENTER on an offline row opens no chat and says so; the counter counts online contacts only",
               "longer renamed contacts retain every stored first-row character across redraws/themes",
               "EDIT opens on the exact v40 STATUS selection, navigation preserves action text and close hides the entire rail",
               "12-row chat and contact scroll preserve the surrounding screen and ABI with IFF 0/1"]

    for theme in range(1, 5):
        reads = machine.history_reads
        menu_choose(machine, 3, theme - 1)
        assert machine.memory[TABLE["_current_theme"]] == theme
        assert machine.history_reads == reads, "theme change must not read history"
        same_as_redraw(f"theme {theme}")
        measured("theme repeated", lambda: call(machine, "_ui_key", ord(str(theme))), set(), 0)
        call(machine, "_ui_notify", 0x2220)
        measured("notification", lambda: tick(8), notice | lobby | editor)
        preserved = bytes(machine.memory[a] for a in sorted(chat | editor | context | top))
        measured("menu open", lambda: key(machine, 7), rail | editor)
        assert machine.memory[TABLE["_ui_menu_visible"]] == 1
        assert all(v < 128 for v in machine.memory[TABLE["_input_cache"]:TABLE["_input_cache"] + 118])
        measured("menu close", lambda: key(machine, 3), rail | editor)
        assert not machine.memory[TABLE["_ui_menu_visible"]]
        colours = pixels(bytes(machine.memory[0x4000:0x5B00]))
        assert set(colours[184 * 256:]) == {colours[183 * 256]}, f"menu still visible in theme {theme}"
        assert bytes(machine.memory[a] for a in sorted(chat | editor | context | top)) == preserved
        tick(250); same_as_redraw("theme/menu/notice expiry")
        snapshot(machine, f"ui-theme-{theme}")
    call(machine, "_ui_key", ord("1"))
    measured("same content", lambda: call(machine, "_ui_render", 15), set(), 0)
    measured("favorite", lambda: (call(machine, "_app_menu_favorite"), settle_lobby(machine)), lobby)
    same_as_redraw("favorite group change")
    assert not contact(machine, 0, 17)[0]
    measured("state", lambda: call(machine, "_app_menu_state_away"), top)
    call(machine, "_app_menu_state_busy"); call(machine, "_app_menu_state_online")
    measured("editor bounds", lambda: [key(machine, k, raw=True) for k in (11, 8, 9)], set(), 0)  # up: no older rows
    measured("break contacts", lambda: key(machine, 3), editor | notice)
    measured("break already focused", lambda: key(machine, 27), set(), 0)
    measured("restore editor", lambda: key(machine, 13), editor | notice)
    measured("type", lambda: key(machine, "H"), cells(20, 20, 2, 3), 40)
    measured("delete", lambda: key(machine, 12), cells(20, 20, 2, 3), 40)
    for char in "Hda": key(machine, char)
    key(machine, 8); key(machine, 8)
    for char in "i A": key(machine, char)
    key(machine, 9); key(machine, 9)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hi Ada"
    measured("point at peer", lambda: key(machine, 10), lobby | notice | editor)  # BREAK first leaves the editor
    expect_ikkle(machine, "\x80\x81 SELECT. ENTER OPENS CHAT".rjust(40), 3, 18)
    assert machine.memory[TABLE["_view"]] == 0 and machine.memory[TABLE["_selected"]] == 1
    measured("request", lambda: key(machine, 13), notice)
    assert cstring(bytes(machine.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Chat request sent"
    assert machine.memory[TABLE["_view"]] == 0 and not history(machine, 1)
    link(machine, 1)
    assert machine.memory[TABLE["_view"]] == 1 and trust(machine, 1) == 2
    for char in "Draft to Ben": key(machine, char)
    key(machine, "!")  # arrows in the editor scroll, so typing never meets a list cursor elsewhere
    assert machine.memory[TABLE["_selected"]] == 1 and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben!"
    key(machine, 12); point_at(0); key(machine, 13)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hi Ada" and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    tick(250)
    pumps = machine.memory[0x2100]
    measured("menu roll", lambda: (menu_open(machine, 0), key(machine, "6", frame="_app_pump"), key(machine, "8", frame="_app_pump"), key(machine, "6", frame="_app_pump"), key(machine, "7", frame="_app_pump")), rail | editor)
    assert machine.memory[0x2100] != pumps, "menu animation stopped pumping network"
    key(machine, 3)
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    before_chat = {a: machine.memory[a] for a in sorted(cells(5, 16, 1, 22))}
    icol = lambda text: 3 + (41 - len(text)) // 2
    cx = lambda text: icol(text) * 4
    for tab, item in ((4, 0), (5, 0), (5, 1)):
        menu_choose(machine, tab, item)
        assert machine.memory[TABLE["_ui_menu_focus"]] == tab, "closed menu lost focus"
        if tab == 5:
            for y in (40, 44, 104, 108):
                expect_pixels(machine, {(x, y): int(y in (40, 104) and 16 <= x < 168) for x in range(8, 176)})
        if tab == 4:
            assert machine.memory[TABLE["_saved_list"]] == 5
            expect_pixels(machine, text_reference("SETTINGS".ljust(12), 8, 24))
            expect_pixels(machine, text_reference("> TIMEZONE  UTC+01", 16, 40))
            key(machine, 6); assert machine.memory[TABLE["_saved_list"]] == 6
            key(machine, 6); assert machine.memory[TABLE["_saved_list"]] == 1
            key(machine, 6); assert machine.memory[TABLE["_saved_list"]] == 2
            key(machine, 8); assert machine.memory[TABLE["_saved_list"]] == 1
            key(machine, 8); assert machine.memory[TABLE["_saved_list"]] == 6
            key(machine, 8); assert machine.memory[TABLE["_saved_list"]] == 5
            key(machine, 3); assert machine.memory[TABLE["_saved_list"]] == 0
        elif not item:
            assert machine.memory[TABLE["_saved_list"]] == 3
            expect_pixels(machine, text_reference("HELP".ljust(12), 8, 24))
            help_lines = ("EDIT         OPEN OR CLOSE MENU", "CS+6 / CS+7  SELECT OR SCROLL",
                          "ENTER        OPEN CHAT OR SEND", "BREAK        RETURN TO CONTACTS",
                          "CS+5 / CS+8  CURSOR    CS+0 DEL", "CS+ENTER     LATEST MESSAGE")
            for row, line in enumerate(help_lines):
                expect_pixels(machine, text_reference(line, 16, 48 + 8 * row))
            assert all(machine.memory[screen_address(x, y)] == 0 for x in range(8, 176, 8) for y in range(14 * 8, 15 * 8))
            hint = "\x82\x83 ABOUT   BREAK: RETURN TO CHAT"
            expect_ikkle(machine, hint, icol(hint), 16)
            assert all(machine.memory[0x5800 + 16 * 32 + c] == 0x46 for c in range(1, 22))
            key(machine, 6); assert machine.memory[TABLE["_saved_list"]] == 4
            key(machine, 3); assert machine.memory[TABLE["_saved_list"]] == 0
            assert {a: machine.memory[a] for a in before_chat} == before_chat
        else:
            m = machine
            assert m.memory[TABLE["_saved_list"]] == 4
            expect_pixels(m, text_reference("ABOUT".ljust(12), 8, 24))
            assert all(m.memory[screen_address(x, y)] == 0 for x in range(8, 176, 8) for y in range(8 * 8, 9 * 8))
            about_rows = (
                (f"OUIJA! V{cold.version().upper()}", 48, 0x46),
                ("APP MESSENGER FOR SPECTRANEXT", 56, 0x47),
                ("(C) 2026 M. IGNACIO MONGE GARCIA", 72, 0x47),
                ("LICENSE: GPL-2.0-ONLY", 80, 0x47),
                ("GITHUB.COM/IGNACIOMONGE/OUIJA", 88, 0x45),
            )
            for line_txt, line_y, line_attr in about_rows:
                expect_pixels(m, text_reference(line_txt, cx(line_txt), line_y))
                srow = line_y // 8
                assert all(m.memory[0x5800 + srow * 32 + c] == line_attr for c in range(1, 22))
            assert all(m.memory[screen_address(x, y)] == 0 for x in range(8, 176, 8) for y in range(14 * 8, 15 * 8))
            hint = "\x82\x83 HELP    BREAK: RETURN TO CHAT"
            expect_ikkle(m, hint, icol(hint), 16)
            assert all(m.memory[0x5800 + 16 * 32 + c] == 0x46 for c in range(1, 22))
            screen = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
            assert bytes(m.memory[0x4000:0x5B00]) == screen, "ABOUT view differs from full redraw"
            for theme, attr in (("2", 0x44), ("3", 0x0E), ("4", 0x38), ("1", 0x46)):
                call(m, "_ui_key", ord(theme))
                assert all(m.memory[0x5800 + 16 * 32 + c] == attr for c in range(1, 22))
            key(m, 3); assert m.memory[TABLE["_saved_list"]] == 0
            assert {a: m.memory[a] for a in before_chat} == before_chat
        tick(250)
    menu_choose(machine, 1, 0)
    assert contact(machine, 0, 17) == b"\x01"
    menu_choose(machine, 2, 1)
    assert machine.memory[TABLE["_favorites_only"]] == 1 and machine.memory[TABLE["_view"]] == 0
    assert all(contact(machine, slot, 17)[0] for slot in lobby_rows(machine) if slot < CONTACTS)
    menu_choose(machine, 2, 0)
    assert not machine.memory[TABLE["_favorites_only"]]
    menu_choose(machine, 1, 0)
    point_at(1); key(machine, 13)
    ben_chat = chat_index(machine, 1)
    assert ben_chat is not None
    # Both menu actions must finish painting the notice before synchronous storage begins.
    footer = TABLE["_footer_cache"]
    def save_block():
        assert bytes(machine.memory[footer:footer + 40]) == b"SAVING BLOCK LIST...".rjust(40)
        machine.hl = 1
    save = TABLE["_saved_set_blocked"]
    machine.sdk_stubs = {save: (save_block, 5)}  # return address, serial pointer and flag
    machine.set_breakpoint(save)
    menu_choose(machine, 1, 1)
    assert bytes(machine.memory[footer:footer + 40]) == b"BLOCKED (USER > UNBLCK)".rjust(40)
    assert machine.memory[TABLE["_view"]] == 255 and trust(machine, 1) == 3
    assert chat_index(machine, 1) == ben_chat
    assert cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    call(machine, "_app_link_allowed", 1)
    assert not (machine.hl & 255)
    menu_choose(machine, 1, 1)
    assert bytes(machine.memory[footer:footer + 40]) == b"CONTACT UNBLOCKED".rjust(40)
    assert machine.memory[TABLE["_view"]] == 255 and trust(machine, 1) == 0
    assert chat_index(machine, 1) == ben_chat and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    point_at(0); key(machine, 13); tick(258)
    checks += ["four themes preserve cache/history contracts and incremental/full redraw equivalence",
               "insert/delete and per-peer drafts survive selection, requests, TAB and menu navigation",
               "six tabs, initial STATUS focus, direct CONFIG/HELP/ABOUT and cooperative network pumping",
               "favorite/filter and block/unblock keep the contact; BLOCK retains the closed chat and draft"]

    reads = machine.history_reads
    measured("send", lambda: key(machine, 13), cells(5, 5, 1, 22) | editor)
    assert machine.history_reads == reads and history(machine, 0) == [b"? HI ADA"]
    assert machine.memory[0x58A1] == 0x43
    theme_marks("pending")
    assert contact(machine, 0, 140) == b"\0"
    call(machine, "_app_link_allowed", 1); assert chat_index(machine, 1) == 1
    machine.history_rows[ROWS] = b"+ Confirmado".ljust(LINE, b"\0")
    machine.memory[chat_at(machine, 1, COUNT)] = 1
    point_at(1); key(machine, 13); link(machine, 1)
    assert machine.memory[0x58A1] == 0x43
    point_at(0); key(machine, 13)
    assert machine.memory[0x58A1] == 0x43
    del machine.history_rows[ROWS]; machine.memory[chat_at(machine, 1, COUNT)] = 0
    measured("stale ACK", lambda: (receipt(machine, 1, 1), receipt(machine, 0, 2)), set(), 0)
    reads = machine.history_reads
    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 3, 4), 11)
    assert machine.history_reads == reads + 1 and history(machine, 0) == [b"+ HI ADA"]
    reads = machine.history_reads
    measured("incoming", lambda: receive(machine, 0, 1, "Hi Ignacio, still here."), cells(6, 6, 1, 22))
    assert machine.history_reads == reads
    theme_marks("sent and received")
    right = {a: machine.memory[a] for a in chat}
    receive(machine, 1, 1, "Aviso en otra conversacion")
    assert contact(machine, 1, 18) == b"\x01" and all(machine.memory[a] == b for a, b in right.items())
    tick(250)
    key(machine, 3)  # Move to contacts: idle background unread still blinks, 0 editor/chat writes.
    measured("unread blink", lambda: tick(25), cells(5, 5, 24, 25), 9)
    key(machine, 13)  # Return to open chat and verify focused unread blink skips chat conversation too.
    measured("unread blink focused", lambda: tick(25), cells(5, 5, 24, 25) | editor, 25)
    measured("background presence", lambda: peer_state(machine, 1, 2), cells(5, 5, 24, 25), 9)
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1 and contact(machine, 1, 18) == b"\0"
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    checks += ["live append reads zero history rows; ACK reads one and changes only its first marker",
               "background receive/presence and unread blink never repaint active conversation"]

    protected = {a: machine.memory[a] for a in cells(0, 23) - chat - notice}
    for seq in range(2, ROWS + 10): receive(machine, 0, seq, f"Message {seq:02d} for scroll")
    assert contact(machine, 0, 141) == bytes((ROWS,))
    assert all(machine.memory[a] == b for a, b in protected.items()), "append scroll overwrote another owner"
    assert history(machine, 0)[-1] == b"> MESSAGE %d FOR SCROLL" % (ROWS + 9)
    same_as_redraw("append scroll")
    reads = machine.history_reads
    measured("scroll older", lambda: key(machine, 128), chat | notice | chat_mark, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads + 1
    mark_gone(); same_as_redraw("scroll older")
    before = bytes(machine.memory[a] for a in sorted(chat))
    receive(machine, 0, 42, "Arrives while reading")
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    assert bytes(machine.memory[a] for a in sorted(chat)) == before
    point_at(1); key(machine, 13); point_at(0); key(machine, 13)
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    reads = machine.history_reads
    measured("scroll newer", lambda: key(machine, 129), chat | notice | chat_mark, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads + 1
    mark_gone(); same_as_redraw("scroll newer")
    key(machine, 130)
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    before = history(machine, 0)
    machine.history_fail_at = machine.history_writes + 3
    machine.set_memory_block(0x2200, b"x" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 43, 0x2200))
    assert machine.hl & 255 == 0
    machine.history_fail_at = 0; receive(machine, 0, 43, "x" * 120)
    assert history(machine, 0) == before[4:] + [b"> " + b"X" * 31, b"i " + b"X" * 40, b"i " + b"X" * 40, b"i " + b"X" * 9]
    same_as_redraw("partial retry")
    five = ("a " + "b" * 39 + " ") * 2 + "a " + "b" * 34
    for seq, text in ((45, "c" * 40 + " " + "d" * 30), (46, "e" * 120), (47, five)):
        reads = machine.history_reads; receive(machine, 0, seq, text)
        assert machine.history_reads == reads
        same_as_redraw(f"multi-row append {seq}")
    assert history(machine, 0)[-5:] == [b"> A", b"i " + b"B" * 39, b"i A", b"i " + b"B" * 39, b"i A " + b"B" * 34]
    snapshot(machine, "ui-chat-history")
    checks += [f"{ROWS}-row ring, per-contact scroll/unread and LIVE preserve history and redraw equivalence",
               "one-row scroll reads exactly one entering history row; partial retries resume without duplicates",
               "multi-row append scrolls once and uses only supplied text"]

    tick(250)
    for index in range(125):
        measured(f"draft {index}", lambda: key(machine, "A"), editor, 1800 if index < 118 else 0)
    assert contact(machine, 0, 140) == bytes((118,)) and cstring(contact(machine, 0, 19, 121)) == b"A" * 118
    same_as_redraw("full two-line draft")
    machine.history_fail_at = machine.history_writes + 2; key(machine, 13); machine.history_fail_at = 0
    assert history(machine, 0)[-1] == b"! " + b"A" * 35
    assert cstring(contact(machine, 0, 19, 121)) == b"A" * 118
    for _ in range(ROWS - CHAT_ROWS): key(machine, 128)
    assert contact(machine, 0, 143) == bytes((ROWS - CHAT_ROWS,))
    receive(machine, 0, 48, "History limit")
    assert contact(machine, 0, 143) == bytes((ROWS - CHAT_ROWS,))
    key(machine, 130)
    for _ in range(120): key(machine, 12)
    for char in "csf1568": key(machine, char)
    assert cstring(contact(machine, 0, 19, 121)) == b"csf1568" and machine.memory[TABLE["_current_theme"]] == 1
    key(machine, 13)
    machine.set_memory_block(0x2000, b"Simulated failure\0"); call(machine, "_app_send_failed", 0x2000)
    assert history(machine, 0)[-1] == b"! CSF1568" and cstring(contact(machine, 0, 19, 121)) == b"csf1568"
    tick(250)
    # Focused chat cursor blinks strictly inside editor; unfocused idle stays 0 VRAM writes.
    measured("caret blink", lambda: [(call(machine, "_app_tick"), call(machine, "_ui_tick")) for _ in range(50)], editor, 32)
    key(machine, 3)
    machine.set_breakpoint(TABLE["_draw_row"])  # quiet blink phases must skip all roster rows
    measured("idle", lambda: [(call(machine, "_app_tick"), call(machine, "_ui_tick")) for _ in range(300)], set(), 0)
    machine.clear_breakpoint(TABLE["_draw_row"])
    measured("unchanged all regions", lambda: call(machine, "_ui_render", 15), set(), 0)
    key(machine, 13); key(machine, "a"); key(machine, 12)  # restore chat focus with fresh caret_ticks == 0
    snapshot(machine, "ui-shared-final")
    checks += ["118-character draft stays visible across rejected input, errors and editing; letters/digits remain text",
               "clock-paused idle app/UI ticks produce zero writes unfocused and bounded caret blink in editor"]

    protected = {a: machine.memory[a] for a in cells(0, 23) - notice}
    machine.set_memory_block(0x2400, b"X" * 300 + b"\0"); call(machine, "_ui_notify", 0x2400)
    start = TABLE["_notif_buf"]
    assert bytes(machine.memory[start:start + 41]) == b"X" * 40 + b"\0"
    tick(12)
    assert all(machine.memory[a] == b for a, b in protected.items()), "notice overwrote another owner"
    tick(250)
    for value in (b"one", b"two", b"three"):
        machine.set_memory_block(0x2000, value + b"\0"); call(machine, "_ui_notify", 0x2000)
    assert cstring(bytes(machine.memory[start:start + 37])) == b"three"
    tick(20)
    assert machine.memory[TABLE["_notif_timeout"]] == 230
    before = bytes(machine.memory[0x4000:0x5B00])
    call(machine, "_ui_notify", 0x2000)
    assert machine.memory[TABLE["_notif_timeout"]] == 250 and bytes(machine.memory[0x4000:0x5B00]) == before
    tick(249)
    assert machine.memory[TABLE["_notif_timeout"]] == 1
    tick(1)
    assert machine.memory[TABLE["_notif_timeout"]] == 0
    menu_choose(machine, 0, 1); assert machine.memory[TABLE["_local_state"]] == 1
    menu_choose(machine, 0, 2); assert machine.memory[TABLE["_local_state"]] == 2
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_local_state"]] == 0 and machine.memory[TABLE["_connected"]] == 1
    # Cancelling DISCNT and reconnecting after transport loss both preserve contacts and open chat.
    menu_choose(machine, 0, 0)
    assert machine.memory[TABLE["_connected"]] == 1
    expect_footer(machine, DISCONNECT_QUESTION, pinned=True)
    key(machine, "n")
    assert machine.memory[TABLE["_connected"]] == 1 and machine.memory[TABLE["_view"]] == 0
    assert cstring(bytes(machine.memory[start:start + 37])) == b"Disconnect cancelled"
    machine.memory[0x2101] = 0
    call(machine, "_app_disconnect", 0)
    assert machine.memory[TABLE["_connected"]] == 0 and machine.memory[TABLE["_view"]] == 0
    menu_choose(machine, 0, 0)
    assert machine.memory[0x2101] == 1 and machine.memory[TABLE["_connected"]] == 0
    ready(machine); peer_state(machine, 0, 0)
    key(machine, 13); menu_choose(machine, 1, 2)
    assert machine.memory[TABLE["_view"]] == 0 and contact(machine, 0, 0, 2) == b"\x01\0"
    machine.set_memory_block(0x2000, b"Simulated failure\0"); call(machine, "_app_send_failed", 0x2000)
    machine.history_fail_at = machine.history_writes + 2
    machine.set_memory_block(0x2200, b"z" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 99, 0x2200))
    assert machine.hl & 255 == 0
    menu_choose(machine, 1, 3); machine.history_fail_at = 0; receive(machine, 0, 99, "z" * 120)
    assert history(machine, 0) == [b"> " + b"Z" * 31, b"i " + b"Z" * 40, b"i " + b"Z" * 40, b"i " + b"Z" * 9]
    menu_choose(machine, 1, 2)
    assert contact(machine, 0, 0, 161) == bytes(161) and chat_index(machine, 0) is None
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 1
    menu_choose(machine, 1, 2)
    assert machine.memory[TABLE["_view"]] == machine.memory[TABLE["_selected"]] == 255
    assert all(byte == 0 for byte in machine.memory[TABLE["_facts"]:TABLE["_facts"] + CONTACTS])
    assert all(byte == 0 for byte in machine.memory[TABLE["_owners"]:TABLE["_owners"] + CHATS])
    assert all(byte == 0 for byte in machine.memory[TABLE["_no_chat"]:TABLE["_no_chat"] + CHAT])
    checks += ["bounded notices replace prior notices and expire without damaging other zones",
               "STATUS reconnect, CLOSE partial-receive reset and FORGET pending-ACK protection retain semantics"]

    ready(machine); peer(machine, 0, "Carla_lab"); call(machine, "_app_request", 0)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 0
    key(machine, "y")
    assert trust(machine, 0) == 2 and machine.memory[TABLE["_view"]] == 0
    peer(machine, 1, "Dan_lab"); call(machine, "_app_request", 1)
    assert machine.memory[TABLE["_view"]] == 0 and machine.memory[TABLE["_selected"]] == 0 and trust(machine, 1) == 1
    assert cstring(bytes(machine.memory[start:start + 37])) == b"Dan_lab wants to chat"
    for char in "ok": key(machine, char)
    assert cstring(contact(machine, 0, 19, 121)) == b"ok"
    key(machine, 11)  # REQUESTS leads: Dan is above Carla
    assert machine.memory[TABLE["_selected"]] == 1
    key(machine, 10)
    assert machine.memory[TABLE["_selected"]] == 0
    key(machine, 11); key(machine, "n")
    assert trust(machine, 1) == 0 and machine.memory[TABLE["_selected"]] == 1 and machine.memory[TABLE["_view"]] == 0
    tick(8)
    assert cstring(bytes(machine.memory[start:start + 37])) == b"Request rejected"
    menu_open(machine, 1); key(machine, "6"); key(machine, "6")
    call(machine, "_app_request", 1)
    assert machine.memory[TABLE["_ui_menu_visible"]]
    settle_lobby(machine)  # the request moves Dan under REQUESTS: rows repaint one name a frame
    same_as_redraw("request leaves menu open")
    key(machine, 3)
    carla = contact(machine, 0, 0, 161)
    key(machine, 11); key(machine, 3); key(machine, 3); key(machine, 13)
    assert contact(machine, 0, 0, 161) == carla and machine.memory[TABLE["_selected"]] == 0
    assert trust(machine, 1) == 1
    key(machine, 11); key(machine, "n")
    stub = bytes(machine.memory[TABLE["_poll_frame"]:TABLE["_poll_frame"] + 5])
    machine.set_memory_block(0x2400, b"\x3A\x01\x21\xB7\xC0\x3C\x32\x01\x21\x2E\x01\xC3" + TABLE["_app_request"].to_bytes(2, "little"))
    machine.set_memory_block(TABLE["_poll_frame"], b"\xC3\x00\x24")
    for action in ("6", "8"):
        machine.memory[0x2101] = 1
        menu_open(machine, 0)
        if action == "8":
            key(machine, "6")  # Leaving an active action rolls back to its group.
        machine.memory[0x2101] = 0
        key(machine, action, frame="_app_pump")  # the main loop: one pump per roll frame
        assert machine.memory[0x2101] == 1 and machine.memory[TABLE["_ui_menu_visible"]] and trust(machine, 1) == 1
        key(machine, 3)
        same_as_redraw("request keeps menu roll intact")
    machine.set_memory_block(TABLE["_poll_frame"], stub)
    # Confirmed voluntary DISCNT resets lobby contacts and active chats/owners, then ONLINE reconnects cleanly.
    machine.memory[0x2101] = 0
    menu_choose(machine, 0, 0)
    assert machine.memory[TABLE["_connected"]] == 1
    expect_footer(machine, DISCONNECT_QUESTION, pinned=True)
    key(machine, "y")
    assert machine.memory[TABLE["_connected"]] == 0 and machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 255
    assert all(byte == 0 for byte in machine.memory[TABLE["_facts"]:TABLE["_facts"] + CONTACTS])
    assert all(byte == 0 for byte in machine.memory[TABLE["_owners"]:TABLE["_owners"] + CHATS])
    assert all(byte == 0 for byte in machine.memory[TABLE["_no_chat"]:TABLE["_no_chat"] + CHAT])
    menu_choose(machine, 0, 0)
    assert machine.memory[0x2101] == 1 and machine.memory[TABLE["_connected"]] == 0
    checks += ["requests show blinking contact and notice without blocking chats, navigation or open menus",
               "Y confirms DISCNT and resets session lobby, contacts and active chats"]
    assert bytes(machine.memory[free:STACK_FLOOR]) == b"\xA7" * (STACK_FLOOR - free), "write between BSS and stack"
    touched = [i for i, byte in enumerate(machine.memory[STACK_FLOOR:STACK_TOP]) if byte != 0xA5]
    stack = max(STACK_BYTES - min(touched) if touched else 0, navigation_saved_test.stack)
    assert stack < STACK_BYTES
    result = {"result": "PASS", "checks": checks, "themes": 4,
              "abi": "SP/IX/IY/IFF preserved on direct app/UI calls; scroll checked with IFF 0/1",
              "stack_exercised_bytes": stack, "match_api_stack_bytes": parser_stack,
              "match_ready_stream": match_timing,
              "video_idle_write_count": write_counts["idle"], "vram_write_counts": write_counts,
              "artifact_sha256": report["artifact_sha256"], "source_sha256": report["source_sha256"],
              "test_sha256": sha256(Path(__file__)),
              "v40_test_sha256": sha256(ROOT / "tools/test_v40.py"),
              "ops_test_sha256": sha256(ROOT / "tools/test_resident_ops.py"),
              "chat_pages_test_sha256": sha256(ROOT / "tools/test_chat_pages.py"),
              "coverage": "real linked app/UI/CRT; XFS intercepted; network/frame_wait stubbed only in emulator RAM",
              "hardware": "PENDING", "fusex": "NOT RUN; desktop and interactive tests owned by user"}
    (BUILD / "ui-tests.json").write_text(json.dumps(result, indent=2) + "\n")
    print(f"PASS: shared app/UI, {len(checks)} checks, bounded VRAM, stack {stack} B, parser stack {parser_stack} B; HW PENDING")


if __name__ == "__main__":
    main()
