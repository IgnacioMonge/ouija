"""Exercise the linked Z80 UI, not a host redraw. Requires installed z80 and Pillow."""
import json
import re
import struct
from pathlib import Path

from PIL import Image
import z80

from build import ROOT, sha256, symbols

BUILD = ROOT / "build"
TABLE = symbols(BUILD / "OuijaZX.map")
FONT = (ROOT / "assets/font64.bin").read_bytes() + bytes((0x08, 0xCE, 0xC8, 0x02, 0x6E, 0x62))  # 128, 129: chat marks
RECEIVED, SENT = "\x80", "\x81"  # solid triangles in place of > and <
THEMES = (ROOT / "assets/themes.bin").read_bytes()
BADGE = (ROOT / "assets/badge-spectranext.scr").read_bytes()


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
            if machine.pc == TABLE["_history_read"]:
                machine.history_reads += 1
                machine.set_memory_block(0x2300, machine.history_rows.get(machine.hl, bytes(64)))
                machine.hl = 0x2300
            elif machine.pc == TABLE["_history_write"]:
                args = bytes(machine.memory[machine.sp + 2:machine.sp + 6])
                index, pointer = struct.unpack("<HH", args)
                text = bytes(machine.memory[pointer:pointer + 64]).split(b"\0", 1)[0]
                assert index < 256 and len(text) <= 63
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
    machine = z80.Z80Machine()
    machine.set_memory_block(0x4000, b"\xA5" * (65536 - 0x4000))
    machine.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
    machine.set_input_callback(lambda port: 0xFF)
    machine.pc, machine.sp = TABLE["__crt_org_code"], 0xFF58
    machine.iff1 = machine.iff2 = 0
    machine.ticks_to_stop = 5_000_000
    machine.set_breakpoint(TABLE["_frame_wait"])
    machine.set_breakpoint(TABLE["_main"])  # BSS is not in the TAP: the CRT must zero it first
    zeroed = False
    while True:
        events = machine.run()
        assert not events & machine._TICKS_LIMIT_HIT, ("boot timeout", hex(machine.pc))
        if events & machine._BREAKPOINT_HIT and machine.pc == TABLE["_main"]:
            assert not any(machine.memory[TABLE["__BSS_head"]:TABLE["__BSS_UNINITIALIZED_head"]]), "BSS not zeroed"
            machine.clear_breakpoint(TABLE["_main"]); zeroed = True
        elif events & machine._BREAKPOINT_HIT:
            break
    assert zeroed and machine.pc == TABLE["_frame_wait"]
    assert machine.memory[TABLE["_connected"]] == 0
    at = TABLE["_notif_buf"]
    assert bytes(machine.memory[at:at + 64]).split(b"\0")[0] == b"Spectranext cartridge not found"
    expect_pixels(machine, text_reference("OUI-JA!", 1, 0, 2))
    expect_ikkle(machine, "[--:--]", 55, 21)


def ready(machine):
    machine.set_memory_block(0x2200, b"Ignacio\0")
    call(machine, "_app_ready", 0x2200)


def peer(machine, slot, name, state=0, favorite=0):
    serial = f"{slot + 10:016x}"
    machine.set_memory_block(0x2200, serial.encode("ascii") + b"\0")
    machine.set_memory_block(0x2220, name.encode("ascii") + b"\0")
    machine.set_memory_block(TABLE["_net_is_favorite"], bytes((0x2E, favorite, 0xC9)))
    call(machine, "_app_peer", stack_args=struct.pack("<HHB", 0x2200, 0x2220, 1))
    assert machine.hl & 255 == slot
    peer_state(machine, slot, state)


def peer_state(machine, slot, state, online=1):
    call(machine, "_app_peer_state", stack_args=bytes((slot, state, online)))


