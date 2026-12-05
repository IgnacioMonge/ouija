"""Exercise the linked Z80 UI, not a host redraw. Requires installed z80 and Pillow."""
import json
import re
import struct
from pathlib import Path

from PIL import Image
import cold
import cart_sram  # noqa: F401  (Memoria's cartridge calls, emulated for every machine below)
import z80

from build import ROOT, sha256, symbols

BUILD = ROOT / "build"
TABLE = symbols(BUILD / "OuijaZX.map")
# The cold page as the shipped TAP's last block carries it, and as tools/cold.py lays it out.
COLD = cold._blocks((BUILD / "OuijaZX.tap").read_bytes())[-1][1:-1]
assert COLD == cold.block(BUILD), "TAP cold block differs from tools/cold.py"
_TAP = cold._blocks((BUILD / "OuijaZX.tap").read_bytes())
assert len(_TAP) == 6 and _TAP[4][:2] == b"\0\3" and _TAP[4][14:16] == (0x4000).to_bytes(2, "little")
assert len(COLD) <= 4096 and b'\xef""\xaf:\xef""\xaf:' in _TAP[1], "loader must load CODE, then the cold page"
# Layer state is private: these are the addresses of its fields in the linked image.
CHAT, PEER = 6, 19  # resident ConversationState, ContactProfile sizes
RECORD, DRAFT = 21, 121  # SRAM records: serial + name per contact, draft per chat (memory_map.h)
DIRECTORY, DRAFTS, LISTS = 0, 1, 2  # Memoria regions
CONTACTS, CHATS, ROWS = 128, 16, 64  # directory slots, chats, history rows per chat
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


def region(machine, number):
    return machine.page(machine.memory[TABLE["_memory_pages"] + number])


def sram_write(machine, number, offset, data):
    page = machine.memory[TABLE["_memory_pages"] + number]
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
    machine.pc, machine.sp = 0x1000, 0xFF58 - len(stack_args)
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
                machine.set_memory_block(0x2300, machine.history_rows.get(machine.hl, bytes(64)))
                machine.hl = 0x2300
            elif machine.pc == TABLE["_history_write"]:
                args = bytes(machine.memory[machine.sp + 2:machine.sp + 6])
                index, pointer = struct.unpack("<HH", args)
                text = bytes(machine.memory[pointer:pointer + 64]).split(b"\0", 1)[0]
                assert index < CHATS * ROWS and len(text) <= 63
                machine.history_writes += 1
                if machine.history_writes == machine.history_fail_at:
                    machine.hl = 0
                else:
                    machine.history_rows[index] = text.ljust(64, b"\0")
                    machine.hl = 1
            else:
                assert machine.pc == 0x1003
                break
            target = int.from_bytes(machine.memory[machine.sp:machine.sp + 2], "little")
            machine.sp += 6 if machine.pc == TABLE["_history_write"] else 2
            machine.pc = target
    assert (machine.sp, machine.ix, machine.iy, machine.iff1, machine.iff2) == (0xFF58, 0x1234, 0x5678, iff, iff), name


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


def boot():
    """Real CRT/main: loaded errors preserve the loader block and retry only on ENTER."""
    def start(present, available):
        m = z80.Z80Machine()
        m.set_memory_block(0x4000, b"\xA5" * (65536 - 0x4000))
        m.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
        # The BASIC loader has cleared the bitmap/attributes before loading the cold block.
        m.set_memory_block(0x4000, bytes(6912))
        m.set_memory_block(cold.COLD_LOAD, COLD)
        m.next_page = cart_sram.LAST_PAGE - available + 1
        if present:
            m.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
        m.set_memory_block(TABLE["_history_init"], bytes.fromhex("2e01c9"))
        m.set_input_callback(lambda port: 0xFF)
        m.pc, m.sp = TABLE["__crt_org_code"], 0xFF58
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

    for present, available in ((False, 0), *((True, n) for n in range(4)), (True, 4)):
        m = start(present, available)
        payload = bytes(m.memory[0x4000:0x5000])
        if available < 4:
            until(m, "_frame_wait")
            assert len(m.sram) == (available if present else 0)
            assert m.sram_copies == 0, "boot failure mapped SRAM"
            reason = "No free SRAM. Press ENTER to retry" if present else "No Spectranext. Press ENTER to retry"
            expect_ikkle(m, reason, 0, 22)
            columns = (len(reason) + 1) // 2
            assert bytes(m.memory[0x5800 + 22 * 32:0x5800 + 22 * 32 + columns]) == b"\x47" * columns, "error text is invisible"
            for _ in range(3):
                assert bytes(m.memory[0x4000:0x5000]) == payload, "error destroyed retry payload"
                held = len(m.sram)
                finish_wait(m); until(m, "_frame_wait")
                assert len(m.sram) == held and m.sram_copies == 0, "startup retried without ENTER"
            # Cartridge inserted / page availability restored, followed by one ENTER.
            m.set_memory_block(TABLE["_net_cartridge"], bytes.fromhex("2e01c9"))
            m.set_input_callback(lambda port: 0xFE if port & 0x40FF == 0x00FE else 0xFF)  # row 6, ENTER
            m.next_page = cart_sram.FIRST_PAGE
            finish_wait(m)
        until(m, "_app_init")
        assert len(m.sram) == 4 and m.sram_copies == 1, "boot did not copy cold data exactly once"
        assert bytes(m.memory[0x4000:0x5000]) == payload, "drawing preceded cold copy"
        assert bytes(region(m, 3)) == payload
        m.clear_breakpoint(TABLE["_app_init"])
        until(m, "_app_connect")
        assert bytes(region(m, 3)) == payload, "UI damaged cold SRAM"
        assert bytes(m.memory[0x4000:0x5000]) != payload, "normal UI did not render"
        assert m.memory[TABLE["_connected"]] == 0
        assert cstring(bytes(m.memory[TABLE["_clock_cache"]:TABLE["_clock_cache"] + 8])) == b"--:--:--"

    # The shared copy gate independently rejects every unreserved region.
    m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003)
    m.set_memory_block(0x2200, b"KEEP")
    for number in range(4):
        for operation in ("_memory_read", "_memory_write"):
            call(m, operation, stack_args=struct.pack("<BHHH", number, 0, 0x2200, 4))
            assert bytes(m.memory[0x2200:0x2204]) == b"KEEP" and m.sram_copies == 0


def ready(machine):
    machine.set_memory_block(0x2200, b"Ignacio\0")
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


