"""T-states of one chat scroll step and of the main-loop iteration that carries it (review scratch).

Same fixture as tools/bench_render.py: linked client, XFS/network stubbed, CPU T-states only, no
ULA contention, no ROM interrupt routine. The iteration is main.c's loop body after frame_wait:
app_pump, read_key over a held CAPS SHIFT + 3 (older) or + 4 (newer), app_key, key_down,
net_defer. Run from the repository root after the build: profile_step.py [--labels].
--contention: main's own loop body instead, with the 48K ULA contention model below (off by default).
"""

import bisect
import re
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import test_ui as T  # noqa: E402
from test_ui import TABLE, call, key, peer, ready, receive, stubbed_client  # noqa: E402

DRIVER = 0x1100
WRAP = 100_000  # the z80 package's frame_tick period
CODE = {
    n: int(v, 16)
    for n, v in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+) ; addr,",
        (ROOT / "build/OuijaZX.map").read_text(),
        re.M,
    )
}
LABELS = sorted(
    (a, n) for n, a in CODE.items() if 0x5D00 <= a < 0x10000 and not n.startswith("__")
)
FUNCS = [(a, n) for a, n in LABELS if n.startswith("_")]


def owner(pc, table):
    i = bisect.bisect_right(table, (pc, "\x7f")) - 1
    return table[i][1] if i >= 0 else "low"


def driver():
    """main.c's loop body after frame_wait, as a routine; app_key and net_defer only on a key."""

    def c(op, name):
        return bytes((op,)) + TABLE[name].to_bytes(2, "little")

    return (
        c(0xCD, "_app_pump")
        + c(0xCD, "_read_key")
        + b"\x7d\xb7"
        + c(0xC4, "_app_key")
        + c(0xCD, "_key_down")
        + b"\x7d\xb7"
        + c(0xC4, "_net_defer")
        + b"\xc9"
    )


def held(m, key):
    """CAPS SHIFT (row 0 bit 0) and one more key down, (row, bit): row 3 is 1..5, row 4 is 0..6."""
    row, bit = key

    def port(p):
        if p & 255 != 254:
            return 255
        v = 255
        if not (p >> 8) & 1:
            v &= ~1
        if not (p >> 8) & (1 << row):
            v &= ~(1 << bit)
        return v

    m.port = port
    m.set_input_callback(port)


def profiled(m):
    """test_ui.call of the driver, one instruction at a time: T-states by label and by function."""
    labels, funcs = Counter(), Counter()
    m.set_memory_block(0x1000, b"\xcd" + DRIVER.to_bytes(2, "little"))
    m.pc, m.sp = 0x1000, T.STACK_TOP & 0xFFFF
    m.ix, m.iy = 0x1234, 0x5678
    m.iff1 = m.iff2 = 0
    while True:
        pc, tick = m.pc, m.frame_tick
        m.ticks_to_stop = 1
        events = m.run()
        if events & m._BREAKPOINT_HIT:
            if m.pc in getattr(m, "sdk_stubs", {}):
                action, drop = m.sdk_stubs[m.pc]
                target = int.from_bytes(m.memory[m.sp : m.sp + 2], "little")
                action()
                m.sp += drop
                m.pc = target
                continue
            if m.pc == TABLE["_history_read"]:
                m.history_reads += 1
                m.set_memory_block(0x2300, m.history_rows.get(m.hl, bytes(T.LINE)))
                m.hl = 0x2300
            elif m.pc == TABLE["_history_write"]:
                raise AssertionError("no history write in a scroll")
            else:
                assert m.pc == 0x1003
                break
            m.pc = int.from_bytes(m.memory[m.sp : m.sp + 2], "little")
            m.sp += 2
            continue
        t = m.frame_tick - tick
        t += WRAP if t < 0 else 0
        labels[owner(pc, LABELS)] += t
        funcs[owner(pc, FUNCS)] += t
    return labels, funcs


