"""Scroll open chats through their history, with messages, ticks and themes in between; one screen hash per key."""
import hashlib, random, sys
sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, clock, key, link, peer, ready, receive, receipt, stubbed_client
m = stubbed_client()
call(m, "_app_init"); ready(m)
names = ("Ada", "Bob_Longname", "C")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot == 0))
key(m, 13); link(m, 0)
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261211)
seq = [0] * len(names)
ALPHA = "abcdefghij klmnop qrstuv wxyz ABCDEFG 0123456789 .,;:!?()-+ "
def text(lo, hi): return "".join(rng.choice(ALPHA) for _ in range(rng.randrange(lo, hi + 1))).strip() or "x"
def shot(tag): print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m), flush=True)
def view(): return m.memory[TABLE["_view"]]
def arrive(slot, lo, hi):
    seq[slot] += 1; receive(m, slot, seq[slot], text(lo, hi))
for _ in range(14): arrive(0, 1, 110)
shot("start")
for step in range(int(sys.argv[1])):
    act = rng.randrange(15)
    try:
        if act < 5:
            for n in range(rng.randrange(1, 14)):
                key(m, rng.choice((128, 128, 128, 131)), raw=True); shot(f"{step}:up:{n}")
        elif act < 9:
            for n in range(rng.randrange(1, 14)):
                key(m, rng.choice((129, 129, 129, 132)), raw=True); shot(f"{step}:down:{n}")
        elif act == 9:
            arrive(view() if view() < len(names) else 0, 1, 110)
        elif act == 10:
            arrive(rng.randrange(len(names)), 1, 60)
        elif act == 11:
            for _ in range(rng.choice((1, 5, 20, 44, 45, 46, 60))): call(m, "_ui_tick")
        elif act == 12:
            for ch in text(1, 70): key(m, ch, raw=True)
            shot(f"{step}:typed")
            if rng.random() < 0.7:
                key(m, 13, raw=True)
                pid = m.memory[TABLE["_pending_id"]] | m.memory[TABLE["_pending_id"] + 1] << 8
                if pid and view() < len(names) and rng.random() < 0.7: receipt(m, view(), pid)
        elif act == 14:  # the same unbroken text both ways at the latest row: a row changes sides with the same cells
            for _ in range(2):
                pid = m.memory[TABLE["_pending_id"]] | m.memory[TABLE["_pending_id"] + 1] << 8
                if pid: receipt(m, m.memory[TABLE["_pending_contact"]], pid)  # or the next send would wait
                for _ in range(128): key(m, 129, raw=True)
                same = rng.choice("ab") * rng.randrange(80, 100)
                slot = view() if view() < len(names) else 0
                seq[slot] += 1; receive(m, slot, seq[slot], same)
                for ch in same: key(m, ch, raw=True)
                key(m, 13, raw=True); shot(f"{step}:same")
        else:
            pick = rng.randrange(4)
            if pick == 0: call(m, "_ui_key", ord(str(rng.randrange(1, 5))))
            elif pick == 1: key(m, 134, raw=True)
            elif pick == 2: clock(m, rng.randrange(24), rng.randrange(60), rng.randrange(60))
            else:
                key(m, 3, raw=True); key(m, rng.choice((10, 11)), raw=True); key(m, 13, raw=True)
                if m.memory[TABLE["_selected"]] < len(names): link(m, m.memory[TABLE["_selected"]])
    except AssertionError as error:
        print("assert", step, act, str(error)[:60])
    shot(f"{step}:{act}")
