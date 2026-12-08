"""handle_reply on the linked client: MATCH replies of every type, for every pairing state the net statics can hold.
The reply is built in scratch RAM; the application, the directory and the links run as linked. One line per reply: the
net statics, the links, the screen, the notice and the hidden state."""

import hashlib, os, random, struct, sys

sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, peer, ready, stubbed_client

m = stubbed_client()
rng = random.Random(20261211)
call(m, "_app_init")
ready(m)
for slot in range(6):
    peer(m, slot, f"Peer{slot}", slot % 3, int(slot == 2))
SERIAL = b"00000000000000ab"
m.set_memory_block(TABLE["_serial"], SERIAL + b"\0")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)

REPLY = 0x2500  # MatchReply: status, type, count, connection[37], address, device[17], name[24]
CONNECTIONS = (
    b"0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0",
    b"00112233-4455-6677-8899-aabbccddeeff",
    b"fedcba98-7654-3210-0123-456789abcdef",
)
BYTES = (
    ("_action", 1),
    ("_wanted", 1),
    ("_select_slot", 1),
    ("_ring_slot", 1),
    ("_pair_slot", 1),
    ("_phase", 1),
    ("_due", 2),
    ("_notified", 1),
    ("_failures", 1),
    ("_ring_at", 2),
    ("_ticks", 2),
    ("_pair_id", 37),
    ("_pair_mine", 1),
    ("_instance", 33),
    ("_request_id", 2),
    ("_random_state", 4),
    ("_stun_fresh", 1),
    ("_links", 13 * 30),
    ("_communication_outgoing", 1),
    ("_communication_wire", 1),
)


def device(slot):
    return f"{slot + 10:016x}".encode()


for step in range(int(sys.argv[1])):
    s = rng.randrange(8)
    poke = {
        "_action": rng.choice((1, 1, 2, 2, 3)),
        "_wanted": rng.choice((255, 255, s, rng.randrange(8))),
        "_select_slot": rng.choice((255, s, s, rng.randrange(8))),
        "_ring_slot": rng.choice((255, 255, s, rng.randrange(8))),
        "_pair_slot": rng.choice((255, 255, s)),
        "_notified": rng.randrange(2),
        "_failures": rng.randrange(4),
        "_phase": rng.choice((0, 2, 2, 3)),
    }
    for name, value in poke.items():
        m.memory[TABLE[name]] = value
    if (
        rng.random() < 0.5
    ):  # the queued send: none, or for the slot SELECT asked for or another; on the wire or not
        m.memory[TABLE["_communication_outgoing"]] = rng.choice(
            (255, s, s, rng.randrange(8))
        )
        m.memory[TABLE["_communication_wire"]] = rng.choice((0, 0, 1))
    ticks = rng.choice((0, 100, 2749, 2750, 2751, 40000, 65535))
    m.set_memory_block(TABLE["_ticks"], struct.pack("<H", ticks))
    m.set_memory_block(
        TABLE["_ring_at"],
        struct.pack(
            "<H",
            rng.choice((0, ticks, (ticks - 2750) & 0xFFFF, (ticks - 2749) & 0xFFFF)),
        ),
    )
    if rng.random() < 0.3:
        m.set_memory_block(TABLE["_pair_id"], rng.choice(CONNECTIONS) + b"\0")
    if rng.random() < 0.2:  # a link leaves: its entry is free again
        link = TABLE["_links"] + 30 * rng.randrange(13)
        m.memory[link + 24] = 0
    elif rng.random() < 0.2:  # one comes up
        link = TABLE["_links"] + 30 * rng.randrange(13)
        m.memory[link + 24], m.memory[link + 25] = (
            rng.choice((1, 2)),
            rng.randrange(1, 9),
        )
    kind = rng.choice((1, 1, 2, 2, 2, 3, 4, 4))
    status = rng.choice((409, 409, 500, 200, 409 + 256))
    who = rng.choice((device(s), device(s), SERIAL, device(rng.randrange(12))))
    shown = rng.choice((b"0|Ana", b"2|Bob", b"Carl", b"3|Dee", b"1|"))
    reply = bytearray(90)
    struct.pack_into("<HBB", reply, 0, status, kind, rng.randrange(3))
    reply[4:41] = rng.choice(CONNECTIONS)
    reply[41:49] = bytes(rng.randrange(256) for _ in range(8))
    reply[49 : 49 + len(who)] = who
    reply[66 : 66 + len(shown)] = shown
    m.set_memory_block(REPLY, bytes(reply))
    call(m, "_handle_reply", REPLY)
    h = hashlib.sha256()
    for name, size in BYTES:
        h.update(bytes(m.memory[TABLE[name] : TABLE[name] + size]))
    print(
        step,
        h.hexdigest()[:16],
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        hashlib.sha256(
            bytes(m.memory[TABLE["_notif_buf"] : TABLE["_notif_buf"] + 41])
        ).hexdigest()[:8],
        state(m),
        flush=True,
    )
