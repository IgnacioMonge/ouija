"""CONFIG sessions that reach every row of SETTINGS and SOUNDS, SAVE included, after a change or none, with the save
failing or not: SAVE pulls the cursor back onto the rows that stay. One line per session: the screen, the application
facts, the notice and the hidden state."""

import hashlib, os, random, sys

sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, ready, stubbed_client

m = stubbed_client()
rng = random.Random(20261210)
call(m, "_app_init")
ready(m)
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)

SAVE = TABLE["_saved_save_config"]
for step in range(int(sys.argv[1])):
    m.set_memory_block(SAVE, bytes((0x2E, rng.choice((1, 1, 0)), 0xC9)))
    call(m, "_app_action", 10)  # SETTINGS
    for _ in range(rng.choice((0, 0, 1))):  # to SOUNDS
        key(m, 9, raw=True)
    for _ in range(rng.randrange(3)):  # a change, or none
        for _ in range(rng.randrange(6)):
            key(m, 10, raw=True)
        key(m, 13, raw=True)
        for _ in range(8):
            key(m, 11, raw=True)
    for _ in range(rng.randrange(8)):
        key(m, 10, raw=True)
    before = bytes(m.memory[TABLE["_app_facts"] + 3 : TABLE["_app_facts"] + 5]).hex()
    key(m, 13, raw=True)
    print(
        step,
        before,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        bytes(m.memory[TABLE["_app_facts"] : TABLE["_app_facts"] + 18]).hex(),
        hashlib.sha256(
            bytes(m.memory[TABLE["_notif_buf"] : TABLE["_notif_buf"] + 41])
        ).hexdigest()[:8],
        state(m),
        flush=True,
    )
    for _ in range(3):
        key(m, 27, raw=True)
