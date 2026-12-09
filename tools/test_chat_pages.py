"""Exercise the linked Z80 history: packed rows in each chat's SRAM page, with no XFS call. Also
the pages themselves: too few refuse to start, and loading again without a power cycle frees
those the earlier load left."""

import struct

import cart_sram
import test_ui as ui
from test_saved_io import CartridgeFiles

BUFFER = 0x5D10  # Free Spectrum RAM below the linked CODE; outside both cartridge windows.
ROW = ui.cold._slot("LOW_RAM_ROW")  # where history_read leaves a row: below the origin, no map symbol
RECORD = 32  # HISTORY_ROW_BYTES
ALL = ui.PAGES + ui.CHATS
KEYS = ui.CHATS * ui.ROWS
OWNER = ui.cold._slot("MEMORY_OWNER")
# A firmware whose table sits elsewhere, as no known image does: 25 slots as in 0.8, table at $3FD0.
MISMATCH = cart_sram.RESERVEPAGE_CODE[:1] + bytes((25,)) + bytes.fromhex("21d03f") + cart_sram.RESERVEPAGE_CODE[5:]


class UnknownSram(cart_sram.CartMachine):
    """Fresh pages contain garbage; nothing may depend on what a page held when it was reserved."""

    def __init__(self):
        super().__init__()
        self.reservations = 0

    def _cartridge(self):
        reserving = self.pc == cart_sram.RESERVEPAGE
        super()._cartridge()
        if reserving:
            self.reservations += 1
            if not self.f & 1:
                self.sram[self.a] = b"\xa5" * cart_sram.PAGE


def start(machine):
    """One load: the loader's four pages, then memory_boot reserves the other fourteen."""
    ui.load_client(machine)
    machine.set_breakpoint(0x1003)
    ui.stage_client(machine)
    files = CartridgeFiles(machine)
    ui.call(machine, "_memory_boot", iff=1)
    return files


def client(pages):
    """A cartridge with that many free pages, the loader's four included."""
    machine = UnknownSram()
    machine.leave(pages)
    return machine, start(machine)


def page_list(machine):
    return bytes(machine.memory[ui.TABLE["_memory_pages"]:ui.TABLE["_memory_pages"] + ALL])


def put(machine, key, text, ok=True):
    encoded = text.encode("latin1")
    machine.set_memory_block(BUFFER, encoded + b"\0")
    ui.call(machine, "_history_write", iff=1, stack_args=struct.pack("<HH", key, BUFFER))
    assert bool(machine.l) == ok, ("write", key, text, machine.l)
    assert bytes(machine.memory[BUFFER:BUFFER + len(encoded) + 1]) == encoded + b"\0", "the write changed its row"


def get(machine, key):
    ui.call(machine, "_history_read", key, iff=1)
    if not machine.hl:
        return None
    assert machine.hl == ROW
    row = bytes(machine.memory[ROW:ROW + ui.LINE])
    assert b"\0" in row, ("unterminated row", key)
    return row.split(b"\0", 1)[0].decode("ascii")


def fold(text):
    return text[:2] + "".join(chr(ord(c) - 32) if ord(c) >= 96 else c for c in text[2:])


