"""Move the lobby window while a redraw is still pending: the cursor or the list changes between two frames."""
import hashlib, random, sys
sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, peer, ready, stubbed_client
m = stubbed_client()
call(m, "_app_init"); ready(m)
names = ("Marion", "Zoe", "FELISSA", "adA_Lab", "Daniel", "Max", "Alberto", "Pablo", "Carla", "Oona",
         "Guillermo", "Sam", "Nuria", "Yolanda", "Gema", "Ben", "Quim", "Rosa", "Tom", "Uma", "Vera", "Walt", "Xena", "Yuri")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot % 5 == 0))
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261212)
def shot(tag):
    print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], m.memory[TABLE["_lobby_pending"]], state(m))
def shuffle(p):
    for slot in range(len(names)):
        if rng.random() < p:
            online = rng.random() < 0.8
            m.memory[TABLE["_facts"] + slot] = 1 | (2 if online else 0) | (rng.randrange(3) << 2) | (16 if rng.random() < 0.3 else 0)
    m.memory[TABLE["_order_clean"]] = 0
shot("start")
for step in range(int(sys.argv[1])):
    shuffle(0.5)
    call(m, "_ui_render", 1)                    # one name a frame: the rest of the window stays pending
    for _ in range(rng.randrange(0, 4)): call(m, "_ui_tick")
    act = rng.randrange(3)
    if act == 0: m.memory[TABLE["_selected"]] = rng.randrange(len(names))   # the cursor jumps without a redraw
    elif act == 1: shuffle(0.2)                                             # the list changes under the pending rows
    call(m, "_ui_tick"); shot(f"{step}:{act}a")
    for _ in range(16): call(m, "_ui_tick")
    shot(f"{step}:{act}b")