# --contention: the 48K ULA. INT at frame T 0; from T 14335, 192 lines of 224 T whose first 128 T
# delay each check of a $4000-$7FFF address (and of an I/O cycle on the ULA) by PATTERN[x % 8].
CONTENDED_START, LINE = 14335, 224
PATTERN = (6, 5, 4, 3, 2, 1, 0, 0)
# Frame T when frame_wait returns: IM1 acceptance 13 + the ROM ISR without KEYBOARD 173 + KEYBOARD
# with a key held (hand count, about 900: no ROM here to run it) + di, pop iy, ret 28. Swept: OFFSETS.
OFFSET = 1114
OFFSETS = range(714, 1715, 25)
TO_HALT = (
    17 + 33
)  # call frame_wait, push iy, ld iy, ei: the HALT must start before T 69888


def delay(t):
    t -= CONTENDED_START
    return PATTERN[t % 8] if 0 <= t < 192 * LINE and t % LINE < 128 else 0


def contended(address):
    return 0x4000 <= address < 0x8000


def bus_log(m):
    """Every memory and I/O cycle of m as (io, address, frame_tick): the core calls back 2 T into a
    memory cycle and 3 T into an I/O cycle, for marked addresses."""
    log = []

    def rd(a):
        log.append((0, a, m.frame_tick))
        return m.memory[a]

    def wr(a, n):
        log.append((0, a, m.frame_tick))
        m.memory[a] = n

    port = getattr(
        m, "port", lambda p: 255
    )  # the setters return None, not the old callback

    def inp(p):
        log.append((1, p, m.frame_tick))
        return port(p)

    def outp(p, v):
        log.append((1, p, m.frame_tick))

    m.set_read_callback(rd)
    m.set_write_callback(wr)
    m.set_input_callback(inp)
    m.set_output_callback(outp)
    m.mark_addrs(0, 0x8000, m.READ_MARK | m.WRITE_MARK)
    m.mark_addrs(0x8000, 0x8000, m.READ_MARK | m.WRITE_MARK)

    def stop():
        m.unmark_addrs(0, 0x8000, m.READ_MARK | m.WRITE_MARK)
        m.unmark_addrs(0x8000, 0x8000, m.READ_MARK | m.WRITE_MARK)
        m.set_input_callback(port)
        m.set_output_callback(lambda p, v: None)

    return log, stop


def checks(log, tick, t, first, prefix):
    """The step-relative T of each contention check of one step (Fuse's cycle lists): a memory cycle
    at its start; each internal T after a data access, which keeps that address on the bus (after
    an M1 the bus holds IR: never contended, as I = $3F); I/O as N:1 C:3, C:1 C:3 or C:1 x4."""
    out, end, keep = [], 0, None
    for i, (io, a, at) in enumerate(log):
        start = (at - tick) % WRAP - (3 if io else 2)
        if keep is not None and contended(keep):
            out += range(end, start)
        if io:
            out += (
                ((start, start + 1) if not a & 1 else range(start, start + 4))
                if contended(a)
                else (() if a & 1 else (start + 1,))
            )
            end, keep = start + 4, None
            continue
        m1 = i == 0 or (i == 1 and first in (0xCB, 0xED) and not prefix)
        if contended(a):
            out.append(start)
        end, keep = start + (4 if m1 else 3), None if m1 else a
    if keep is not None and contended(keep):
        out += range(end, t)
    return out


