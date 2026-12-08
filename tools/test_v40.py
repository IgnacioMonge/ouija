"""Compare a realistic session in the linked cartridge binary with the approved v40 SCREEN$."""

REFERENCE_SHA256 = "071a5e936b72da963ad517f990095ebb1bd9c10a5db0f35e5e0cc87f30ad71e4"


def pixels(screen):
    """Visible ULA colour index, including BRIGHT. Black is identical at either level."""
    result = bytearray()
    for y in range(192):
        start = ((y & 192) << 5) + ((y & 7) << 8) + ((y & 56) << 2)
        for col, byte in enumerate(screen[start : start + 32]):
            attr = screen[6144 + (y // 8) * 32 + col]
            assert not attr & 128
            for bit in range(7, -1, -1):
                colour = (attr & 7) if byte & (1 << bit) else (attr >> 3) & 7
                result.append(colour + (8 if colour and attr & 64 else 0))
    return result


def open_menu_pixels(reference):
    """The mockup's rail with VIEW and INFO, and the selected STATUS tab's top and bottom lines in
    its cyan ink, the bar's paper (user decision 2026-12-07)."""
    from v40_assets import offset, relabel_menu
    screen = relabel_menu(bytearray(reference))
    for scan in (0, 7):
        screen[offset(23, scan, 1) : offset(23, scan, 6)] = b"\xff" * 5
    return pixels(screen)[184 * 256:]


def design_with_subtitle(reference, font):
    """Draw the approved caption independently of the build's bitmap overlay."""
    design = pixels(reference)
    from cold import version
    label = version()
    assert label.endswith("dev")
    lowercase = {"d": (1, 3, 5, 7), "e": (0, 3, 6, 3), "v": (0, 5, 5, 2)}
    for index, ch in enumerate(label):
        at = 2 * (ord(ch) - 32)
        rows = lowercase.get(ch)
        if rows is None:
            word = int.from_bytes(font[at:at + 2], "big")
            rows = [(word >> shift) & 15 for shift in (12, 8, 4, 0)]
        x = 120 - 4 * (len(label) - index)
        for y, row in enumerate(rows, 18):
            for bit in range(4):
                if row & (8 >> bit):
                    pos = y * 256 + x + bit
                    assert design[pos] == 0, "version overlaps the logo"
                    design[pos] = 15
    x = 6
    for ch in "IS ANYONE THERE?":
        if ch == " ":
            x += 2
            continue
        at = 2 * (ord(ch) - 32)
        glyph = int.from_bytes(font[at : at + 2], "big")
        for bit in range(16):
            if glyph & (0x8000 >> bit):
                pos = (18 + bit // 4) * 256 + x + bit % 4
                assert design[pos] == 0, "subtitle overlaps the logo"
                design[pos] = 15
        x += 4
    return design


def mono_marker(favourite, state):
    """Distinct 5x5 presence marks (solid, A1, B2, hollow) with an optional 2x2 favourite dot."""
    shapes = (
        (0x70, 0xF8, 0xF8, 0xF8, 0x70),
        (0x70, 0xE8, 0xE8, 0xE8, 0x70),
        (0x70, 0xF8, 0x88, 0xF8, 0x70),
        (0x70, 0x88, 0x88, 0x88, 0x70),
    )
    scans = [0, *shapes[state], 0, 0]
    if favourite:
        scans[0] |= 0x06
        scans[1] |= 0x06
    return bytes(scans)


REQUEST_MARKER = bytes((0, 0x60, 0x60, 0x60, 0, 0x60, 0, 0))
BLOCKED_MARKER = bytes((0, 136, 80, 32, 80, 136, 0, 0))
UNREAD_MARKER = bytes((0, 0xF8, 0xD8, 0xA8, 0x88, 0xF8, 0, 0))


def check_marker_geometry():
    """Small badges remain distinct without colour, leaving >=2 blank px before contact names."""
    presence = [mono_marker(favourite, state) for favourite in (0, 1) for state in range(4)]
    markers = [*presence, REQUEST_MARKER, BLOCKED_MARKER, UNREAD_MARKER]
    assert len(set(markers)) == len(markers), "ambiguous mono marker"
    for glyph in markers:
        points = [(x, y) for y, row in enumerate(glyph) for x in range(8) if row & (128 >> x)]
        assert points and glyph[6] == glyph[7] == 0, ("bottom margin", glyph)
    for glyph in (*presence[:4], REQUEST_MARKER, BLOCKED_MARKER, UNREAD_MARKER):
        assert glyph[0] == 0 and all((row & 7) == 0 for row in glyph), ("5x5 core", glyph)
    for glyph in presence[4:]:
        assert glyph[0] == 0x06 and (glyph[1] & 7) == 6 and not glyph[2] & 7, ("favourite dot", glyph)
    assert UNREAD_MARKER[1] == UNREAD_MARKER[5] == 0xF8 and UNREAD_MARKER[2] == 0xD8 and UNREAD_MARKER[3] == 0xA8, "5x5 S2 envelope"


def row_slot(machine, row):
    """The slot the renderer drew on lobby row `row` (its LobbyRow cache: name[12], state, attr, slot, names, bits, look)."""
    from test_ui import TABLE

    return machine.memory[TABLE["_lobby_cache"] + 18 * row + 14]


def expected_lobby(machine, canvas):
    """Draw only the new roster/counter zones from their documented glyphs and facts."""
    from test_ui import TABLE, CONTACTS, contact, facts, lobby_rows, screen_address
    result = canvas.copy()
    rows = lobby_rows(machine)
    top = machine.memory[TABLE["_lobby_top"]]
    selected = machine.memory[TABLE["_selected"]]
    blink = machine.memory[TABLE["_blink_on"]]
    labels = ("CONNECTED", "FAVORITES", "LOBBY", "BLOCKED", "REQUESTS")
    def fill(row, x, width, colour):
        for dy in range(8):
            at = (row * 8 + dy) * 256 + x
            result[at:at + width] = bytes([colour]) * width
    def ikkle(text, x, y, colour):
        for n, char in enumerate(text):
            at = TABLE["_ikkle_packed"] + (ord(char) - 32) * 2
            bits = int.from_bytes(machine.memory[at:at + 2], "big")
            for bit in range(16):
                if bits & (0x8000 >> bit): result[(y + bit // 4) * 256 + x + n * 4 + bit % 4] = colour
    def heading(row, slot):
        ikkle(labels[slot - CONTACTS], 192, row * 8 + 2, 13)
        start = 192 + 4 * (len(labels[slot - CONTACTS]) + 1)
        base = (row * 8 + 3) * 256
        result[base + start:base + 248] = bytes([13]) * (248 - start)
    # A heading just above the window sits in the panel's spare row 4 (user decision 2026-12-06).
    lead = top and CONTACTS <= rows[top - 1] < CONTACTS + 5
    fill(4, 192, 56, 0)
    if lead:
        heading(4, rows[top - 1])
    for index in range(12):
        slot = rows[top + index] if top + index < len(rows) else 255
        row = 5 + index
        paper = 9 if slot < CONTACTS and slot == selected else 0
        fill(row, 192, 56, paper)
        if CONTACTS <= slot < CONTACTS + 5:
            heading(row, slot)
        elif slot < CONTACTS:
            name = bytes(contact(machine, slot, 2, 13)).split(b"\0", 1)[0].decode().upper().ljust(12)
            for n, char in enumerate(name):
                at = TABLE["_font64_packed"] + (ord(char) - 32) * 3
                packed = bytes(machine.memory[at:at + 3])
                glyph = [0, *(v for b in packed for v in (b >> 4, b & 15)), 0]
                for dy, bits in enumerate(glyph):
                    for dx in range(4):
                        result[(row * 8 + dy) * 256 + 200 + n * 4 + dx] = 15 if bits & (8 >> dx) else paper
            f = facts(machine, slot); level = f >> 5 & 3
            state = (f >> 2 & 3) if f & 2 else 3
            ink = (12, 14, 10, 15)[state]
            glyph = mono_marker(f & 16, state)
            unread = bool(contact(machine, slot, 18)[0])
            if level == 3: glyph, ink = BLOCKED_MARKER, 15
            elif level == 1: glyph, ink = (REQUEST_MARKER, 10) if blink else (bytes(8), paper)
            elif unread: glyph = UNREAD_MARKER if blink else bytes(8)
            for dy, bits in enumerate(glyph):
                for dx in range(8): result[(row * 8 + dy) * 256 + 192 + dx] = ink if bits & (128 >> dx) else paper
    # The counter keeps the original band: online contacts in the window over all online ones.
    for dy in range(8):
        at = (144 + dy) * 256 + 192; result[at:at + 56] = bytes([9]) * 56
    count = sum(s < CONTACTS and bool(facts(machine, s) & 2) for s in rows[top:top + 12])
    total = sum(bool(facts(machine, s) & 2) for s in range(CONTACTS))
    ikkle(f"({count:02d}/{total:02d})", 206 if total < 100 else 204, 146, 14)
    for active, x, widths in ((top > lead, 195, (1, 3, 5)), (top + 12 < len(rows), 244, (5, 3, 1))):
        if active:
            for dy, width in enumerate(widths):
                for dx in range(-(width // 2), width // 2 + 1): result[(146 + dy) * 256 + x + dx] = 14
    return result


def check_palette(reference, screen, theme, machine, top):
    """Check the recoloured v40 and the single monochrome presence cell per contact."""
    from test_ui import TABLE, contact, screen_address, trust

    # ULA colour indices in black, blue, red, magenta, green, cyan, yellow, white order.
    colours = {
        2: (0, 4, 12, 12, 12, 4, 12, 4),
        3: (1, 7, 2, 3, 4, 5, 6, 7),
        4: (7, 0, 0, 0, 0, 0, 0, 0),
    }[theme]
    canvas, selection = colours[0], colours[5]
    bitmap = bytearray(reference[:6144])
    if theme in (2, 4):
        blink = machine.memory[TABLE["_blink_on"]]
        selected = machine.memory[TABLE["_selected"]]
        assert top == machine.memory[TABLE["_lobby_top"]]
        for index in range(12):
            slot, row = row_slot(machine, index), 5 + index
            if slot >= 128:
                continue
            online, state, favourite, unread = contact(machine, slot, 15, 4)
            level = trust(machine, slot)
            glyph = mono_marker(favourite, state if online else 3)
            if level == 1:
                glyph = REQUEST_MARKER if blink else bytes(8)
            elif level == 3:
                glyph = BLOCKED_MARKER
            elif unread:
                glyph = UNREAD_MARKER if blink else bytes(8)
            normal, inverse = (0x04, 0x20) if theme == 2 else (0x38, 0x07)
            attr = screen[6144 + row * 32 + 24]
            assert attr == (inverse if slot == selected else normal), (theme, slot, attr)
            for dy, bits in enumerate(glyph):
                bitmap[screen_address(192, row * 8 + dy) - 0x4000] = bits
        # The focus box keeps the bar's top and bottom lines (user decision 2026-12-06).
        if machine.memory[TABLE["_ui_menu_visible"]]:
            first = 1 + 5 * machine.memory[TABLE["_ui_menu_focus"]]
            for y in (184, 191):
                at = screen_address(0, y) - 0x4000
                bitmap[at + first:at + first + 5] = bytes([255]) * 5
    assert screen[:6144] == bitmap, ("theme bitmap", theme)
    lines = set()
    if theme in (2, 4) and machine.memory[TABLE["_ui_menu_visible"]]:
        first = 1 + 5 * machine.memory[TABLE["_ui_menu_focus"]]
        lines = {(x, y) for y in (184, 191) for x in range(first * 8, first * 8 + 40)}
    actual = pixels(screen)
    for i, colour in enumerate(pixels(reference)):
        y, x = divmod(i, 256)
        colour &= 7
        expected = colours[colour]
        if y // 8 in (3, 18):
            if colour == (1 if x < 184 else 6):
                expected = canvas  # Lettering on its panel's filled band.
        elif (x, y) in lines:
            attr = screen[6144 + 23 * 32 + x // 8]
            expected = (attr & 7) + (8 if attr & 7 and attr & 64 else 0)  # focus ink: the bar's paper
            bar = screen[6144 + 23 * 32 + (6 if x < 48 else 1)]
            assert expected == (bar >> 3 & 7) + (8 if bar >> 3 & 7 and bar & 64 else 0), ("focus line colour", theme)
        elif y >= 184 and colour == 1:
            expected = canvas  # Dark lettering or the background of the active option.
        elif 40 <= y < 136 and 192 <= x < 248:
            if theme in (2, 4) and x < 200:
                continue  # All bitmap bytes and the ULA attribute were checked above.
            attr = reference[6144 + y // 8 * 32 + x // 8]
            if (attr >> 3) & 7 == 1:  # Selected contact.
                if colour == 1:
                    expected = selection
                elif x >= 200 or colours[colour] % 8 == selection:
                    expected = canvas
                else:
                    expected = colours[colour] % 8
        assert actual[i] == expected, ("theme pixel", theme, x, y, actual[i], expected)


def check_roster():
    """The keyboard skips headings while the viewport, counts and drafts follow names."""
    from test_ui import (TABLE, call, contact, cstring, key, peer, ready, receive,
                         settle_lobby, stubbed_client, lobby_rows, link)
    m = stubbed_client(); call(m, "_app_init"); ready(m)
    top = 0
    def window(selected):
        nonlocal top
        settle_lobby(m)
        visual = lobby_rows(m)
        if visual:
            rank = visual.index(selected)
            top = min(top, max(0, len(visual) - 12))
            if rank < top: top = rank
            elif rank >= top + 12: top = rank - 11
            if top < len(visual) and visual[top] >= 128: top += 1  # its heading moves to row 4
        else: top = 0
        assert m.memory[TABLE["_selected"]] == selected
        assert selected < 128 or selected == 255, "header selected"
        assert m.memory[TABLE["_lobby_top"]] == top, ("viewport", selected, top)
        actual = pixels(bytes(m.memory[0x4000:0x5B00]))
        assert actual == expected_lobby(m, actual), ("roster/counter pixels", selected)
    window(255)
    favourites = (0, 5, 15)
    for i in range(16): peer(m, i, f"PEER{i:02d}", favorite=int(i in favourites))
    order = [0, 5, 15] + [i for i in range(16) if i not in favourites]
    window(0); key(m, 13); key(m, "a")
    for selected in order[1:]:
        key(m, 10); window(selected)
        assert m.memory[TABLE["_view"]] == 0
    key(m, 10); window(order[-1])
    for selected in reversed(order[:-1]): key(m, 11); window(selected)
    key(m, 11); window(0)
    receive(m, 14, 1, "Message from the last contact")
    key(m, 6); window(14)
    assert m.memory[TABLE["_view"]] == 14
    key(m, "z"); call(m, "_app_key", 11); key(m, "!"); window(14)  # up in the editor scrolls; the cursor stays
    assert cstring(contact(m, 0, 19, 121)) == b"a" and cstring(contact(m, 14, 19, 121)) == b"z!"
    call(m, "_app_menu_view_favs"); window(0)
    assert m.memory[TABLE["_view"]] == 255
    call(m, "_app_menu_view_all"); window(0)
    before = bytes(m.memory[0x4000:0x5B00]); call(m, "_ui_render", 16)
    assert bytes(m.memory[0x4000:0x5B00]) == before, "full redraw lost roster position"
    call(m, "_app_menu_forget"); window(5)
    # All four nonempty headings are visible at once, with real linked/blocked states.
    m = stubbed_client(); call(m, "_app_init"); ready(m); top = 0
    for slot in range(4): peer(m, slot, ("LINKED", "FAVOURITE", "LOBBY", "BLOCKED")[slot], favorite=int(slot == 1))
    link(m, 0)
    call(m, "_contacts_block", stack_args=bytes((3, 1))); call(m, "_ui_render", 1)
    assert lobby_rows(m) == [128, 0, 129, 1, 130, 2, 131, 3]
    for selected in range(4):
        if selected: key(m, 10)
        window(selected)
        key(m, 13)
        assert m.memory[TABLE["_view"]] == (selected if selected < 2 else 1), "ENTER activated a heading or blocked contact"
    for selected in (2, 1, 0): key(m, 11); window(selected)
    # A request moves its row above CONNECTED, under REQUESTS; the cursor skips both headings.
    call(m, "_app_request", 2); settle_lobby(m)
    assert lobby_rows(m) == [132, 2, 128, 0, 129, 1, 131, 3]
    window(0); key(m, 11); window(2)
    key(m, 11); window(2)
    key(m, 10); window(0)
    key(m, 11); key(m, "n"); window(2)
    assert lobby_rows(m) == [128, 0, 129, 1, 130, 2, 131, 3], "an ended request returns to its group"
    # Under FAVS a non-favourite requester stays listed so that Y/N can reach its row.
    call(m, "_app_menu_view_favs"); call(m, "_app_request", 2); settle_lobby(m)
    assert lobby_rows(m) == [132, 2, 129, 1]
    key(m, 11); window(2)
    call(m, "_app_menu_view_all")
    # The cartridge order_build matches that contract on random facts under both filters,
    # including requesters that are also linked or favourite, and unknown slots with trust bits.
    import random
    from test_ui import CONTACTS
    rng, m = random.Random(5), stubbed_client()
    values = (0, 32, 48, 1, 3, 17, 19, 33, 35, 49, 51, 65, 67, 81, 83, 97, 99, 113, 115,
              129, 131, 145, 147, 161, 163, 177, 179, 193, 195)
    for trial in range(40):
        facts = bytes(rng.choice(values) for _ in range(CONTACTS))
        for favourites in (0, 1):
            m.memory[TABLE["_favorites_only"]] = favourites
            m.set_memory_block(TABLE["_facts"], facts)
            call(m, "_order_build")
            n = m.memory[TABLE["_order_count"]]
            assert list(m.memory[TABLE["_order"]:TABLE["_order"] + n]) == lobby_rows(m), ("order_build", trial, favourites)


def check_mono_presence():
    from test_ui import (
        TABLE,
        call,
        key,
        peer,
        peer_state,
        ready,
        receive,
        screen_address,
        stubbed_client,
    )

    m = stubbed_client()
    call(m, "_app_init")
    ready(m)
    peer(m, 0, "Normal")
    peer(m, 1, "Favourite", favorite=1)

    def check_icon(slot, state, attr, unread=None):
        # The favourite leads while online (T-53): find the row that shows this slot.
        row = 5 + [row_slot(m, i) for i in range(12)].index(slot)
        glyph = bytes(m.memory[screen_address(192, row * 8 + y)] for y in range(8))
        expected_glyph = mono_marker(slot == 1, state) if unread is None else (UNREAD_MARKER if unread else bytes(8))
        assert glyph == expected_glyph, (theme, slot, state, glyph)
        assert m.memory[0x5800 + row * 32 + 24] == attr, (theme, slot, state, attr)
        assert m.memory[0x5800 + row * 32 + 24] & 56 == m.memory[0x5800 + row * 32 + 25] & 56, ("marker/name paper", theme, slot, unread)

    for theme, normal, inverse in ((2, 0x04, 0x20), (4, 0x38, 0x07)):
        call(m, "_ui_key", ord(str(theme)))
        # Each theme starts from the same lobby: both online, the cursor on slot 0.
        for slot in range(2):
            peer_state(m, slot, 0)
        m.memory[TABLE["_selected"]] = 0
        call(m, "_ui_render", 16)
        seen = set()
        for step in (11, 10):  # favourites keep their group even when offline
            key(m, step)
            selected = m.memory[TABLE["_selected"]]
            seen.add(selected)
            for state in range(4):
                for slot in range(2):
                    peer_state(m, slot, state if state < 3 else 0, int(state < 3))
                for slot in range(2):
                    check_icon(slot, state, inverse if slot == selected else normal)
        assert seen == {0, 1}, seen

    for slot in range(2):
        peer_state(m, slot, 1)
        receive(m, slot, 1, "Hi!")
    for theme, normal, inverse in ((2, 0x04, 0x20), (4, 0x38, 0x07)):
        call(m, "_ui_key", ord(str(theme)))
        for _ in range(2):  # both phases, starting from whichever the earlier frames left
            blinking = bool(m.memory[TABLE["_blink_on"]])
            selected = m.memory[TABLE["_selected"]]
            for slot in (0, 1):
                check_icon(slot, 1, inverse if slot == selected else normal, blinking)
            for _ in range(25):
                call(m, "_ui_tick")


def check_colour_unread():
    """Unread shape blinks while selected and unselected rows retain their paper."""
    from test_ui import TABLE, call, key, peer, peer_state, ready, receive, screen_address, snapshot, stubbed_client

    m = stubbed_client()
    call(m, "_app_init"); ready(m)
    peer(m, 0, "Felissa"); peer(m, 1, "Ada", favorite=1)
    for slot in range(2):
        receive(m, slot, 1, "Hi!")
    for theme, resting, selected_attrs in (
        (1, (0x44, 0x46, 0x42, 0x47), (0x4C, 0x4E, 0x4A, 0x4F)),
        (3, (0x0C, 0x0E, 0x0A, 0x0F), (0x2C, 0x2E, 0x2A, 0x2F)),
    ):
        call(m, "_ui_key", ord(str(theme)))
        for selected in (0, 1):
            key(m, 10 if selected else 11)
            cursor = m.memory[TABLE["_selected"]]  # T-53 order: the favourite may lead
            for state in range(4):
                for slot in range(2):
                    peer_state(m, slot, state if state < 3 else 0, int(state < 3))
                phases = []
                for _ in range(2):  # whichever phase the state change left, then the other
                    blinking = bool(m.memory[TABLE["_blink_on"]])
                    shown = [row_slot(m, r) for r in range(12)]
                    for slot in range(2):
                        row = 5 + shown.index(slot)
                        glyph = bytes(m.memory[screen_address(192, row * 8 + y)] for y in range(8))
                        assert glyph == (UNREAD_MARKER if blinking else bytes(8)), (theme, selected, state, blinking, slot)
                        row_attr = (0x4F if theme == 1 else 0x29) if slot == cursor else (0x47 if theme == 1 else 0x0F)
                        attr = (selected_attrs if slot == cursor else resting)[state] if blinking else row_attr
                        actual_attr = m.memory[0x5800 + row * 32 + 24]
                        assert actual_attr == attr, (theme, selected, state, blinking, slot, attr)
                        assert actual_attr & 56 == m.memory[0x5800 + row * 32 + 25] & 56, ("marker/name paper", theme, slot, blinking)
                    screen = bytes(m.memory[0x4000:0x5B00])
                    phases.append(screen)
                    if theme == 1 and state == 1:
                        snapshot(m, f"ui-ada-{'selected' if cursor == 1 else 'unselected'}-{'unread' if blinking else 'resting'}")
                    call(m, "_ui_render", 16)
                    assert bytes(m.memory[0x4000:0x5B00]) == screen, "unread redraw"
                    for _ in range(25):
                        call(m, "_ui_tick")
                assert phases[0] != phases[1], (theme, selected, state, "invisible unread")


def check_icon_cells():
    """The packed callee writes exactly one ULA cell, including when erasing it."""
    from struct import pack
    from test_ui import call, screen_address, stubbed_client

    machine = stubbed_client()
    shape = bytes.fromhex("80 11 00 ff 66 19")
    machine.set_memory_block(0x3000, shape)
    background = bytes((i * 13 + 7) & 255 for i in range(6912))
    for row in range(24):
        for col in range(32):
            for pointer in (0, 0x3000):
                attr = (row + col * 11) & 255
                expected = bytearray(background)
                lines = b"\0" + (shape if pointer else bytes(6)) + b"\0"
                for y, bits in enumerate(lines):
                    expected[screen_address(col * 8, row * 8 + y) - 0x4000] = bits
                expected[6144 + 32 * row + col] = attr
                machine.set_memory_block(0x4000, background)
                call(
                    machine,
                    "_icon",
                    iff=int(bool(pointer)),
                    stack_args=pack("<BBHB", row, col, pointer, attr),
                )
                assert machine.memory[0x4000:0x5B00] == expected, (row, col, pointer)


def check_v40():
    from test_ui import (
        ROOT,
        TABLE,
        call,
        clock,
        key,
        link,
        peer,
        peer_state,
        ready,
        receipt,
        receive,
        sha256,
        snapshot,
        settle_lobby,
        stubbed_client,
    )

    check_marker_geometry()
    reference = ROOT / "assets/ui-v40.screen"
    assert sha256(reference) == REFERENCE_SHA256, (
        "the approved mockup must stay immutable"
    )
    from test_ui import title_reference
    m = stubbed_client()
    at = TABLE["_ikkle_packed"]
    design = design_with_subtitle(reference.read_bytes(), m.memory[at : at + 128])
    expected = design.copy()
    for (x, y), ink in title_reference("Ignacio", "Felissa").items():
        expected[y * 256 + x] = 9 if ink else 13
    # CONTACTS starts at column 48.
    for y in range(25, 31):
        r_row = y * 256 + 192
        expected[r_row : r_row + 56] = expected[r_row + 11 : r_row + 56] + bytes([9]) * 11
    expected[184 * 256 :] = bytes(8 * 256)  # The bottom row is revealed by EDIT.
    call(m, "_app_init")
    ready(m)
    for slot, (name, presence, favourite) in enumerate(
        [
            ("Felissa", 0, 0),
            ("Ada", 1, 1),
            ("Bruno", 2, 0),
            ("Iris", 0, 0),
            ("Nico", 0, 0),
            ("Vega", 2, 1),
            ("Leo", 0, 0),
            ("Mara", 1, 0),
            ("Pixel", 0, 0),
            ("Nora", 0, 1),
            ("Teo", 0, 0),
            ("Luna", 1, 0),
            ("Sol", 0, 0),
            ("Alex", 1, 0),
            ("Noa", 2, 0),
            ("Max", 0, 1),
        ]
    ):
        m.set_memory_block(
            TABLE["_saved_is_blocked"], bytes((0x2E, int(name == "Pixel"), 0xC9))
        )
        peer(m, slot, name, presence, favourite)
    peer_state(m, 4, 0, 0)
    peer_state(m, 10, 0, 0)
    # T-53 lists online favourites, other online rows, then offline ones. With the four
    # contacts below v40's twelve rows offline, the visible rows are v40's in that order.
    for slot in (12, 13, 14, 15):
        peer_state(m, slot, 0, 0)
    call(m, "_app_request", 3)
    link(m, 0)
    clock(m, 14, 23, 9)
    messages = (
        (False, "Hi there!"),
        (True, "Hi! Loud and clear."),
        (False, "Got your tape ready?"),
        (
            True,
            "I found it in the blue box with the handwritten label. Side A has the game we used to play after school.",
        ),
        (
            False,
            "I remember the bird on the stairs. We spent all afternoon in the first room and never found out what the key was for.",
        ),
        (True, "Mine's rewound. Is yours?"),
    )
    seq = 0
    for incoming, message in messages:
        if incoming:
            seq += 1
            receive(m, 0, seq, message)
        else:
            for ch in message:
                key(m, ch)
            key(m, 13)
            at = TABLE["_pending_id"]
            receipt(m, 0, int.from_bytes(m.memory[at : at + 2], "little"))
    draft = "Brilliant! I've got the same tape here. Shall we load it together?"
    for ch in draft:
        key(m, ch)
    receive(m, 1, 1, "Hi!")
    for _ in range(8):
        call(m, "_ui_tick")

    def blink_phase(wanted):
        # Deferred names change how many frames the scene takes; compare a known phase.
        for _ in range(25):
            if m.memory[TABLE["_blink_on"]] == wanted:
                break
            call(m, "_ui_tick")
        assert m.memory[TABLE["_blink_on"]] == wanted, ("blink phase timeout", wanted)

    def apply_caret(screen_pixels, on):
        patched = screen_pixels.copy()
        for y in range(169, 175):
            for x in (44, 45, 46):
                patched[y * 256 + x] = 15 if on else 0
        return patched

    # Check both caret blink phases explicitly (0.5 s period).
    while m.memory[TABLE["_caret_ticks"]] != 0:
        call(m, "_ui_tick")
    for want in (True, False):
        assert (m.memory[TABLE["_caret_ticks"]] < 25) == want
        for y in range(169, 175):
            assert [pixels(bytes(m.memory[0x4000:0x5B00]))[y * 256 + x] for x in (44, 45, 46)] == [15 if want else 0] * 3
        for _ in range(25):
            call(m, "_ui_tick")

    blink_phase(1)

    from test_ui import lobby_rows
    settle_lobby(m)
    visual = lobby_rows(m)
    top = m.memory[TABLE["_lobby_top"]]
    assert top == 1 and visual[0] >= 128, "the first heading moves to row 4"
    for row in range(12):
        assert row_slot(m, row) == visual[top + row], ("display order", row)
    # The client moved the design's original chat-side count into the roster footer.
    for y in range(144, 152):
        expected[y * 256 + 160:y * 256 + 176] = bytes([13]) * 16
    # Footer notices end in column 42, over the hidden history arrows (user decision 2026-12-07).
    shift = (40 - len("NEW MESSAGE FROM ADA")) * 4
    for y in range(144, 152):
        at = y * 256 + 12
        expected[at:at + 160] = bytes([13]) * shift + expected[at:at + 160 - shift]
    expected_cur = expected_lobby(m, apply_caret(expected, m.memory[TABLE["_caret_ticks"]] < 25))
    raw = bytes(m.memory[0x4000:0x5B00])
    actual = pixels(raw)
    snapshot(m, "ui-v40-live")
    mismatch = [
        (i % 256, i // 256, a, b)
        for i, (a, b) in enumerate(zip(actual, expected_cur))
        if a != b
    ]
    if mismatch:
        from collections import Counter

        print(
            "Mismatch rows:", sorted(Counter(y // 8 for x, y, a, b in mismatch).items())
        )
        print(
            "First differences per row:",
            {
                y: next(v for v in mismatch if v[1] // 8 == y)
                for y in sorted({v[1] // 8 for v in mismatch})
            },
        )
    assert not mismatch, ("v40 displayed pixels differ", len(mismatch), mismatch[:12])
    call(m, "_ui_render", 16)
    assert pixels(bytes(m.memory[0x4000:0x5B00])) == actual, (
        "v40 redraw differs from live updates"
    )
    # Check all pixels in the resting phase too (R2 clears blinking alert/unread cells).
    blink_phase(0)
    resting = expected_lobby(m, apply_caret(expected, m.memory[TABLE["_caret_ticks"]] < 25))
    assert pixels(bytes(m.memory[0x4000:0x5B00])) == resting, "v40 resting pixels differ"
    call(m, "_ui_render", 16)
    assert pixels(bytes(m.memory[0x4000:0x5B00])) == resting, "v40 resting redraw differs"
    blink_phase(1)
    assert pixels(bytes(m.memory[0x4000:0x5B00])) == expected_lobby(m, apply_caret(expected, m.memory[TABLE["_caret_ticks"]] < 25))
    while m.memory[TABLE["_caret_ticks"]] != 0:
        call(m, "_ui_tick")
    blink_phase(1)
    # The same busy scene with the rail hidden, opened, then displaying a USER action.
    for step in ("closed", "open", "action"):
        if step == "open":
            key(m, 7)
        elif step == "action":
            key(m, "8")
            key(m, "6")
        baseline = bytes(m.memory[0x4000:0x5B00])
        reads = m.history_reads
        for theme, name in ((2, "terminal"), (3, "commander"), (4, "alto")):
            call(m, "_ui_key", ord(str(theme)))
            screen = bytes(m.memory[0x4000:0x5B00])
            check_palette(baseline, screen, theme, m, m.memory[TABLE["_lobby_top"]])
            if step == "closed":
                snapshot(m, "ui-v40-" + name)
        call(m, "_ui_key", ord("1"))
        assert bytes(m.memory[0x4000:0x5B00]) == baseline
        assert m.history_reads == reads
    key(m, 7)
    # The first off-screen contact enters at the bottom; Felissa stays open.
    call(m, "_app_request_gone", 3)
    for _ in range(12):
        key(m, 10)
    settle_lobby(m)  # a scroll draws one name a frame; the main loop runs those frames
    assert m.memory[TABLE["_selected"]] == [s for s in visual if s < 128][12] and m.memory[TABLE["_view"]] == 0
    snapshot(m, "ui-v40-contacts-scroll")
    # Reach both ends of the real chat window and check the 5x3 arrows against the design.
    for j in range(4):
        receive(m, 0, seq + j + 1, "One more line")
    key(m, 128)
    # A notice hides the arrows (user decision 2026-12-07); they return when it expires.
    queued = bytes(m.memory)
    while m.memory[TABLE["_notif_timeout"]]:
        call(m, "_ui_tick")
    active = pixels(bytes(m.memory[0x4000:0x5B00]))
    for y in range(144, 152):
        start = 256 * y + 160
        assert active[start : start + 16] == design[start : start + 16], (
            "v40 scroll arrows"
        )
    m.memory[:] = queued

    # Recolouring must preserve the whole caption, including the question mark
    # which spans the boundary between opposite bitmap polarities.
    # Let the newly queued notice paint its first frame, as the main loop does
    # before dispatching a keyboard event.
    call(m, "_ui_tick")
    scrolled = bytes(m.memory[0x4000:0x5B00])
    for theme in "2341":
        call(m, "_ui_key", ord(theme))
        screen = bytes(m.memory[0x4000:0x5B00])
        if theme != "1":
            check_palette(scrolled, screen, int(theme), m, m.memory[TABLE["_lobby_top"]])
        colours = pixels(screen)
        attr = screen[6144 + 2 * 32 + 8]
        ink, paper = attr & 7, (attr >> 3) & 7
        ink += 8 if ink and attr & 64 else 0
        paper += 8 if paper and attr & 64 else 0
        assert ink != paper
        for y in range(18, 22):
            start = y * 256 + 8
            assert colours[start : start + 60] == bytes(
                ink if colour else paper for colour in design[start : start + 60]
            ), ("subtitle palette", theme, y)
    check_roster()
    check_mono_presence()
    check_colour_unread()
    check_icon_cells()

    # Check monochrome top-right connection square shapes vs solid colour LEDs.
    from test_ui import screen_address as saddr
    sq_m = stubbed_client(); call(sq_m, "_app_init")
    solid = b"\x00\x3C\x3C\x3C\x3C\x00\x00\x00"
    hollow = b"\x00\x3C\x24\x24\x3C\x00\x00\x00"
    def led_bytes(): return bytes(sq_m.memory[saddr(240, 8 + dy)] for dy in range(8))
    for theme, offline in ((2, hollow), (4, hollow), (1, solid), (3, solid)):
        sq_m = stubbed_client(); call(sq_m, "_app_init"); call(sq_m, "_ui_key", ord(str(theme)))
        assert led_bytes() == offline, (theme, "offline square")
        # A connection step is not a state: the square stays as offline (user decision 2026-12-08).
        for p in (1, 2, 3, 4):
            call(sq_m, "_app_lobby_phase", p)
            assert led_bytes() == offline, (theme, "square during connection step", p)
        ready(sq_m)
        assert led_bytes() == solid, (theme, "online square")

    return [
        "v40: all 49,152 colours and full redraws match in both blink phases; group headings and the centred counter count visible people",
        "IS ANYONE THERE? matches the approved Ikkle4 caption and remains legible in all four themes",
        "all 49,152 pixels in each alternate palette match v40 geometry with the menu hidden, open or rolled",
        "sixteen contacts accessible; roster arrows, selection, drafts, filtering and removal match the visible window",
        "all themes: sparse marks distinguish presence, favourite, unread, request and block; three blank columns separate marks from names",
        "Terminal and Alto: normal and favourite icons distinguish all four states with either selection polarity",
        "Spectranext and Commander: unread favourites blink in all four states while marker paper always matches the name's paper",
        "icon draw and erase preserve the rest of SCREEN$ and the callee ABI in all 768 cells",
    ]


if __name__ == "__main__":
    print(*check_v40(), sep="\n")
