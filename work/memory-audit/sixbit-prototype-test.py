import random, re, z80
code = open("sixbit.bin", "rb").read()
sym = {n: int(v, 16) for n, v in re.findall(r"^(\w+)\s*=\s*\$([0-9A-F]+)", open("sixbit.map").read(), re.M)}
SRC, REC, OUT = 0x9000, 0x9100, 0x9200
def run(m, addr, de, hl):
    m.set_memory_block(0x7000, b"\xcd" + addr.to_bytes(2, "little") + b"\x76")
    m.pc, m.sp, m.de, m.hl = 0x7000, 0xFF00, de, hl
    m.iff1 = m.iff2 = 0
    m.set_breakpoint(0x7003)
    m.ticks_to_stop = 1_000_000
    m.run()
    assert m.pc == 0x7003, hex(m.pc)
    return 1_000_000 - m.ticks_to_stop - 17
def fold(t):
    return "".join(chr(ord(c) - 32) if ord(c) >= 0x60 else c for c in t)
random.seed(1)
res = {}
for variant in "sg":
    worst_p = worst_u = 0
    for trial in range(3000):
        n = random.choice([0, 1, 2, 3, 4, 5, 39, 40]) if trial < 400 else random.randint(0, 40)
        text = "".join(chr(random.randint(32, 126)) for _ in range(n))
        if trial == 0: text = "~" * 40; n = 40
        kind = random.choice("> i?+!o")
        m = z80.Z80Machine()
        m.set_memory_block(0x8000, code)
        m.set_memory_block(REC - 1, b"\xEE" * 34)
        m.set_memory_block(OUT - 1, b"\xDD" * 46)
        m.set_memory_block(SRC, (kind + " " + text).encode() + b"\0")
        tp = run(m, sym["pack_" + variant], SRC, REC)
        rec = bytes(m.memory[REC - 1:REC + 33])
        assert rec[0] == 0xEE and rec[33] == 0xEE, "pack wrote outside the record"
        assert rec[1] == ord(kind) and rec[2] == n, (variant, kind, n, text, rec.hex(), tp)
        tu = run(m, sym["unpack_" + variant], OUT, REC)
        out = bytes(m.memory[OUT:OUT + 44])
        got = out.split(b"\0", 1)[0].decode()
        assert got == kind + " " + fold(text), (variant, text, got)
        assert m.memory[OUT - 1] == 0xDD and m.memory[OUT + 43] == 0xDD, "unpack wrote outside 43 bytes"
        if n == 40: worst_p, worst_u = max(worst_p, tp), max(worst_u, tu)
    res[variant] = (worst_p, worst_u)
print("40-char row T-states (pack, unpack):", res)