def key(machine, value, *, frame="_taboption_tick"):
    """One key, then the frames a label roll needs: the main loop ticks it once a frame."""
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
        key(machine, value)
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
            text = bytes(machine.memory[TABLE["_draft"]:TABLE["_draft"] + state[DRAFT_LEN]])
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
    return [cstring(machine.history_rows.get(base + ((head + n) % ROWS), bytes(64)))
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
        at = font + (ord(char) - 32) * 2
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
    if tab < 3:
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

    machine.set_memory_block(TABLE["_last_k"], bytes(4))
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

    shortcuts = [((0, 0), (3, bit)) for bit in range(5)] + [((0, 0), (4, bit)) for bit in range(5)]
    shortcuts += [((0, 0), (7, 0)), ((7, 1), (2, 0)), ((7, 1), (2, 1)), ((7, 1), (2, 2)), ((7, 1), (5, 2))]
    for modifier, base in shortcuts:
        machine.set_memory_block(TABLE["_last_k"], bytes(4))
        assert read(modifier, base)
        assert read((0, 0), (7, 1), base) == 0
        for _ in range(40): assert read(base) == 0, ("shortcut release typed", modifier, base)
        for _ in range(9): read()
        assert read(base), ("released base stayed blocked", base)
    for keys, expected in [(((6, 0),), 13), (((0, 0), (3, 0)), 7), (((0, 0), (3, 1)), 6),
                           (((0, 0), (7, 0)), 3), (((7, 1), (5, 2)), 130), (((7, 1), (2, 2)), 133)]:
        machine.set_memory_block(TABLE["_last_k"], bytes(4))
        assert read(*keys) == expected
        for _ in range(40): assert read(*keys) == 0, ("transition repeated", expected)
    for keys in [((0, 0), (4, 4)), ((0, 0), (3, 2)), ((7, 1), (2, 1))]:
        machine.set_memory_block(TABLE["_last_k"], bytes(4))
        first = read(*keys)
        assert first and first in [read(*keys) for _ in range(25)], "navigation lost repeat"

    machine.set_memory_block(TABLE["_last_k"], bytes(4))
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
    machine.set_memory_block(TABLE["_last_k"], bytes(4))
    return ["raw keyboard ULA ports: Break/Edit/Tab/Scroll/Delete/arrows/quote/letters", "raw keyboard preserves ABI with IFF enabled and disabled", "Shift-release suppression", "shortcut base suppressed until physical release, including both shifts", "transition keys never repeat; navigation, text and Delete still repeat"]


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


def stubbed_client():
    """The linked client with XFS intercepted, the network stubbed in emulator RAM and its SRAM
    pages reserved and the cold page filled, as the loader, main and app_prepare_storage leave
    them: the cold TAP block on the screen, then memory_boot."""
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    machine.set_memory_block(cold.COLD_LOAD, COLD)
    call(machine, "_memory_boot")
    assert machine.hl & 255 == 1
    machine.history_rows = {}
    machine.history_reads = machine.history_writes = machine.history_fail_at = 0
    machine.set_breakpoint(TABLE["_history_read"]); machine.set_breakpoint(TABLE["_history_write"])
    machine.set_memory_block(TABLE["_history_init"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_send_message"], b"\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_saved_set_favorite"], b"\xC1\xD1\x33\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_saved_set_blocked"], b"\xC1\xD1\x33\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_state"], bytes.fromhex("2e01c9"))
    machine.set_memory_block(TABLE["_net_request"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_hold"], b"\x2E\x00\xC9")
    for symbol in ("_net_cancel_send", "_net_close", "_net_forget", "_net_block", "_net_reject", "_frame_wait"):
        machine.set_memory_block(TABLE[symbol], b"\xC9")
    machine.set_memory_block(TABLE["_net_poll"], b"\x21\x00\x21\x34\xC9")
    machine.set_memory_block(TABLE["_net_identify"], bytes.fromhex("210024c9"))  # borrowed boot scratch
    machine.set_memory_block(TABLE["_saved_load_all"], bytes.fromhex("2e01c9"))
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

    m = setup(); menu_open(m, 2); key(m, "6")
    for _ in range(30): physical(m, (6, 0))
    assert not m.memory[0x2102] and cstring(contact(m, 0, 19, 121)) == b"draft", "held menu Enter sent a draft"
    m = setup(); key(m, 10); key(m, 13); key(m, "b"); key(m, 11); key(m, 13); key(m, 10)
    for _ in range(30): physical(m, (6, 0))
    assert m.memory[TABLE["_view"]] == 1 and not m.memory[0x2102] and cstring(contact(m, 1, 19, 121)) == b"b"
    m = setup(); physical(m, (0, 0), (4, 4))
    for _ in range(30): physical(m, (4, 4))
    assert m.memory[TABLE["_selected"]] == 1 and cstring(contact(m, 0, 19, 121)) == b"draft"
    physical(m); physical(m, (4, 4))
    assert cstring(contact(m, 0, 19, 121)) == b"draft6"
    m = setup(); menu_open(m, 0); assert cstring(bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12])) == b"DISCNT"
    call(m, "_app_disconnect", 0); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); assert bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12]) == b"ONLINE"
    ready(m); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); assert bytes(m.memory[TABLE["_ui_menu_labels"] + 6:TABLE["_ui_menu_labels"] + 12]) == b"DISCNT"

    m = setup()
    m.set_memory_block(0xFD58, b"\xA5" * 512)
    free = TABLE["__BSS_END_tail"]
    m.set_memory_block(free, b"\xA7" * (0xFD58 - free))
    for i in range(2, 16): peer(m, i, "Peer_%d" % i)
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    for at, magic, first in ((0, b"OZF2", 10), (LIST, b"OZB2", 100)):
        data = bytearray(LIST); data[:4] = magic
        for i in range(8): data[4 + i * 8:12 + i * 8] = (first + i).to_bytes(8, "big")
        for byte in data[:LIST - 1]: data[LIST - 1] ^= byte
        sram_write(m, LISTS, at, data)
    atomic = TABLE["_spxf_replace_atomic"]
    # Actual list serializer and rollback; only the cartridge transaction is stubbed.
    success = b"\xC1" + b"\x33" * 8 + b"\xC5\x21\x00\x00\xC9"
    m.set_memory_block(atomic, success)
    menu_choose(m, 3, 0)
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

    m.sdk_stubs = {TABLE["_spxf_select_slot"]: (ok, 2), TABLE["_spxn_rom_error_clear"]: (ok, 2),
                   TABLE["_spxf_open"]: (open_saved, 8), TABLE["_spxf_read"]: (read_saved, 7),
                   TABLE["_spxf_close"]: (ok, 2)}
    for address in m.sdk_stubs: m.set_breakpoint(address)
    m.set_memory_block(atomic, success.replace(b"\x21\x00\x00", b"\x21\xFF\xFF"))
    key(m, 13)
    assert region(m, LISTS)[:LIST] == before, "failed save changed list"
    assert xfs["at"] == LIST and xfs["reads"] > 1 and m.memory[TABLE["_lists_ready"]] == 1
    m.set_memory_block(atomic, success)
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
    call(m, "_app_disconnect", 0); call(m, "_app_menu_config"); key(m, 13)
    assert not any(region(m, LISTS)[20:28]), "offline remove failed with sixteen occupied contact slots"
    key(m, 3); m.set_memory_block(TABLE["_lists_ready"], b"\0\0"); call(m, "_app_menu_config")
    expect_pixels(m, text_reference("LIST UNAVAILABLE; RECONNECT", 12, 48))
    assert m.memory[TABLE["_saved_index"]] == 255
    assert bytes(m.memory[free:0xFD58]) == b"\xA7" * (0xFD58 - free), "saved manager wrote past BSS"
    # 32 entries: eight rows follow the selection, and the footer rows stay the footer.
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    data = bytearray(LIST); data[:4] = b"OZF2"
    for i in range(32): data[4 + i * 8:12 + i * 8] = (100 + i).to_bytes(8, "big")
    for byte in data[:LIST - 1]: data[LIST - 1] ^= byte
    sram_write(m, LISTS, 0, data)
    key(m, 3); call(m, "_app_menu_config")
    m.memory[TABLE["_saved_index"]] = 31; call(m, "_ui_render", 16)
    expect_pixels(m, text_reference("> %016X" % 131, 12, 104))
    expect_pixels(m, text_reference("%016X" % 124, 20, 48))
    expect_pixels(m, text_reference("CS+6/7: SELECT", 12, 112))
    touched = [i for i, byte in enumerate(m.memory[0xFD58:0xFF58]) if byte != 0xA5]
    navigation_saved_test.stack = 512 - min(touched)
    assert navigation_saved_test.stack < 512
    return ["held Enter cannot cross menu/list into sending; shortcut release never edits a draft",
            "connection transitions close stale STATUS menus",
            "CONFIG manages all saved entries offline with full live slots, atomic rollback and background unread"]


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
                key(m, 10)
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
            key(m, 10)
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
    """Independent display contract: four nonempty groups, names only in the cursor walk."""
    groups = [[] for _ in range(4)]
    for slot in range(CONTACTS):
        f = facts(machine, slot)
        if not f & 1 or (machine.memory[TABLE["_favorites_only"]] and not f & 16):
            continue
        g = 3 if f >> 5 & 3 == 3 else 0 if f & 128 else 1 if f & 16 else 2
        groups[g].append(slot)
    for g in (1, 2):
        groups[g].sort(key=lambda slot: (not bool(facts(machine, slot) & 2), slot))
    return [row for g, slots in enumerate(groups) if slots for row in [CONTACTS + g, *slots]]


