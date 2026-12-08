"""Receive a message that a history failure leaves under way, then resume it: the same seq and length, the same seq with
another length, one older or newer, one apart only in the high byte, or seq 0. One line per step: the slot, the result,
the screen, the receiving table and the hidden state."""

import hashlib, os, random, struct, sys

sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, peer, ready, stubbed_client

m = stubbed_client()
rng = random.Random(20261209)
call(m, "_app_init")
ready(m)
for slot in range(6):
    peer(m, slot, f"Peer{slot}")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)

TEXTS = (
    b"Hi",
    b"ok",
    b"A message long enough to wrap onto a second row of the chat, and then onto a third row as well",
    b"Another message that needs two rows of the chat window",
)
last = {}  # the last seq each slot received
for step in range(int(sys.argv[1])):
    s = rng.randrange(6)
    call(m, "_app_link_allowed", s)
    got = 255
    if m.l:
        seq = last.get(s, 1)
        seq = rng.choice(
            (0, 1, 255, 256, 65535, seq, seq, seq, seq)
            + tuple((seq + d) & 0xFFFF for d in (-1, 1, -256, 256))
        )
        last[s] = seq
        m.set_memory_block(0x2200, rng.choice(TEXTS) + b"\0")
        if rng.random() < 0.5:  # a later row fails: the message stays under way
            m.history_fail_at = m.history_writes + rng.randrange(1, 4)
        call(m, "_app_receive", stack_args=struct.pack("<BHH", s, seq, 0x2200))
        got = m.l
        m.history_fail_at = 0
    print(
        step,
        s,
        got,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        bytes(m.memory[TABLE["_receiving"] : TABLE["_receiving"] + 48]).hex(),
        state(m),
        flush=True,
    )
