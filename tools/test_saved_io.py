"""Run the linked saved-list writer and its SDK bridge up to the cartridge ROM entry."""

import argparse
from pathlib import Path
import struct

import test_ui as ui
from build import symbols

TARGET, TEMP = "/OUIJAZX.BLK", "/OUIJAZX.BTMP"
HLCALL, IXCALL = 0x3FFA, 0x3FFD
VECTORS = {
    0x3EAE: "OPENDIR",
    0x3EB1: "OPEN",
    0x3EB4: "UNLINK",
    0x3EC6: "COMMIT",
    0x3EC9: "READ",
    0x3ECC: "WRITE",
    0x3ECF: "SEEK",
    0x3ED2: "CLOSE",
    0x3EE4: "RENAME",
    0x3EE7: "SLOT",
}


class CartridgeFiles:
    """One local mount. A shadow, when supplied, stays visible until explicitly unlinked."""

    def __init__(self, m):
        self.files = {}
        self.committed = set()
        self.path = None
        self.shadow = None
        self.fault = None
        self.short = None
        self.calls = []
        self.read_sizes = []
        m.sdk_stubs = {}
        for addr in (HLCALL, IXCALL):
            m.set_breakpoint(addr)
            m.sdk_stubs[addr] = (lambda: self.dispatch(m), 2)

    def dispatch(self, m):
        def pathname(ptr):
            return bytes(m.memory[ptr : ptr + 32]).split(b"\0", 1)[0].decode("ascii")

        assert not m.iff1
        op = VECTORS[m.hl if m.pc == HLCALL else m.ix]
        self.calls.append(op)
        m.f &= ~1
        if op == "SLOT":
            assert m.a == 0
        elif op == "OPENDIR":
            m.a, m.f = 2, m.f | 1
        elif op == "UNLINK":
            name = pathname(m.hl)
            if name == TARGET and self.shadow is not None:
                self.shadow = None
            elif name in self.files:
                del self.files[name]
                self.committed.discard(name)
            else:
                m.a, m.f = 2, m.f | 1
        elif op == "OPEN":
            assert self.path is None
            name = pathname(m.hl)
            if m.de == 0x302:
                self.files[name] = b""
            elif name not in self.files:
                m.a, m.f = 2, m.f | 1
                return
            else:
                assert m.de == 1
            self.path, self.pos, m.a = name, 0, 3
        elif op == "COMMIT":
            assert self.path is None and m.de == 0x8000
            self.committed.add(pathname(m.hl))
        elif op == "RENAME":
            old, new = pathname(m.hl), pathname(m.de)
            assert old in self.committed and self.path is None
            self.files[new] = self.files.pop(old)
            self.committed.remove(old)
            self.committed.add(new)
        else:
            assert self.path is not None and m.a == 3
            if self.fault and self.fault[:2] == (op, self.path):
                result = self.fault[2]
                if op == "CLOSE":
                    self.path = None
                if result in ("stall", "overcount"):
                    m.bc = 0 if result == "stall" else m.bc + 1
                else:
                    m.a, m.f = result, m.f | 1
                return
            data = (
                self.shadow
                if self.path == TARGET and self.shadow is not None
                else self.files[self.path]
            )
            if op == "CLOSE":
                self.path = None
            elif op == "SEEK":
                assert m.de == m.hl == 0 and m.bc in (0, 2)
                self.pos = len(data) if m.bc == 2 else 0
                m.de, m.hl = divmod(self.pos, 65536)
            elif op == "WRITE":
                assert self.path in (TEMP, "/OUIJAZX.FTMP") and self.pos == len(data)
                self.files[self.path] += bytes(m.memory[m.hl : m.hl + m.bc])
                self.pos += m.bc
            elif op == "READ":
                self.read_sizes.append(m.bc)
                if self.pos == len(data):
                    m.a, m.f = 0x21, m.f | 1
                else:
                    chunk = data[self.pos : self.pos + min(m.bc, self.short or m.bc)]
                    m.set_memory_block(m.de, chunk)
                    m.bc = len(chunk)
                    self.pos += m.bc