def full_roster_test():
    """All 64 arrivals stay inside the twelve-row panel and its footer."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine)
    allowed = cells(5, 16, 24, 31) | cells(18, 18, 24, 31)
    writes, counts = [], {}

    def record(address, value):
        writes.append(address); machine.memory[address] = value

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK)
    machine.set_write_callback(record)
    for slot in range(CONTACTS):
        writes.clear()
        peer(machine, slot, f"Peer_{slot:02d}")
        # The first contact replaces the empty-lobby hint; later arrivals only change the roster.
        changed = allowed | cells(18, 18, 1, 20) if slot == 0 else allowed
        assert set(writes) <= changed, ("roster arrival outside panel", slot, set(writes) - changed)
        counts[f"roster arrival {slot + 1}"] = len(writes)
    assert bytes(machine.memory[TABLE["_count_cache"]:TABLE["_count_cache"] + 8]) == b"(11/%d)" % CONTACTS
    assert machine.memory[TABLE["_lobby_arrows"]] == 2 and machine.memory[TABLE["_lobby_top"]] == 0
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
    assert set(writes) <= cells(6, 7, 24, 31), ("cursor move outside its two rows", set(writes) - cells(6, 7, 24, 31))
    assert machine.sram_copies - copies <= 2, ("cursor move read SRAM", machine.sram_copies - copies)
    counts["cursor move"] = len(writes)
    # Right/left page twelve rows while no chat is open; the list follows the cursor.
    key(machine, 9)
    assert machine.memory[TABLE["_selected"]] == 13 and machine.memory[TABLE["_lobby_top"]] == 3
    key(machine, 9); key(machine, 8)
    assert machine.memory[TABLE["_selected"]] == 13
    key(machine, 8); key(machine, 8)
    assert machine.memory[TABLE["_selected"]] == 0 and machine.memory[TABLE["_lobby_top"]] == 0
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
    assert set(writes) <= cells(18, 18, 1, 20), "background message wrote outside the notice"
    assert cstring(bytes(machine.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"New message from Peer_127"
    writes.clear()
    for seq in range(2, ROWS + 1): receive(machine, CONTACTS - 1, seq, f"High row {seq}")
    assert chat_index(machine, CONTACTS - 1) == CHATS - 1
    assert sorted(machine.history_rows) == list(range((CHATS - 1) * ROWS, CHATS * ROWS))
    assert history(machine, CONTACTS - 1)[-1] == b"> High row %d" % ROWS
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
    assert ada_state[1:] == (110, 4)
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
    """T-35: on a 120-character draft a key or an arrow redraws only what changes."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada_lab", favorite=1); key(machine, 13)
    for i in range(119):
        key(machine, chr(97 + i % 26))

    def timed(value, label, viewport=False):
        key(machine, value)
        used = 5_000_000 - machine.ticks_to_stop
        assert used < (450_000 if viewport else 15_000), (label, used)
        before = rows(machine, 20, 21)
        call(machine, "_ui_render", 16)  # UI_ALL draws the same line from scratch
        assert rows(machine, 20, 21) == before, label

    timed("z", "key reveals hidden tail", viewport=True)
    timed(8, "left at the end")
    for _ in range(118):
        key(machine, 8)
    timed(8, "left at the start", viewport=True)
    timed(9, "right at the start")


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
    """Real history I/O keeps the 16-bit next row, caches up to the last row (KEYS - 1) and stops at KEYS."""
    keys = CHATS * ROWS
    last = keys - 1
    text = (BUILD / "OuijaZX.map").read_text()

    def local(name):
        return int(re.search(rf"^{name}\s*=\s*\$([0-9A-Fa-f]+)\s*;\s*addr,\s*\w+,\s*,\s*history_c,", text, re.M)[1], 16)

    machine = z80.Z80Machine()
    machine.next_page = cart_sram.LAST_PAGE + 1
    load_client(machine)
    machine.set_breakpoint(0x1003)
    # spxf_read callee (fd, buffer, size): count at $2000, return the requested size.
    machine.set_memory_block(TABLE["_spxf_read"], bytes.fromhex("21002034d133c1e1d5c9"))
    machine.memory[local("_active")] = 1
    machine.set_memory_block(local("_allocated"), keys.to_bytes(2, "little"))
    machine.set_memory_block(local("_next"), last.to_bytes(2, "little"))
    call(machine, "_history_read", last)
    assert int.from_bytes(machine.memory[local("_next"):local("_next") + 2], "little") == keys, "the last row lost the high next byte"
    window = local("_window")

    def start(first):
        machine.memory[local("_loaded")] = machine.memory[0x2000] = 0
        machine.set_memory_block(local("_next"), first.to_bytes(2, "little"))

    # A low page plus the last chat's page: two six-row transfers, no extra seek.
    for first in (48, keys - 26):
        start(first)
        for key in range(first, first + 12):
            call(machine, "_history_read", key)
            assert machine.hl == window + (key - first) % 6 * 64, ("row pointer", key, hex(machine.hl))
        assert machine.memory[0x2000] == 2, ("spxf_read calls for a page", first, machine.memory[0x2000])
        assert int.from_bytes(machine.memory[local("_next"):local("_next") + 2], "little") == first + 12
    start(keys - 6)
    for key in range(keys - 6, keys):
        call(machine, "_history_read", key)
        assert machine.hl == window + (key - keys + 6) * 64
    assert machine.memory[0x2000] == 1, "cache up to the last row reread the window"
    assert int.from_bytes(machine.memory[local("_next"):local("_next") + 2], "little") == keys
    call(machine, "_history_read", keys)
    assert machine.hl == 0 and machine.memory[0x2000] == 1, "row KEYS reached XFS"

    # Actual seek_row(last) must pass offset last * 64 and retain the final-row write bounds.
    # spxf_seek callee: unpack fd/offset/whence/position, record low offset, return position.
    machine.set_memory_block(TABLE["_spxf_seek"], bytes.fromhex("e1c1d1f1e3783202207b3203207023732372233600210000c9"))
    machine.set_memory_block(TABLE["_spxf_write"], bytes.fromhex("21042034d133c1e1d5c9"))
    machine.memory[0x2004] = 0
    machine.set_memory_block(0x2300, b"> High row\0")
    call(machine, "_history_write", stack_args=struct.pack("<HH", last, 0x2300))
    assert machine.hl & 255 == 1 and machine.memory[0x2004] == 2
    assert bytes(machine.memory[0x2002:0x2004]) == (last * 64).to_bytes(2, "little")
    call(machine, "_history_write", stack_args=struct.pack("<HH", keys, 0x2300))
    assert machine.hl & 255 == 0 and machine.memory[0x2004] == 2, "write row KEYS reached XFS"
    machine.set_memory_block(local("_allocated"), b"\0\0")
    machine.set_memory_block(0x2002, b"##\0")
    call(machine, "_history_write", stack_args=struct.pack("<HH", keys, 0x2300))
    assert machine.hl & 255 == 0 and machine.memory[0x2004] == 0, "invalid row preallocated records"
    assert bytes(machine.memory[0x2002:0x2004]) == b"##", "invalid row reached seek"
    assert bytes(machine.memory[local("_allocated"):local("_allocated") + 2]) == b"\0\0"

    # Drive real scroll keys through the app and XFS window starting with a cold cache.
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada", favorite=1)
    machine.next_page = cart_sram.LAST_PAGE + 1  # Exercise XFS prefetch; SRAM mirrors have their own integration check.
    call(machine, "_app_key", 13)
    machine.memory[chat_at(machine, 0, COUNT)] = ROWS  # full ring
    machine.set_memory_block(local("_allocated"), ROWS.to_bytes(2, "little"))
    start(0)
    for step in range(1, 13):
        call(machine, "_app_key", 128)
        assert machine.memory[chat_at(machine, 0, SCROLL)] == step
        assert machine.memory[0x2000] == (step + 5) // 6, ("backward XFS refills", step)
        assert int.from_bytes(machine.memory[0x2002:0x2004], "little") == (ROWS - 18 if step <= 6 else ROWS - 24) * 64


