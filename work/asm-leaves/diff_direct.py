"""Call the leaves of Conexion and Comunicacion directly on the Z80 over seeded tables; one line per call."""
import hashlib, random, struct, sys
sys.path.insert(0, "tools")
import z80
from test_ui import TABLE, call, load_client, stage_client
m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003); stage_client(m); call(m, "_memory_boot")
for spec in [a for a in sys.argv[2:] if "," in a]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
from test_ui import STACK_TOP
def run(name, arg=0, stack_args=b""):
    """call() without its callee-cleanup check: communication_accept leaves its arguments to the caller."""
    m.set_memory_block(0x1000, bytes([0xCD]) + TABLE[name].to_bytes(2, "little"))
    m.pc, m.sp = 0x1000, (STACK_TOP - len(stack_args)) & 0xFFFF
    if stack_args: m.set_memory_block(m.sp, stack_args)
    m.ix, m.iy, m.hl, m.ticks_to_stop = 0x1234, 0x5678, arg, 2_000_000
    while True:
        events = m.run()
        assert not events & m._TICKS_LIMIT_HIT, (name, hex(m.pc))
        if events & m._BREAKPOINT_HIT: break
    assert m.pc == 0x1003 and (m.ix, m.iy) == (0x1234, 0x5678), (name, hex(m.pc))
    return (STACK_TOP - m.sp) & 0xFFFF
rng = random.Random(20261212)
DELIVERED, LINKS, NO_LINK, BUF = TABLE["_delivered"], TABLE["_links"], TABLE["_no_link"], 0x2400
LINK = (NO_LINK - LINKS) // 13
def h(at, size): return hashlib.sha256(bytes(m.memory[at:at + size])).hexdigest()[:10]
def slot(): return rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 126, 127, 128, 200, 254, 255))
SESSIONS = [bytes(rng.randrange(256) for _ in range(4)) for _ in range(3)]
def seed_delivered():
    for i in range(13):
        owner = rng.choice((0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 13, 128))
        m.set_memory_block(DELIVERED + i * 7, bytes([owner]) + rng.choice(SESSIONS) + struct.pack("<H", rng.choice((0, 1, 2, 3, 255, 256, 300, 65535))))
def seed_links():
    m.set_memory_block(LINKS, bytes(rng.choice((0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 13, 128)) for _ in range(13 * LINK)))
def where(at):
    if at == NO_LINK: return "none"
    return f"link{(at - LINKS) // LINK}+{(at - LINKS) % LINK}" if LINKS <= at < NO_LINK else f"?{at - LINKS}"
def payload():
    size = rng.choice((0, 1, 3, 4, 5, 6, 20, 60, 123, 124, 125, 126, 200, 300, 65535))
    text = bytes(rng.choice((32, 65, 97, 126, 48)) if rng.random() < 0.97 else rng.choice((0, 31, 127, 128, 255, 10)) for _ in range(140))
    m.set_memory_block(BUF, rng.choice(SESSIONS) + text + b"\xEE" * 8)
    return size
seed_delivered(); seed_links()
print("start", LINK, flush=True)
for step in range(int(sys.argv[1])):
    act = rng.randrange(12)
    s = slot()
    if act == 0: seed_delivered(); seed_links(); out = "seed"
    elif act < 3:
        take = rng.choice((0, 1, 1, 2, 255))
        left = run("_record", stack_args=bytes([s, take])); out = f"record {s} {take} = {m.hl & 255} sp{left}"
    elif act < 6:
        ident, size = rng.choice((0, 1, 2, 3, 255, 256, 300, 65535)), payload()
        left = run("_communication_accept", stack_args=struct.pack("<BHHH", s, ident, BUF, size))
        out = f"accept {s} {ident} {size} = {m.hl & 255} {h(BUF, 160)} sp{left}"
    elif act == 6:
        ident = rng.choice((1, 2, 3, 255, 256, 300, 65535)); payload()
        left = run("_communication_stored", stack_args=struct.pack("<BHH", s, ident, BUF)); out = f"stored {s} {ident} sp{left}"
    elif act == 7:
        run("_communication_forget", s); out = f"forget {s}"
    elif act < 10:
        run("_link_at", s); out = f"link_at {s} = {where(m.hl)}"
    else:
        if rng.random() < 0.5: seed_links()
        run("_link_take", s); out = f"link_take {s} = {where(m.hl)}"
    print(step, out, h(DELIVERED, 91), h(LINKS, 13 * LINK), h(NO_LINK, LINK), flush=True)
