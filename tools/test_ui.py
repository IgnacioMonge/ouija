"""Exercise the linked Z80 UI, not a host redraw. Requires installed z80 and Pillow."""
import json
import struct
from pathlib import Path

from PIL import Image
import z80

from build import ROOT, sha256, symbols

BUILD = ROOT / "build"
TABLE = symbols(BUILD / "OuijaZX.map")
FONT = (ROOT / "assets/font64.bin").read_bytes()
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


def boot():
    machine = z80.Z80Machine()
    machine.set_memory_block(0x4000, b"\xA5" * (65536 - 0x4000))
    machine.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
    machine.set_input_callback(lambda port: 0xFF)
    machine.pc, machine.sp = TABLE["__crt_org_code"], 0xFF58
    machine.iff1 = machine.iff2 = 0
    machine.ticks_to_stop = 5_000_000
    machine.set_breakpoint(TABLE["_frame_wait"])
    while True:
        events = machine.run()
        assert not events & machine._TICKS_LIMIT_HIT, ("boot timeout", hex(machine.pc))
        if events & machine._BREAKPOINT_HIT:
            break
    assert machine.pc == TABLE["_frame_wait"]
    assert machine.memory[TABLE["_connected"]] == 0
    at = TABLE["_notif_buf"]
    assert bytes(machine.memory[at:at + 64]).split(b"\0")[0] == b"Spectranext cartridge not found"
    expect_pixels(machine, text_reference("OUI-JA!", 1, 0, 2))
    expect_pixels(machine, text_reference("[--:--]", 55 * 4, 168))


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


def expect_ikkle(machine, message, col=None, row=2, inverse=False):
    message = message.upper()
    x = (64 - len(message)) * 4 if col is None else col * 4
    font = TABLE["_ikkle_packed"]
    expected = {}
    for i, char in enumerate(message):
        at = font + (ord(char) - 32) * 2
        packed = machine.memory[at:at + 2]
        for y, bits in enumerate(n for byte in packed for n in (byte >> 4, byte & 15)):
            for bit in range(4):
                expected[x + i * 4 + bit, row * 8 + 2 + y] = ((bits >> (3 - bit)) & 1) ^ inverse
    expect_pixels(machine, expected)


def menu_open(machine, tab):
    key(machine, 7)  # Spectrum EDIT: Caps Shift + 1.
    assert machine.memory[TABLE["_ui_menu_visible"]] == 1
    for _ in range(4):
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

    machine.set_memory_block(TABLE["_last_k"], bytes(3))
    assert read((0, 0), (1, 0)) == ord("A")
    assert read((1, 0)) == 0, "releasing Shift repeated the letter"
    assert read() == 0
    assert read((1, 0)) == ord("a")
    assert read((0, 0), (4, 0)) == 12
    for _ in range(8):
        assert read((4, 0)) == 0, "releasing Delete's Shift emitted a stray zero"
    assert read((4, 0)) == ord("0")

    machine.set_memory_block(TABLE["_last_k"], bytes(3))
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
    machine.set_memory_block(TABLE["_last_k"], bytes(3))
    return ["raw keyboard ULA ports: Break/Edit/Tab/Scroll/Delete/arrows/quote/letters", "raw keyboard preserves ABI with IFF enabled and disabled", "Shift-release suppression", "Delete-release zero debounce", "original text and Delete auto-repeat"]


def cells(first_row, last_row, first_col=0, last_col=32):
    return {screen_address(x * 8, y) for y in range(first_row * 8, (last_row + 1) * 8)
            for x in range(first_col, last_col)} | {
                0x5800 + row * 32 + x for row in range(first_row, last_row + 1) for x in range(first_col, last_col)}


