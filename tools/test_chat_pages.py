"""Exercise linked Z80 history, optional SRAM mirrors and the real SDK XFS bridge."""

import re
import struct

import cart_sram
import test_ui as ui
from test_saved_io import CartridgeFiles, HLCALL, VECTORS

BUFFER = 0x5B00  # Real Spectrum RAM below the linked CODE; outside both cartridge windows.


class HistoryFiles(CartridgeFiles):
    """The history file at the cartridge ROM boundary, including partial transfers."""

    def __init__(self, machine):
        super().__init__(machine)
        self.short = None
        self.write_budget = None

    def dispatch(self, machine):
        op = VECTORS[machine.hl if machine.pc == HLCALL else machine.ix]
        if op == "SLOT":
            return super().dispatch(machine)
        assert not machine.iff1
        self.calls.append(op)
        machine.f &= ~1
        if op == "OPEN":
            assert self.path is None and machine.de == 0x303 and machine.bc == 0
            name = bytes(machine.memory[machine.hl:machine.hl + 32]).split(b"\0", 1)[0]
            assert name == b"/OUIJAZX.HST"
            self.path, self.pos, machine.a = name, 0, 3
            self.files[name] = b""
            return
        assert self.path == b"/OUIJAZX.HST" and machine.a == 3
        data = self.files[self.path]
        if op == "SEEK":
            assert machine.bc == 0 and machine.de == 0 and machine.hl % 64 == 0
            self.pos = machine.hl
            assert self.pos < ui.CHATS * ui.ROWS * 64
        elif op == "WRITE":
            if self.write_budget == 0:
                machine.a, machine.f = 5, machine.f | 1
                return
            if self.write_budget is not None:
                self.write_budget -= 1
            count = min(machine.bc, self.short or machine.bc)
            assert 0 < count <= 64 and self.pos + count <= ui.CHATS * ui.ROWS * 64
            part = bytes(machine.memory[machine.hl:machine.hl + count])
            self.files[self.path] = data[:self.pos] + part + data[self.pos + count:]
            self.pos += count
            machine.bc = count
        elif op == "READ":
            self.read_sizes.append(machine.bc)
            part = data[self.pos:self.pos + min(machine.bc, self.short or machine.bc)]
            if not part:
                machine.a, machine.f = 0x21, machine.f | 1
                return
            machine.set_memory_block(machine.de, part)
            self.pos += len(part)
            machine.bc = len(part)
        elif op == "CLOSE":
            self.path = None
        else:
            raise AssertionError(("unexpected history operation", op))


class UnknownSram(cart_sram.CartMachine):
    """Fresh pages contain garbage; correctness must come from Memoria's initialization."""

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


def client(extra):
    machine = UnknownSram()
    ui.load_client(machine)
    machine.set_breakpoint(0x1003)
    machine.next_page = cart_sram.LAST_PAGE - (8 + extra) + 1
    ui.stage_client(machine)  # the loader's four pages; memory_boot reserves only the other four
    ui.call(machine, "_memory_boot", iff=1)
    assert machine.l == 1 and len(machine.sram) == machine.reservations == 8
    # Detection alone is stubbed. History, Memoria and all spxf functions stay linked.
    machine.set_memory_block(ui.TABLE["_spxn_detect"], bytes.fromhex("210100c9"))
    files = HistoryFiles(machine)
    ui.call(machine, "_history_init", iff=1)
    assert machine.l == 1 and files.calls == ["SLOT", "OPEN"]
    mandatory = tuple(ui.region(machine, i) for i in range(8))
    return machine, files, mandatory


def put(machine, key, text, ok=True):
    encoded = text.encode("ascii")
    assert len(encoded) <= 64
    machine.set_memory_block(BUFFER, encoded + b"\0")
    ui.call(machine, "_history_write", iff=1, stack_args=struct.pack("<HH", key, BUFFER))
    assert bool(machine.l) == ok, ("write", key, text, machine.l)


def get(machine, key):
    ui.call(machine, "_history_read", key, iff=1)
    if not machine.hl:
        return None
    row = bytes(machine.memory[machine.hl:machine.hl + 64])
    assert b"\0" in row, ("unterminated row", key)
    return row.split(b"\0", 1)[0].decode("ascii")


def discard_window(machine):
    ui.call(machine, "_storage_scratch", iff=1)
    machine.set_memory_block(machine.hl, b"\xff" * (2 * ui.LIST))


def intact(machine, mandatory):
    assert tuple(ui.region(machine, i) for i in range(8)) == mandatory
    assert not machine.paged_in and machine.page_b is None and not machine.page_stack


