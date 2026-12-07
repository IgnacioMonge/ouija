"""Exercise the linked Z80 history: packed rows in each chat's SRAM page, with no XFS call."""

import struct

import cart_sram
import test_ui as ui
from test_saved_io import CartridgeFiles

BUFFER = 0x5D10  # Free Spectrum RAM below the linked CODE; outside both cartridge windows.
ROW = ui.cold._slot("LOW_RAM_ROW")  # where history_read leaves a row: below the origin, no map symbol
RECORD = 32  # HISTORY_ROW_BYTES
ALL = ui.PAGES + ui.CHATS
KEYS = ui.CHATS * ui.ROWS


class UnknownSram(cart_sram.CartMachine):
    """Fresh pages contain garbage; nothing may depend on what a page held when it was reserved."""

    def __init__(self):
        super().__init__()
        self.reservations = 0

    def _cartridge(self):
        reserving = self.pc == cart_sram.RESERVEPAGE
        page = self.next_page
        if reserving:
            self.reservations += 1
        super()._cartridge()
        if reserving and page in self.sram:
            self.sram[page] = b"\xa5" * cart_sram.PAGE


def client(pages):
    """A cartridge with that many free pages, the loader's four included."""
    machine = UnknownSram()
    ui.load_client(machine)
    machine.set_breakpoint(0x1003)
    machine.next_page = cart_sram.LAST_PAGE - pages + 1
    ui.stage_client(machine)  # the loader's four pages; memory_boot reserves the other fourteen
    files = CartridgeFiles(machine)
    ui.call(machine, "_memory_boot", iff=1)
    return machine, files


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
    pages = bytes(machine.memory[ui.TABLE["_memory_pages"]:ui.TABLE["_memory_pages"] + ALL])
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
    held = bytes(machine.memory[ui.TABLE["_memory_pages"]:ui.TABLE["_memory_pages"] + ALL])
    machine.next_page = cart_sram.FIRST_PAGE  # the cartridge frees pages; a retry takes only the missing ones
    for page in range(cart_sram.FIRST_PAGE, cart_sram.FIRST_PAGE + ALL - pages):
        assert page not in machine.sram
    ui.call(machine, "_memory_boot", iff=1)
    now = bytes(machine.memory[ui.TABLE["_memory_pages"]:ui.TABLE["_memory_pages"] + ALL])
    assert machine.l == 1 and len(machine.sram) == ALL and now[:pages] == held[:pages] and len(set(now)) == ALL
    put(machine, KEYS - 1, "> a page now")
    assert get(machine, KEYS - 1) == "> A PAGE NOW" and not files.calls
    print(f"PASS: {pages} of {ALL} SRAM pages refuse to start and keep what they hold for the retry")


def main():
    rows()
    short(ALL - 1)
    short(ui.PAGES)


if __name__ == "__main__":
    main()
