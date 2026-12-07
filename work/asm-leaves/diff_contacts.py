"""Call Contactos leaves directly on the Z80 over seeded facts; one line per call."""
import hashlib, random, struct, sys
sys.path.insert(0, "tools")
import z80
from test_ui import STACK_TOP, TABLE, call, load_client, stage_client
m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003); stage_client(m); call(m, "_memory_boot")
for spec in [a for a in sys.argv[2:] if "," in a]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
def run(name, arg=0, stack_args=b""):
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
rng = random.Random(20261213)
FACTS, SEEN, SHOWN, NONE = TABLE["_facts"], TABLE["_seen"], TABLE["_shown"], TABLE["_no_contact"]
def seed():
    m.set_memory_block(FACTS, bytes(rng.randrange(256) | (rng.random() < 0.8) for _ in range(128)))
    m.set_memory_block(SEEN, bytes(rng.randrange(256) for _ in range(16)))
    m.memory[TABLE["_favorites_only"]] = rng.randrange(2)
    m.memory[TABLE["_shown_slot"]] = rng.choice((0, 1, 2, 3, 127, 128))
    m.memory[TABLE["_order_clean"]] = 1
def state():
    h = hashlib.sha256()
    for symbol, size in (("_facts", 128), ("_seen", 16), ("_shown", 19), ("_shown_slot", 1), ("_order_clean", 1), ("_known_count", 1)):
        h.update(bytes(m.memory[TABLE[symbol]:TABLE[symbol] + size]))
    return h.hexdigest()[:12]
def low(): return rng.choice((0, 1, 2, 3, 3, 5, 9, 64, 126, 127))
def any_slot(): return rng.choice((low(), low(), low(), 128, 129, 200, 255))
def where(): return "shown" if m.hl == SHOWN else "none" if m.hl == NONE else "?"
seed()
print("start", flush=True)
for step in range(int(sys.argv[1])):
    act = rng.randrange(19)
    if act == 0: seed(); out = "seed"
    elif act == 1: s = low(); run("_expand", s); out = f"expand {s}"
    elif act == 2: s, v = low(), rng.randrange(256); left = run("_set_facts", stack_args=bytes([s, v])); out = f"set_facts {s} {v} sp{left}"
    elif act == 3: s = any_slot(); run("_contacts_profile", s); out = f"profile {s} = {where()}"
    elif act == 4: s = any_slot(); run("_contacts_status", s); out = f"status {s} = {where()}"
    elif act in (5, 6):
        s, st, on = any_slot(), rng.choice((0, 1, 2, 2, 3, 200)), rng.choice((0, 1, 1, 2))
        left = run("_contacts_state", stack_args=bytes([s, st, on])); out = f"state {s} {st} {on} = {m.hl & 255} sp{left}"
    elif act in (7, 8):
        s, on = any_slot(), rng.choice((0, 1, 1, 2, 255))
        left = run("_contacts_set_linked", stack_args=bytes([s, on])); out = f"linked {s} {on} = {m.hl & 255} sp{left}"
    elif act == 9: s = low(); run("_contact_listed", s); out = f"listed {s} = {m.hl & 255}"
    elif act == 10: s = low(); run("_contacts_missed", s); out = f"missed {s} = {m.hl & 255}"
    elif act == 11: s, t = low(), rng.randrange(4); left = run("_set_trust", stack_args=bytes([s, t])); out = f"trust {s} {t} sp{left}"
    elif act == 12: s, v = low(), rng.choice((0, 1, 2, 255)); left = run("_set_favorite", stack_args=bytes([s, v])); out = f"favorite {s} {v} sp{left}"
    elif act == 13: s = low(); run("_group", s); out = f"group {s} = {m.hl & 255}"
    elif act == 14: s, v = low(), rng.randrange(2); run("_contacts_block", stack_args=bytes([s, v])); out = f"block {s} {v}"
    elif act == 15: s, v = low(), rng.randrange(2); run("_contacts_favorite", stack_args=bytes([s, v])); out = f"fav {s} {v}"
    elif act == 16: s, v = low(), rng.randrange(3); run("_contacts_saved_removed", stack_args=bytes([s, v])); out = f"removed {s} {v}"
    elif act == 17: s = low(); run("_contacts_forget", s); out = f"forget {s}"
    else: s = low(); run("_contact_next", s) ; out = f"next {s} = {m.hl & 255}"
    print(step, out, state(), flush=True)