def expect_separator(machine, hidden=False):
    for x in range(256):
        attr = machine.memory[0x5840 + x // 8]
        bit = machine.memory[screen_address(x, 16)] & (128 >> (x % 8))
        assert (attr & 7 if bit else (attr >> 3) & 7) == 7, ("banner hairline", x)
    if hidden:
        expect_ikkle(machine, "CHAT ", 0, 2)
        expect_ikkle(machine, "STATE", 6, 2)
        expect_ikkle(machine, "NET  ", 12, 2)
        expect_ikkle(machine, "THEME", 18, 2)
        assert not any(machine.memory[screen_address(x, y)] for x in range(100, 256) for y in range(18, 22))


def scroll_test():
    for iff in (0, 1):
        machine = z80.Z80Machine()
        machine.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
        screen = bytes((i * 13 + i // 256) & 255 for i in range(0x1B00))
        machine.set_memory_block(0x4000, screen)
        machine.memory[TABLE["_theme_attrs"] + 5] = 7
        machine.set_breakpoint(0x1003)
        call(machine, "_scroll_main_zone", iff=iff)
        expected = bytearray(screen)
        for row in range(5, 20):
            for col in range(11, 32):
                for scan in range(8):
                    at = screen_address(col * 8, row * 8 + scan) - 0x4000
                    expected[at] = screen[screen_address(col * 8, (row + 1) * 8 + scan) - 0x4000] if row < 19 else 0
                expected[0x1800 + row * 32 + col] = screen[0x1800 + (row + 1) * 32 + col] if row < 19 else 7
        assert bytes(machine.memory[0x4000:0x5B00]) == expected, "scroll copied outside the right chat or skipped a Spectrum third"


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
    boot(); scroll_test()
    machine = z80.Z80Machine()
    machine.set_memory_block(TABLE["__crt_org_code"], (BUILD / "OuijaZX_CODE.bin").read_bytes())
    machine.set_memory_block(0xFD58, b"\xA5" * 512)
    machine.set_memory_block(0xF500, b"\xA7" * 2048)
    machine.set_breakpoint(0x1003)
    machine.history_rows = {}
    machine.history_reads = machine.history_writes = machine.history_fail_at = 0
    machine.set_breakpoint(TABLE["_history_read"]); machine.set_breakpoint(TABLE["_history_write"])
    machine.set_memory_block(TABLE["_history_init"], b"\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_send_message"], b"\xC1" + b"\x33" * 5 + b"\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_favorite"], b"\xC1\xD1\xC5\x2E\x01\xC9")
    machine.set_memory_block(TABLE["_net_set_state"], b"\x2E\x01\xC9")
    for symbol in ("_net_cancel_send", "_net_close", "_net_forget", "_frame_wait"):
        machine.set_memory_block(TABLE[symbol], b"\xC9")
    machine.set_memory_block(TABLE["_net_poll"], b"\x21\x00\x21\x34\xC9")
    machine.set_memory_block(TABLE["_net_connect"], b"\x21\x01\x21\x34\xC9")
    writes, write_counts = [], {}

    def record_write(address, value):
        writes.append(address); machine.memory[address] = value

    def measured(label, action, allowed, maximum=None):
        writes.clear(); action()
        assert set(writes) <= allowed, (label, "outside changed zone", set(writes) - allowed)
        if maximum is not None: assert len(writes) <= maximum, (label, len(writes), maximum)
        write_counts[label] = len(writes)

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK); machine.set_write_callback(record_write)
    call(machine, "_app_init")
    keyboard_checks = keyboard_tests(machine)
    assert machine.memory[TABLE["_view"]] == 255
    measured("no contacts", lambda: (key(machine, 10), key(machine, 11), key(machine, 13)), set(), 0)
    ready(machine); peer(machine, 0, "Ada_lab", favorite=1); peer(machine, 1, "Ben_lab", state=1)
    assert machine.memory[TABLE["_view"]] == machine.memory[TABLE["_selected"]] == 0
    expect_pixels(machine, text_reference("CONTACTS", 1, 25))
    expect_pixels(machine, text_reference("(2/8)", 49, 25))
    expect_ikkle(machine, "*", 22, 3)
    expect_pixels(machine, text_reference("     Ada_lab", 200, 25))
    expect_pixels(machine, text_reference("Ada_lab", 12, 40))
    expect_pixels(machine, text_reference("Ben_lab", 12, 48))
    expect_pixels(machine, text_reference("[Ignacio] [@Ada_lab] [2 ON]", 0, 168))
    expect_pixels(machine, text_reference("[--:--]", 220, 168))
    expect_pixels(machine, text_reference("> ", 0, 176))
    expect_separator(machine, hidden=True)
    in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
    assert all(machine.memory[a] == in_attr for a in cells(22, 23, 1, 32) if a >= 0x5800)
    assert machine.memory[0x4188] == 0xFF and machine.memory[0x4189] == 0x08 and machine.memory[0x418A] == 0x7F
    assert all(machine.memory[screen_address(72, y)] == (8 if 26 <= y <= 165 else 0) for y in range(24, 168))
    assert not any(machine.memory[a] for a in cells(20, 20, 10, 32) if a < 0x5800)
    assert not any(machine.memory[a] for a in cells(20, 20, 0, 9) if a < 0x5800), "all eight slots fit: no page arrows"
    measured("clock", lambda: clock(machine, 12, 34, 10), status_clock_addresses())
    expect_pixels(machine, text_reference("[12:34]", 220, 168))
    measured("clock seconds", lambda: clock(machine, 12, 34, 11), set(), 0)
    for args in ((24, 0, 0), (12, 60, 0), (12, 34, 60)):
        measured(str(args), lambda: clock(machine, *args), set(), 0)
    snapshot(machine, "ui-shared-lobby")
    checks = ["real CRT/main boot without cartridge", "unchanged Contact and taboption ABI", *keyboard_checks,
              "first peer opens automatically; simultaneous compact list and chat", "native banner, hairline, 64-col full-width input and cursor",
              "clock bounds, invalid samples and second-only zero writes", "bounded CPU scroll across all Spectrum thirds with IFF 0/1"]

    for theme in range(1, 5):
        menu_choose(machine, 3, theme - 1)
        assert machine.memory[TABLE["_current_theme"]] == theme
        assert bytes(machine.memory[TABLE["_theme_attrs"]:TABLE["_theme_attrs"] + 20]) == THEMES[(theme - 1) * 25:(theme - 1) * 25 + 20]
        expect_pixels(machine, text_reference("OUI-JA!", 112 if theme == 4 else 1, 0, 2))
        expect_separator(machine, hidden=True)
        in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
        assert all(machine.memory[a] == in_attr for a in cells(22, 23, 1, 32) if a >= 0x5800)
        measured(f"theme {theme} repeated", lambda: call(machine, "_ui_key", ord(str(theme))), set(), 0)
        if theme == 1:
            # Design rows 13..14 (cells 11..20 / 10..19) land right-aligned in banner rows 0..1.
            for row in (0, 1):
                for i in range(10):
                    cell, source = 22 - row + i, 11 - row + i
                    assert machine.memory[0x5800 + row * 32 + cell] == BADGE[6144 + (13 + row) * 32 + source]
                    for scan in range(8):
                        expected = BADGE[screen_address(source * 8, (13 + row) * 8 + scan) - 0x4000]
                        assert machine.memory[screen_address(cell * 8, row * 8 + scan)] == expected, ("badge", row, cell)
        preserved = rows(machine, 3, 23)
        machine.set_memory_block(0x2000, b"Mensaje de Ada_lab\0")
        call(machine, "_ui_notify", 0x2000)
        measured("notification", lambda: [call(machine, "_ui_tick") for _ in range(8)], cells(20, 20, 11, 32))
        expect_ikkle(machine, "Mensaje de Ada_lab", row=20); expect_separator(machine)
        menu_open(machine, 0); expect_separator(machine); expect_ikkle(machine, "Mensaje de Ada_lab", row=20)
        key(machine, 3); expect_ikkle(machine, "Mensaje de Ada_lab", row=20)
        for _ in range(250): call(machine, "_ui_tick")
        assert rows(machine, 3, 23) == preserved, "notification/menu overwrote content"
        expect_separator(machine, hidden=True)
        snapshot(machine, f"ui-theme-{theme}")
    call(machine, "_ui_key", ord("1"))
    checks += ["four themes and badge pixels", "Ikkle notifications on row 20 under the chat, independent of the menu, then expire", "hairline survives every theme and menu transition"]

    measured("favorite", lambda: call(machine, "_app_menu_favorite"), cells(3, 3, 11, 12), 8)
    measured("state", lambda: call(machine, "_app_menu_state_away"), cells(21, 21, 31, 32), 9)
    call(machine, "_app_menu_state_busy"); call(machine, "_app_menu_state_online")
    measured("same content", lambda: call(machine, "_ui_render", 15), set(), 0)
    measured("bounds and break", lambda: [key(machine, k) for k in (11, 8, 9, 3, 27)], set(), 0)
    measured("type", lambda: key(machine, "H"), cells(22, 22, 1, 2), 16)
    measured("delete", lambda: key(machine, 12), cells(22, 22, 1, 2), 16)
    for char in "Holda": key(machine, char)
    key(machine, 8); key(machine, 8)
    for char in "a A": key(machine, char)
    key(machine, 9); key(machine, 9)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hola Ada", cstring(contact(machine, 0, 19, 121))
    before = rows(machine, 5, 19)
    selection_attrs = {a for a in cells(5, 6, 0, 9) if a >= 0x5800}
    measured("select peer", lambda: key(machine, 10), selection_attrs | cells(3, 3, 10, 32) |
             cells(5, 19, 11, 32) | cells(21, 21, 0, 27) | cells(22, 23, 0, 32))
    assert machine.memory[TABLE["_view"]] == 1
    assert rows(machine, 5, 19)[:15 * 256] == before[:15 * 256], "selection rewrote contact glyphs"
    for char in "Borrador Ben": key(machine, char)
    key(machine, 11)
    assert cstring(contact(machine, 0, 19, 121)) == b"Hola Ada"
    assert cstring(contact(machine, 1, 19, 121)) == b"Borrador Ben"
    expect_pixels(machine, text_reference("Hola Ada_", 8, 176))
    pumps = machine.memory[0x2100]
    preserved = rows(machine, 3, 23)
    measured("open menu", lambda: menu_open(machine, 0), cells(2, 2))
    expect_ikkle(machine, "NEW  ", 0, 2, inverse=True)
    key(machine, "6"); expect_ikkle(machine, "FAV  ", 0, 2, inverse=True)
    key(machine, "7"); expect_ikkle(machine, "NEW  ", 0, 2, inverse=True)
    assert rows(machine, 3, 23) == preserved and machine.memory[0x2100] != pumps
    key(machine, 13); assert machine.memory[TABLE["_view"]] == 1
    menu_choose(machine, 0, 0); assert machine.memory[TABLE["_view"]] == 0
    checks += ["typing/deletion touch two glyphs; cursor mid-line insert/delete; favorite/state bounded", "immediate selection, no wrapping, per-peer drafts", "menu animation pumps network and stays in row 2"]

    status = rows(machine, 21, 21)
    reads_before = machine.history_reads
    measured("send", lambda: key(machine, 13), cells(5, 5, 11, 32) | cells(22, 22, 1, 6))
    assert machine.history_reads == reads_before, "append must use the row already in RAM"
    assert history(machine, 0) == [b"? Hola Ada"]
    expect_pixels(machine, text_reference("< Hola Ada", 88, 40))
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x46
    assert contact(machine, 0, 140) == b"\0" and cstring(contact(machine, 0, 19, 121)) == b""
    count_at = TABLE["_contacts"] + 161 + 141
    machine.history_rows[32] = b"+ Confirmado".ljust(64, b"\0"); machine.memory[count_at] = 1
    key(machine, 10); assert machine.memory[TABLE["_view"]] == 1
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x44, "confirmed marker kept the pending colour"
    key(machine, 11); assert machine.memory[TABLE["_view"]] == 0
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x46, "pending marker kept the confirmed colour"
    del machine.history_rows[32]; machine.memory[count_at] = 0
    measured("stale ACK", lambda: (receipt(machine, 1, 1), receipt(machine, 0, 2)), set(), 0)
    reads_before = machine.history_reads
    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 11, 12))
    assert machine.history_reads == reads_before + 1, "ACK must only read the updated history row once"
    assert history(machine, 0) == [b"+ Hola Ada"] and contact(machine, 0, 140) == b"\0"
    expect_pixels(machine, text_reference("< Hola Ada", 88, 40))
    assert machine.memory[0x5800 + 5 * 32 + 11] == 0x44
    reads_before = machine.history_reads
    measured("incoming", lambda: receive(machine, 0, 1, "Hola Ignacio, seguimos aqui."), cells(6, 6, 11, 32))
    assert machine.history_reads == reads_before, "incoming append must not read cartridge history"
    expect_pixels(machine, text_reference("> Hola Ignacio, seguimos aqui.", 88, 48))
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
    for seq in range(2, 42): receive(machine, 0, seq, f"Mensaje {seq:02d} para scroll")
    assert contact(machine, 0, 141) == b"\x20"
    assert all(machine.memory[a] == b for a, b in protected.items()), "append scroll overwrote another owner"
    assert history(machine, 0)[-1] == b"> Mensaje 41 para scroll"
    expect_pixels(machine, text_reference("> Mensaje 41 para scroll", 88, 152))
    key(machine, 128); assert contact(machine, 0, 143) == b"\x01"
    scrollback = {a: machine.memory[a] for a in cells(5, 19, 11, 32)}
    receive(machine, 0, 42, "Llega mientras lees")
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    assert all(machine.memory[a] == b for a, b in scrollback.items())
    key(machine, 10); key(machine, 11)
    assert contact(machine, 0, 143) == b"\x02" and contact(machine, 0, 18) == b"\x01"
    key(machine, 129); assert contact(machine, 0, 143) == b"\x01"
    key(machine, 130)
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    expect_pixels(machine, text_reference("> Llega mientras lees", 88, 152))
    before = history(machine, 0)
    machine.history_fail_at = machine.history_writes + 3
    machine.set_memory_block(0x2200, b"x" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 43, 0x2200))
    assert machine.hl & 255 == 0
    machine.history_fail_at = 0; receive(machine, 0, 43, "x" * 120)
    assert history(machine, 0) == before[3:] + [b"> " + b"x" * 40, b"  " + b"x" * 40, b"  " + b"x" * 40]
    assert machine.memory[0x5800 + 18 * 32 + 11] == machine.memory[TABLE["_theme_attrs"] + 5]
    assert machine.memory[0x5800 + 19 * 32 + 11] == machine.memory[TABLE["_theme_attrs"] + 5]
    call(machine, "_app_reset_receive", 0)
    snapshot(machine, "ui-chat-history")
    checks += ["32-row ring and bounded right-panel append scroll", "scrollback/unread survive contact changes and incoming messages", "direct and menu CHAT history controls and live return", "partial XFS retry preserves exactly three wrapped rows"]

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
    expect_pixels(machine, text_reference("<!" + "A" * 40, 88, 152))
    assert cstring(contact(machine, 0, 19, 121)) == b"A" * 120
    for _ in range(17): key(machine, 128)
    assert contact(machine, 0, 143) == b"\x11"
    receive(machine, 0, 44, "Tope de historial")
    assert contact(machine, 0, 143) == b"\x11"
    expect_pixels(machine, text_reference(history(machine, 0)[0].decode("ascii"), 88, 40))
    menu_choose(machine, 0, 3)
    assert contact(machine, 0, 143) == contact(machine, 0, 18) == b"\0"
    for _ in range(120): key(machine, 12)
    for char in "csf1568": key(machine, char)
    assert cstring(contact(machine, 0, 19, 121)) == b"csf1568" and machine.memory[TABLE["_current_theme"]] == 1
    key(machine, 13)
    machine.set_memory_block(0x2000, b"Fallo simulado\0"); call(machine, "_app_send_failed", 0x2000)
    assert history(machine, 0)[-1] == b"! csf1568"
    expect_pixels(machine, text_reference("<!csf1568", 88, 152))
    assert cstring(contact(machine, 0, 19, 121)) == b"csf1568"
    for _ in range(250): call(machine, "_ui_tick")
    measured("idle", lambda: [(call(machine, "_app_tick"), call(machine, "_ui_tick")) for _ in range(300)], set(), 0)
    measured("unchanged all regions", lambda: call(machine, "_ui_render", 15), set(), 0)
    snapshot(machine, "ui-shared-final")
    checks += ["120-character input covers two 64-col rows and never reaches status bar", "letters/digits remain text", "failed send is marked and returns its text to the input", "300 idle app/UI ticks produce zero video writes"]

    tabs = {a: machine.memory[a] for a in cells(2, 2) | cells(20, 20, 0, 11)}
    machine.set_memory_block(0x2400, b"X" * 300 + b"\0"); call(machine, "_ui_notify", 0x2400)
    start = TABLE["_notif_buf"]
    assert bytes(machine.memory[start:start + 63]) == b"X" * 62 + b"\0"
    for _ in range(12): call(machine, "_ui_tick")
    assert all(machine.memory[a] == b for a, b in tabs.items()), "notice left the chat side of row 20"
    for _ in range(250): call(machine, "_ui_tick")
    for value in (b"uno", b"dos", b"tres"):
        machine.set_memory_block(0x2000, value + b"\0"); call(machine, "_ui_notify", 0x2000)
    assert cstring(bytes(machine.memory[start:start + 63])) == b"dos -\x01tres"
    menu_choose(machine, 1, 1); assert machine.memory[TABLE["_local_state"]] == 1
    menu_choose(machine, 1, 2); assert machine.memory[TABLE["_local_state"]] == 2
    menu_choose(machine, 1, 0); assert machine.memory[TABLE["_local_state"]] == 0
    menu_choose(machine, 2, 1); assert machine.memory[TABLE["_connected"]] == 0
    menu_choose(machine, 2, 0)
    assert machine.memory[0x2101] == 1 and machine.memory[TABLE["_connected"]] == 0
    checks += ["notification length bound, queue and tab-safe area", "marker colour follows contact switch", "menu reconnect callback preserves shared screen"]
    machine.set_memory_block(0x2000, b"Ignacio\0"); call(machine, "_app_ready", 0x2000)
    call(machine, "_app_peer_state", stack_args=bytes((0, 0, 1)))
    key(machine, 13)
    menu_choose(machine, 0, 4)
    assert machine.memory[TABLE["_view"]] == 0 and contact(machine, 0, 0, 2) == b"\x01\0"
    machine.set_memory_block(0x2000, b"Fallo simulado\0"); call(machine, "_app_send_failed", 0x2000)
    machine.history_fail_at = machine.history_writes + 2
    machine.set_memory_block(0x2200, b"z" * 120 + b"\0")
    call(machine, "_app_receive", stack_args=struct.pack("<BHH", 0, 99, 0x2200))
    assert machine.hl & 255 == 0
    menu_choose(machine, 0, 2); machine.history_fail_at = 0
    receive(machine, 0, 99, "z" * 120)
    assert history(machine, 0) == [b"> " + b"z" * 40, b"  " + b"z" * 40, b"  " + b"z" * 40]
    menu_choose(machine, 0, 4)
    assert contact(machine, 0, 0, 161) == bytes(161) and machine.memory[TABLE["_draft_cursor"]] == 0
    assert machine.memory[TABLE["_view"]] == 1
    menu_choose(machine, 0, 4)
    assert machine.memory[TABLE["_view"]] == 255
    expect_pixels(machine, text_reference("(0/8)", 49, 25))
    assert all(byte == 0 for byte in machine.memory[TABLE["_contacts"]:TABLE["_contacts"] + 8 * 161])
    checks += ["live appends read zero history rows; ACK still reads one", "BORRA resets partial reception before retry", "OLVID blocks pending ACK, clears slots and returns to empty lobby"]
    ready(machine); peer(machine, 0, "Carla_lab"); call(machine, "_app_request", 0)
    assert machine.memory[TABLE["_view"]] == 255 and machine.memory[TABLE["_selected"]] == 0
    expect_ikkle(machine, "Accept chat request? Y/N", row=20)
    unanswered = rows(machine, 3, 23)
    for value in ("x", 13, 7, 10): key(machine, value)
    assert rows(machine, 3, 23) == unanswered, "only Y, N and BREAK answer a selected request"
    key(machine, "y")
    assert machine.memory[TABLE["_trust"]] == 2 and machine.memory[TABLE["_view"]] == 0
    checks += ["a selected request keeps its chat closed and asks Y/N on the notice line; other keys do nothing"]
    assert bytes(machine.memory[0xF500:0xFD00]) == b"\xA7" * 2048
    touched = [i for i, byte in enumerate(machine.memory[0xFD58:0xFF58]) if byte != 0xA5]
    stack = 512 - min(touched) if touched else 0
    assert stack < 512
    result = {"result": "PASS", "checks": checks, "themes": 4,
              "abi": "SP/IX/IY/IFF preserved on direct app/UI calls; scroll checked with IFF 0/1",
              "stack_exercised_bytes": stack, "video_idle_write_count": write_counts["idle"], "vram_write_counts": write_counts,
              "artifact_sha256": report["artifact_sha256"], "source_sha256": report["source_sha256"],
              "test_sha256": sha256(Path(__file__)),
              "coverage": "real linked app/UI and separate CRT boot; XFS read/write intercepted; net functions and frame_wait stubbed only in emulator RAM",
              "hardware": "PENDING", "fusex": "NOT RUN; desktop and interactive tests owned by user"}
    (BUILD / "ui-tests.json").write_text(json.dumps(result, indent=2) + "\n")
    print(f"PASS: shared app/UI, {len(checks)} checks, bounded VRAM, stack {stack} B; HW PENDING")


if __name__ == "__main__":
    main()
