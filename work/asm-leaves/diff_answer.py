"""A chat request answered from the keyboard while the chats are full or not: Y must take a chat or say CHATS_FULL.
Each step starts from a fresh client. One line per step: the chats held, the screen, the application facts, the notice
and the hidden state."""

import hashlib, os, random, sys

sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, link, peer, ready, stubbed_client

rng = random.Random(20261212)
for step in range(int(sys.argv[1])):
    m = stubbed_client()
    call(m, "_app_init")
    ready(m)
    for slot in range(14):
        peer(m, slot, f"Peer{slot}")
    for spec in sys.argv[2:]:
        sym, off, val = spec.split(",")
        m.memory[TABLE[sym] + int(off)] = int(val)
    held = rng.choice((0, 11, 12, 12, 12))
    for slot in range(held):
        link(m, slot)
    asker = rng.choice((12, 13, 13, 0))
    m.memory[TABLE["_app_facts"] + 1] = asker  # the cursor on the asker
    call(m, "_app_request", asker)
    answer = rng.choice(("y", "y", "Y", "n", "q"))
    try:
        key(m, answer)
    except AssertionError as error:
        print(step, "assert", str(error)[:50])
    print(
        step,
        held,
        asker,
        answer,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        bytes(m.memory[TABLE["_app_facts"] : TABLE["_app_facts"] + 16]).hex(),
        bytes(m.memory[TABLE["_notif_buf"] : TABLE["_notif_buf"] + 41])
        .split(b"\0")[0]
        .decode("latin-1"),
        state(m),
        flush=True,
    )