def recorded(m, stop_at):
    """main's loop body from frame_wait's return to its next call, one step at a time: per step its
    T, its contention checks and its label (the same stubs as profiled)."""
    log, stop = bus_log(m)
    steps, prefix = [], False
    m.pc, m.sp = stop_at + 3, T.STACK_TOP & 0xFFFF
    m.ix, m.iy = 0x1234, 0x5678
    m.iff1 = m.iff2 = 0
    while m.pc != stop_at:
        pc, tick, first = m.pc, m.frame_tick, m.memory[m.pc]
        del log[:]
        m.ticks_to_stop = 1
        events = m.run()
        if events & m._BREAKPOINT_HIT:
            if m.pc in getattr(m, "sdk_stubs", {}):
                action, drop = m.sdk_stubs[m.pc]
                target = int.from_bytes(m.memory[m.sp : m.sp + 2], "little")
                action()
                m.sp += drop
                m.pc = target
                continue
            if m.pc == TABLE["_history_read"]:
                m.history_reads += 1
                m.set_memory_block(0x2300, m.history_rows.get(m.hl, bytes(T.LINE)))
                m.hl = 0x2300
            else:
                raise AssertionError(f"breakpoint at {m.pc:04x}")
            m.pc = int.from_bytes(m.memory[m.sp : m.sp + 2], "little")
            m.sp += 2
            continue
        t = (m.frame_tick - tick) % WRAP
        steps.append(
            (
                t,
                checks(log, tick, t, first, prefix),
                owner(pc, LABELS),
                owner(pc, FUNCS),
            )
        )
        prefix = first in (0xDD, 0xFD) and len(log) == 1 and t == 4
    stop()
    return steps


def replay(steps, offset):
    """Contended T of the recorded steps from frame T offset, and the delay by label and function."""
    now, labels, funcs = offset, Counter(), Counter()
    for t, at, label, func in steps:
        d = 0
        for rel in at:
            d += delay(now + rel + d)
        now += t + d
        if d:
            labels[label] += d
            funcs[func] += d
    return now - offset, labels, funcs


def loop_call():
    """main's call to frame_wait in its loop: the second call to it in main."""
    at = TABLE["_main"]
    code = bytes(stubbed_client().memory[at : at + 256])
    fw = b"\xcd" + TABLE["_frame_wait"].to_bytes(2, "little")
    return at + code.index(fw, code.index(fw) + 1)


def selftest():
    """The cycle lists against Fuse's: LDI with both operands on screen, from uncontended code."""
    import z80

    m = z80.Z80Machine()
    log, stop = bus_log(m)
    for code, want in (
        (b"\xed\xa0", [8, 11, 14, 15]),
        (b"\x34", [4, 7, 8]),
        (b"\x18\x00", []),
        (b"\xed\x67", [8, 11, 12, 13, 14, 15]),
        (b"\xdb\xfe", [7, 8]),  # A = $7F: port $7FFE, contended high byte, ULA
    ):
        m.set_memory_block(0x8000, code + bytes(4))
        m.pc, m.hl, m.de, m.bc, m.a = 0x8000, 0x4000, 0x4800, 9, 0x7F
        del log[:]
        tick = m.frame_tick
        m.ticks_to_stop = 1
        m.run()
        got = checks(log, tick, (m.frame_tick - tick) % WRAP, code[0], False)
        assert got == want, (code.hex(), got, want)
    # 64 LDI from $8000, both operands in the pixel area, from the first contended T of a line.
    m.set_memory_block(0x8000, b"\xed\xa0" * 64)
    m.pc, m.hl, m.de, m.bc = 0x8000, 0x4000, 0x4800, 64
    steps = []
    while m.pc < 0x8080:
        del log[:]
        tick = m.frame_tick
        m.ticks_to_stop = 1
        m.run()
        t = (m.frame_tick - tick) % WRAP
        steps.append((t, checks(log, tick, t, 0xED, False), "", ""))
    stop()
    run = [replay(steps[:n], CONTENDED_START + LINE * 10 - 8)[0] for n in range(1, 9)]
    each = [b - a for a, b in zip([0] + run, run)]  # the first hl read lands on x = 0
    print(f"selftest PASS; LDI screen to screen from x = 0 of a pixel line: {each} T")