def match_api_test():
    """The parser as linked: SDCC's code, recursion and stack, over a stubbed driver."""
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    machine.set_memory_block(0x2000, b"{}\0safe\0")
    wire = {"data": b"", "at": 0}

    def word(at):
        return machine.memory[at] | machine.memory[at + 1] << 8

    def text(at, size=64):
        return bytes(machine.memory[at:at + size]).split(b"\0")[0]

    def poll():
        machine.hl = 4 if wire["at"] < len(wire["data"]) else 0  # SPXN_POLLIN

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
        machine.pc, machine.sp = 0x1000, 0xFF58 - len(stack_args)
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
    machine.set_memory_block(0xFD58, b"\xA5" * 512)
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
    touched = [i for i, byte in enumerate(machine.memory[0xFD58:0xFF58]) if byte != 0xA5]
    stack = 512 - min(touched)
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
    assert history(machine, 0) == [b"> " + b"x" * 37]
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
    expect_ikkle(m, "OFFLINE. STATUS > ONLINE RETRIES".rjust(36), 3, 18)
    # The first frame must already be readable when the cartridge identity call begins.
    def identify():
        expect_pixels(m, text_reference("OUI-JA!", 16, 56))
        expect_pixels(m, text_reference("1/3  CHECKING IDENTITY AND LISTS", 20, 96))
        m.hl = 0x2400
    m.sdk_stubs = {TABLE["_net_identify"]: (identify, 2)}
    m.set_breakpoint(TABLE["_net_identify"])
    call(m, "_app_connect")
    phases = ("1/3  CHECKING IDENTITY AND LISTS", "2/3  FINDING PUBLIC ADDRESS",
              "3/3  JOINING THE LOBBY", "RETRYING LOBBY CONNECTION")
    for phase, text in enumerate(phases, 1):
        if phase != 1:
            call(m, "_app_lobby_phase", phase)
        expect_pixels(m, text_reference("OUI-JA!", 16, 56))
        expect_pixels(m, text_reference("SPECTRANEXT MESSENGER", 20, 64))
        expect_pixels(m, text_reference("(C) 2026 M. IGNACIO MONGE GARCIA", 20, 72))
        expect_pixels(m, text_reference(text.ljust(32), 20, 96))
        expect_ikkle(m, "CONNECTING. EDIT OPENS MENU".rjust(36), 3, 18)
        if phase == 3:
            snapshot(m, "ui-lobby-joining")
    m.set_memory_block(0x2400, b"No MATCH reply; retrying" + bytes(1))
    call(m, "_app_disconnect", 0x2400)
    for _ in range(8):
        call(m, "_ui_tick")
    expect_ikkle(m, "NO MATCH REPLY; RETRYING", 3, 18)
    call(m, "_app_connect")
    ready(m)
    for _ in range(250):
        call(m, "_ui_tick")
    expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(36), 3, 18)
    call(m, "_app_lobby_phase", 4)  # MATCH can drop after accepting an empty lobby.
    expect_ikkle(m, "CONNECTING. EDIT OPENS MENU".rjust(36), 3, 18)
    ready(m)
    expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(36), 3, 18)
    for row in (7, 8, 9, 12):
        expect_pixels(m, text_reference(" " * 34, 20, row * 8))
    peer(m, 0, "Ada", favorite=1)
    expect_ikkle(m, "CS+6/7 SELECT. EDIT OPENS MENU".rjust(36), 3, 18)
    key(m, 13)
    for char in "private draft":
        key(m, char)
    expect_ikkle(m, "ENTER SENDS. BREAK CONTACTS".rjust(36), 3, 18)
    panel = rows(m, 5, 16)
    draft = rows(m, 20, 21)
    reads = m.history_reads
    call(m, "_app_lobby_phase", 4)
    assert rows(m, 5, 16) == panel and rows(m, 20, 21) == draft and m.history_reads == reads
    return ["connection card follows checking/STUN/MATCH/retry, clears on ready, preserves live chat; footer follows context and errors"]


