"""Walk the lobby cursor over a stable list (the pure scroll path); one screen hash per key."""
import hashlib, random, sys
sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, peer, ready, receive, stubbed_client
m = stubbed_client()
call(m, "_app_init"); ready(m)
names = ("Marion", "Zoe", "FELISSA", "adA_Lab", "Daniel", "Max", "Alberto", "Pablo", "Carla", "Oona",
         "Guillermo", "Sam", "Nuria", "Yolanda", "Gema", "Ben", "Quim", "Rosa", "Tom", "Uma",
         "Victor", "Wanda", "Xavi", "Ines", "Hugo", "Lola", "Kiko", "Jon")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot % 5 == 0))
for slot in (1, 3, 5, 8, 21):
    receive(m, slot, 1, "Unread")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261209)
def shot(tag):
    print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m), flush=True)
def facts():
    for slot in range(len(names)):
        if rng.random() < 0.4:
            online = rng.random() < 0.7
            trust = rng.choice((0, 0, 1, 2, 2, 3))
            f = 1 | (2 if online else 0) | (rng.randrange(3) << 2) | (16 if rng.random() < 0.3 else 0) | (trust << 5)
            if online and trust in (0, 2) and rng.random() < 0.3: f |= 128
            m.memory[TABLE["_facts"] + slot] = f
    m.memory[TABLE["_order_clean"]] = 0
    call(m, "_ui_render", 1)
facts()
for _ in range(14): call(m, "_ui_tick")
shot("start")
for step in range(int(sys.argv[1])):
    act = rng.randrange(8)
    try:
        if act < 6:
            for n in range(rng.randrange(1, 16)):
                key(m, 10 if act < 3 else 11, raw=True); shot(f"{step}:{act}:{n}")
        elif act == 6:
            for _ in range(rng.randrange(1, 40)): call(m, "_ui_tick")
        else:
            facts()
            for _ in range(14): call(m, "_ui_tick")
    except AssertionError as error:
        print("assert", step, act, str(error)[:60])
    shot(f"{step}:{act}")
