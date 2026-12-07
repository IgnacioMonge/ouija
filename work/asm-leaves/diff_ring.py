"""Fill chats past the 128-row ring, with a send left pending and the window scrolled; screen and state per step."""
import hashlib, os, random, sys
sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, link, peer, ready, receive, receipt, stubbed_client
m = stubbed_client()
call(m, "_app_init"); ready(m)
for slot, name in enumerate(("Ada", "Bob_Longname")):
    peer(m, slot, name, slot % 3, int(slot == 0))
key(m, 13); link(m, 0)
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261214)
seq = [0, 0]
ALPHA = "abcdefghij klmnop qrstuv wxyz ABCDEFG 0123456789 .,;:!?()-+ "
def text(lo, hi): return "".join(rng.choice(ALPHA) for _ in range(rng.randrange(lo, hi + 1))).strip() or "x"
def shot(tag): print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m), flush=True)
def pending(): return m.memory[TABLE["_pending_id"]] | m.memory[TABLE["_pending_id"] + 1] << 8
shot("start")
for step in range(int(sys.argv[1])):
    act = rng.randrange(20)
    try:
        if act < 12:
            slot = 0 if act < 10 else 1
            seq[slot] += 1; receive(m, slot, seq[slot], text(1, 119))
        elif act < 14:
            if not pending():
                for ch in text(1, 100): key(m, ch, raw=True)
                key(m, 13, raw=True)
        elif act == 14:
            if pending() and m.memory[TABLE["_view"]] < 2: receipt(m, m.memory[TABLE["_view"]], pending())
        elif act == 15:
            if pending():
                m.set_memory_block(0x2000, b"Simulated failure\0"); call(m, "_app_send_failed", 0x2000)
        elif act < 18:
            for _ in range(rng.randrange(1, 12)): key(m, 128 if act == 16 else 129, raw=True)
        elif act == 18:
            for _ in range(rng.randrange(1, 50)): call(m, "_ui_tick")
        else:
            key(m, 3, raw=True); key(m, rng.choice((10, 11)), raw=True); key(m, 13, raw=True)
            if m.memory[TABLE["_selected"]] < 2: link(m, m.memory[TABLE["_selected"]])
    except AssertionError as error:
        print("assert", step, act, str(error)[:60])
    shot(f"{step}:{act}")