def contention_main():
    selftest()
    stop_at = loop_call()
    m = fixture()
    m.set_input_callback(lambda p: 255)
    call(m, "__driver")
    print(
        f"## real loop {stop_at + 3:04x}..{stop_at:04x}; frame_wait returns at T {OFFSET} "
        f"(swept {OFFSETS.start}..{OFFSETS.stop - 1}); fits if T + {TO_HALT} <= 69888"
    )
    for label, held_key in (
        ("older 0-1", (3, 2)),
        ("older 1-2", (3, 2)),
        ("newer 2-1", (3, 3)),
        ("newer 1-0", (3, 3)),
        ("up 0-1", (4, 3)),
        ("up 1-2", (4, 3)),
        ("down 2-1", (4, 4)),
        ("down 1-0", (4, 4)),
    ):
        held(m, held_key)
        for kind in ("pressed", "held"):
            steps = recorded(m, stop_at)
            flat = sum(s[0] for s in steps)
            cost, labels, funcs = replay(steps, OFFSET)
            sweep = (
                [replay(steps, o)[0] for o in OFFSETS] if kind == "pressed" else [cost]
            )
            print(
                f"  {label:10s} {kind:7s} {flat:6d} T flat, {cost:6d} T contended (+{cost - flat}), "
                f"sweep {min(sweep)}..{max(sweep)}, margin {69888 - OFFSET - TO_HALT - max(sweep):+d}"
            )
            if kind == "pressed":
                print(
                    "      delay by function:",
                    ", ".join(f"{n} {d}" for n, d in funcs.most_common(6)),
                )
        m.set_input_callback(lambda p: 255)
        call(m, "__driver")


def fixture():
    m = stubbed_client()
    m.set_memory_block(DRIVER, driver())
    TABLE["__driver"] = DRIVER
    call(m, "_app_init")
    ready(m)
    names = (
        "Marion",
        "Zoe",
        "FELISSA",
        "adA_Lab",
        "Daniel",
        "Max",
        "Alberto",
        "Pablo",
        "Carla",
        "Oona",
        "Guillermo",
        "Sam",
        "Nuria",
        "Yolanda",
        "Gema",
        "Ben",
    )
    for slot, name in enumerate(names):
        peer(m, slot, name, slot % 3, int(slot % 5 == 0))
    key(m, 13)
    for seq in range(1, 17):
        receive(m, 0, seq, f"Message {seq:02d} for the scroll test")
    return m


def show(label, hists, top):
    total = sum(hists[0].values())
    print(f"## {label}: {total} T")
    for kind, hist in zip(("label", "function"), hists):
        if top:
            print(f"  by {kind}:")
            for name, t in hist.most_common(top):
                print(f"  {t:8d}  {100 * t / total:5.1f}%  {name}")
    return total


def main():
    top = 40 if "--labels" in sys.argv else 15
    m = fixture()
    m.set_input_callback(lambda p: 255)
    call(m, "__driver")  # settle: no key
    totals = {}
    # Scroll 0 -> 1 -> 2 -> 1 -> 0 of 4: the first and last steps change the footer arrows.
    # CS+3 / CS+4 are keys 128 / 129; in the editor CS+7 / CS+6 (11 / 10) scroll the same way.
    for label, held_key in (
        ("older 0-1", (3, 2)),
        ("older 1-2", (3, 2)),
        ("newer 2-1", (3, 3)),
        ("newer 1-0", (3, 3)),
        ("up 0-1", (4, 3)),
        ("up 1-2", (4, 3)),
        ("down 2-1", (4, 4)),
        ("down 1-0", (4, 4)),
    ):
        held(m, held_key)
        totals[label] = show(f"iteration, key pressed: {label}", profiled(m), top)
        totals[label + " held"] = show(
            f"iteration, key held, no repeat: {label}", profiled(m), 0
        )
        m.set_input_callback(lambda p: 255)
        call(m, "__driver")
    totals["idle"] = show("iteration, no key", profiled(m), 0)
    print("## summary (frame 69888 T)")
    for k, v in totals.items():
        print(f"  {k:28s} {v:7d} T  {69888 - v:+7d}")


if __name__ == "__main__":
    contention_main() if "--contention" in sys.argv else main()