def menu_changes():
    m = ui.stubbed_client()
    code = (ui.BUILD / "OuijaZX_CODE.bin").read_bytes()
    for symbol, size in (
        ("_saved_set_blocked", 7),
        ("_saved_set_favorite", 7),
        ("_saved_load_all", 3),
    ):
        addr = ui.TABLE[symbol]
        start = addr - ui.TABLE["__crt_org_code"]
        m.set_memory_block(addr, code[start : start + size])
    fs = CartridgeFiles(m)
    ui.call(m, "_app_init")
    ui.call(m, "_saved_load_all")
    ui.ready(m)
    ui.peer(m, 0, "Alba")
    for blocked in (True, False, True):
        fs.calls.clear()
        ui.menu_choose(m, 1, 1)
        assert len(fs.calls) == 15 and (ui.trust(m, 0) == 3) == blocked
        assert bool(any(fs.files[TARGET][4:-1])) == blocked

    ui.menu_choose(m, 3, 0)
    ui.key(m, 9)  # CONFIG, blocked list
    fs.calls.clear()
    ui.key(m, 13)
    assert (
        len(fs.calls) == 15 and not any(fs.files[TARGET][4:-1]) and ui.trust(m, 0) != 3
    )
    ui.key(m, 3)
    for favorite in (True, False):
        fs.calls.clear()
        ui.menu_choose(m, 1, 0)
        assert (
            len(fs.calls) == 15
            and bool(any(fs.files["/OUIJAZX.FAV"][4:-1])) == favorite
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--baseline", type=Path, help="measure a previously archived build"
    )
    args = parser.parse_args()
    if args.baseline:
        ui.BUILD = args.baseline
        ui.TABLE.update(symbols(ui.BUILD / "OuijaZX.map"))
    m = ui.z80.Z80Machine()
    ui.load_client(m)
    m.set_breakpoint(0x1003)
    ui.call(m, "_memory_boot")
    fs = CartridgeFiles(m)
    ui.call(m, "_saved_load_all")
    assert m.l == 1
    serial = "0123456789abcdef"
    m.set_memory_block(0x2400, serial.encode() + b"\0")
    for block in (1, 0):
        fs.calls.clear()
        fs.read_sizes.clear()
        m.set_memory_block(0xFD58, b"\xa5" * 512)
        ui.call(m, "_saved_set_blocked", stack_args=struct.pack("<HB", 0x2400, block))
        stack = 512 - next(
            i for i, b in enumerate(m.memory[0xFD58:0xFF58]) if b != 0xA5
        )
        assert m.l == 1 and fs.committed == {TARGET} and fs.path is None
        assert (
            fs.calls.count("WRITE")
            == fs.calls.count("COMMIT")
            == fs.calls.count("RENAME")
            == 1
        )
        data = fs.files[TARGET]
        assert len(data) == ui.LIST and data[:4] == b"OZB2"
        assert data[4:12] == (bytes.fromhex(serial) if block else bytes(8))
        print(
            f"{'BLOCK' if block else 'UNBLCK'}: {len(fs.calls)} XFS, READ {fs.read_sizes}, "
            f"SEEK {fs.calls.count('SEEK')}, CPU {5_000_000 - (m.ticks_to_stop & 0xFFFFFF)} T, stack {stack} B"
        )
        if not args.baseline:
            assert (
                len(fs.calls) == 15
                and fs.read_sizes == [261, 261]
                and fs.calls.count("SEEK") == 2
            )
        # Clear live SRAM, then reconstruct the state from the committed file.
        ui.sram_write(m, ui.LISTS, 0, bytes(ui.LIST * 2))
        ui.call(m, "_saved_load_all")
        assert m.l == 1
        ui.call(m, "_saved_is_blocked", 0x2400)
        assert m.l == block
    if args.baseline:
        return

    # Challenge the linked transaction directly so application recovery cannot mask a bad return.
    for ptr, name in ((0x2400, TARGET), (0x2420, TEMP)):
        m.set_memory_block(ptr, name.encode() + b"\0")

    def replace(payload):
        m.set_memory_block(0x2500, payload)
        ui.call(
            m,
            "_spxf_replace_atomic",
            stack_args=struct.pack("<4H", 0x2400, 0x2420, 0x2500, len(payload)),
        )
        return m.hl

    payload = bytes(range(256)) + b"final"
    for length in (0, 1, 255, 256, 257, 261, 262, 522):
        data = (payload * 2)[:length]
        assert replace(data) == 0 and fs.files[TARGET] == data
    fs.short = 59
    assert replace(payload) == 0 and fs.files[TARGET] == payload
    fs.short = None
    for shadow in (
        b"",
        payload[:-1],
        payload + b"!",
        payload[:-1] + b"!",
        payload + bytes(65536),
    ):
        fs.shadow = shadow
        assert (
            replace(payload) == 0 and fs.shadow is None and fs.files[TARGET] == payload
        )
    for op, fault in (
        ("READ", "overcount"),
        ("READ", "stall"),
        ("READ", 0x21),
        ("READ", 5),
        ("SEEK", 5),
        ("CLOSE", 5),
    ):
        fs.fault = (op, TARGET, fault)
        fs.shadow = payload
        assert (
            replace(payload) in (0xFFF9, 0xFFFF)
            and fs.shadow == payload
            and fs.path is None
        )
    fs.shadow = None
    fs.fault = ("READ", TEMP, 5)
    assert (
        replace(b"changed") == 0xFFFF
        and fs.files[TARGET] == payload
        and fs.files[TEMP] == b"changed"
    )
    menu_changes()
    print(
        "PASS: USER/CONFIG edits, persisted reload, short reads, length/byte mismatches and I/O failures"
    )


if __name__ == "__main__":
    main()
