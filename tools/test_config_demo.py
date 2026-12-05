"""Boot ConfigMockup.tap in Z80, drive SETTINGS/FRIENDS/BLOCKED via the Spectrum keyboard matrix, and export a PNG."""

from functools import reduce
from operator import xor
import json
import struct

from PIL import Image
import z80

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols
from cold import block as cold_block, catalog
from test_v40 import pixels


def save_png(screen, path):
    rgb = []
    for y in range(192):
        start = ((y & 192) << 5) + ((y & 7) << 8) + ((y & 56) << 2)
        for x in range(256):
            attr = screen[6144 + (y // 8) * 32 + x // 8]
            bit = (screen[start + x // 8] >> (7 - x % 8)) & 1
            colour = (attr & 7) if bit else (attr >> 3) & 7
            level = 255 if attr & 64 else 192
            rgb.append(tuple(level if colour & c else 0 for c in (2, 4, 1)))
    image = Image.new("RGB", (256, 192))
    image.putdata(rgb)
    image.resize((1024, 768), Image.Resampling.NEAREST).save(path)


def s8(value):
    return value - 256 if value >= 128 else value


def main():
    out = ROOT / "build/config-demo"
    report = json.loads((out / "build.json").read_text())
    tape = out / "ConfigMockup.tap"
    assert sha256(tape) == report["tap_sha256"]
    assert all(
        sha256(ROOT / path) == digest
        for path, digest in report["source_sha256"].items()
    )
    table = symbols(out / "ConfigMockup.map")
    table["_selected"] = table["_app_facts"] + 1
    table["_view"] = table["_app_facts"] + 2
    table["_saved_list"] = table["_app_facts"] + 3
    table["_clock_hour"] = table["_app_facts"] + 6

    data = tape.read_bytes()
    blocks, pos = [], 0
    while pos < len(data):
        size = int.from_bytes(data[pos : pos + 2], "little")
        block = data[pos + 2 : pos + 2 + size]
        assert len(block) == size and reduce(xor, block) == 0
        blocks.append(block)
        pos += size + 2
    assert len(blocks) == 4 and blocks[0][:2] == b"\0\0" and blocks[2][:2] == b"\0\3"
    assert struct.unpack_from("<H", blocks[0], 14)[0] == 10
    code = blocks[3][1:-1]
    origin = table["__crt_org_code"]
    assert struct.unpack_from("<HH", blocks[2], 12) == (len(code), origin)
    assert code == (out / "ConfigMockup_CODE.bin").read_bytes()

    m = z80.Z80Machine()
    m.set_memory_block(origin, code)
    assets = cold_block(out)[len(catalog()[0]) :]
    cold_at = table["_demo_cold"]
    assert bytes(m.memory[cold_at : cold_at + len(assets)]) == assets, "demo cold asset offsets"
    m.set_memory_block(0x38, bytes.fromhex("fb ed 4d"))
    m.pc, m.sp = origin, STACK_TOP
    free, floor = table["__BSS_END_tail"], STACK_TOP - STACK_BYTES
    m.set_memory_block(free, b"\xa7" * (floor - free))
    m.set_memory_block(floor, b"\xa5" * STACK_BYTES)
    keys = ()

    def read_port(port):
        result = 0xFF
        if port & 255 == 0xFE:
            for row, bit in keys:
                if not port & (1 << (8 + row)):
                    result &= ~(1 << bit)
        return result

    m.set_input_callback(read_port)

    def run_to(label):
        addr = table[label]
        m.set_breakpoint(addr)
        for _ in range(250):
            m.ticks_to_stop = 70_000
            event = m.run()
            if event & m._BREAKPOINT_HIT:
                assert m.pc == addr
                m.clear_breakpoint(addr)
                return
            if m.halted:
                assert m.on_handle_active_int()
        raise AssertionError(("config demo timed out", label, hex(m.pc)))

    def frame(pressed):
        nonlocal keys
        keys = pressed
        run_to("_read_key")
        run_to("_frame_wait")

    def tap(*pressed):
        frame(pressed)
        for _ in range(5):
            frame(())

    def settle_lobby():
        for _ in range(16):
            if not m.memory[table["_lobby_pending"]]:
                break
            frame(())
        else:
            raise AssertionError("lobby redraw did not finish within 16 frames")

    font = (ROOT / "assets/font64.bin").read_bytes()
    header_colours = {1: (9, 13), 2: (0, 4), 3: (1, 5), 4: (7, 0)}

    def assert_header(title, theme=None):
        if theme is None:
            theme = m.memory[table["_current_theme"]]
        ink, paper = header_colours[theme]
        scr = pixels(bytes(m.memory[0x4000:0x5B00]))
        for i, ch in enumerate(title.ljust(12)):
            packed = font[3 * (ord(ch) - 32) : 3 * (ord(ch) - 32) + 3]
            glyph = [0, *(n for b in packed for n in (b >> 4, b & 15)), 0]
            for y, bits in enumerate(glyph):
                start = (24 + y) * 256 + 12 + i * 4
                expected = bytes(ink if bits & (8 >> x) else paper for x in range(4))
                assert scr[start : start + 4] == expected, (title, theme, i, ch, y)

    def assert_chat_text(row, col_offset, text):
        scr = pixels(bytes(m.memory[0x4000:0x5B00]))
        for i, ch in enumerate(text):
            packed = font[3 * (ord(ch) - 32) : 3 * (ord(ch) - 32) + 3]
            glyph = [0, *(n for b in packed for n in (b >> 4, b & 15)), 0]
            for y, bits in enumerate(glyph):
                start = ((5 + row) * 8 + y) * 256 + (3 + col_offset + i) * 4
                drawn = scr[start : start + 4]
                if not any(bits & (8 >> x) for x in range(4)):
                    assert len(set(drawn)) == 1
                else:
                    paper = drawn[0] if not (bits & 8) else drawn[-1] if not (bits & 1) else None
                    if paper is not None:
                        assert all((drawn[x] != paper) == bool(bits & (8 >> x)) for x in range(4)), (row, ch, y)

    left = ((0, 0), (3, 4))
    right = ((0, 0), (4, 2))
    down = ((0, 0), (4, 4))
    up = ((0, 0), (4, 3))
    enter = ((6, 0),)
    edit = ((0, 0), (3, 0))
    tab = ((0, 0), (3, 1))
    brk = ((0, 0), (7, 0))

    save_attr_by_theme = {1: 0x44, 2: 0x44, 3: 0x0C, 4: 0x38}
    label_attr_by_theme = {1: 0x45, 2: 0x04, 3: 0x0D, 4: 0x38}

    def assert_save_green(theme=None):
        if theme is None:
            theme = m.memory[table["_current_theme"]]
        expected = bytes([save_attr_by_theme[theme]]) * 21
        assert bytes(m.memory[0x5941 : 0x5941 + 21]) == expected, (
            "SAVE attr",
            theme,
            bytes(m.memory[0x5941 : 0x5941 + 21]),
        )

    def assert_labels_cyan(theme=None):
        if theme is None:
            theme = m.memory[table["_current_theme"]]
        expected = bytes([label_attr_by_theme[theme]]) * 4
        for row in (0, 1, 2, 3, 7, 8):
            base = 0x58A3 + row * 32
            assert bytes(m.memory[base : base + 4]) == expected, (
                "label attr",
                row,
                theme,
                bytes(m.memory[base : base + 4]),
            )

    def assert_ikkle(x, y, text, ink, paper):
        scr = pixels(bytes(m.memory[0x4000:0x5B00]))
        for i, ch in enumerate(text.upper()):
            at = table["ikkle_packed"] + (ord(ch) - 32) * 2
            bits = int.from_bytes(m.memory[at : at + 2], "big")
            for bit in range(16):
                px = x + i * 4 + bit % 4
                py = y + bit // 4
                expected = ink if bits & (0x8000 >> bit) else paper
                assert scr[py * 256 + px] == expected, (
                    text,
                    i,
                    ch,
                    bit,
                    scr[py * 256 + px],
                    expected,
                )

    def assert_notice(text, theme=None):
        if theme is None:
            theme = m.memory[table["_current_theme"]]
        ink, paper = header_colours[theme]
        assert_ikkle(12, 146, text.ljust(36), ink, paper)

    # 1. Boot lands in SETTINGS with UTC+01, clock at 14:xx:xx, cyan labels, Ikkle-4 instructions, and consistent footer.
    run_to("_frame_wait")
    assert m.memory[table["_settings_open"]] == 1
    assert s8(m.memory[table["_cur_tz"]]) == 1
    assert m.memory[table["_clock_hour"]] == 14
    assert_header("SETTINGS")
    assert_chat_text(0, 1, "> TIMEZONE    UTC+01")
    assert_labels_cyan(1)
    assert m.memory[0x58A2] == 0x46  # '>' cursor in yellow
    assert bytes(m.memory[0x58A9 : 0x58B6]) == bytes([0x46]) * 13  # focused value in yellow
    assert_chat_text(5, 0, " " * 10)
    assert_chat_text(6, 0, " " * 10)
    assert_chat_text(9, 0, " " * 38)
    assert_ikkle(24, 122, "CS+6/7 MOVE   ENTER/5/8 CHANGE", 15, 0)
    assert_ikkle(24, 130, "TAB: FRIENDS   BREAK: RETURN TO CHAT", 15, 0)
    assert_notice("           SETTINGS. EDIT OPENS MENU", 1)
    save_png(bytes(m.memory[0x4000:0x5B00]), out / "config-settings.png")

    # Wait past 250-tick notice timeout: SETTINGS footer stays consistent, never falling back to chat's IDLE_CHAT.
    for _ in range(260):
        frame(())
    assert_notice("           SETTINGS. EDIT OPENS MENU", 1)

    # Clean navigation stops at FILTER (3); item 4 (SAVE) is unreachable and row 6 stays blank.
    for expected_cursor in (1, 2, 3, 3):
        tap(*down)
        assert m.memory[table["_settings_cursor"]] == expected_cursor
        assert_labels_cyan(1)
    for expected_cursor in (2, 1, 0):
        tap(*up)
        assert m.memory[table["_settings_cursor"]] == expected_cursor
        assert_labels_cyan(1)

    # 2. TIMEZONE: CS+8 increments (revealing green SAVE & unsaved footer), CS+5 back hides SAVE, wraps -12 <-> +14.
    tap(*right)
    assert s8(m.memory[table["_cur_tz"]]) == 2
    assert m.memory[table["_clock_hour"]] == 15
    assert_header("SETTINGS")
    assert_chat_text(0, 1, "> TIMEZONE    UTC+02")
    assert_chat_text(5, 3, "SAVE    ")
    assert_save_green(1)
    assert_notice("      UNSAVED CHANGES. SAVE OR BREAK", 1)
    save_png(bytes(m.memory[0x4000:0x5B00]), out / "config-settings-dirty.png")
    tap(*left)
    assert s8(m.memory[table["_cur_tz"]]) == 1
    assert m.memory[table["_clock_hour"]] == 14
    assert_chat_text(5, 0, " " * 10)
    assert_notice("           SETTINGS. EDIT OPENS MENU", 1)
    tap(*left)
    assert s8(m.memory[table["_cur_tz"]]) == 0
    assert m.memory[table["_clock_hour"]] == 13
    assert_chat_text(5, 3, "SAVE    ")
    assert_save_green(1)
    for _ in range(12):
        tap(*left)
    assert s8(m.memory[table["_cur_tz"]]) == -12
    tap(*left)
    assert s8(m.memory[table["_cur_tz"]]) == 14
    tap(*right)
    assert s8(m.memory[table["_cur_tz"]]) == -12
    # Restore to +2 (dirty) for subsequent tests.
    for _ in range(14):
        tap(*right)
    assert s8(m.memory[table["_cur_tz"]]) == 2

    # 3. THEME: ENTER cycles all 4 themes live while keeping SETTINGS open, header intact, and SAVE green.
    tap(*down)
    assert m.memory[table["_settings_cursor"]] == 1
    for expected_theme, label in ((2, "TERMNL"), (3, "COMNDR"), (4, "ALTOX"), (1, "SPCTNX")):
        tap(*enter)
        assert m.memory[table["_current_theme"]] == expected_theme
        assert m.memory[table["_settings_open"]] == 1
        assert_header("SETTINGS", expected_theme)
        assert_chat_text(1, 1, "> THEME       " + label)
        assert_labels_cyan(expected_theme)
        assert_save_green(expected_theme)

    # 4. STARTUP: ENTER cycles ONLINE -> AWAY -> BUSY -> OFFLINE -> ONLINE.
    tap(*down)
    assert m.memory[table["_settings_cursor"]] == 2
    for expected_startup in (1, 2, 3, 0):
        tap(*enter)
        assert m.memory[table["_cur_startup"]] == expected_startup

    # 5. FILTER: ENTER toggles ALL <-> FAVS ONLY, updating live lobby without closing SETTINGS.
    tap(*down)
    assert m.memory[table["_settings_cursor"]] == 3
    tap(*enter)
    settle_lobby()
    assert m.memory[table["_cur_filter"]] == 1
    assert m.memory[table["_settings_open"]] == 1
    assert m.memory[table["_lobby_cache"] + 14] == 129  # FAVORITES heading
    assert m.memory[table["_lobby_cache"] + 18 * 5 + 14] == 255  # only heading + 4 favs
    assert_header("SETTINGS")
    tap(*enter)
    settle_lobby()
    assert m.memory[table["_cur_filter"]] == 0
    assert m.memory[table["_lobby_cache"] + 14] == 128  # CONNECTED heading

    # 6. SAVE: visible and green when dirty, commits cur -> saved, hides row 5, returns focus to item 0.
    tap(*down)
    assert m.memory[table["_settings_cursor"]] == 4
    assert_chat_text(5, 1, "> SAVE  ")
    assert_save_green(1)
    tap(*enter)
    assert s8(m.memory[table["_saved_tz"]]) == 2
    assert m.memory[table["_saved_theme"]] == 0
    assert m.memory[table["_saved_startup"]] == 0
    assert m.memory[table["_saved_filter"]] == 0
    assert m.memory[table["_settings_cursor"]] == 0
    assert_chat_text(5, 0, " " * 10)
    assert_chat_text(0, 1, "> TIMEZONE    UTC+02")
    assert_notice("SETTINGS SAVED", 1)

    # 7. Dirty edit + BREAK: modifies TIMEZONE (revealing green SAVE), then BREAK discards back to saved & restores Felissa.
    tap(*right)
    assert s8(m.memory[table["_cur_tz"]]) == 3
    assert m.memory[table["_clock_hour"]] == 16
    assert s8(m.memory[table["_saved_tz"]]) == 2
    assert_chat_text(5, 3, "SAVE    ")
    assert_save_green(1)
    tap(*brk)
    settle_lobby()
    assert m.memory[table["_settings_open"]] == 0
    assert s8(m.memory[table["_cur_tz"]]) == 2
    assert m.memory[table["_clock_hour"]] == 15
    assert_header("FELISSA")
    assert_notice("UNSAVED CHANGES DISCARDED", 1)

    # 8. EDIT -> CONFIG reopens SETTINGS; focused menu tab uses white ink on blue paper (0x4F).
    tap(*edit)
    assert bytes(m.memory[0x5AE1:0x5AE6]) == bytes([0x4F]) * 5
    tap(*right)
    tap(*right)
    tap(*right)
    assert bytes(m.memory[0x5AF0:0x5AF5]) == bytes([0x4F]) * 5
    save_png(bytes(m.memory[0x4000:0x5B00]), out / "config-menu.png")
    tap(*enter)
    assert m.memory[table["_settings_open"]] == 1
    assert_header("SETTINGS")

    # 9. TAB cycles SETTINGS -> FRIENDS -> BLOCKED -> SETTINGS, preserving unsaved cur_tz across tabs.
    tap(*right)  # cur_tz = 3 (unsaved)
    assert s8(m.memory[table["_cur_tz"]]) == 3
    tap(*tab)
    assert m.memory[table["_settings_open"]] == 0
    assert m.memory[table["_saved_list"]] == 1
    assert_header("FRIENDS")
    tap(*tab)
    assert m.memory[table["_saved_list"]] == 2
    assert_header("BLOCKED")
    tap(*tab)
    assert m.memory[table["_saved_list"]] == 0
    assert m.memory[table["_settings_open"]] == 1
    assert s8(m.memory[table["_cur_tz"]]) == 3
    assert_header("SETTINGS")

    # 10. Check RAM guard & stack high-water mark.
    assert bytes(m.memory[free:floor]) == b"\xa7" * (floor - free), "free RAM sentinel overwritten"
    touched = next(i for i, b in enumerate(m.memory[floor:STACK_TOP]) if b != 0xA5)
    stack_used = STACK_BYTES - touched
    assert stack_used < STACK_BYTES
    print(
        f"PASS: ConfigMockup TAP {report['tap_bytes']} B, resident {report['resident_bytes']} B, "
        f"BSS {report['bss_bytes']} B, headroom {report['headroom_to_stack']} B, stack {stack_used}/{STACK_BYTES} B"
    )


if __name__ == "__main__":
    main()
