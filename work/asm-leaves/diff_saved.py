"""Call the SAVED overlay over random list and settings files, with XFS faults; print one line per call."""

import hashlib, pathlib, random, re, struct, sys

sys.path.insert(0, "tools")
import test_ui as ui
from test_saved_io import HLCALL, VECTORS, CartridgeFiles

FILES = (
    "/OUIJAZX.FAV",
    "/OUIJAZX.BLK",
    "/OUIJAZX.CFG",
    "/OUIJAZX.FTMP",
    "/OUIJAZX.BTMP",
    "/OUIJAZX.CTMP",
)
rng = random.Random(20261213)


class Files(CartridgeFiles):
    """The cartridge mount of test_saved_io plus one fault on a call that takes no descriptor."""

    once, wait = None, 0

    def dispatch(self, m):
        op = VECTORS[m.hl if m.pc == HLCALL else m.ix]
        if self.once and self.once[0] == op:
            if self.wait:
                self.wait -= 1
            else:
                kind, self.once = self.once[1], None
                self.calls.append(op + "!")
                if (
                    kind == "published"
                ):  # RENAME reports an error although the new file is in place
                    old, new = (
                        bytes(m.memory[p : p + 32]).split(b"\0", 1)[0].decode()
                        for p in (m.hl, m.de)
                    )
                    if old in self.files:
                        self.files[new] = self.files.pop(old)
                        self.committed.discard(old)
                        self.committed.add(new)
                elif kind == "foreign":  # another writer replaced the target meanwhile
                    self.files[
                        bytes(m.memory[m.de : m.de + 32]).split(b"\0", 1)[0].decode()
                    ] = list_file(b"OZB2", 0.4)
                m.a, m.f = (2 if kind == "absent" else 5), m.f | 1
                return
        super().dispatch(m)


def xor(data):
    x = 0
    for b in data:
        x ^= b
    return x


def list_file(magic, fill):
    data = bytearray(ui.LIST)
    data[:4] = magic
    for i in range(32):
        if rng.random() < fill:
            data[4 + i * 8 : 12 + i * 8] = rng.randrange(1, 40).to_bytes(8, "big")
    data[-1] = xor(data[:-1])
    return bytes(data)


def old_file(magic):
    """The first format: eight 16-digit serials with their NULs, 141 bytes that XOR to zero."""
    data = bytearray(141)
    data[:4] = magic[:3] + b"1"
    for i in range(8):
        kind = rng.randrange(8)
        if kind == 0:
            continue
        text = f"{rng.randrange(1, 40):016x}"
        if kind == 1:
            text = text.upper().replace("0", "A", 1)
        if kind == 2:
            text = "g" + text[1:]
        data[4 + i * 17 : 20 + i * 17] = text.encode()
        if kind == 3:
            data[20 + i * 17] = 1
    data[-1] = xor(data[:-1])
    return bytes(data)


def some_list(magic):
    kind = rng.randrange(16)
    good = list_file(magic, rng.choice((0, 0.1, 0.5, 1, 1)))
    if kind < 8:
        return good
    if kind == 8:
        return good[:-1] + bytes((good[-1] ^ 1,))
    if kind == 9:
        return good[: rng.randrange(0, ui.LIST)]
    if kind == 10:
        return good + bytes(rng.randrange(1, 3))
    if kind == 11:
        return b"OZX2" + good[4:]
    if kind == 12:
        return good[:3] + b"3" + good[4:]
    if kind == 13:
        old = old_file(magic)
        return rng.choice(
            (old, old[:-1] + bytes((old[-1] ^ 4,)), old[:140], old + b"\0")
        )
    if kind == 14:
        return old_file(magic)
    return None


def some_cfg():
    kind = rng.randrange(12)
    body = bytearray(
        b"OZC2"
        + bytes(
            (
                rng.randrange(256),
                rng.choice((rng.randrange(-12, 15), rng.randrange(-128, 128))) & 255,
                rng.choice((rng.randrange(32), rng.randrange(256))),
            )
        )
    )
    if kind == 6:
        body[3] = ord("1")
    if kind == 7:
        body[3] = ord("3")
    if kind == 8:
        body[0] = ord("X")
    data = bytes(body) + bytes((xor(body),))
    if kind == 9:
        return data[:-1] + bytes((data[-1] ^ 1,))
    if kind == 10:
        return rng.choice((data[: rng.randrange(8)], data + b"\0"))
    if kind == 11:
        return None
    return data


def serial():
    kind = rng.randrange(12)
    text = f"{rng.randrange(1, 40):016x}"
    if kind == 0:
        return "0" * 16
    if kind == 1:
        return text.upper().replace("0", "B", 1)
    if kind == 2:
        return text[:15]
    if kind == 3:
        return text[:8] + "z" + text[9:]
    return text


