"""Drive the linked client through random lobby states; print one screen hash per step."""
import hashlib, random, sys
sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, peer, ready, receive, stubbed_client
m = stubbed_client()
call(m, "_app_init"); ready(m)
names = ("Marion", "Zoe", "FELISSA", "adA_Lab", "Daniel", "Max", "Alberto", "Pablo", "Carla", "Oona",
         "Guillermo", "Sam", "Nuria", "Yolanda", "Gema", "Ben", "Quim", "Rosa", "Tom", "Uma")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot % 5 == 0))
for slot in (1, 3, 5, 8):
    receive(m, slot, 1, "Unread")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261207)
def shot(tag):
    print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m))
shot("start")
for step in range(int(sys.argv[1])):
    for slot in range(len(names)):
        if rng.random() < 0.3:
            online = rng.random() < 0.7
            trust = rng.choice((0, 0, 1, 2, 2, 3))
            f = 1 | (2 if online else 0) | (rng.randrange(3) << 2) | (16 if rng.random() < 0.3 else 0) | (trust << 5)
            if online and trust in (0, 2) and rng.random() < 0.3: f |= 128
            m.memory[TABLE["_facts"] + slot] = f
    m.memory[TABLE["_order_clean"]] = 0
    act = rng.randrange(6)
    if act == 0: call(m, "_ui_key", ord(str(rng.randrange(1, 5))))
    elif act == 1: key(m, 10, raw=True)
    elif act == 2: key(m, 11, raw=True)
    elif act == 3:
        for _ in range(rng.randrange(1, 60)): call(m, "_ui_tick")
    elif act == 4: call(m, "_ui_render", 1)
    else: call(m, "_ui_render", 16)
    for _ in range(14): call(m, "_ui_tick")   # pending names finish over the next frames
    shot(f"{step}:{act}")