def receive(machine, slot, seq, text):
    encoded = text.encode("ascii")
    assert 1 <= len(encoded) <= 120
    machine.set_memory_block(0x2200, encoded + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", slot, seq, 0x2200))
    assert machine.hl & 255 == 1


def receipt(machine, slot, seq):
    call(machine, "_app_receipt", stack_args=struct.pack("<BH", slot, seq))


def clock(machine, hour, minute, second):
    call(machine, "_app_time", stack_args=bytes((hour, minute, second)))


def key(machine, value):
    call(machine, "_app_key", ord(value) if isinstance(value, str) else value)


def rows(machine, first, last):
    """Independent Spectrum geometry, bitmap and attributes, inclusive row range."""
    return bytes(machine.memory[screen_address(x * 8, y)]
                 for y in range(first * 8, (last + 1) * 8) for x in range(32)) + bytes(
                     machine.memory[0x5800 + first * 32:0x5800 + (last + 1) * 32])


def contact(machine, slot, offset, size=1):
    # SDCC byte-packed Contact; assert the linked array size before using offsets.
    at = TABLE["_contacts"] + slot * 161 + offset
    return bytes(machine.memory[at:at + size])


def cstring(data):
    return data.split(b"\0")[0]


def history(machine, slot):
    count, head = contact(machine, slot, 141, 2)
    return [cstring(machine.history_rows.get(slot * 32 + ((head + n) % 32), bytes(64)))
            for n in range(count)]


def envelope(machine, slot=1):
    return bytes(machine.memory[screen_address(64, (5 + slot) * 8 + scan)] for scan in range(8))


def status_clock_addresses():
    return {screen_address(x * 8, y) for y in range(168, 176) for x in range(27, 31)} | set(range(0x5ABB, 0x5ABF))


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


def expect_heart(machine, row, on):
    """USERS > ADDFAV mark: the user's 5x5 heart in cell 7 of the lobby row, red ink (theme 1)."""
    shape = bytes((0, 0, 20, 42, 34, 20, 8, 0)) if on else bytes(8)
    assert bytes(machine.memory[screen_address(56, row * 8 + scan)] for scan in range(8)) == shape, ("heart", row)
    assert not on or machine.memory[0x5800 + row * 32 + 7] & 7 == 2, ("heart ink", row)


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
    assert TABLE["_last_k"] - TABLE["_chat_cache"] == 15 * 43, "chat cache size"
    cache_at = TABLE["_chat_cache"]
    # rows = 0 scrolls one row towards older rows (down); 1..5 move the panel up that many
    # rows at once, as a message of several rows does (T-36).
    for rows_up in (0, 1, 3, 5):
        for iff in (0, 1):
            machine = z80.Z80Machine()
            load_client(machine)
            screen = bytes((i * 13 + i // 256) & 255 for i in range(0x1B00))
            machine.set_memory_block(0x4000, screen)
            cache = bytes((i * 7 + 1) & 255 for i in range(15 * 43))
            machine.set_memory_block(cache_at, cache)
            machine.set_breakpoint(0x1003)
            call(machine, "_scroll_main_zone", rows_up, iff=iff)
            assert machine.hl & 255 == (15 - rows_up if rows_up else 0), "first entering chat row"
            # Rows move up rows_up rows (towards older: one down); entering rows keep their pixels.
            step = rows_up or -1
            expected = bytearray(screen)
            for row in range(5, 20):
                if not 5 <= row + step <= 19:
                    continue
                for col in range(11, 32):
                    for scan in range(8):
                        at = screen_address(col * 8, row * 8 + scan) - 0x4000
                        expected[at] = screen[screen_address(col * 8, (row + step) * 8 + scan) - 0x4000]
                    expected[0x1800 + row * 32 + col] = screen[0x1800 + (row + step) * 32 + col]
            assert bytes(machine.memory[0x4000:0x5B00]) == expected, "scroll copied outside the right chat or skipped a Spectrum third"
            rows = [cache[r * 43:(r + 1) * 43] for r in range(15)]
            moved = rows[step:] + rows[15 - step:] if rows_up else rows[:1] + rows[:-1]
            assert bytes(machine.memory[cache_at:cache_at + 15 * 43]) == b"".join(moved), "chat cache did not follow the panel"


def stubbed_client():
    """The linked client with XFS intercepted and the network stubbed in emulator RAM."""
    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    machine.history_rows = {}
    machine.history_reads = machine.history_writes = machine.history_fail_at = 0
    machine.set_breakpoint(TABLE["_history_read"]); machine.set_breakpoint(TABLE["_history_write"])
    machine.set_memory_block(TABLE["_history_init"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_send_message"], b"\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_favorite"], b"\xC1\xD1\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_blocked"], b"\xC1\xD1\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_state"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_request"], b"\x2E\x01\xC9")
    for symbol in ("_net_cancel_send", "_net_close", "_net_forget", "_net_reject", "_frame_wait"):
        machine.set_memory_block(TABLE[symbol], b"\xC9")
    machine.set_memory_block(TABLE["_net_poll"], b"\x21\x00\x21\x34\xC9")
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

    def physical(m, *pressed):
        def port_value(port):
            value = 255
            if port & 255 == 254:
                for row, bit in pressed:
                    if not (port >> 8) & (1 << row): value &= ~(1 << bit)
            return value
        m.set_input_callback(port_value)
        call(m, "_read_key")
        value = m.l
        if value: key(m, value)
        return value

    m = setup(); menu_open(m, 2)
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
    m = setup(); menu_open(m, 0); expect_ikkle(m, "DISCNT", 0, 2, inverse=True)
    call(m, "_app_disconnect", 0); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); expect_ikkle(m, "ONLINE", 0, 2, inverse=True)
    ready(m); assert not m.memory[TABLE["_ui_menu_visible"]]
    menu_open(m, 0); expect_ikkle(m, "DISCNT", 0, 2, inverse=True)

    m = setup()
    m.set_memory_block(0xFD58, b"\xA5" * 512)
    free = TABLE["__BSS_END_tail"]
    m.set_memory_block(free, b"\xA7" * (0xFD58 - free))
    for i in range(2, 8): peer(m, i, "Peer_%d" % i)
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    for name, magic, first in (("_favorites", b"OZF1", 10), ("_blocked", b"OZB1", 100)):
        data = bytearray(141); data[:4] = magic
        for i in range(8): data[4 + i * 17:20 + i * 17] = ("%016x" % (first + i)).encode()
        for byte in data[:140]: data[140] ^= byte
        m.set_memory_block(TABLE[name], data)
    atomic = TABLE["_spxf_replace_atomic"]
    # Exercise the linked list transaction with deterministic XFS results.
    def list_readback(data):
        m.set_memory_block(0x2200, data)
        m.set_memory_block(TABLE["_read_list"], b"\x21\x00\x22\x11"
                           + TABLE["_packet"].to_bytes(2, "little")
                           + b"\x01\x8D\x00\xED\xB0\x2E\x01\xC9")

    success = b"\xC1" + b"\x33" * 8 + b"\xC5\x21\x00\x00\xC9"
    m.set_memory_block(atomic, success)
    menu_choose(m, 3, 0)
    assert m.memory[TABLE["_saved_list"]] == 1 and m.memory[TABLE["_saved_index"]] == 0
    expect_pixels(m, text_reference("000000000000000a", 96, 48))
    screen = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
    assert bytes(m.memory[0x4000:0x5B00]) == screen, "saved view differs from full redraw"
    snapshot(m, "ui-saved-friends")
    for _ in range(30): physical(m, (6, 0))
    assert not m.memory[TABLE["_favorites"] + 4] and m.memory[TABLE["_favorites"] + 21]
    assert not m.memory[0x2102] and m.memory[TABLE["_saved_index"]] == 1
    before = bytes(m.memory[TABLE["_favorites"]:TABLE["_favorites"] + 141])
    m.set_memory_block(atomic, success.replace(b"\x21\x00\x00", b"\x21\xFF\xFF"))
    list_readback(before)
    key(m, 13)
    assert bytes(m.memory[TABLE["_favorites"]:TABLE["_favorites"] + 141]) == before, "failed save changed list"
    key(m, 6); assert m.memory[TABLE["_saved_list"]] == 2
    address = TABLE["_blocked"]
    published = bytearray(m.memory[address:address + 141])
    for byte in published[4:21]: published[140] ^= byte
    published[4:21] = bytes(17)
    list_readback(published)
    key(m, 13)
    assert bytes(m.memory[address:address + 141]) == published, "published unblock was ignored"
    m.set_memory_block(TABLE["_read_list"], b"\x2E\x00\xC9")
    key(m, 13)
    assert bytes(m.memory[TABLE["_lists_ready"]:TABLE["_lists_ready"] + 2]) == b"\x01\x02"
    m.set_memory_block(atomic, success)
    key(m, 13)
    assert bytes(m.memory[address:address + 141]) == published, "unverified list could still be edited"
    chat_cells = sorted(cells(5, 19, 11, 32))
    before = bytes(m.memory[a] for a in chat_cells)
    receive(m, 0, 45, "received behind saved lists")
    assert contact(m, 0, 18) == b"\x01" and bytes(m.memory[a] for a in chat_cells) == before
    key(m, 3)
    assert not m.memory[TABLE["_saved_list"]] and cstring(contact(m, 0, 19, 121)) == b"draft"
    assert contact(m, 0, 18) == b"\0"
    call(m, "_app_disconnect", 0); call(m, "_app_menu_config"); key(m, 13)
    assert not m.memory[TABLE["_favorites"] + 21], "offline remove failed with eight occupied contact slots"
    key(m, 3); m.set_memory_block(TABLE["_lists_ready"], b"\0\0"); call(m, "_app_menu_config")
    expect_pixels(m, text_reference("List unavailable; reconnect", 96, 48))
    assert m.memory[TABLE["_saved_index"]] == 255
    assert bytes(m.memory[free:0xFD58]) == b"\xA7" * (0xFD58 - free), "saved manager wrote past BSS"
    touched = [i for i, byte in enumerate(m.memory[0xFD58:0xFF58]) if byte != 0xA5]
    navigation_saved_test.stack = 512 - min(touched)
    assert navigation_saved_test.stack < 512
    return ["held Enter cannot cross menu/list into sending; shortcut release never edits a draft",
            "connection transitions close stale STATUS menus",
            "CONFIG manages saved entries offline, reconciles XFS errors before/after rename and preserves background unread"]


def draft_cursor_test():
    """SDCC 4.5 lost the store of the cursor bit (draw_input): read the pixels, not the model."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada_lab", favorite=1); key(machine, 13)
    key(machine, "a"); key(machine, "b")
    scanline, cache = screen_address(0, 183), TABLE["_input_cache"]

    def expect(pressed, under, drawn):
        key(machine, pressed)
        assert bytes(machine.memory[scanline + 1:scanline + 3]) == bytes(under), (pressed, under)
        assert bytes(machine.memory[cache:cache + 4]) == bytes(drawn), (pressed, drawn)

    expect(8, (0x0E, 0), (0x61, 0xE2, 0x20, 0x20))  # LEFT: under b, odd column
    expect(8, (0xE0, 0), (0xE1, 0x62, 0x20, 0x20))  # LEFT: under a, even column
    expect(9, (0x0E, 0), (0x61, 0xE2, 0x20, 0x20))
    expect("x", (0, 0xE0), (0x61, 0x78, 0xE2, 0x20))  # insertion moves it with the text
    expect(9, (0, 0), (0x61, 0x78, 0x62, 0x5F))  # at the end the cursor is the _ glyph


def long_draft_test():
    """T-35: on a 120-character draft a key or an arrow redraws only what changes."""
    machine = stubbed_client()
    call(machine, "_app_init"); ready(machine); peer(machine, 0, "Ada_lab", favorite=1); key(machine, 13)
    for i in range(119):
        key(machine, chr(97 + i % 26))

    def timed(value, label):
        key(machine, value)
        used = 5_000_000 - machine.ticks_to_stop
        assert used < 15_000, (label, used)  # T-34 scanned the whole line: about 70 kT
        before = rows(machine, 22, 23)
        call(machine, "_ui_render", 16)  # UI_ALL draws the same line from scratch
        assert rows(machine, 22, 23) == before, label

    timed("z", "key at the end")
    timed(8, "left at the end")
    for _ in range(118):
        key(machine, 8)
    timed(8, "left at the start")
    timed(9, "right at the start")


def history_wrap_test():
    """SDCC 4.5 cleared the high byte of next = key + 1: row 255 must leave no valid position.
    T-36: a chat page runs the real history_read over a stubbed spxf_read: two reads of eight rows."""
    text = (BUILD / "OuijaZX.map").read_text()

    def local(name):
        return int(re.search(rf"^{name}\s*=\s*\$([0-9A-Fa-f]+)\s*;\s*addr,\s*\w+,\s*,\s*history_c,", text, re.M)[1], 16)

    machine = z80.Z80Machine()
    load_client(machine)
    machine.set_breakpoint(0x1003)
    # spxf_read callee (fd, buffer, size): pop de; inc sp; pop bc; pop hl; push de; ret returns size.
    machine.set_memory_block(TABLE["_spxf_read"], bytes.fromhex("d133c1e1d5c9"))
    machine.memory[local("_active")] = 1
    machine.set_memory_block(local("_allocated"), (256).to_bytes(2, "little"))
    machine.set_memory_block(local("_next"), (255).to_bytes(2, "little"))
    call(machine, "_history_read", 255)
    assert int.from_bytes(machine.memory[local("_next"):local("_next") + 2], "little") > 255, "row 255 left a valid next"
    # Rows 48..62 from the file position 48: no seek (spxf_seek is not stubbed), and the
    # stub counts its calls at $2000. Zero bytes are empty, valid rows.
    machine.set_memory_block(TABLE["_spxf_read"], bytes.fromhex("210020" "34" "d133c1e1d5c9"))
    machine.memory[0x2000] = 0
    machine.set_memory_block(local("_next"), (48).to_bytes(2, "little"))
    window = local("_window")
    for key in range(48, 63):
        call(machine, "_history_read", key)
        assert machine.hl == window + (key - 48) % 8 * 64, ("row pointer", key, hex(machine.hl))
    assert machine.memory[0x2000] == 2, ("spxf_read calls for a page", machine.memory[0x2000])
    assert int.from_bytes(machine.memory[local("_next"):local("_next") + 2], "little") == 64, "next after the page"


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

    def poll_reply():
        for _ in range(100):
            result = run("_match_api_poll")
            if result:
                run("_match_api_reply")
                return result, machine.hl
        raise AssertionError("no reply")

    def http(body, status=b"200 OK"):
        run("_match_api_close")
        wire["data"], wire["at"] = b"HTTP/1.1 %s\r\nContent-Length: %d\r\n\r\n%s" % (status, len(body), body), 0
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        return poll_reply()

    machine.set_memory_block(0xFD58, b"\xA5" * 512)
    connection = b"12345678-abcd-4567-8910-123456789abc"
    pair = (b'{"connection":"%s","initiator":"0123456789abcdef","peer":{"device":"fedcba9876543210",'
            b'"name":"0|Ada_lab","address":{%%s"ip":"192.0.2.42","port":65535}}}' % connection)
    result, reply = http(pair % b"")
    assert result == 1 and word(reply) == 200 and machine.memory[reply + 2] == 2
    assert text(reply + 332) == b"fedcba9876543210" and text(reply + 349) == b"0|Ada_lab" and text(reply + 373) == connection
    assert list(machine.memory[reply + 410:reply + 414]) == [192, 0, 2, 42] and word(reply + 414) == 65535
    rows = b",".join(b'{"device":"0123456789abcde%x","name":"User_%d"}' % (i, i) for i in range(9))
    result, reply = http(b'{"peers":[%s]}' % rows)
    assert result == 1 and machine.memory[reply + 2] == 1 and machine.memory[reply + 3] == 8
    for i in range(8):
        assert text(reply + 4 + 41 * i) == b"0123456789abcde%x" % i and text(reply + 21 + 41 * i) == b"User_%d" % i
    result, reply = http(b'{"error":"peer_busy"}', b"409 Conflict")
    assert result == 1 and word(reply) == 409 and machine.memory[reply + 2] == 4
    # 255 is -1: the whole response fails, whatever came before the error.
    for body in (b'{"peers":[],}', b'{"peers":[{}]}', pair % b'"x":' + b"[" * 8 + b"0" + b"]" * 8 + b","):
        assert http(body)[0] == 255, body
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
    return stack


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


def main():
    report = json.loads((BUILD / "build.json").read_text())
    for name, digest in report["source_sha256"].items():
        assert sha256(ROOT / name) == digest, ("stale source", name)
    for name, digest in report["artifact_sha256"].items():
        assert sha256(BUILD / name) == digest, ("stale artifact", name)
    assert TABLE["_self_name"] - TABLE["_contacts"] == 8 * 161, "Contact ABI changed"
    for part in ("visible", "focus", "item"):
        assert TABLE[f"taboption_{part}_addr"] == TABLE[f"_ui_menu_{part}"]
    assert TABLE["taboption_cache"] == TABLE["timer_roll_buffer"] + 5
    assert TABLE["timer_roll_font"] == TABLE["ikkle_packed"]
    assert TABLE["_spectrum_frame_wait"] == TABLE["_frame_wait"] == TABLE["frame_wait_plain"]
    assert TABLE["_rom_frames"] == 0x5C78, "udp_send must read FRAMES"
    boot(); scroll_test(); draft_cursor_test(); long_draft_test(); history_wrap_test(); codec_test()
    parser_stack = match_api_test()
    machine = stubbed_client()
    machine.set_memory_block(0xFD58, b"\xA5" * 512)
    free = TABLE["__BSS_END_tail"]
    machine.set_memory_block(free, b"\xA7" * (0xFD58 - free))
    writes, write_counts = [], {}

    def record_write(address, value):
        writes.append(address); machine.memory[address] = value

    def measured(label, action, allowed, maximum=None):
        writes.clear(); action()
        assert set(writes) <= allowed, (label, "outside changed zone", set(writes) - allowed)
        if maximum is not None: assert len(writes) <= maximum, (label, len(writes), maximum)
        write_counts[label] = len(writes)

    def same_as_redraw(label):
        screen = bytes(machine.memory[0x4000:0x5B00])
        call(machine, "_ui_render", 16)
        diff = [hex(0x4000 + i) for i, value in enumerate(bytes(machine.memory[0x4000:0x5B00])) if value != screen[i]]
        assert not diff, (label, "differs from a full redraw", diff[:8])

    def theme_marks(label):
        # Theme 3 colours each mark kind and theme 1 restores the tested colours; chat marks
        # take their kind from the cache, never from the history.
        for theme in "31":
            reads = machine.history_reads
            measured(f"theme marks {label}", lambda: call(machine, "_ui_key", ord(theme)), cells(0, 23), 4000)
            assert machine.history_reads == reads, (label, "theme change read the history")
            same_as_redraw(f"theme {theme} marks {label}")

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK); machine.set_write_callback(record_write)
    call(machine, "_app_init")
    keyboard_checks = keyboard_tests(machine) + navigation_saved_test()
    assert machine.memory[TABLE["_view"]] == 255
    measured("no contacts", lambda: (key(machine, 10), key(machine, 11), key(machine, 13)), set(), 0)
    ready(machine); peer(machine, 0, "Ada_lab", favorite=1); peer(machine, 1, "Ben_lab", state=1)
    # The cursor waits on the first row; only ENTER opens a chat, and only then the input appears.
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 0
    expect_ikkle(machine, "[Ignacio] [@--] [2 ON]", 0, 21)
    assert not any(machine.memory[a] for a in cells(22, 22, 0, 1) if a < 0x5800), "no chat, no prompt"
    key(machine, 13); assert machine.memory[TABLE["_view"]] == machine.memory[TABLE["_selected"]] == 0
    expect_ikkle(machine, "CONTACTS", 0, 3, scan=3)
    expect_ikkle(machine, "(2/8)", 12, 3, scan=3)
    assert machine.memory[0x5860] == machine.memory[0x5866] == 0x47, "CONTACTS (n/8): white ink"
    expect_heart(machine, 5, 1); expect_heart(machine, 6, 0)
    assert not any(machine.memory[a] for a in cells(3, 3, 11, 12) if a < 0x5800), "no favourite mark in the chat header"
    expect_pixels(machine, text_reference("     Ada_lab", 200, 25))
    expect_pixels(machine, text_reference("Ada_lab", 12, 40))
    expect_pixels(machine, text_reference("Ben_lab", 12, 48))
    expect_ikkle(machine, "[Ignacio] [@Ada_lab] [2 ON]", 0, 21)
    expect_ikkle(machine, "[--:--]", 55, 21)
    expect_pixels(machine, text_reference("> ", 0, 176))
    expect_separator(machine, hidden=True)
    in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
    assert all(machine.memory[a] == in_attr for a in cells(22, 23, 1, 32) if a >= 0x5800)
    assert all(machine.memory[0x4180 + cell] == 0xFF for cell in range(32)), "one rule, edge to edge"
    assert all(machine.memory[screen_address(72, y)] == (0xFF if y == 33 else 8 if y >= 26 else 0) for y in range(24, 168))
    assert not any(machine.memory[a] for a in cells(20, 20, 10, 32) if a < 0x5800)
    assert not any(machine.memory[a] for a in cells(20, 20, 0, 9) if a < 0x5800), "all eight slots fit: no page arrows"
    measured("clock", lambda: clock(machine, 12, 34, 10), status_clock_addresses())
    expect_ikkle(machine, "[12:34]", 55, 21)
    measured("clock seconds", lambda: clock(machine, 12, 34, 11), set(), 0)
    for args in ((24, 0, 0), (12, 60, 0), (12, 34, 60)):
        measured(str(args), lambda: clock(machine, *args), set(), 0)
    snapshot(machine, "ui-shared-lobby")
    checks = ["real CRT/main boot without cartridge", "unchanged Contact and taboption ABI", *keyboard_checks,
              "draft cursor underline follows the cursor on both column parities", "history row 255 leaves no valid next position",
              "linked hex_value on every byte and decimal_digits across 0..65535",
              "linked MATCH parser: PAIR, nine-row PEERS capped at eight, HTTP 409, malformed bodies and seven levels of unknown JSON",
              "the cursor waits on the first peer and only ENTER opens its chat; simultaneous compact list and chat", "native banner, hairline, 64-col full-width input and cursor",
              "clock bounds, invalid samples and second-only zero writes", "bounded CPU scroll up and down across all Spectrum thirds with IFF 0/1; the chat cache follows"]

    for theme in range(1, 5):
        menu_choose(machine, 2, theme - 1)
        assert machine.memory[TABLE["_current_theme"]] == theme
        same_as_redraw(f"theme {theme}")
        assert bytes(machine.memory[TABLE["_theme_attrs"]:TABLE["_theme_attrs"] + 20]) == THEMES[(theme - 1) * 25:(theme - 1) * 25 + 20]
        # y=15 holds the ALTOX line, checked by expect_separator.
        expect_pixels(machine, {at: bit for at, bit in text_reference("OUI-JA!", 112 if theme == 4 else 1, 0, 2).items() if at[1] < 15})
        expect_separator(machine, hidden=True)
        in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
        assert all(machine.memory[a] == in_attr for a in cells(22, 23, 1, 32) if a >= 0x5800)
        assert machine.memory[0x5860] == machine.memory[0x5860 + 30], ("CONTACTS header follows the theme", theme)
        measured(f"theme {theme} repeated", lambda: call(machine, "_ui_key", ord(str(theme))), set(), 0)
        if theme == 1:
            # Design rows 13..14 (cells 11..20 / 10..19) land right-aligned in banner rows 0..1.
            # T-25: one cell further right, so row 0 loses the design's last cell at the edge.
            assert not any(machine.memory[screen_address(22 * 8, scan)] for scan in range(8))
            for row in (0, 1):
                for i in range(10 - (row == 0)):
                    cell, source = 23 - row + i, 11 - row + i
                    assert machine.memory[0x5800 + row * 32 + cell] == BADGE[6144 + (13 + row) * 32 + source]
                    for scan in range(8):
                        expected = BADGE[screen_address(source * 8, (13 + row) * 8 + scan) - 0x4000]
                        assert machine.memory[screen_address(cell * 8, row * 8 + scan)] == expected, ("badge", row, cell)
        preserved = rows(machine, 3, 23)
        machine.set_memory_block(0x2000, b"Message from Ada_lab\0")
        call(machine, "_ui_notify", 0x2000)
        measured("notification", lambda: [call(machine, "_ui_tick") for _ in range(8)], cells(20, 20, 11, 32), 700)
        expect_ikkle(machine, "Message from Ada_lab", row=20); expect_separator(machine)
        # T-27: a glyph in an odd column now also writes bit 7 of the next byte while it rolls.
        measured("menu open", lambda: key(machine, 7), cells(2, 2), 180)
        assert machine.memory[TABLE["_ui_menu_visible"]] == 1
        expect_separator(machine); expect_ikkle(machine, "Message from Ada_lab", row=20)
        measured("menu close", lambda: key(machine, 3), cells(2, 2), 80)
        expect_ikkle(machine, "Message from Ada_lab", row=20); same_as_redraw("menu close")
        for _ in range(250): call(machine, "_ui_tick")
        assert rows(machine, 3, 23) == preserved, "notification/menu overwrote content"
        expect_separator(machine, hidden=True)
        snapshot(machine, f"ui-theme-{theme}")
    reads_before = machine.history_reads
    measured("theme change", lambda: call(machine, "_ui_key", ord("1")), cells(0, 23), 4000)
    assert machine.history_reads == reads_before, "theme change must not read the history"
    same_as_redraw("theme change")
    checks += ["four themes and badge pixels", "Ikkle notifications on row 20 under the chat, independent of the menu, then expire", "hairline survives every theme and menu transition",
               "theme change and menu close equal a full redraw within bounded writes and no history reads; the notice slides without clearing"]

    measured("favorite", lambda: call(machine, "_app_menu_favorite"), cells(5, 5, 7, 8), 9); expect_heart(machine, 5, 0)
    measured("state", lambda: call(machine, "_app_menu_state_away"), cells(21, 21, 31, 32), 9)
    call(machine, "_app_menu_state_busy"); call(machine, "_app_menu_state_online")
    measured("same content", lambda: call(machine, "_ui_render", 15), set(), 0)
    measured("bounds and break", lambda: [key(machine, k) for k in (11, 8, 9, 3, 27)], set(), 0)
    measured("type", lambda: key(machine, "H"), cells(22, 22, 1, 2), 16)
    assert 5_000_000 - machine.ticks_to_stop < 20_000, "typing scans only the drawn part of the input"
    measured("delete", lambda: key(machine, 12), cells(22, 22, 1, 2), 16)
    for char in "Hda": key(machine, char)
    key(machine, 8); key(machine, 8)
    for char in "i A": key(machine, char)
    key(machine, 9); key(machine, 9)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hi Ada", cstring(contact(machine, 0, 19, 121))
    before = rows(machine, 5, 19)
    selection_attrs = {a for a in cells(5, 6, 0, 9) if a >= 0x5800}
    measured("point at peer", lambda: key(machine, 10), selection_attrs)
    assert machine.memory[TABLE["_view"]] == 0 and machine.memory[TABLE["_selected"]] == 1
    measured("request", lambda: key(machine, 13), set(), 0)  # no message: nothing reaches the chat
    assert machine.memory[TABLE["_view"]] == 0 and not history(machine, 1)
    for _ in range(8): call(machine, "_ui_tick")
    expect_ikkle(machine, "Chat request sent", row=20)
    measured("peer accepts", lambda: call(machine, "_app_linked", 1), cells(3, 3, 10, 32) |
             cells(5, 19, 11, 32) | cells(21, 21, 0, 27) | cells(22, 23, 0, 32))
    assert machine.memory[TABLE["_view"]] == 1 and machine.memory[TABLE["_trust"] + 1] == 2
    assert rows(machine, 5, 19)[:15 * 256] == before[:15 * 256], "selection rewrote contact glyphs"
    for char in "Draft to Ben": key(machine, char)
    key(machine, 11); assert machine.memory[TABLE["_view"]] == 1 and machine.memory[TABLE["_selected"]] == 0
    key(machine, "!"); assert machine.memory[TABLE["_selected"]] == 1 and cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben!"  # typing returns the cursor
    key(machine, 12); key(machine, 11); key(machine, 13)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hi Ada"
    assert cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    expect_pixels(machine, text_reference("Hi Ada_", 8, 176))
    for _ in range(250): call(machine, "_ui_tick")  # the acceptance notice expires
    pumps = machine.memory[0x2100]
    preserved = rows(machine, 3, 23)
    measured("open menu", lambda: menu_open(machine, 0), cells(2, 2))
    expect_ikkle(machine, "DISCNT", 0, 2, inverse=True)  # connected and online: STATUS offers DISCNT
    # The cursor keeps two blank pixels on each side of the shifted glyphs: x = 0..26.
    expect_pixels(machine, {(x, y): int(x <= 26) for x in range(32) for y in (17, 22)})
    key(machine, "6"); expect_ikkle(machine, " AWAY ", 0, 2, inverse=True)  # four letters, centred
    key(machine, "8"); expect_ikkle(machine, "STATUS", 0, 2); expect_ikkle(machine, "ADDFAV", 8, 2, inverse=True)
    key(machine, "6"); expect_ikkle(machine, "BLOCK ", 8, 2, inverse=True)
    key(machine, "7"); expect_ikkle(machine, "ADDFAV", 8, 2, inverse=True)
    assert rows(machine, 3, 23) == preserved and machine.memory[0x2100] != pumps
    key(machine, 3); assert machine.memory[TABLE["_view"]] == 0 and machine.memory[TABLE["_ui_menu_visible"]] == 0
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1  # TAB (the old CHAT > NEW) toggles back
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    # CONFIG and ABOUT are direct tabs: their name stays under the cursor and Enter acts at once.
    for tab, name, notice in ((3, "CONFIG", None), (4, "ABOUT ", "OUI-JA! by M. Ignacio Monge - GPL-2.0")):
        menu_open(machine, tab); expect_ikkle(machine, name, tab * 8, 2, inverse=True)
        key(machine, "6"); expect_ikkle(machine, name, tab * 8, 2, inverse=True)
        key(machine, 13); assert machine.memory[TABLE["_ui_menu_visible"]] == 0
        for _ in range(8): call(machine, "_ui_tick")
        if notice:
            expect_ikkle(machine, notice, row=20)
        else:
            assert machine.memory[TABLE["_saved_list"]] == 1
            expect_pixels(machine, text_reference("Saved friends", 96, 40))
            key(machine, 3)
        expect_separator(machine, hidden=True)
        for _ in range(250): call(machine, "_ui_tick")
    # USERS: ADDFAV hearts Ada; FAVS hides Ben and the hearts and titles the list FAVOURITES
    # (listed/contacts); ALL restores CONTACTS (listed/8); REMFAV clears the heart.
    menu_choose(machine, 1, 0); expect_heart(machine, 5, 1)
    menu_open(machine, 1); expect_ikkle(machine, "REMFAV", 8, 2, inverse=True)
    for _ in range(4): key(machine, "6")
    expect_ikkle(machine, " FAVS ", 8, 2, inverse=True); key(machine, 13)
    assert machine.memory[TABLE["_favorites_only"]] == 1 and machine.memory[TABLE["_view"]] == 0
    expect_pixels(machine, text_reference("Ada_lab", 12, 40)); expect_heart(machine, 5, 0)
    expect_ikkle(machine, "FAVOURITES", 0, 3, scan=3); expect_ikkle(machine, "(1/2)", 12, 3, scan=3)
    assert not any(machine.memory[a] for a in cells(6, 6, 0, 9) if a < 0x5800), "FAVS lists only favourites"
    menu_open(machine, 1)
    for _ in range(4): key(machine, "6")
    expect_ikkle(machine, " ALL  ", 8, 2, inverse=True); key(machine, 13)
    assert machine.memory[TABLE["_favorites_only"]] == 0
    expect_pixels(machine, text_reference("Ben_lab", 12, 48)); expect_heart(machine, 5, 1)
    expect_ikkle(machine, "CONTACTS  ", 0, 3, scan=3); expect_ikkle(machine, "(2/8)", 12, 3, scan=3)
    menu_choose(machine, 1, 0); expect_heart(machine, 5, 0)
    # BLOCK keeps Ben's row, marked with a slashed ring, and closes its chat; UNBLCK leaves it closed.
    key(machine, 10); key(machine, 13); assert machine.memory[TABLE["_view"]] == 1
    menu_choose(machine, 1, 1)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 1
    assert machine.memory[TABLE["_trust"] + 1] == 3
    assert bytes(machine.memory[screen_address(0, 48 + scan)] for scan in range(8)) == bytes((0, 60, 70, 74, 82, 98, 60, 0))
    expect_pixels(machine, text_reference("Ben_lab", 12, 48))
    for _ in range(8): call(machine, "_ui_tick")
    expect_ikkle(machine, "Blocked (USERS > UNBLCK)", row=20)
    menu_open(machine, 1); key(machine, "6"); expect_ikkle(machine, "UNBLCK", 8, 2, inverse=True); key(machine, 13)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 1 and machine.memory[TABLE["_trust"] + 1] == 0
    assert cstring(contact(machine, 1, 19, 121)) == b"Draft to Ben"
    key(machine, 11); key(machine, 13); assert machine.memory[TABLE["_view"]] == 0
    for _ in range(258): call(machine, "_ui_tick")
    checks += ["typing/deletion touch two glyphs; cursor mid-line insert/delete; favorite/state bounded", "the cursor only points: ENTER requests with no message, the link opens the chat and typing returns the cursor; per-peer drafts", "menu animation pumps network and stays in row 2", "five 6-character tabs every 8 columns; CONFIG/ABOUT act directly; binary labels follow the live state; four-letter labels centred", "USERS ADDFAV/FAVS/ALL/REMFAV: heart in cell 7, FAVOURITES (listed/contacts) title, favourites-only compact list, header one scanline low", "USERS BLOCK keeps a marked row with its chat closed; UNBLCK leaves it closed"]

    status = rows(machine, 21, 21)
    reads_before = machine.history_reads
    measured("send", lambda: key(machine, 13), cells(5, 5, 11, 32) | cells(22, 22, 1, 6))
    assert machine.history_reads == reads_before, "append must use the row already in RAM"
    assert history(machine, 0) == [b"? Hi Ada"]
    expect_pixels(machine, text_reference(SENT + " Hi Ada", 88, 40))
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x46
    theme_marks("pending")
    assert contact(machine, 0, 140) == b"\0" and cstring(contact(machine, 0, 19, 121)) == b""
    count_at = TABLE["_contacts"] + 161 + 141
    machine.history_rows[32] = b"+ Confirmado".ljust(64, b"\0"); machine.memory[count_at] = 1
    key(machine, 10); key(machine, 13); call(machine, "_app_linked", 1); assert machine.memory[TABLE["_view"]] == 1
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x44, "confirmed marker kept the pending colour"
    key(machine, 11); key(machine, 13); assert machine.memory[TABLE["_view"]] == 0
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x46, "pending marker kept the confirmed colour"
    del machine.history_rows[32]; machine.memory[count_at] = 0
    measured("stale ACK", lambda: (receipt(machine, 1, 1), receipt(machine, 0, 2)), set(), 0)
    reads_before = machine.history_reads
    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 11, 12))
    assert machine.history_reads == reads_before + 1, "ACK must only read the updated history row once"
    assert history(machine, 0) == [b"+ Hi Ada"] and contact(machine, 0, 140) == b"\0"
    expect_pixels(machine, text_reference(SENT + " Hi Ada", 88, 40))
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x44
    reads_before = machine.history_reads
    measured("incoming", lambda: receive(machine, 0, 1, "Hi Ignacio, still here."), cells(6, 6, 11, 32))
    assert machine.history_reads == reads_before, "incoming append must not read cartridge history"
    expect_pixels(machine, text_reference(RECEIVED + " Hi Ignacio, still here.", 88, 48))
    theme_marks("sent and received")
    assert rows(machine, 21, 21) == status
    right = {a: machine.memory[a] for a in cells(5, 19, 10, 32)}
    receive(machine, 1, 1, "Aviso en otra conversacion")
    assert contact(machine, 1, 18) == b"\x01" and all(machine.memory[a] == b for a, b in right.items())
    for _ in range(250): call(machine, "_ui_tick")
    measured("envelope blink", lambda: [call(machine, "_ui_tick") for _ in range(25)], cells(6, 6, 8, 9), 9)
    pattern = bytes((0, 126, 66, 102, 90, 66, 126, 0)) if machine.memory[TABLE["_blink_on"]] else bytes(8)
    assert envelope(machine) == pattern
    measured("background presence", lambda: peer_state(machine, 1, 2), cells(6, 6, 0, 1), 9)
    snapshot(machine, "ui-chat-unread")
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 1 and contact(machine, 1, 18) == b"\0" and envelope(machine) == bytes(8)
    key(machine, 6); assert machine.memory[TABLE["_view"]] == 0
    checks += ["consecutive incoming/outgoing messages without speaker-only rows", "send clears the input line; ACK changes one marker in place", "background receive/presence, Fast-Reply TAB and per-contact blink never repaint active chat"]

    protected = {a: machine.memory[a] for a in cells(0, 23) - cells(5, 19, 11, 32)}
    for seq in range(60, 70): receive(machine, 0, seq, f"Fill {seq}")
    assert contact(machine, 0, 141) == b"\x0c", "twelve rows before the long message"
    receive(machine, 0, 70, ("a " + "b" * 39 + " ") * 2 + "a " + "b" * 34)
    same_as_redraw("a five-row message fills the page: two rows scroll")
    for seq in range(2, 42): receive(machine, 0, seq, f"Message {seq:02d} for scroll")
    assert contact(machine, 0, 141) == b"\x20"
    assert all(machine.memory[a] == b for a, b in protected.items()), "append scroll overwrote another owner"
    assert history(machine, 0)[-1] == b"> Message 41 for scroll"
    expect_pixels(machine, text_reference(RECEIVED + " Message 41 for scroll", 88, 152))
    same_as_redraw("append scroll")
    chat_scroll = cells(3, 3, 12, 13) | cells(5, 19, 11, 32)
    reads_before = machine.history_reads
    measured("scroll older", lambda: key(machine, 128), chat_scroll, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads_before + 1, "one-row scroll reads only the entering row"
    same_as_redraw("scroll older")
    scrollback = {a: machine.memory[a] for a in cells(5, 19, 11, 32)}
    receive(machine, 0, 42, "Arrives while reading")
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    assert all(machine.memory[a] == b for a, b in scrollback.items())
    key(machine, 10); key(machine, 13); key(machine, 11); key(machine, 13)
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    reads_before = machine.history_reads
    measured("scroll newer", lambda: key(machine, 129), chat_scroll, 3200)
    assert contact(machine, 0, 143) == b"\x01" and machine.history_reads == reads_before + 1, "one-row scroll reads only the entering row"
    same_as_redraw("scroll newer")
    key(machine, 130)
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    expect_pixels(machine, text_reference(RECEIVED + " Arrives while reading", 88, 152))
    before = history(machine, 0)
    machine.history_fail_at = machine.history_writes + 3
    machine.set_memory_block(0x2200, b"x" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 43, 0x2200))
    assert machine.hl & 255 == 0
    machine.history_fail_at = 0; receive(machine, 0, 43, "x" * 120)
    assert history(machine, 0) == before[3:] + [b"> " + b"x" * 40, b"  " + b"x" * 40, b"  " + b"x" * 40]
    assert machine.memory[0x5800 + 18 * 32 + 11] == machine.memory[TABLE["_theme_attrs"] + 5]
    assert machine.memory[0x5800 + 19 * 32 + 11] == machine.memory[TABLE["_theme_attrs"] + 5]
    same_as_redraw("rows saved before a failed write, then the retry")
    call(machine, "_app_reset_receive", 0)
    # T-36: a message of two to five rows scrolls the open chat once, rebuilds its rows from
    # the text and reads no history.
    five = ("a " + "b" * 39 + " ") * 2 + "a " + "b" * 34
    for seq, text in ((45, "c" * 40 + " " + "d" * 30), (46, "e" * 120), (47, five)):
        reads_before = machine.history_reads
        receive(machine, 0, seq, text)
        assert machine.history_reads == reads_before, ("multi-row append read the history", seq)
        same_as_redraw(f"multi-row append {seq}")
    assert history(machine, 0)[-5:] == [b"> a", b"  " + b"b" * 39, b"  a", b"  " + b"b" * 39, b"  a " + b"b" * 34]
    snapshot(machine, "ui-chat-history")
    checks += ["32-row ring and bounded right-panel append scroll equal to a full redraw", "scrollback/unread survive contact changes and incoming messages", "direct and menu CHAT history controls and live return", "one-row scroll moves the panel, reads one history row and equals a full redraw", "partial XFS retry preserves exactly three wrapped rows", "a message of two to five rows scrolls once, also when it fills the page, reads no history and equals a full redraw"]

    for _ in range(250): call(machine, "_ui_tick")
    for index in range(125):
        allowed = set()
        if index < 120:
            for pos in range(index, min(index + 2, 120)):
                abs_pos = pos + 2
                allowed |= cells(22 + (abs_pos >> 6), 22 + (abs_pos >> 6), (abs_pos & 63) // 2, (abs_pos & 63) // 2 + 1)
        measured(f"draft {index}", lambda: key(machine, "A"), allowed, 16 if allowed else 0)
    assert contact(machine, 0, 140) == b"\x78" and cstring(contact(machine, 0, 19, 121)) == b"A" * 120
    expect_pixels(machine, text_reference("A" * 62, 8, 176))
    expect_pixels(machine, text_reference("A" * 58, 0, 184))
    machine.history_fail_at = machine.history_writes + 2
    key(machine, 13)
    machine.history_fail_at = 0
    assert history(machine, 0)[-1] == b"! " + b"A" * 40
    expect_pixels(machine, text_reference(SENT + "!" + "A" * 40, 88, 152))
    assert cstring(contact(machine, 0, 19, 121)) == b"A" * 120
    for _ in range(17): key(machine, 128)
    assert contact(machine, 0, 143) == b"\x11"
    receive(machine, 0, 44, "History limit")
    assert contact(machine, 0, 143) == b"\x11"
    expect_pixels(machine, text_reference(history(machine, 0)[0].decode("ascii").replace(">", RECEIVED, 1), 88, 40))
    key(machine, 130)  # LIVE: keys only since T-25
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    for _ in range(120): key(machine, 12)
    for char in "csf1568": key(machine, char)
    assert cstring(contact(machine, 0, 19, 121)) == b"csf1568" and machine.memory[TABLE["_current_theme"]] == 1
    key(machine, 13)
    machine.set_memory_block(0x2000, b"Simulated failure\0"); call(machine, "_app_send_failed", 0x2000)
    assert history(machine, 0)[-1] == b"! csf1568"
    expect_pixels(machine, text_reference(SENT + "!csf1568", 88, 152))
    assert cstring(contact(machine, 0, 19, 121)) == b"csf1568"
    for _ in range(250): call(machine, "_ui_tick")
    measured("idle", lambda: [(call(machine, "_app_tick"), call(machine, "_ui_tick")) for _ in range(300)], set(), 0)
    measured("unchanged all regions", lambda: call(machine, "_ui_render", 15), set(), 0)
    snapshot(machine, "ui-shared-final")
    checks += ["120-character input covers two 64-col rows and never reaches status bar",
               "on a 120-character draft a key or an arrow at either end costs < 15 kT and equals a full redraw", "letters/digits remain text", "failed send is marked and returns its text to the input", "300 idle app/UI ticks produce zero video writes"]

    tabs = {a: machine.memory[a] for a in cells(2, 2) | cells(20, 20, 0, 11)}
    machine.set_memory_block(0x2400, b"X" * 300 + b"\0"); call(machine, "_ui_notify", 0x2400)
    start = TABLE["_notif_buf"]
    assert bytes(machine.memory[start:start + 43]) == b"X" * 42 + b"\0"
    for _ in range(12): call(machine, "_ui_tick")
    assert all(machine.memory[a] == b for a, b in tabs.items()), "notice left the chat side of row 20"
    for _ in range(250): call(machine, "_ui_tick")
    for value in (b"one", b"two", b"three"):
        machine.set_memory_block(0x2000, value + b"\0"); call(machine, "_ui_notify", 0x2000)
    assert cstring(bytes(machine.memory[start:start + 43])) == b"three"  # one text at a time, whole
    menu_choose(machine, 0, 1); assert machine.memory[TABLE["_local_state"]] == 1
    menu_choose(machine, 0, 2); assert machine.memory[TABLE["_local_state"]] == 2
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_local_state"]] == 0  # ONLINE from BUSY
    assert machine.memory[TABLE["_connected"]] == 1
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_connected"]] == 0  # DISCNT
    menu_choose(machine, 0, 0)  # ONLINE reconnects
    assert machine.memory[0x2101] == 1 and machine.memory[TABLE["_connected"]] == 0
    checks += ["notification length bound, a new notice replaces the old and tab-safe area", "marker colour follows contact switch", "menu reconnect callback preserves shared screen"]
    machine.set_memory_block(0x2000, b"Ignacio\0"); call(machine, "_app_ready", 0x2000)
    call(machine, "_app_peer_state", stack_args=bytes((0, 0, 1)))
    key(machine, 13)
    menu_choose(machine, 1, 2)
    assert machine.memory[TABLE["_view"]] == 0 and contact(machine, 0, 0, 2) == b"\x01\0"
    machine.set_memory_block(0x2000, b"Simulated failure\0"); call(machine, "_app_send_failed", 0x2000)
    machine.history_fail_at = machine.history_writes + 2
    machine.set_memory_block(0x2200, b"z" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 99, 0x2200))
    assert machine.hl & 255 == 0
    menu_choose(machine, 1, 3); machine.history_fail_at = 0
    receive(machine, 0, 99, "z" * 120)
    assert history(machine, 0) == [b"> " + b"z" * 40, b"  " + b"z" * 40, b"  " + b"z" * 40]
    menu_choose(machine, 1, 2)
    assert contact(machine, 0, 0, 161) == bytes(161) and machine.memory[TABLE["_draft_cursor"]] == 0
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 1  # its chat closes; the cursor takes the first row
    menu_choose(machine, 1, 2)
    assert machine.memory[TABLE["_view"]] == machine.memory[TABLE["_selected"]] == 255
    expect_ikkle(machine, "(0/8)", 12, 3, scan=3)
    assert all(byte == 0 for byte in machine.memory[TABLE["_contacts"]:TABLE["_contacts"] + 8 * 161])
    checks += ["live appends read zero history rows; ACK still reads one", "CLEAR resets partial reception before retry", "FORGET blocks pending ACK, clears slots and returns to empty lobby"]
    ready(machine); peer(machine, 0, "Carla_lab"); call(machine, "_app_request", 0)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 0
    expect_ikkle(machine, "Accept chat request? Y/N", row=20)
    unanswered = rows(machine, 3, 23)
    for value in ("x", 13, 7, 10): key(machine, value)
    assert rows(machine, 3, 23) == unanswered, "only Y, N and BREAK answer a selected request"
    key(machine, "y")
    assert machine.memory[TABLE["_trust"]] == 2 and machine.memory[TABLE["_view"]] == 0
    # N: its row stays under the cursor and the notice replaces the request's, whole.
    peer(machine, 1, "Dan_lab"); call(machine, "_app_request", 1)
    for _ in range(8): call(machine, "_ui_tick")
    expect_ikkle(machine, "Chat request from Dan_lab", row=20)
    key(machine, 10); key(machine, "n")
    assert machine.memory[TABLE["_trust"] + 1] == 0 and machine.memory[TABLE["_selected"]] == 1 and machine.memory[TABLE["_view"]] == 0
    expect_pixels(machine, text_reference("Dan_lab", 12, 48))
    for _ in range(8): call(machine, "_ui_tick")
    expect_ikkle(machine, "Request rejected", row=20)
    assert not any(machine.memory[a] for a in cells(20, 20, 11, 24) if a < 0x5800), "the old notice left a trace"
    checks += ["a selected request keeps its chat closed and asks Y/N on the notice line; other keys do nothing", "N keeps the row and its notice reads whole"]
    # A request lands under the cursor with USERS > FORGET open: the menu closes at once, so BREAK
    # and ENTER cannot run FORGET on the open chat.
    closed_tabs = rows(machine, 2, 2)
    menu_open(machine, 1); key(machine, "6"); key(machine, "6")
    call(machine, "_app_request", 1)
    assert machine.memory[TABLE["_ui_menu_visible"]] == 0, "the menu stays open under the question"
    assert rows(machine, 2, 2) == closed_tabs, "the closed menu left row 2 dirty"
    carla = contact(machine, 0, 0, 161)
    key(machine, 3); key(machine, 13)
    assert contact(machine, 0, 0, 161) == carla and machine.memory[TABLE["_selected"]] == 0
    assert machine.memory[TABLE["_trust"] + 1] == 1
    # The same request inside the menu's own roll: net_poll runs between its frames.
    key(machine, 10); key(machine, "n")
    stub = bytes(machine.memory[TABLE["_net_poll"]:TABLE["_net_poll"] + 5])
    machine.set_memory_block(0x2400, b"\x3A\x01\x21\xB7\xC0\x3C\x32\x01\x21\x2E\x01\xC3"
                             + TABLE["_app_request"].to_bytes(2, "little"))
    machine.set_memory_block(TABLE["_net_poll"], b"\xC3\x00\x24")
    for opening in (7, "8"):  # the roll into the first option, and a move's roll back to the label
        if opening == "8":
            key(machine, "n"); machine.memory[0x2101] = 1; menu_open(machine, 0)
        machine.memory[0x2101] = 0
        key(machine, opening)
        assert machine.memory[0x2101] == 1, "the pump never ran"
        assert machine.memory[TABLE["_ui_menu_visible"]] == 0 and machine.memory[TABLE["_trust"] + 1] == 1
        assert rows(machine, 2, 2) == closed_tabs, ("a roll kept painting the closed menu", opening)
    machine.set_memory_block(TABLE["_net_poll"], stub)
    key(machine, "n")
    checks += ["a request under the cursor closes the open menu at once, also inside its roll"]
    assert bytes(machine.memory[free:0xFD58]) == b"\xA7" * (0xFD58 - free), "write between BSS and the stack"
    touched = [i for i, byte in enumerate(machine.memory[0xFD58:0xFF58]) if byte != 0xA5]
    stack = max(512 - min(touched) if touched else 0, navigation_saved_test.stack)
    assert stack < 512
    result = {"result": "PASS", "checks": checks, "themes": 4,
              "abi": "SP/IX/IY/IFF preserved on direct app/UI calls; scroll checked with IFF 0/1",
              "stack_exercised_bytes": stack, "match_api_stack_bytes": parser_stack, "video_idle_write_count": write_counts["idle"], "vram_write_counts": write_counts,
              "artifact_sha256": report["artifact_sha256"], "source_sha256": report["source_sha256"],
              "test_sha256": sha256(Path(__file__)),
              "coverage": "real linked app/UI and separate CRT boot; XFS read/write intercepted; net functions and frame_wait stubbed only in emulator RAM",
              "hardware": "PENDING", "fusex": "NOT RUN; desktop and interactive tests owned by user"}
    (BUILD / "ui-tests.json").write_text(json.dumps(result, indent=2) + "\n")
    print(f"PASS: shared app/UI, {len(checks)} checks, bounded VRAM, stack {stack} B, parser stack {parser_stack} B; HW PENDING")


if __name__ == "__main__":
    main()
