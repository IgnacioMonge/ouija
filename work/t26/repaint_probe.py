"""T-26 repaint audit: VRAM writes, bytes that change, kT and XFS reads per UI event.

Read-only: loads the build artifacts through the tools/test_ui.py helpers.
Usage: python work/t26/repaint_probe.py <repo-root> [build-subdir]
repaint-t25.txt: T-25 native build (build/native before T-26); repaint-t26.txt: T-26 native build.
"""

import collections
import sys
from pathlib import Path

ROOT = Path(sys.argv[1])
sys.path.insert(0, str(ROOT / "tools"))
import test_ui as T  # noqa: E402

if len(sys.argv) > 2:  # e.g. build/native
    T.BUILD = ROOT / sys.argv[2]
    T.TABLE = T.symbols(T.BUILD / "OuijaZX.map")
TABLE = T.TABLE


def machine_setup():
    m = T.z80.Z80Machine()
    m.set_memory_block(
        TABLE["__crt_org_code"], (T.BUILD / "OuijaZX_CODE.bin").read_bytes()
    )
    m.set_breakpoint(0x1003)
    m.history_rows = {}
    m.history_reads = m.history_writes = m.history_fail_at = 0
    m.set_breakpoint(TABLE["_history_read"])
    m.set_breakpoint(TABLE["_history_write"])
    m.set_memory_block(TABLE["_history_init"], b"\x2e\x01\xc9")
    m.set_memory_block(
        TABLE["_net_send_message"], b"\xc1" + b"\x33" * 5 + b"\xc5\x2e\x01\xc9"
    )
    m.set_memory_block(TABLE["_net_set_favorite"], b"\xc1\xd1\xc5\x2e\x01\xc9")
    m.set_memory_block(TABLE["_net_set_blocked"], b"\xc1\xd1\xc5\x2e\x01\xc9")
    m.set_memory_block(TABLE["_net_set_state"], b"\x2e\x01\xc9")
    for symbol in ("_net_cancel_send", "_net_close", "_net_forget", "_frame_wait"):
        m.set_memory_block(TABLE[symbol], b"\xc9")
    m.set_memory_block(TABLE["_net_poll"], b"\x21\x00\x21\x34\xc9")
    m.set_memory_block(TABLE["_net_connect"], b"\x21\x01\x21\x34\xc9")
    return m


m = machine_setup()
log = []
ticks_used = [0]
_call = T.call


def timed_call(machine, name, arg=0, **kw):
    _call(machine, name, arg, **kw)
    ticks_used[0] += 5_000_000 - machine.ticks_to_stop


T.call = timed_call


def record(address, value):
    log.append((address, m.memory[address], value))
    m.memory[address] = value


m.mark_addrs(0x4000, 0x1B00, m.WRITE_MARK)
m.set_write_callback(record)
T.call(m, "_app_init")
T.ready(m)
T.peer(m, 0, "Ada_lab", favorite=1)
T.peer(m, 1, "Ben_lab", state=1)
T.peer(m, 2, "Carla_lab", state=2)
seq = 1
for n in range(18):  # Ada's chat scrolls: more rows than the 15 visible
    T.receive(m, 0, seq, f"Line {n:02} from Ada, filler text to fill the row.")
    seq += 1
T.clock(m, 12, 34, 0)
for _ in range(300):
    T.call(m, "_ui_tick")  # notices expire

results = []


def region(address):
    if address >= 0x5800:
        return "attr r%02d" % ((address - 0x5800) // 32)
    y = ((address >> 5) & 0xC0) | ((address >> 2) & 0x38) | ((address >> 8) & 7)
    return "pix  r%02d" % (y // 8)


def event(label, action):
    log.clear()
    ticks_used[0] = 0
    reads = m.history_reads
    action()
    reads = m.history_reads - reads
    first = {}
    for address, old, _ in log:
        first.setdefault(address, old)
    final = {address: m.memory[address] for address in first}
    changed = sum(1 for a in first if final[a] != first[a])
    noop = sum(1 for _, old, new in log if old == new)
    waste_rows = collections.Counter(region(a) for a in first if final[a] == first[a])
    results.append((label, len(log), len(first), changed, noop, waste_rows, ticks_used[0], reads))


def key(value):
    return lambda: T.key(m, value)


def ticks(n):
    return lambda: [T.call(m, "_ui_tick") for _ in range(n)]


# Text entry
event("type char at end", key("H"))
event("type 2nd char", key("i"))
event("cursor left", key(8))
event("insert mid", key("X"))
event("delete mid", key(12))
event("cursor right", key(9))
for ch in " there":
    T.key(m, ch)
event("send (Enter)", key(13))
event("ACK", lambda: T.receipt(m, 0, 1))
# Chat
event(
    "receive in open chat",
    lambda: T.receive(m, 0, 100, "Incoming line while chatting."),
)
event("scroll up 1", key(128))
event("scroll up 1 again", key(128))
event("scroll down 1", key(129))
event("LIVE (SS+E)", key(130))
# Contacts
event("select next contact", key(10))
event("select back", key(11))
event("receive background", lambda: T.receive(m, 1, 200, "Ping from Ben."))
event("presence change bg", lambda: T.peer_state(m, 2, 0))
event("envelope blink 25 ticks", ticks(25))
event("clock minute", lambda: T.clock(m, 12, 35, 0))
# Notices
event(
    "notify + slide 8 ticks",
    lambda: (
        T.call(m, "_ui_notify", 0x2600)
        if m.set_memory_block(0x2600, b"Message from Ada_lab\0") is None
        else None,
        ticks(8)(),
    ),
)
event("notice expiry 250 ticks", ticks(250))
# Menu
event("menu open (EDIT)", key(7))
event("menu tab right", key("8"))
event("menu item down", key("6"))
event("menu close (BREAK)", key(3))
event("ADDFAV via menu", lambda: T.menu_choose(m, 1, 0))
event("FAVS via menu", lambda: T.menu_choose(m, 1, 4))
event("ALL via menu", lambda: T.menu_choose(m, 1, 4))
# Themes
for theme in (2, 3, 4, 1):
    event(
        f"theme -> {theme} (ui_key)",
        (lambda t: lambda: T.call(m, "_ui_key", ord(str(t))))(theme),
    )
event("theme -> 2 via menu", lambda: T.menu_choose(m, 2, 1))
event("same theme again", lambda: T.call(m, "_ui_key", ord("2")))
event("ui_render(UI_ALL) same theme", lambda: T.call(m, "_ui_render", 16))

print(f"{'event':30} {'writes':>7} {'changed':>7} {'waste%':>6} {'kT':>6} {'xfs':>4}  top no-change regions")
for label, writes, addrs, changed, noop, waste_rows, used, reads in results:
    waste = 100 * (writes - changed) / writes if writes else 0
    top = ", ".join(f"{r}:{n}" for r, n in waste_rows.most_common(4))
    print(f"{label:30} {writes:7} {changed:7} {waste:6.0f} {used / 1000:6.0f} {reads:4}  {top}")
