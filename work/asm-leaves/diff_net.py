"""Call three leaves of Conexion directly on the Z80: the advertised name, the pairing token and the instance."""

import random, struct, sys

sys.path.insert(0, "tools")
import z80
from test_ui import STACK_TOP, TABLE, load_client, stage_client, call

m = z80.Z80Machine()
load_client(m)
m.set_breakpoint(0x1003)
stage_client(m)
call(m, "_memory_boot")
for spec in [a for a in sys.argv[2:] if "," in a]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)


def run(name, stack_args=b""):
    """call() without its callee-cleanup check: decode_token leaves its arguments to the caller."""
    m.set_memory_block(0x1000, bytes([0xCD]) + TABLE[name].to_bytes(2, "little"))
    m.pc, m.sp = 0x1000, (STACK_TOP - len(stack_args)) & 0xFFFF
    if stack_args:
        m.set_memory_block(m.sp, stack_args)
    m.ix, m.iy, m.ticks_to_stop = 0x1234, 0x5678, 2_000_000
    while True:
        events = m.run()
        assert not events & m._TICKS_LIMIT_HIT, (name, hex(m.pc))
        if events & m._BREAKPOINT_HIT:
            break
    assert m.pc == 0x1003 and (m.ix, m.iy) == (0x1234, 0x5678), (name, hex(m.pc))
    return (STACK_TOP - m.sp) & 0xFFFF


rng = random.Random(20261214)
TEXT, OUT = 0x2400, 0x2500
HEX = "0123456789abcdef"


def word(at):
    return int.from_bytes(m.memory[at : at + 2], "little")


for step in range(int(sys.argv[1])):
    act = rng.randrange(3)
    try:
        if act == 0:
            text = rng.choice(
                (
                    "",
                    "|",
                    "0",
                    "1|",
                    "0|Ana",
                    "1|Ana",
                    "2|Bob_Longname",
                    "3|Carla",
                    "/|x",
                    "2x|y",
                    "Ana",
                    "1Ana",
                    "|2|",
                    "22|",
                )
            )
            if rng.random() < 0.3:
                text = "".join(rng.choice("0123|Aa ") for _ in range(rng.randrange(6)))
            m.set_memory_block(TEXT, text.encode() + b"\0")
            m.set_memory_block(OUT, b"\xee" * 4)
            left = run("_peer_name", struct.pack("<HHH", TEXT, OUT, OUT + 2))
            out = f"name {text!r} +{word(OUT) - TEXT} state {m.memory[OUT + 2]} {m.memory[OUT + 3]:02x} sp{left}"
        elif act == 1:
            digits = "".join(
                rng.choice(HEX if rng.random() < 0.9 else HEX.upper() + "g-z ")
                for _ in range(32)
            )
            text = (
                "-".join(
                    (
                        digits[:8],
                        digits[8:12],
                        digits[12:16],
                        digits[16:20],
                        digits[20:],
                    )
                )
                if rng.random() < 0.8
                else digits
            )
            m.set_memory_block(TEXT, text.encode() + b"\0" * 8)
            m.set_memory_block(OUT, b"\xee" * 18)
            left = run("_decode_token", struct.pack("<HH", TEXT, OUT))
            out = f"token {text} {bytes(m.memory[OUT : OUT + 18]).hex()} sp{left}"
        else:
            seed = rng.choice((0, 1, 0x80000000, rng.randrange(1 << 32)))
            m.set_memory_block(TABLE["_random_state"], seed.to_bytes(4, "little"))
            m.set_memory_block(TABLE["_request_id"], b"\x34\x12")
            left = run("_new_instance")
            out = (
                f"instance {seed:08x} {bytes(m.memory[TABLE['_instance'] : TABLE['_instance'] + 33])!r} id {word(TABLE['_request_id'])} "
                f"state {bytes(m.memory[TABLE['_random_state'] : TABLE['_random_state'] + 4]).hex()} sp{left}"
            )
    except AssertionError as error:
        out = "assert " + str(error)[:60]
    print(step, out, flush=True)
