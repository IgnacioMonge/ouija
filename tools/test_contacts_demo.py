"""Boot the delivered TAP payload and drive its main loop via the Spectrum keyboard matrix."""

from functools import reduce
from operator import xor
import json
import struct

import z80

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols
from demo_history import assets, visual_helpers
from test_v40 import pixels


def main():
    out = ROOT / "build/contacts-demo"
    report = json.loads((out / "build.json").read_text())
    tape = out / "Contactos16.tap"
    assert sha256(tape) == report["tap_sha256"]
    assert all(
        sha256(ROOT / path) == digest
        for path, digest in report["source_sha256"].items()
    )
    table = symbols(out / "Contactos16.map")
    table["_selected"], table["_view"] = table["_app_facts"] + 1, table["_app_facts"] + 2  # AppView fields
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
    assert code == (out / "Contactos16_CODE.bin").read_bytes()

    m = z80.Z80Machine()
    m.set_memory_block(origin, code)
    asset_bytes = assets(out)
    cold_at = table["_demo_cold"]
    assert bytes(m.memory[cold_at : cold_at + len(asset_bytes)]) == asset_bytes, "demo cold asset offsets"
    # A minimal IM1 ISR wakes the real EI/HALT frame wait. The demo is unmodified.
    m.set_memory_block(0x38, bytes.fromhex("fb ed 4d"))
    m.pc, m.sp = origin, STACK_TOP & 0xFFFF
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
        raise AssertionError(("demo timed out", label, hex(m.pc)))

    def frame(pressed):
        nonlocal keys
        keys = pressed
        run_to("_read_key")
        run_to("_frame_wait")

    def tap(*pressed):
        frame(pressed)
        for _ in range(5):  # released: a taboption roll paints one phase per frame
            frame(())

    names = "FELISSA ADA BRUNO IRIS NICO VEGA LEO MARA PIXEL NORA TEO LUNA SOL ALEX NOA MAX".split()
    font = (ROOT / "assets/font64.bin").read_bytes()

    expected_top = 0
    def check(selected, roster):
        nonlocal expected_top
        rank = roster.index(selected)
        expected_top = min(expected_top, max(0, len(roster) - 12))
        if rank < expected_top: expected_top = rank
        elif rank >= expected_top + 12: expected_top = rank - 11
        if rank == expected_top and rank and roster[rank - 1] >= 128: expected_top -= 1
        top = expected_top
        assert m.memory[table["_lobby_top"]] == top, ("demo viewport", selected, top)
        # A filter can replace all twelve rows; the renderer draws one name per frame.
        for _ in range(16):
            if not m.memory[table["_lobby_pending"]]:
                break
            frame(())
        else:
            raise AssertionError("demo lobby redraw did not finish within 16 frames")
        scr = pixels(bytes(m.memory[0x4000:0x5B00]))
        assert m.memory[table["_selected"]] == selected
        slots = roster[top:top + 12]
        for row in range(12):
            slot = slots[row] if row < len(slots) else 255
            if 128 <= slot < 133:
                label = ("CONNECTED", "FAVORITES", "LOBBY", "BLOCKED", "REQUESTS")[slot - 128]
                expected = [[0] * 56 for _ in range(8)]
                for n, char in enumerate(label):
                    at = table["ikkle_packed"] + (ord(char) - 32) * 2
                    glyph = int.from_bytes(m.memory[at:at + 2], "big")
                    for bit in range(16):
                        if glyph & (0x8000 >> bit): expected[2 + bit // 4][n * 4 + bit % 4] = 13
                start = 4 * (len(label) + 1)
                expected[3][start:] = [13] * (56 - start)
                for y in range(8):
                    start = (40 + row * 8 + y) * 256 + 192
                    assert scr[start:start + 56] == bytes(expected[y]), ("demo heading", slot, y)
                continue
            name = names[slot] if slot < 128 else ""
            paper = 9 if slot == selected else 0
            for i, ch in enumerate(name.ljust(12)):
                packed = font[3 * (ord(ch) - 32):3 * (ord(ch) - 32) + 3]
                glyph = [0, *(n for b in packed for n in (b >> 4, b & 15)), 0]
                for y, bits in enumerate(glyph):
                    start = (40 + row * 8 + y) * 256 + 200 + i * 4
                    assert scr[start:start + 4] == bytes(15 if bits & (8 >> x) else paper for x in range(4)), (row, name)
        count = f"({sum(s < 128 for s in slots):02d}/16)"
        expected = [[9] * 56 for _ in range(8)]
        for i, ch in enumerate(count):
            at = table["ikkle_packed"] + 2 * (ord(ch) - 32)
            bits = int.from_bytes(m.memory[at : at + 2], "big")
            for bit in range(16):
                if bits & (0x8000 >> bit):
                    expected[2 + bit // 4][14 + i * 4 + bit % 4] = 14
        for active, centre, widths in (
            (top > 0, 3, (1, 3, 5)),
            (top + 12 < len(roster), 52, (5, 3, 1)),
        ):
            if active:
                for y, width in enumerate(widths):
                    for x in range(centre - width // 2, centre + width // 2 + 1):
                        expected[2 + y][x] = 14
        for y in range(8):
            start = (144 + y) * 256 + 192
            assert scr[start : start + 56] == bytes(expected[y]), (
                "counter or arrows",
                count,
                top,
                y,
            )

    # T-53 display order: online favourites, other online rows, then offline (Nico, Pixel, Teo).
    full = [128, 0, 129, 1, 5, 9, 15, 130, 2, 3, 6, 7, 11, 12, 13, 14, 4, 10, 131, 8]
    walk = [s for s in full if s < 128]
    run_to("_frame_wait")
    at = table["ikkle_packed"]
    helpers = visual_helpers(out)
    design = helpers.design_with_subtitle(
        (out / "historical/assets/ui-v40.screen").read_bytes(), m.memory[at : at + 128]
    )
    menu = helpers.open_menu_pixels((out / "historical/assets/ui-v40.screen").read_bytes())
    boot = pixels(bytes(m.memory[0x4000:0x5B00]))
    for y in range(144):
        assert boot[y * 256 : y * 256 + 184] == design[y * 256 : y * 256 + 184], (
            "v40 sample chat",
            y,
        )
    start = 184 * 256
    assert boot[152 * 256 : start] == design[152 * 256 : start], "v40 editor"
    assert not any(boot[start:]), "menu visible at boot"

    def rail():
        return pixels(bytes(m.memory[0x4000:0x5B00]))[start:]

    edit = ((0, 0), (3, 0))  # Caps Shift + 1
    tap(*edit)
    assert rail() == menu and m.memory[table["_ui_menu_focus"]] == 0
    tap((0, 0), (4, 2))  # Caps Shift + 8: USER
    assert m.memory[table["_ui_menu_focus"]] == 1 and m.memory[table["_selected"]] == 0
    tap((1, 3))  # The menu consumes F; the demo filter stays off.
    assert not m.memory[table["_favorites_only"]]
    tap((0, 0), (4, 4))  # Caps Shift + 6: first USER action
    assert m.memory[table["_ui_menu_item"]] == 5 and m.memory[table["_selected"]] == 0
    tap(*edit)
    assert not any(rail())
    tap(*edit)
    assert rail() == menu, "reopening did not select STATUS"
    tap((0, 0), (7, 0))  # BREAK
    assert not any(rail())
    right, down, enter = ((0, 0), (4, 2)), ((0, 0), (4, 4)), ((6, 0),)
    for number, canvas, band in ((2, 0, 4), (3, 1, 5), (4, 7, 0), (1, 0, 13)):
        tap(*edit)
        tap(*right)
        tap(*right)
        for _ in range(number):
            tap(*down)
        tap(*enter)
        assert m.memory[table["_current_theme"]] == number
        assert not m.memory[table["_ui_menu_visible"]]
        scr = pixels(bytes(m.memory[0x4000:0x5B00]))
        assert scr[72] == canvas and scr[24 * 256 + 5] == band
        assert set(scr[start:]) == {canvas}
        colours = {
            2: (0, 4, 12, 12, 12, 4, 12, 4),
            3: (1, 7, 2, 3, 4, 5, 6, 7),
            4: (7, 0, 0, 0, 0, 0, 0, 0),
        }
        for y in range(24):  # Fixed logo/caption: exercise every theme plane against the SCREEN$.
            expected = design[y * 256 : y * 256 + 184]
            if number != 1:
                expected = bytes(colours[number][pixel & 7] for pixel in expected)
            assert scr[y * 256 : y * 256 + 184] == expected, ("demo theme logo", number, y)
        if number in (2, 4):
            for index, favourite, state in (
                (0, False, 0),
                (1, True, 1),
                (2, False, 2),
                (15, True, 0),  # offline rows sit below the twelfth (test_v40 checks state 3)
                (5, True, 2),
                (9, True, 0),
            ):
                colours = (canvas, band) if index else (band, canvas)
                for dy, bits in enumerate(helpers.mono_marker(favourite, state)):
                    pos = (40 + full.index(index) * 8 + dy) * 256 + 192
                    assert scr[pos : pos + 8] == bytes(
                        colours[bool(bits & (128 >> x))] for x in range(8)
                    ), (number, names[index], dy)
    check(0, full)
    for selected in walk[1:]:
        tap((0, 0), (4, 4)); check(selected, full)
        assert m.memory[table["_view"]] == 0
    tap((0, 0), (4, 4)); check(walk[-1], full)
    for selected in reversed(walk[:-1]):
        tap((0, 0), (4, 3)); check(selected, full)
    tap((1, 3)); check(1, [129, 1, 5, 9, 15])
    tap((1, 3)); check(1, full)
    assert bytes(m.memory[free:floor]) == b"\xa7" * (floor - free)
    touched = next(i for i, b in enumerate(m.memory[floor:STACK_TOP]) if b != 0xA5)
    print(
        f"PASS: autoboot TAP, 16 names, physical keys, four arrow states, centred counts, stack {STACK_BYTES - touched} B"
    )


if __name__ == "__main__":
    main()
