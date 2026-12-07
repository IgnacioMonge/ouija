"""Drive the linked client through random chat states; print one screen hash per step."""

import hashlib, random, sys

sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import (
    TABLE,
    call,
    clock,
    key,
    link,
    peer,
    ready,
    receive,
    receipt,
    stubbed_client,
)

m = stubbed_client()
call(m, "_app_init")
ready(m)
names = ("Ada", "Bob_Longname", "C", "Daniel")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot == 0))
key(m, 13)
link(m, 0)
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261208)
steps = int(sys.argv[1]) if len(sys.argv) > 1 else 600
seq = [0] * len(names)
ALPHA = "abcdefghij klmnop qrstuv wxyz ABCDEFG 0123456789 .,;:!?'()-+ "


def text(lo, hi):
    n = rng.randrange(lo, hi + 1)
    s = "".join(rng.choice(ALPHA) for _ in range(n)).strip() or "x"
    return s


def shot(tag):
    print(
        tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m), flush=True
    )


def view():
    return m.memory[TABLE["_view"]]


shot("start")
for step in range(steps):
    act = rng.randrange(12)
    try:
        if act in (0, 1):
            slot = view() if view() < len(names) else 0
            seq[slot] += 1
            receive(m, slot, seq[slot], text(1, 120 if act else 30))
        elif act in (2, 3):
            for ch in text(1, 100 if act == 3 else 20):
                key(m, ch, raw=True)
            key(m, 13, raw=True)
            end = rng.randrange(3)
            if end == 0:
                pid = (
                    m.memory[TABLE["_pending_id"]]
                    | m.memory[TABLE["_pending_id"] + 1] << 8
                )
                if pid and view() < len(names):
                    receipt(m, view(), pid)
            elif end == 1:
                m.set_memory_block(0x2000, b"Simulated failure\0")
                call(m, "_app_send_failed", 0x2000)
        elif act == 4:
            call(m, "_ui_key", ord(str(rng.randrange(1, 5))))
        elif act in (5, 6):
            for _ in range(rng.randrange(1, 9)):
                key(m, 11 if act == 5 else 10, raw=True)
        elif act == 7:
            slot = rng.randrange(len(names))
            seq[slot] += 1
            receive(m, slot, seq[slot], text(1, 60))
        elif act == 8:
            key(m, 3, raw=True)
            for _ in range(rng.randrange(1, 4)):
                key(m, rng.choice((10, 11)), raw=True)
            key(m, 13, raw=True)
            if m.memory[TABLE["_selected"]] < len(names):
                link(m, m.memory[TABLE["_selected"]])
        elif act == 9:
            for _ in range(rng.randrange(1, 60)):
                call(m, "_ui_tick")
        elif act == 10:
            clock(m, rng.randrange(24), rng.randrange(60), rng.randrange(60))
        else:
            for ch in text(1, 40):
                key(m, ch, raw=True)
            for _ in range(rng.randrange(0, 12)):
                key(m, rng.choice((8, 9, 12)), raw=True)
    except AssertionError as error:
        print("assert", step, act, str(error)[:60])
    shot(f"{step}:{act}")