def rows():
    machine, files = client(ALL)
    assert machine.l == 1 and len(machine.sram) == machine.reservations == ALL
    pages = page_list(machine)
    assert len(set(pages)) == ALL and all(pages)
    shared = tuple(ui.page(machine, i) for i in range(ui.PAGES))
    # A page holds what it held when reserved until its rows are written: such a record is no row.
    assert get(machine, 0) is None and get(machine, KEYS - 1) is None
    expected = {}
    for chat in range(ui.CHATS):
        for row in (0, 1, ui.ROWS // 2 - 1, ui.ROWS - 1):
            key = chat * ui.ROWS + row
            expected[key] = f"> Chat {chat:02d} row {row:03d} `{{|}}~"
            before = ui.page(machine, ui.PAGES + chat)
            put(machine, key, expected[key])
            after = ui.page(machine, ui.PAGES + chat)
            at = row * RECORD
            assert after[:at] == before[:at] and after[at + RECORD:] == before[at + RECORD:], "write outside the record"
            assert after[at] == ord(">") and after[at + 1] == len(expected[key]) - 2
    for key in reversed(expected):
        assert get(machine, key) == fold(expected[key])
    assert get(machine, 2) is None
    # Background delivery updates and a recycled chat overwrite their physical rows.
    for marker in ("? pending", "+ acknowledged", "! failed", "> recycled chat"):
        put(machine, ui.ROWS, marker)
        assert get(machine, 0) == fold(expected[0])
        assert get(machine, ui.ROWS) == fold(marker)
        assert get(machine, KEYS - 1) == fold(expected[KEYS - 1])
    # The longest row and the shortest; the kind keeps its case.
    longest = "o " + "z" * 40
    put(machine, ui.ROWS - 1, longest)
    assert get(machine, ui.ROWS - 1) == "o " + "Z" * 40
    put(machine, ui.ROWS - 2, "i ")
    assert get(machine, ui.ROWS - 2) == "i "
    # Rows Persistencia refuses never reach a page.
    held = dict(machine.sram)
    for key, text in ((ui.ROWS - 1, "o " + "z" * 41), (5, ""), (5, ">"), (5, ">x"), (5, "> invalid\nrow"),
                      (5, "> \x7f"), (5, "> \xe9"), (KEYS, "> late"), (65535, "> late")):
        put(machine, key, text, ok=False)
    assert get(machine, KEYS) is None and get(machine, 65535) is None
    assert {page: bytes(data) for page, data in machine.sram.items()} == {page: bytes(data) for page, data in held.items()}
    assert get(machine, ui.ROWS - 1) == "o " + "Z" * 40
    # A reconnect keeps the pages and their rows.
    ui.call(machine, "_memory_init", iff=1)
    assert machine.l == 1 and machine.reservations == ALL and get(machine, 0) == fold(expected[0])
    assert tuple(ui.page(machine, i) for i in range(ui.PAGES)) == shared
    assert not machine.paged_in and machine.page_b is None and not machine.page_stack
    assert not files.calls, ("history touched XFS", files.calls)
    for name in ("_history_init", "_history_expect_older", "_spxf_seek", "_spxf_write"):
        assert name not in ui.TABLE, (name, "is still linked")
    print(f"PASS: {ui.CHATS} chats of {ui.ROWS} packed rows in their own SRAM pages, folding, bounds, delivery/recycle and no XFS")


def short(pages):
    machine, files = client(pages)
    assert machine.l == 0 and len(machine.sram) == pages and machine.reservations == pages + 1
    put(machine, KEYS - 1, "> no page", ok=False)
    assert get(machine, KEYS - 1) is None
    before = page_list(machine)
    others = machine.owners.count(cart_sram.OTHER)
    # Loading again frees this load's pages but not the other program's, so it still refuses.
    ui.run_neon(machine, ui.neon_cfg(0x20))
    assert sorted(machine.frees) == sorted(before[:pages]) and machine.owners.count(cart_sram.OTHER) == others
    files = start(machine)
    before = page_list(machine)
    assert machine.l == 0 and sorted(before[:pages]) == sorted(machine.frees) and not any(before[pages:])
    machine.release()  # the other program frees its pages; a retry takes only the missing ones
    for page in range(cart_sram.FIRST_PAGE, cart_sram.FIRST_PAGE + ALL - pages):
        assert page not in machine.sram
    ui.call(machine, "_memory_boot", iff=1)
    now = page_list(machine)
    assert machine.l == 1 and len(machine.sram) == ALL and now[:pages] == before[:pages] and len(set(now)) == ALL
    put(machine, KEYS - 1, "> a page now")
    assert get(machine, KEYS - 1) == "> A PAGE NOW" and not files.calls
    print(f"PASS: {pages} of {ALL} SRAM pages refuse to start, also when loaded again, and keep what they hold for the retry")


def reload(firmware=cart_sram.RESERVEPAGE_CODE):
    """A second load without a power cycle. The table still tags the first load's 18 pages, and each
    page still holds what that load wrote. Only the TAP's first block frees them."""
    machine = cart_sram.CartMachine()  # a page keeps its bytes, as SRAM does until the power goes
    machine.reserve_code = firmware
    machine.owners[-1] = cart_sram.OTHER  # another program's page outlives both loads
    start(machine)
    first = page_list(machine)
    tagged = bytes(cart_sram.FIRMWARE_TAGS) + bytes((OWNER,)) * ALL + b"\0" + bytes((cart_sram.OTHER,))
    assert machine.l == 1 and bytes(machine.owners) == tagged
    for chat in range(ui.CHATS):
        put(machine, chat * ui.ROWS, f"> first load, chat {chat}")
    blocked = bytes(7) + b"\x0b"
    stale = b"OZB2" + blocked + bytes(31 * 8)
    ui.sram_write(machine, ui.LISTS, ui.LIST, stale + bytes((0x0b ^ ord("O") ^ ord("Z") ^ ord("B") ^ ord("2"),)))
    for region in range(1, ui.PAGES):  # as an older version would leave its catalogue, assets and overlays
        machine.sram[first[region]] = b"\x5a" * cart_sram.PAGE
    kept = {page: machine.page(page) for page in first}
    ui.run_neon(machine, ui.neon_cfg(0x20))
    assert {page: machine.page(page) for page in first} == kept, "freeing changed a page"
    if firmware != cart_sram.RESERVEPAGE_CODE:
        # Another firmware's table may be elsewhere: nothing is freed and the load reports it.
        assert not machine.frees and bytes(machine.owners) == tagged
        start(machine)
        assert machine.l == 0 and bytes(machine.owners).count(OWNER) == ALL + 1
        print("PASS: on a firmware whose RESERVEPAGE differs, loading again frees nothing and refuses to start")
        return
    assert sorted(machine.frees) == sorted(first)
    assert bytes(machine.owners) == bytes(cart_sram.FIRMWARE_TAGS) + bytes(ALL + 1) + bytes((cart_sram.OTHER,))
    files = start(machine)
    assert machine.l == 1 and page_list(machine) == first and bytes(machine.owners) == tagged
    # This load's assets, overlays and catalogue replace the first load's.
    assert bytes(ui.region(machine, ui.ASSETS_PAGE))[:len(ui.ASSETS)] == ui.ASSETS
    for i, name in enumerate(("match", "saved", "panels")):
        raw = (ui.BUILD / f"ovl_{name}.bin").read_bytes()
        assert bytes(ui.page(machine, ui.OVERLAY_PAGES + i))[:len(raw)] == raw
    assert bytes(ui.region(machine, ui.COLD_PAGE))[:len(ui.COLD)] == ui.COLD
    # The first load's rows and lists stay in their pages, but nothing reads them: lists count only
    # once read from XFS, and a chat only its own rows, as when a chat is recycled.
    machine.set_memory_block(BUFFER, b"000000000000000b\0")
    ui.call(machine, "_saved_is_blocked", BUFFER, iff=1)
    assert machine.l == 0, "the first load's blocked list surfaced"
    ui.call(machine, "_conversation_open", 0, iff=1)
    assert machine.l == 1 and machine.memory[ui.chat_at(machine, 0, ui.COUNT)] == machine.memory[ui.chat_at(machine, 0, ui.DRAFT_LEN)] == 0
    assert not files.calls
    print(f"PASS: loading again without a power cycle frees the first load's {ALL} pages, starts on them and shows none of their rows")


def main():
    rows()
    short(ALL - 1)
    short(ui.PAGES)
    reload()
    reload(MISMATCH)


if __name__ == "__main__":
    main()