def request_notice_test():
    """The request glyph owns a separate footer cell, with alias or Y/N and no legend."""
    m = stubbed_client(); call(m, "_app_init"); ready(m)
    peer(m, 0, "Alice", favorite=1); peer(m, 1, "Bob")
    from test_v40 import REQUEST_MARKER as question
    def glyph(): return bytes(m.memory[screen_address(8, 144 + y)] for y in range(8))
    def ticks(n):
        for _ in range(n): call(m, "_ui_tick")
    def same_redraw():
        settle_lobby(m)
        before = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
        assert bytes(m.memory[0x4000:0x5B00]) == before, "request footer redraw differs"
    key(m, 7)
    menu = tuple(m.memory[TABLE["_ui_menu_" + part]] for part in ("visible", "focus", "item"))
    call(m, "_app_request", 1); ticks(8)
    assert tuple(m.memory[TABLE["_ui_menu_" + part]] for part in ("visible", "focus", "item")) == menu
    key(m, 7)
    assert cstring(bytes(m.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Bob"
    assert glyph() == question
    expect_ikkle(m, "BOB", 5, 18)
    expect_pixels(m, {(x, y): 0 for x in range(16, 20) for y in range(144, 152)})
    m.set_memory_block(0x2200, b"Bob\0")
    before = bytes(m.memory[0x4000:0x5B00])
    timer = m.memory[TABLE["_notif_timeout"]]
    call(m, "_ui_request", 0x2200)
    assert bytes(m.memory[0x4000:0x5B00]) == before, "repeated request repainted"
    assert m.memory[TABLE["_notif_timeout"]] == timer
    key(m, 10)
    assert glyph() == question; expect_ikkle(m, "Y/N", 5, 18)
    ticks(250)
    assert glyph() == question; expect_ikkle(m, "Y/N", 5, 18)
    same_redraw()
    key(m, "n"); ticks(8)
    assert not any(bits & 0xF0 for bits in glyph()), "rejection left request glyph"
    expect_ikkle(m, "REQUEST REJECTED", 3, 18)
    key(m, 11); call(m, "_app_request", 1); ticks(8)
    assert glyph() == question
    ticks(250)
    assert not any(bits & 0xF0 for bits in glyph()), "unselected request glyph did not expire"
    expect_ikkle(m, "CS+6/7 SELECT. EDIT OPENS MENU".rjust(36), 3, 18)
    same_redraw()
    call(m, "_ui_request", 0x2200); ticks(8)
    # The same alias used as an ordinary notice must release the icon cell too.
    call(m, "_ui_notify", 0x2200); ticks(8)
    # Ordinary text restores the original x12 origin, including this cell's right nibble.
    assert not any(bits & 0xF0 for bits in glyph()); expect_ikkle(m, "BOB", 3, 18)
    for theme in (2, 3, 4, 1):
        call(m, "_ui_request", 0x2200); ticks(8)
        call(m, "_ui_key", ord(str(theme)))
        assert glyph() == question; same_redraw()
        m.set_memory_block(0x2220, b"Other notice\0"); call(m, "_ui_notify", 0x2220); ticks(8)
        assert not any(bits & 0xF0 for bits in glyph()); same_redraw()
    assert not m.memory[TABLE["_ui_menu_visible"]]
    return ["request footer: alias/icon and Y/N, repeat preservation, expiry/rejection/ordinary-notice cleanup and four-theme redraw equivalence"]


def request_notice_cache_test():
    """Count actual ULA writes, including the icon half-cell shared with notice text."""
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
    from test_v40 import REQUEST_MARKER as question

    def glyph():
        return bytes(m.memory[screen_address(8, 144 + y)] for y in range(8))

    def redraw():
        before = bytes(m.memory[0x4000:0x5B00])
        call(m, "_ui_render", 16)
        assert bytes(m.memory[0x4000:0x5B00]) == before, (
            "cached request differs from full redraw"
        )

    for theme in (1, 2, 3, 4):
        call(m, "_ui_key", ord(str(theme)))
        call(m, "_ui_ask", 1)
        assert glyph() == question
        for request in (False, True):
            m.set_memory_block(0x2200, b"Long notification under the prompt\0")
            writes.clear()
            call(m, "_ui_request" if request else "_ui_notify", 0x2200)
            assert not writes, "hidden notice repainted the selected request"
            for tick in range(250):
                writes.clear()
                call(m, "_ui_tick")
                assert not writes, (
                    "unchanged Y/N repainted ULA",
                    theme,
                    request,
                    tick,
                    writes,
                )
            assert m.memory[TABLE["_ask_on"]] == 5, (
                "expired request flag survived under Y/N"
            )
            assert glyph() == question
            expect_ikkle(m, "Y/N", 5, 18)
            redraw()
        call(m, "_ui_ask", 0)
        m.set_memory_block(0x2200, b"A long request alias for scrolling\0")
        call(m, "_ui_request", 0x2200)
        for _ in range(6):
            call(m, "_ui_tick")
            assert glyph() == question
            redraw()
        writes.clear()
        call(m, "_ui_request", 0x2200)
        assert not writes, "repeated request repainted ULA"
        for _ in range(244):
            call(m, "_ui_tick")
        assert m.memory[TABLE["_ask_on"]] == 0, (
            "expired unselected request flag survived"
        )
        assert not any(bits & 0xF0 for bits in glyph())
        expect_ikkle(m, "LOBBY READY. EDIT OPENS MENU".rjust(36), 3, 18)
        redraw()
    return [
        "request cache: zero ULA writes for Y/N slides/expiry, cleared request state, shared icon cell and full redraw in four themes"
    ]


def request_notice_length_test():
    m = stubbed_client()
    m.memory[TABLE["_ask_on"]] = 1  # Compose the selected request, which reserves two half-cells.
    for text in (b"", b"Y", b"Y/N", b"YES/NO", b"X" * 40):
        m.set_memory_block(0x2200, text + b"\0" + b"POISON" * 7)
        m.set_memory_block(TABLE["_chat_text"], b"!" * 42)
        call(m, "_compose_notice", 0x2200)
        assert m.hl & 255 == 1
        actual = cstring(
            bytes(m.memory[TABLE["_chat_text"] : TABLE["_chat_text"] + 42])
        )
        assert actual == b"  " + text[:34], (
            "request keys ignored NUL or footer width",
            text,
            actual,
        )
        end = TABLE["_chat_text"] + len(actual) + 1
        assert bytes(m.memory[end : TABLE["_chat_text"] + 42]) == b"!" * (
            41 - len(actual)
        ), "request keys copied beyond NUL"
    return [
        "request key text: empty, short, current, longer and overlong strings respect NUL and 34-cell limit"
    ]


def main():
    from test_v40 import check_v40, pixels
    from test_resident_ops import check_resident_ops
    from test_chat_pages import mirrors, exhausted

    report = json.loads((BUILD / "build.json").read_text())
    check_resident_ops(stubbed_client(), TABLE, call)
    for name, digest in report["source_sha256"].items():
        assert sha256(ROOT / name) == digest, ("stale source", name)
    for name, digest in report["artifact_sha256"].items():
        assert sha256(BUILD / name) == digest, ("stale artifact", name)
    layout = stubbed_client()
    call(layout, "_memory_init"); assert layout.hl & 255 == 1 and len(layout.sram) == 4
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
    boot(); scroll_test(); lobby_scroll_test(); draft_cursor_test(); long_draft_test(); draft_wrap_cursor_test(); history_wrap_test(); codec_test(); renamed_history_test(); menu_focus_test(); menu_pixels_test()
    roster_counts = full_roster_test()
    parser_stack, match_timing = match_api_test()
    checks = connection_card_test() + chat_focus_restore_test() + check_v40() + request_notice_test() + request_notice_cache_test() + request_notice_length_test()
    mirrors(); exhausted(0); exhausted(1)
    checks += ["16 independent SRAM chat mirrors preserve XFS writes, delivery/recycle and reconnect; exhausted four/five-page cartridges retain XFS fallback without repeated allocations"]
    machine = stubbed_client()
    machine.set_memory_block(0xFD58, b"\xA5" * 512)
    free = TABLE["__BSS_END_tail"]
    machine.set_memory_block(free, b"\xA7" * (0xFD58 - free))
    writes, write_counts = [], roster_counts
    chat = cells(5, 16, 1, 22)
    lobby = cells(5, 16, 24, 31)
    editor = cells(20, 21, 1, 31)
    notice = cells(18, 18, 1, 22)
    rail = cells(23, 23)
    top = cells(1, 2, 26, 31)
    context = cells(3, 3, 1, 22)
    count = cells(18, 18, 24, 31)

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
               "128-contact/16-chat SRAM layout and roster arrivals stay inside twelve rows and footer; the last chat owns history 960..1023",
               "real XFS reads keep the 9-bit next row, cache to row 255 and reject row 256",
               "longer renamed contacts retain every stored first-row character across redraws/themes",
               "EDIT opens on the exact v40 STATUS selection, navigation preserves action text and close hides the entire rail",
               "12-row chat and contact scroll preserve the surrounding screen and ABI with IFF 0/1"]

    for theme in range(1, 5):
        reads = machine.history_reads
        menu_choose(machine, 2, theme - 1)
        assert machine.memory[TABLE["_current_theme"]] == theme
        assert machine.history_reads == reads, "theme change must not read history"
        same_as_redraw(f"theme {theme}")
        measured("theme repeated", lambda: call(machine, "_ui_key", ord(str(theme))), set(), 0)
        call(machine, "_ui_notify", 0x2220)
        measured("notification", lambda: tick(8), notice | lobby)
        preserved = bytes(machine.memory[a] for a in sorted(chat | editor | context | top))
        measured("menu open", lambda: key(machine, 7), rail)
        assert machine.memory[TABLE["_ui_menu_visible"]] == 1
        measured("menu close", lambda: key(machine, 3), rail)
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
    measured("editor bounds", lambda: [key(machine, k) for k in (11, 8, 9)], set(), 0)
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
    measured("point at peer", lambda: key(machine, 10), lobby | notice)
    expect_ikkle(machine, "CS+6/7 SELECT. EDIT OPENS MENU".rjust(36), 3, 18)
    assert machine.memory[TABLE["_view"]] == 0 and machine.memory[TABLE["_selected"]] == 1
    measured("request", lambda: key(machine, 13), notice)
    assert cstring(bytes(machine.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37])) == b"Chat request sent"
    assert machine.memory[TABLE["_view"]] == 0 and not history(machine, 1)
    link(machine, 1)
    assert machine.memory[TABLE["_view"]] == 1 and trust(machine, 1) == 2
    for char in "Draft to Ben": key(machine, char)
    point_at(0); key(machine, "!")
    assert machine.memory[TABLE["_selected"]] == 1 and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben!"
    key(machine, 12); point_at(0); key(machine, 13)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hi Ada" and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    tick(250)
    pumps = machine.memory[0x2100]
    measured("menu roll", lambda: (menu_open(machine, 0), key(machine, "6", frame="_app_pump"), key(machine, "8", frame="_app_pump"), key(machine, "6", frame="_app_pump"), key(machine, "7", frame="_app_pump")), rail)
    assert machine.memory[0x2100] != pumps, "menu animation stopped pumping network"
    key(machine, 3)
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    for tab in (3, 4, 5):
        menu_choose(machine, tab, 0)
        assert machine.memory[TABLE["_ui_menu_focus"]] == tab, "closed menu lost focus"
        if tab == 3:
            assert machine.memory[TABLE["_saved_list"]] == 1; key(machine, 3)
        else:
            buf = cstring(bytes(machine.memory[TABLE["_notif_buf"]:TABLE["_notif_buf"] + 37]))
            if tab == 4:
                assert buf.startswith(b"HELP 1/3:")
            else:
                assert buf == b"OUI-JA!  M. Ignacio Monge  GPL-2.0"
        tick(250)
    menu_choose(machine, 1, 0)
    assert contact(machine, 0, 17) == b"\x01"
    menu_choose(machine, 1, 4)
    assert machine.memory[TABLE["_favorites_only"]] == 1 and machine.memory[TABLE["_view"]] == 0
    assert all(contact(machine, slot, 17)[0] for slot in lobby_rows(machine) if slot < CONTACTS)
    menu_choose(machine, 1, 4)
    assert not machine.memory[TABLE["_favorites_only"]]
    menu_choose(machine, 1, 0)
    point_at(1); key(machine, 13)
    ben_chat = chat_index(machine, 1)
    assert ben_chat is not None
    # Both menu actions must finish painting the notice before synchronous storage begins.
    footer = TABLE["_footer_cache"]
    def save_block():
        assert bytes(machine.memory[footer:footer + 36]).rstrip(b" ") == b"SAVING BLOCK LIST..."
        machine.hl = 1
    save = TABLE["_saved_set_blocked"]
    machine.sdk_stubs = {save: (save_block, 5)}  # return address, serial pointer and flag
    machine.set_breakpoint(save)
    menu_choose(machine, 1, 1)
    assert bytes(machine.memory[footer:footer + 36]).rstrip(b" ") == b"BLOCKED (USER > UNBLCK)"
    assert machine.memory[TABLE["_view"]] == 255 and trust(machine, 1) == 3
    assert chat_index(machine, 1) == ben_chat
    assert cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    call(machine, "_app_link_allowed", 1)
    assert not (machine.hl & 255)
    menu_choose(machine, 1, 1)
    assert bytes(machine.memory[footer:footer + 36]).rstrip(b" ") == b"CONTACT UNBLOCKED"
    assert machine.memory[TABLE["_view"]] == 255 and trust(machine, 1) == 0
    assert chat_index(machine, 1) == ben_chat and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    point_at(0); key(machine, 13); tick(258)
    checks += ["four themes preserve cache/history contracts and incremental/full redraw equivalence",
               "insert/delete and per-peer drafts survive selection, requests, TAB and menu navigation",
               "six tabs, initial STATUS focus, direct CONFIG/HELP/ABOUT and cooperative network pumping",
               "favorite/filter and block/unblock keep the contact; BLOCK retains the closed chat and draft"]

    reads = machine.history_reads
    measured("send", lambda: key(machine, 13), cells(5, 5, 1, 22) | editor)
    assert machine.history_reads == reads and history(machine, 0) == [b"? Hi Ada"]
    assert machine.memory[0x58A1] == 0x43
    theme_marks("pending")
    assert contact(machine, 0, 140) == b"\0"
    call(machine, "_app_link_allowed", 1); assert chat_index(machine, 1) == 1
    machine.history_rows[ROWS] = b"+ Confirmado".ljust(64, b"\0")
    machine.memory[chat_at(machine, 1, COUNT)] = 1
    point_at(1); key(machine, 13); link(machine, 1)
    assert machine.memory[0x58A1] == 0x43
    point_at(0); key(machine, 13)
    assert machine.memory[0x58A1] == 0x43
    del machine.history_rows[ROWS]; machine.memory[chat_at(machine, 1, COUNT)] = 0
    measured("stale ACK", lambda: (receipt(machine, 1, 1), receipt(machine, 0, 2)), set(), 0)
    reads = machine.history_reads
    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 3, 4), 9)
    assert machine.history_reads == reads + 1 and history(machine, 0) == [b"+ Hi Ada"]
    reads = machine.history_reads
    measured("incoming", lambda: receive(machine, 0, 1, "Hi Ignacio, still here."), cells(6, 6, 1, 22))
    assert machine.history_reads == reads
    theme_marks("sent and received")
    right = {a: machine.memory[a] for a in chat}
    receive(machine, 1, 1, "Aviso en otra conversacion")
    assert contact(machine, 1, 18) == b"\x01" and all(machine.memory[a] == b for a, b in right.items())
    tick(250)
    measured("unread blink", lambda: tick(25), cells(6, 6, 24, 25), 9)
    measured("background presence", lambda: peer_state(machine, 1, 2), cells(6, 6, 24, 25), 9)
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1 and contact(machine, 1, 18) == b"\0"
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    checks += ["live append reads zero history rows; ACK reads one and changes only its first marker",
               "background receive/presence and unread blink never repaint active conversation"]

    protected = {a: machine.memory[a] for a in cells(0, 23) - chat - notice}
    for seq in range(2, ROWS + 10): receive(machine, 0, seq, f"Message {seq:02d} for scroll")
    assert contact(machine, 0, 141) == bytes((ROWS,))
    assert all(machine.memory[a] == b for a, b in protected.items()), "append scroll overwrote another owner"
    assert history(machine, 0)[-1] == b"> Message %d for scroll" % (ROWS + 9)
    same_as_redraw("append scroll")
    reads = machine.history_reads
    measured("scroll older", lambda: key(machine, 128), chat | notice, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads + 1
    same_as_redraw("scroll older")
    before = bytes(machine.memory[a] for a in sorted(chat))
    receive(machine, 0, 42, "Arrives while reading")
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    assert bytes(machine.memory[a] for a in sorted(chat)) == before
    point_at(1); key(machine, 13); point_at(0); key(machine, 13)
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    reads = machine.history_reads
    measured("scroll newer", lambda: key(machine, 129), chat | notice, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads + 1
    same_as_redraw("scroll newer")
    key(machine, 130)
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    before = history(machine, 0)
    machine.history_fail_at = machine.history_writes + 3
    machine.set_memory_block(0x2200, b"x" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 43, 0x2200))
    assert machine.hl & 255 == 0
    machine.history_fail_at = 0; receive(machine, 0, 43, "x" * 120)
    assert history(machine, 0) == before[4:] + [b"> " + b"x" * 31, b"i " + b"x" * 40, b"i " + b"x" * 40, b"i " + b"x" * 9]
    same_as_redraw("partial retry")
    five = ("a " + "b" * 39 + " ") * 2 + "a " + "b" * 34
    for seq, text in ((45, "c" * 40 + " " + "d" * 30), (46, "e" * 120), (47, five)):
        reads = machine.history_reads; receive(machine, 0, seq, text)
        assert machine.history_reads == reads
        same_as_redraw(f"multi-row append {seq}")
    assert history(machine, 0)[-5:] == [b"> a", b"i " + b"b" * 39, b"i a", b"i " + b"b" * 39, b"i a " + b"b" * 34]
    snapshot(machine, "ui-chat-history")
    checks += [f"{ROWS}-row ring, per-contact scroll/unread and LIVE preserve history and redraw equivalence",
               "one-row scroll reads exactly one entering history row; partial retries resume without duplicates",
               "multi-row append scrolls once and uses only supplied text"]

    tick(250)
    for index in range(125):
        measured(f"draft {index}", lambda: key(machine, "A"), editor, 1800 if index < 120 else 0)
    assert contact(machine, 0, 140) == b"\x78" and cstring(contact(machine, 0, 19, 121)) == b"A" * 120
    same_as_redraw("120-character viewport")
    machine.history_fail_at = machine.history_writes + 2; key(machine, 13); machine.history_fail_at = 0
    assert history(machine, 0)[-1] == b"! " + b"A" * 35
    assert cstring(contact(machine, 0, 19, 121)) == b"A" * 120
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
    assert history(machine, 0)[-1] == b"! csf1568" and cstring(contact(machine, 0, 19, 121)) == b"csf1568"
    tick(250)
    machine.set_breakpoint(TABLE["_draw_row"])  # quiet blink phases must skip all roster rows
    measured("idle", lambda: [(call(machine, "_app_tick"), call(machine, "_ui_tick")) for _ in range(300)], set(), 0)
    machine.clear_breakpoint(TABLE["_draw_row"])
    measured("unchanged all regions", lambda: call(machine, "_ui_render", 15), set(), 0)
    snapshot(machine, "ui-shared-final")
    checks += ["120-character draft preserved through viewport scrolling, errors and editing; letters/digits remain text",
               "clock-paused idle app/UI ticks produce zero writes; live clock is separately bounded"]

    protected = {a: machine.memory[a] for a in cells(0, 23) - notice}
    machine.set_memory_block(0x2400, b"X" * 300 + b"\0"); call(machine, "_ui_notify", 0x2400)
    start = TABLE["_notif_buf"]
    assert bytes(machine.memory[start:start + 37]) == b"X" * 36 + b"\0"
    tick(12)
    assert all(machine.memory[a] == b for a, b in protected.items()), "notice overwrote another owner"
    tick(250)
    for value in (b"one", b"two", b"three"):
        machine.set_memory_block(0x2000, value + b"\0"); call(machine, "_ui_notify", 0x2000)
    assert cstring(bytes(machine.memory[start:start + 37])) == b"three"
    menu_choose(machine, 0, 1); assert machine.memory[TABLE["_local_state"]] == 1
    menu_choose(machine, 0, 2); assert machine.memory[TABLE["_local_state"]] == 2
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_local_state"]] == 0 and machine.memory[TABLE["_connected"]] == 1
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_connected"]] == 0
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
    assert history(machine, 0) == [b"> " + b"z" * 31, b"i " + b"z" * 40, b"i " + b"z" * 40, b"i " + b"z" * 9]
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
    unanswered = bytes(machine.memory[0x4000:0x5B00])
    for value in ("x", 13, 7, 10): key(machine, value)
    assert bytes(machine.memory[0x4000:0x5B00]) == unanswered
    key(machine, "y")
    assert trust(machine, 0) == 2 and machine.memory[TABLE["_view"]] == 0
    peer(machine, 1, "Dan_lab"); call(machine, "_app_request", 1)
    tick(8); key(machine, 10); key(machine, "n")
    assert trust(machine, 1) == 0 and machine.memory[TABLE["_selected"]] == 1 and machine.memory[TABLE["_view"]] == 0
    tick(8)
    assert cstring(bytes(machine.memory[start:start + 37])) == b"Request rejected"
    menu_open(machine, 1); key(machine, "6"); key(machine, "6")
    call(machine, "_app_request", 1)
    assert not machine.memory[TABLE["_ui_menu_visible"]]
    same_as_redraw("request closes menu")
    carla = contact(machine, 0, 0, 161)
    key(machine, 3); key(machine, 13)
    assert contact(machine, 0, 0, 161) == carla and machine.memory[TABLE["_selected"]] == 0
    assert trust(machine, 1) == 1
    key(machine, 10); key(machine, "n")
    stub = bytes(machine.memory[TABLE["_net_poll"]:TABLE["_net_poll"] + 5])
    machine.set_memory_block(0x2400, b"\x3A\x01\x21\xB7\xC0\x3C\x32\x01\x21\x2E\x01\xC3" + TABLE["_app_request"].to_bytes(2, "little"))
    machine.set_memory_block(TABLE["_net_poll"], b"\xC3\x00\x24")
    for action in ("6", "8"):
        if action == "8":
            key(machine, "n")
        machine.memory[0x2101] = 1
        menu_open(machine, 0)
        if action == "8":
            key(machine, "6")  # Leaving an active action rolls back to its group.
        machine.memory[0x2101] = 0
        key(machine, action, frame="_app_pump")  # the main loop: one pump per roll frame
        assert not rolling(machine), "a hidden menu must stop its roll"
        assert machine.memory[0x2101] == 1 and not machine.memory[TABLE["_ui_menu_visible"]] and trust(machine, 1) == 1
        same_as_redraw("request interrupts roll")
    machine.set_memory_block(TABLE["_net_poll"], stub); key(machine, "n")
    checks += ["selected requests accept only Y/N/BREAK, keep other drafts and rows",
               "request under cursor closes menu immediately and interrupts its network-pumping roll"]
    assert bytes(machine.memory[free:0xFD58]) == b"\xA7" * (0xFD58 - free), "write between BSS and stack"
    touched = [i for i, byte in enumerate(machine.memory[0xFD58:0xFF58]) if byte != 0xA5]
    stack = max(512 - min(touched) if touched else 0, navigation_saved_test.stack)
    assert stack < 512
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