def mirrors():
    machine, files, mandatory = client(16)
    machine.set_memory_block(BUFFER, b"KEEP")
    for key, mode in ((64, 0), (64, 2), (64, 3), (1024, 1), (65535, 1)):
        ui.call(machine, "_memory_history", iff=1, stack_args=struct.pack("<HHB", key, BUFFER, mode))
        assert machine.l == 0 and machine.reservations == 8
        assert bytes(machine.memory[BUFFER:BUFFER + 4]) == b"KEEP"
    expected = {}
    for chat in range(16):
        for row in (0, 31, 63):
            key = chat * 64 + row
            expected[key] = f"> chat {chat:02d} row {row:02d}"
            put(machine, key, expected[key])
    assert len(machine.sram) == machine.reservations == 24
    optional = bytes(machine.memory[ui.TABLE["_memory_pages"] + 8:ui.TABLE["_memory_pages"] + 24])
    assert len(set(optional)) == 16 and all(optional)
    required = bytes(machine.memory[ui.TABLE["_memory_pages"]:ui.TABLE["_memory_pages"] + 8])
    assert set(optional).isdisjoint(required)
    ui.call(machine, "_memory_init", iff=1)
    assert machine.l == 1 and machine.reservations == 24
    discard_window(machine)
    files.calls.clear()
    for key in reversed(expected):
        assert get(machine, key) == expected[key]
    assert not files.calls, ("warm switch touched XFS", files.calls)
    # Unknown bytes in a fresh page are misses; an untouched XFS row remains empty.
    assert get(machine, 1) == "" and "READ" in files.calls
    discard_window(machine)
    files.calls.clear()
    assert get(machine, 1) == "" and not files.calls
    intact(machine, mandatory)

    # Background delivery updates and a recycled chat overwrite their physical rows.
    for marker in ("? pending", "+ acknowledged", "! failed", "> recycled chat"):
        put(machine, 64, marker)
        discard_window(machine)
        files.calls.clear()
        assert get(machine, 0) == expected[0]
        assert get(machine, 64) == marker
        assert get(machine, 1023) == expected[1023]
        assert not files.calls
    long_row = "z" * 63
    files.short = 3
    put(machine, 127, long_row)
    files.short = None
    discard_window(machine)
    files.calls.clear()
    assert get(machine, 127) == long_row and not files.calls
    put(machine, 127, "invalid\nrow", ok=False)
    assert get(machine, 127) == long_row and not files.calls

    # Neither a partial row nor a failed final commit may resurrect the previous mirror.
    for budget in (2, 16):
        files.short, files.write_budget = 4, budget
        put(machine, 64, "interrupted replacement", ok=False)
        files.short, files.write_budget = None, None
        discard_window(machine)
        files.calls.clear()
        assert get(machine, 64) is None and "READ" in files.calls
        put(machine, 64, "recovered")
    discard_window(machine)
    files.calls.clear()
    ui.call(machine, "_history_init", iff=1)  # Active reconnect keeps the file and mirrors.
    assert machine.l == 1 and get(machine, 64) == "recovered" and not files.calls
    # Simulate closing the session through the linked SDK, then clear the owning flag.
    ui.call(machine, "_spxf_close", 3, iff=1)
    entries = re.findall(r"^_active\s*=\s*\$([0-9A-Fa-f]+).*?,\s*history_c,", (ui.BUILD / "OuijaZX.map").read_text(), re.M)
    assert len(entries) == 1, ("history's private active flag", entries)
    machine.memory[int(entries[0], 16)] = 0
    ui.call(machine, "_history_init", iff=1)
    assert machine.l == 1
    put(machine, 65, "new session")
    assert get(machine, 64) == "" and get(machine, 65) == "new session"
    intact(machine, mandatory)
    print("PASS: 16 independent SRAM chat mirrors, zero warm XFS, delivery/recycle, partial writes and session reset")


def exhausted(extra):
    machine, files, mandatory = client(extra)
    for chat in range(3):
        put(machine, chat * 64, f"> chat {chat}")
    attempts = machine.reservations
    assert len(machine.sram) == 8 + extra and attempts == 9 + extra
    discard_window(machine)
    files.calls.clear()
    assert get(machine, 0) == "> chat 0"
    assert bool(files.calls) == (extra == 0)
    discard_window(machine)
    files.calls.clear()
    assert get(machine, 64) == "> chat 1" and "READ" in files.calls
    assert get(machine, 128) == "> chat 2"
    put(machine, 129, "> still writable")
    assert get(machine, 129) == "> still writable" and machine.reservations == attempts
    intact(machine, mandatory)
    print(f"PASS: {8 + extra} SRAM pages total, XFS fallback and no repeated failed reservations")


def main():
    if "_memory_history" not in ui.TABLE:
        raise SystemExit(f"Build does not contain SRAM chat mirrors: {ui.BUILD}")
    mirrors()
    exhausted(0)
    exhausted(1)


if __name__ == "__main__":
    main()
