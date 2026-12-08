"""Check the actual standalone Z80 mockup, TAP payload, controls and panel bounds."""
import json
import re
import struct
from functools import reduce
from operator import xor

from PIL import Image
import z80

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols

BUILD = ROOT / "build/mockup"
TABLE = symbols(BUILD / "OuijaZX-Mockup.map")
FONT = (ROOT / "assets/font64.bin").read_bytes()


def pixel_address(x, y):
    return 0x4000 + ((y & 192) << 5) + ((y & 7) << 8) + ((y & 56) << 2) + x // 8


def expect_divider(machine):
    """The vertical rule at x=76, y=26..165, in the divider colour."""
    for y in range(24, 168):
        assert machine.memory[pixel_address(72, y)] == (8 if 26 <= y <= 165 else 0), ("divider", y)
    attrs = machine.memory[TABLE["_theme_attrs"]:TABLE["_theme_attrs"] + 20]
    base = attrs[5] if machine.memory[TABLE["_current_theme"]] == 4 else attrs[14]
    for row in range(3, 21):
        assert machine.memory[0x5800 + row * 32 + 9] == base, ("divider attr", row)


def expect_text(machine, value, x, y, scale=1):
    for i, char in enumerate(value):
        packed = FONT[(ord(char) - 32) * 3:(ord(char) - 32) * 3 + 3]
        rows = [0, *(n for byte in packed for n in (byte >> 4, byte & 15)), 0]
        for row, bits in enumerate(rows):
            for repeat in range(scale):
                for bit in range(4):
                    px, py = x + i * 4 + bit, y + row * scale + repeat
                    actual = (machine.memory[pixel_address(px, py)] >> (7 - px % 8)) & 1
                    assert actual == (bits >> (3 - bit)) & 1, (value, px, py)


def expect_ikkle(machine, message, col, row=2, scan=2):
    message = message.upper()
    x = col * 4 + (row == 2)  # T-27: taboption text sits one pixel right of its cells
    font = TABLE["_ikkle_packed"]
    for i, char in enumerate(message):
        at = font + (ord(char) - 32) * 2
        packed = machine.memory[at:at + 2]
        for y, bits in enumerate(n for byte in packed for n in (byte >> 4, byte & 15)):
            for bit in range(4):
                px, py = x + i * 4 + bit, row * 8 + scan + y
                actual = (machine.memory[pixel_address(px, py)] >> (7 - px % 8)) & 1
                assert actual == ((bits >> (3 - bit)) & 1), (message, px, py)


def call(machine, name, arg=0):
    machine.set_memory_block(0x1000, b"\xcd" + TABLE[name].to_bytes(2, "little"))
    machine.pc, machine.sp, machine.hl = 0x1000, STACK_TOP & 0xFFFF, arg
    machine.ix, machine.iy = 0x1234, 0x5678
    machine.iff1 = machine.iff2 = 0
    machine.ticks_to_stop = 5_000_000
    while True:
        event = machine.run()
        assert not event & machine._TICKS_LIMIT_HIT, (name, hex(machine.pc))
        if event & machine._BREAKPOINT_HIT:
            assert machine.pc == 0x1003
            break
    assert (machine.sp, machine.ix, machine.iy, machine.iff1, machine.iff2) == (STACK_TOP & 0xFFFF, 0x1234, 0x5678, 0, 0), name


def key(machine, value):
    call(machine, "_mock_key", ord(value) if isinstance(value, str) else value)


def cells(rows, first=0, last=32):
    return {pixel_address(x * 8, y) for row in rows for y in range(row * 8, row * 8 + 8)
            for x in range(first, last)} | {0x5800 + row * 32 + x for row in rows for x in range(first, last)}