m = ui.z80.Z80Machine()
ui.load_client(m)
m.set_breakpoint(0x1003)
ui.stage_client(m)
ui.call(m, "_memory_boot")
fs = Files(m)
READY = ui.TABLE["_lists_ready"]
# A mutation goes in once the overlay is in its slot; nothing here loads another one.
ui.call(m, "_saved_load_config")
OVL = {
    n: int(v, 16)
    for n, v in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)",
        pathlib.Path("build/ovl_saved.map").read_text(),
        re.M,
    )
}
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[(OVL if sym in OVL else ui.TABLE)[sym] + int(off)] = int(val)  # an overlay label, or a resident one
for step in range(int(sys.argv[1])):
    for name, make in (
        ("/OUIJAZX.FAV", lambda: some_list(b"OZF2")),
        ("/OUIJAZX.BLK", lambda: some_list(b"OZB2")),
        ("/OUIJAZX.CFG", some_cfg),
    ):
        if rng.random() < 0.15:
            data = make()
            fs.files.pop(name, None)
            fs.committed.discard(name)
            if data is not None:
                fs.files[name] = data
    if rng.random() < 0.05:
        m.set_memory_block(READY, bytes(rng.randrange(3) for _ in range(2)))
    if rng.random() < 0.03:
        ui.sram_write(
            m,
            ui.LISTS,
            rng.choice((0, ui.LIST)),
            list_file(rng.choice((b"OZF2", b"OZB2")), 0.3),
        )
    fs.calls.clear()
    fs.fault = fs.short = fs.once = None
    fs.wait = 0
    fs.path = None
    fault = rng.randrange(20)
    target = rng.choice(FILES)
    if fault == 0:
        fs.fault = ("READ", target, rng.choice(("stall", "overcount", 0x21, 5)))
    elif fault == 1:
        fs.fault = (rng.choice(("CLOSE", "SEEK", "WRITE")), target, 5)
    elif fault == 2:
        fs.short = rng.choice((1, 7, 59, 200))
    elif fault == 3:
        fs.once = ("RENAME", rng.choice(("plain", "published", "foreign")))
    elif fault == 4:
        fs.once = (
            rng.choice(("OPEN", "OPEN", "SLOT", "COMMIT", "UNLINK")),
            rng.choice(("fail", "absent")),
        )
        fs.wait = rng.randrange(3)
    op = rng.randrange(12)
    try:
        if op < 2:
            name = "load_all"
            ui.call(m, "_saved_load_all")
        elif op < 6:
            name = rng.choice(("favorite", "blocked"))
            text, on = serial(), rng.randrange(2)
            m.set_memory_block(0x2400, text.encode() + b"\0")
            ui.call(m, "_saved_set_" + name, stack_args=struct.pack("<HB", 0x2400, on))
            name += f" {text} {on}"
        elif op < 8:
            args = (
                rng.randrange(2),
                rng.choice((rng.randrange(32), rng.randrange(256))),
            )
            name = f"remove {args}"
            ui.call(m, "_saved_remove", stack_args=bytes(args))
        elif op < 10:
            name = "load_config"
            ui.call(m, "_saved_load_config")
        else:
            cfg = (
                rng.randrange(256),
                rng.choice((rng.randrange(-12, 15), rng.randrange(-128, 128))),
                rng.randrange(7),
                rng.randrange(6),
                rng.randrange(3),
                rng.randrange(3),
            )
            m.set_memory_block(0x2400, struct.pack("<BbBBBB", *cfg))
            name = f"save_config {cfg}"
            ui.call(m, "_saved_save_config", 0x2400)
        result = m.l
    except AssertionError as error:
        result = "assert " + str(error)[:40]
    has = []  # the resident lookups read the list the overlay left in SRAM
    for lookup in ("_saved_is_favorite", "_saved_is_blocked"):
        m.set_memory_block(0x2400, serial().encode() + b"\0")
        ui.call(m, lookup, 0x2400)
        has.append(m.l)
    ui.call(m, "_saved_config")
    print(
        step,
        name,
        result,
        has,
        bytes(m.memory[READY : READY + 2]).hex(),
        bytes(m.memory[m.hl : m.hl + 6]).hex(),
        ",".join(fs.calls),
        hashlib.sha256(
            b"|".join(k.encode() + fs.files[k] for k in sorted(fs.files))
        ).hexdigest()[:12],
        hashlib.sha256(bytes(ui.region(m, ui.LISTS)[: 2 * ui.LIST])).hexdigest()[:12],
        sorted(fs.committed),
        flush=True,
    )