def expect_separator(machine, hidden=False):
    for x in range(256):
        byte = machine.memory[pixel_address(x, 16)]
        attr = machine.memory[0x5840 + x // 8]
        colour = attr & 7 if byte & (128 >> (x % 8)) else (attr >> 3) & 7
        assert colour == 7, ("missing white banner hairline", x)
    if hidden:
        for tab, name in enumerate(("STATUS", "USERS ", "THEME ", "CONFIG", "ABOUT ")):
            expect_ikkle(machine, name, tab * 8, 2)
        assert not any(machine.memory[pixel_address(x, y)] for x in range(188, 256) for y in range(18, 22))


def snapshot(machine, name):
    screen = bytes(machine.memory[0x4000:0x5B00])
    (BUILD / (name + ".scr")).write_bytes(screen)
    pixels = []
    for y in range(192):
        for x in range(256):
            attr = machine.memory[0x5800 + (y // 8) * 32 + x // 8]
            ink = (machine.memory[pixel_address(x, y)] >> (7 - x % 8)) & 1
            colour = attr & 7 if ink else (attr >> 3) & 7
            level = 255 if attr & 64 else 192
            pixels.append(tuple(level if colour & bit else 0 for bit in (2, 4, 1)))
    image = Image.new("RGB", (256, 192))
    image.putdata(pixels)
    image.resize((1024, 768), Image.Resampling.NEAREST).save(BUILD / (name + ".png"))


def check_golden():
    out = BUILD / "golden"
    script = out / "historical/tools/test_mockup.py"
    source = script.read_text()
    # Relocate only the original suite's output directory; keep every assertion intact.
    original = 'BUILD = ROOT / "build"'
    assert source.count(original) == 1
    source = source.replace(original, f'BUILD = ROOT / "{out.relative_to(ROOT).as_posix()}"')
    namespace = {"__file__": str(script), "__name__": "historical_mockup_test"}
    exec(compile(source, str(script), "exec"), namespace)
    namespace["FONT"] = (out / "historical/assets/font64.bin").read_bytes()
    namespace["main"]()
    result_path = out / "mockup-tests.json"
    result = json.loads(result_path.read_text())
    result["test_sha256"] = sha256(script)
    result["runner_sha256"] = sha256(ROOT / "tools/test_mockup.py")
    result_path.write_text(json.dumps(result, indent=2) + "\n")
    print("PASS: tracked T-25 reference reproduced byte for byte and exercised with its original CPU suite")


def main():
    report = json.loads((BUILD / "mockup-build.json").read_text())
    for name, digest in report["source_sha256"].items():
        assert sha256(ROOT / name) == digest, ("stale source", name)
    for name, digest in report["artifact_sha256"].items():
        assert sha256(BUILD / name) == digest, ("stale artifact", name)
    tape = (BUILD / "OuijaZX-Mockup.tap").read_bytes()
    # This later layout study is distinct from the tracked T-25 reference.
    check_golden()
    blocks, offset = [], 0
    while offset < len(tape):
        length = struct.unpack_from("<H", tape, offset)[0]
        block = tape[offset + 2:offset + 2 + length]
        assert len(block) == length and reduce(xor, block) == 0
        blocks.append(block); offset += length + 2
    code = (BUILD / "OuijaZX-Mockup_CODE.bin").read_bytes()
    assert offset == len(tape) and len(blocks) == 4
    assert blocks[0][:2] == b"\0\0" and blocks[2][:2] == b"\0\3"
    assert struct.unpack_from("<H", blocks[0], 14)[0] == 10
    assert struct.unpack_from("<HH", blocks[2], 12) == (len(code), report["origin"])
    assert blocks[3][1:-1] == code
    checks = ["TAP checksums, autostart BASIC loader, CODE address and exact delivered payload"]

    machine = z80.Z80Machine()
    machine.set_memory_block(report["origin"], code)
    floor = STACK_TOP - STACK_BYTES
    machine.set_memory_block(floor, b"\xA5" * STACK_BYTES)
    free = TABLE["__BSS_END_tail"]
    machine.set_memory_block(free, b"\xA7" * (floor - free))
    machine.set_input_callback(lambda port: 0xFF)
    machine.pc, machine.sp = report["origin"], STACK_TOP & 0xFFFF
    machine.set_breakpoint(TABLE["_frame_wait"])
    machine.ticks_to_stop = 5_000_000
    while True:
        event = machine.run()
        assert not event & machine._TICKS_LIMIT_HIT, "CRT boot timeout"
        if event & machine._BREAKPOINT_HIT:
            assert machine.pc == TABLE["_frame_wait"]
            break
    assert machine.memory[TABLE["_ui_menu_visible"]] == 0
    expect_text(machine, "OUI-JA!", 1, 0, 2)
    expect_ikkle(machine, "CONTACTS", 0, 3, scan=3)
    expect_ikkle(machine, "(24)", 12, 3, scan=3)
    assert machine.memory[0x5860] == machine.memory[0x5866] == 0x47, "CONTACTS (24): white ink"
    expect_text(machine, "     Ada_lab", 200, 24)
    expect_text(machine, "Ada_lab", 12, 40)
    expect_text(machine, "Bruno_lab", 12, 48)
    expect_text(machine, "Pablo", 12, 96)
    expect_text(machine, "Gema", 12, 152)
    expect_text(machine, ">", 88, 40)
    expect_text(machine, "Hi Ignacio. I am here; the lobby stays", 96, 40)
    expect_text(machine, "in view.", 96, 48)
    expect_text(machine, "<", 88, 56)
    expect_text(machine, "Great. I can see Bruno online.", 96, 56)
    expect_text(machine, ">", 88, 64)
    expect_text(machine, "His envelope shows when he writes.", 96, 64)
    expect_text(machine, "<", 88, 72)
    expect_text(machine, "Yes, it is blinking now.", 96, 72)
    expect_text(machine, "> ", 0, 176)
    expect_text(machine, "OK, still here_", 8, 176)
    in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
    assert all(machine.memory[a] == in_attr for a in cells(range(22, 24), 1, 32) if a >= 0x5800)
    expect_text(machine, "[12:34]", 220, 168)
    expect_separator(machine, hidden=True)
    expect_ikkle(machine, "$", 0, 20)
    assert machine.memory[0x4188] == 0xFF and machine.memory[0x4189] == 0x08 and machine.memory[0x418A] == 0x7F
    expect_divider(machine)
    snapshot(machine, "mockup-native")
    checks += ["real CRT/main boot; native font, consecutive wrapped messages, white banner hairline, full-width 64-col input and cursor"]

    machine.clear_breakpoint(TABLE["_frame_wait"])
    machine.set_breakpoint(0x1003)
    # Deterministic direct-call checks replace only the IRQ wait in emulator RAM.
    machine.set_memory_block(TABLE["_frame_wait"], b"\xc9")
    writes = []

    def write(address, value):
        writes.append(address); machine.memory[address] = value

    machine.mark_addrs(0x4000, 0x1B00, machine.WRITE_MARK)
    machine.set_write_callback(write)
    repaint_counts = {}

    def measured(label, action, allowed, maximum):
        writes.clear(); action()
        assert set(writes) <= allowed, (label, "writes outside changed field", set(writes) - allowed)
        assert len(writes) <= maximum, (label, "excessive repaint", len(writes), maximum)
        repaint_counts[label] = len(writes)

    measured("idle 24 frames", lambda: [call(machine, "_ui_tick") for _ in range(24)], set(), 0)
    writes.clear()
    call(machine, "_ui_tick")
    assert set(writes) == cells((6, 11), 8, 9), "blink crossed its two envelope cells"
    assert not machine.memory[TABLE["_mock_blink"]]
    writes.clear()
    for _ in range(25): call(machine, "_ui_tick")
    assert set(writes) == cells((6, 11), 8, 9), "blink crossed its two envelope cells"
    assert machine.memory[TABLE["_mock_blink"]]
    checks += ["25-frame envelope blink writes only visible unread cells"]
    measured("same theme", lambda: call(machine, "_app_menu_theme1"), set(), 0)
    measured("same content", lambda: [call(machine, name) for name in ("_header", "_chat", "_input", "_footer")], set(), 0)
    measured("type", lambda: key(machine, "X"), cells((22,), 8, 9), 18)
    measured("delete", lambda: key(machine, 12), cells((22,), 8, 9), 18)
    measured("favorite", lambda: call(machine, "_app_menu_favorite"), cells((5,), 7, 8), 9)
    heart = bytes((0, 0, 20, 42, 34, 20, 8, 0))
    assert bytes(machine.memory[pixel_address(56, 40 + y)] for y in range(8)) == heart, "heart on the row"
    call(machine, "_app_menu_favorite")
    assert not any(machine.memory[pixel_address(56, 40 + y)] for y in range(8)), "heart cleared"
    measured("state", lambda: call(machine, "_app_menu_state_away"), cells((21,), 31, 32), 9)
    call(machine, "_app_menu_state_online")  # AWAY -> ONLINE; DISCNT only when online
    measured("disconnect", lambda: call(machine, "_app_menu_state_online"), cells((21,), 0, 32), 64)
    measured("state while offline connects", lambda: call(machine, "_app_menu_state_busy"), cells((21,), 0, 32), 64)
    call(machine, "_app_menu_state_online")

    # Use the real keyboard decoder for Caps Shift plus the Spectrum cursor keys.
    for row, bit, expected in ((3, 4, 8), (4, 2, 9), (4, 4, 10), (4, 3, 11), (4, 0, 12), (3, 0, 7)):
        def pressed(port, row=row, bit=bit):
            value = 255
            if not port & (1 << 8): value &= ~1
            if not port & (1 << (row + 8)): value &= ~(1 << bit)
            return value
        machine.set_input_callback(pressed)
        machine.set_memory_block(TABLE["_last_k"], bytes(3))
        call(machine, "_read_key")
        assert machine.hl & 255 == expected, (row, bit, machine.hl)
    machine.set_input_callback(lambda port: 0xFF)
    checks += ["real cursor/Delete/EDIT matrix decoding; letters remain available for chat"]

    measured("first page bounds", lambda: (key(machine, 11), key(machine, 8)), set(), 0)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (0, 0)
    measured("page down", lambda: key(machine, 9),
             cells(range(5, 21), 0, 9) | cells((3,), 10, 32) | cells(range(3, 21), 9, 10) |
             cells(range(5, 21), 11, 32) | cells((21,), 0, 27) | cells(range(22, 24), 1, 32), 4000)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (15, 9)
    expect_divider(machine)
    expect_text(machine, "Berta", 12, 40); expect_text(machine, "Hugo", 12, 88); expect_text(machine, "Sara", 12, 152)
    expect_ikkle(machine, "^", 16, 20)
    assert not any(machine.memory[a] for a in cells((20,), 0, 1) if a < 0x5800), "down arrow at list end"
    snapshot(machine, "mockup-native-page2")
    writes.clear()
    for _ in range(25): call(machine, "_ui_tick")
    assert set(writes) == cells((14, 19), 8, 9), "unread marker above the window leaked into screen"
    key(machine, 8)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (0, 0)
    expect_divider(machine)
    assert any(machine.memory[a] for a in cells((20,), 0, 1) if a < 0x5800), "missing down arrow"
    assert not any(machine.memory[a] for a in cells((20,), 8, 9) if a < 0x5800), "up arrow at list start"
    for slot in range(1, 15):
        key(machine, 10)
        assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (slot, 0)
    measured("scroll one entry", lambda: key(machine, 10),
             cells(range(5, 21), 0, 9) | cells((3,), 10, 32) | cells(range(3, 21), 9, 10) |
             cells(range(5, 21), 11, 32) | cells((21,), 0, 27) | cells(range(22, 24), 1, 32), 4000)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (15, 1)
    expect_divider(machine)
    expect_text(machine, "Bruno_lab", 12, 40); expect_text(machine, "Hugo", 12, 152)
    expect_ikkle(machine, "^", 16, 20)
    for slot in range(16, 24):
        key(machine, 10)
        assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (slot, slot - 14)
        expect_divider(machine)
    key(machine, 10); key(machine, 9)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (23, 9)
    for slot in range(22, 8, -1):
        key(machine, 11)
        assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (slot, 9)
    key(machine, 11)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (8, 8)
    expect_divider(machine)
    key(machine, 8)
    assert (machine.memory[TABLE["_mock_selected"]], machine.memory[TABLE["_mock_offset"]]) == (0, 0)
    expect_separator(machine, hidden=True)
    checks += ["SPX-style lobby navigation: cursor scrolls one entry past the window, page keys move a panel; arrows only toward hidden entries; blink confined to the window"]

    selection_attrs = {a for a in cells((5, 6), 0, 9) if a >= 0x5800}
    measured("select contact", lambda: key(machine, 10),
             selection_attrs | cells((6,), 8, 9) | cells((3,), 10, 32) |
             cells(range(5, 21), 11, 32) | cells((21,), 0, 27) | cells(range(22, 24), 1, 32), 2000)
    key(machine, "B"); key(machine, 11)
    initial_draft = b"OK, still here\0"
    assert bytes(machine.memory[TABLE["_drafts"]:TABLE["_drafts"] + len(initial_draft)]) == initial_draft
    key(machine, 10)
    assert machine.memory[TABLE["_drafts"] + 121] == ord("B")
    key(machine, 9); paged = machine.memory[TABLE["_mock_selected"]]
    key(machine, "Z"); key(machine, 8); key(machine, 9)
    assert machine.memory[TABLE["_mock_selected"]] == paged == 16
    assert machine.memory[TABLE["_drafts"] + paged * 121] == ord("Z")
    key(machine, 8)
    assert machine.memory[TABLE["_mock_selected"]] == 1
    checks += ["per-contact drafts survive row and page navigation"]

    key(machine, 12)
    for index in range(125):
        affected = set()
        if index < 120:
            for position in range(index, min(index + 2, 120)):
                abs_pos = position + 2
                affected |= cells((22 + (abs_pos >> 6),), (abs_pos & 63) // 2, (abs_pos & 63) // 2 + 1)
        measured(f"type at {index}", lambda: key(machine, "A"), affected, 18 if affected else 0)
    assert machine.memory[TABLE["_draft_len"] + 1] == 120
    assert machine.memory[TABLE["_drafts"] + 121 + 120] == 0
    measured("local send", lambda: key(machine, 13),
             cells(range(8, 11), 11, 32) | cells(range(22, 24), 0, 32), 2300)
    assert machine.memory[TABLE["_draft_len"] + 1] == 0
    assert bytes(machine.memory[TABLE["_sent"] + 121:TABLE["_sent"] + 241]) == b"A" * 120
    expect_text(machine, "A" * 40, 96, 64)
    expect_text(machine, "A" * 40, 96, 72)
    expect_text(machine, "A" * 40, 96, 80)
    measured("empty send/delete", lambda: (key(machine, 13), key(machine, 12)), set(), 0)
    # Replacing a long local preview must remove its former continuation rows.
    key(machine, "Z"); key(machine, 13)
    expect_text(machine, "Z", 96, 64)
    assert not any(machine.memory[a] for a in cells((9, 10), 11, 32) if a < 0x5800)
    expect_separator(machine, hidden=True)
    checks += ["120-character draft and local send wrap within right panel; no network or receipt claim"]

    writes.clear(); key(machine, 7)
    assert machine.memory[TABLE["_ui_menu_visible"]] == 1
    assert set(writes) <= cells((2,)), "menu opening damaged the conversation"
    expect_separator(machine)
    snapshot(machine, "mockup-native-menu")
    key(machine, 3)
    assert machine.memory[TABLE["_ui_menu_visible"]] == 0
    expect_separator(machine, hidden=True)
    for number in range(1, 5):
        key(machine, 7)
        for _ in range(6):
            if machine.memory[TABLE["_ui_menu_focus"]] == 2: break
            key(machine, "8")
        for _ in range(number - 1): key(machine, "6")
        key(machine, 13)
        assert machine.memory[TABLE["_current_theme"]] == number
        assert machine.memory[TABLE["_ui_menu_visible"]] == 0
        expect_separator(machine, hidden=True)
        expect_divider(machine)
        in_attr = machine.memory[TABLE["_theme_attrs"] + 7]
        assert all(machine.memory[a] == in_attr for a in cells(range(22, 24), 1, 32) if a >= 0x5800)
        measured(f"theme {number} repeated", lambda: call(machine, f"_app_menu_theme{number}"), set(), 0)
        key(machine, 7); expect_separator(machine); key(machine, 3)
    checks += ["EDIT reveals shared taboption only on row 2; BREAK and selection hide it; four themes"]
    key(machine, 7)
    for _ in range(6):
        if machine.memory[TABLE["_ui_menu_focus"]] == 1: break
        key(machine, "8")
    for _ in range(2): key(machine, "6")
    assert machine.memory[TABLE["_ui_menu_item"]] == 7, "USERS FORGET is its third action"
    selected = machine.memory[TABLE["_mock_selected"]]
    preserved = {a: machine.memory[a] for a in cells((*range(3, 20), 21, 22, 23))}
    measured("forget fixture notice", lambda: key(machine, 13), cells((2, 20)), 1024)
    assert machine.memory[TABLE["_ui_menu_visible"]] == 0
    assert machine.memory[TABLE["_mock_selected"]] == selected
    assert all(machine.memory[a] == value for a, value in preserved.items())
    expect_ikkle(machine, "Client only", 53, 20)
    expect_separator(machine)
    checks += ["USERS FORGET explains the fixed fictional fixture without removing a contact or changing its panels"]
    # The chat owns rows 5..19, as the client's CHAT_ROWS: another contact's chat, repainted in
    # full (its cache invalidated), leaves the notice. The map has the renderer's _chat_cache too.
    local = {name: int(value, 16) for name, value in re.findall(
        r"^(_chat_cache|_input_cache)\s*=\s*\$([0-9A-Fa-f]+) ; addr, local, , split_view_c",
        (BUILD / "OuijaZX-Mockup.map").read_text(), re.M)}
    machine.set_memory_block(local["_chat_cache"], b"\xFF" * (local["_input_cache"] - local["_chat_cache"]))
    notice_row = {a: machine.memory[a] for a in cells((20,), 11, 32)}
    key(machine, 10); key(machine, 13)
    assert machine.memory[TABLE["_mock_selected"]] != selected
    assert all(machine.memory[a] == value for a, value in notice_row.items()), "the chat painted the notice row"
    checks += ["chat rows stop at 19: switching chats leaves the row 20 notice"]
    checks += ["VRAM write bounds/counts: typing, deletion, selection, pages, send, favorite, state, menu and no-op actions; full redraw only on actual theme change"]
    assert bytes(machine.memory[free:floor]) == b"\xA7" * (floor - free), "write between BSS and the stack"
    touched = [i for i, b in enumerate(machine.memory[floor:STACK_TOP]) if b != 0xA5]
    stack = STACK_BYTES - min(touched) if touched else 0
    assert stack < STACK_BYTES
    checks += ["SP/IX/IY/IFF preserved on direct calls; reserved-memory guard intact"]
    result = {"result": "PASS", "checks": checks, "stack_exercised_bytes": stack,
              "vram_write_counts": repaint_counts,
              "artifact_sha256": report["artifact_sha256"], "source_sha256": report["source_sha256"],
              "test_sha256": sha256(ROOT / "tools/test_mockup.py"),
              "limits": ["Direct control checks replace frame_wait with RET in emulator RAM",
                         "Physical hardware and ROM interrupt stack untested", "Fictional contacts; no network"]}
    (BUILD / "mockup-tests.json").write_text(json.dumps(result, indent=2) + "\n")
    print(f"PASS: TAP/boot/panels/blink/drafts/menu/themes; exercised stack {stack} B; HW PENDING")


if __name__ == "__main__":
    main()
