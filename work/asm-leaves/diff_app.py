"""Drive the application's key handlers and lobby news on the linked client; one line per step.
The network, the saved lists and the beeper are Python stubs: each logs its call and arguments and returns with BC, DE and A
scrambled, as C code may leave them. The lists are scripted, so FRIENDS and BLOCKED have entries to walk and remove.
Each line hashes the screen, the hidden state, the application and interface statics, and the calls the stubs saw."""

import hashlib, os, random, struct, sys

sys.path.insert(0, "tools")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, key, peer, ready, receive, stubbed_client
import z80

# A stub reached from the outermost call returns past the top of memory: SP wraps, as on the Z80.
_sp = z80.Z80Machine.sp
z80.Z80Machine.sp = property(
    _sp.fget, lambda self, value: _sp.fset(self, value & 0xFFFF)
)
m = stubbed_client()
rng = random.Random(20261208)
wire = random.Random(
    7
)  # what the stubs answer: its own sequence, so a changed call count shows in the log
log = []
last_seq = {}  # the last seq each slot received
lists = [
    [],
    [],
]  # serial text of the FRIENDS and BLOCKED entries, by index; None for a free entry
TEXT = 0x2380


def word(at):
    return m.memory[at] | m.memory[at + 1] << 8


def arg(n):
    return m.memory[m.sp + 2 + n]


def answer(value, wide=False):
    """A C callee leaves A, F, BC, DE and the high byte of an 8-bit result as anything."""
    m.hl = value if wide else (value & 0xFF) | 0xC300
    m.bc, m.de, m.af = 0xA55A, 0x5AA5, 0x3CD7


def text(at):
    return bytes(m.memory[at : at + 20]).split(b"\0")[0].decode("latin-1")


def entry():
    l, i = arg(0), arg(1)
    got = lists[l][i] if l < 2 and i < len(lists[l]) else None
    if got:
        m.set_memory_block(TEXT, got.encode() + b"\0")
    log.append(f"e{l},{i}")
    answer(TEXT if got else 0, True)


def remove():
    l, i = arg(0), arg(1)
    r = wire.choice((1, 1, 1, 0, 2))
    if r == 1 and l < 2 and i < len(lists[l]):
        lists[l][i] = None
    log.append(f"rm{l},{i}={r}")
    answer(r)


def setlist(name):
    def act():
        r = wire.choice((1, 1, 1, 0, 2))
        log.append(f"{name}{text(word(m.sp + 2))},{arg(2)}={r}")
        answer(r)

    return act


def logged(name, result=None, fmt=None, wide=False):
    def act():
        log.append(name + (fmt() if fmt else ""))
        answer(result() if callable(result) else result or 0, wide)

    return act


STUBS = {
    "_net_request": (
        logged("req", lambda: wire.choice((1, 1, 0)), lambda: str(m.l)),
        2,
    ),
    "_net_reject": (logged("rej", None, lambda: str(m.l)), 2),
    "_net_close": (logged("close"), 2),
    "_net_forget": (logged("fgt", None, lambda: str(m.l)), 2),
    "_net_block": (logged("blk", None, lambda: str(m.l)), 2),
    "_net_set_state": (
        logged("st", lambda: wire.choice((1, 1, 0)), lambda: str(m.l)),
        2,
    ),
    "_net_hold": (
        logged("hold", lambda: wire.choice((0, 0, 0, 1, 2)), lambda: str(m.l)),
        2,
    ),
    "_net_cancel_send": (logged("cancel"), 2),
    "_net_send_message": (
        logged(
            "send",
            lambda: wire.choice((1, 1, 1, 0)),
            lambda: f"{arg(0)},{word(m.sp + 3)},{text(word(m.sp + 5))}",
        ),
        7,
    ),
    "_net_connect": (logged("connect"), 2),
    "_net_identify": (logged("id", 0x2400, wide=True), 2),
    "_sound_play": (logged("snd", None, lambda: str(m.l)), 2),
    "_saved_entry": (entry, 4),
    "_saved_remove": (remove, 4),
    "_saved_set_favorite": (setlist("fav"), 5),
    "_saved_set_blocked": (setlist("blo"), 5),
    "_saved_save_config": (
        logged(
            "cfg",
            lambda: wire.choice((1, 1, 0)),
            lambda: bytes(m.memory[m.hl : m.hl + 5]).hex(),
        ),
        2,
    ),
}
m.sdk_stubs = {}
for name, stub in STUBS.items():
    m.sdk_stubs[TABLE[name]] = stub
    m.set_breakpoint(TABLE[name])
m.set_memory_block(0x2400, b"0123456789abcdef\0")


def notice(address, value):
    """Each new notice, even one that a later notice replaces before the line is read, and whether it slides in."""
    m.memory[address] = value
    if address == TABLE["_notif_slide_len"]:
        log.append("n%d%s" % (value, text(TABLE["_notif_buf"])[:3]))
    elif value:  # a notice shown at once
        log.append("p%d" % value)


m.mark_addrs(TABLE["_notif_slide_len"], 1, m.WRITE_MARK)
m.mark_addrs(TABLE["_notif_slide_pos"], 1, m.WRITE_MARK)
m.set_write_callback(notice)

call(m, "_app_init")
ready(m)
NAMES = (
    "Marion",
    "Zoe",
    "FELISSA_LONG",
    "adA_Lab",
    "Daniel",
    "Max",
    "Alberto",
    "Pablo",
    "Carla",
    "Oona",
)
for slot, name in enumerate(NAMES):
    peer(m, slot, name, slot % 3, int(slot % 4 == 0))
for slot in (1, 3, 6):
    receive(m, slot, 1, "Unread")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)

STATICS = (
    ("_app_facts", 16),
    ("_confirm_disconnect", 1),
    ("_menu_contact_lost", 1),
    ("_last_unread", 1),
    ("_prev_view", 1),
    ("_lobby_synced", 1),
    ("_pending", 1),
    ("_clock_ticks", 1),
    ("_notif_buf", 41),
    ("_ask_on", 1),
    ("_ui_menu_visible", 1),
    ("_ui_menu_focus", 1),
    ("_ui_menu_item", 1),
    ("_current_theme", 1),
    ("_mask", 1),
    ("consumed_row_df", 2),
    ("_utc_hours", 1),
    ("_notif_slide_pos", 1),
    ("_notif_slide_len", 1),
    ("_notif_timeout", 1),
    ("_pending_id", 2),
    ("_pending_ticks", 2),
    ("_pending_contact", 1),
    ("_pending_row", 1),
    ("_receiving", 48),
)
KEYS = (
    3,
    27,
    6,
    7,
    8,
    9,
    10,
    11,
    13,
    13,
    128,
    129,
    130,
    131,
    132,
    133,
    134,
    134,
    "y",
    "Y",
    "n",
    "N",
    "a",
    "z",
    " ",
    12,
    5,
    4,
    0,
    200,
    "q",  # q and f differ from y and n in one bit: a wrong case-fold mask would take them for an answer
    "F",
    "Q",
    "f",
    "x",
    "9",
    "Y",
    "n",
)


def serial(slot):
    return f"{slot + 10:016x}"


def shot(tag):
    h = hashlib.sha256()
    for symbol, size in STATICS:
        h.update(bytes(m.memory[TABLE[symbol] : TABLE[symbol] + size]))
    print(
        tag,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        h.hexdigest()[:12],
        state(m),
        hashlib.sha256(" ".join(log).encode()).hexdigest()[:8],
        len(log),
        flush=True,
    )
    log.clear()
    m.set_memory_block(TABLE["consumed_row_df"], bytes(2))


def walk():
    keys = [] if m.memory[TABLE["_ui_menu_visible"]] else [7]
    keys += (
        [rng.choice((9, 8))] * rng.randrange(6)
        + [13]
        + [rng.choice((10, 11))] * rng.randrange(5)
    )
    return keys + [13] * (rng.random() < 0.9)


def slot():
    return rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 127, 128, 200))


def lobby():
    """One lobby reply: who it lists, renamed or not, then the rows it left out go or stay."""
    call(m, "_peer_list_begin")
    for s in range(12):
        if rng.random() < 0.75:
            m.set_memory_block(0x2200, serial(s).encode() + b"\0")
            name = (
                NAMES[s]
                if s < len(NAMES) and rng.random() < 0.8
                else rng.choice(("Newname", "", "Q", "Zoe"))
            )
            m.set_memory_block(0x2220, name.encode() + b"\0")
            m.set_memory_block(
                TABLE["_saved_is_favorite"],
                bytes((0x2E, int(rng.random() < 0.2), 0xC9)),
            )
            call(
                m,
                "_app_peer",
                stack_args=struct.pack(
                    "<HHB",
                    0x2200,
                    0x2220 if rng.random() < 0.9 else 0,
                    rng.choice((1, 1, 0)),
                ),
            )
    call(m, "_app_lobby_complete")
    call(m, "_app_flush")


for l in (0, 1):
    lists[l] = [serial(rng.randrange(14)) for _ in range(5)]
shot("start")
for step in range(int(sys.argv[1])):
    act = rng.randrange(31)
    try:
        if act < 7:
            for _ in range(rng.randrange(1, 5)):
                key(m, rng.choice(KEYS), raw=True)
        elif act < 9:
            for k in walk():
                key(m, k, raw=True)
        elif act < 11:
            call(m, "_app_request", slot())
            if rng.random() < 0.5:
                call(m, "_app_key", 10 if rng.random() < 0.5 else 11)
        elif act == 11:
            call(m, "_app_request_gone", slot())
        elif act == 12:
            lobby()
        elif act == 13:
            favorites = [i for i in range(12) if m.memory[TABLE["_facts"] + i] & 16]
            if (
                favorites and rng.random() < 0.4
            ):  # a favorite may come back online and chime
                s = rng.choice(favorites)
            else:
                s = rng.choice((*range(12), 127, 128, 200))
            call(
                m,
                "_app_peer_state",
                stack_args=bytes(
                    (s, rng.choice((0, 1, 2, 3)), rng.choice((0, 1, 1, 2)))
                ),
            )
            call(m, "_app_flush")
        elif act == 14:
            s = rng.randrange(12)
            call(m, "_app_link_allowed", s)
            if m.l:
                call(m, "_app_linked", s)
        elif act == 15:
            if rng.random() < 0.5:
                call(m, "_app_disconnect", rng.choice((0, 4, 0x2300)))
            else:
                call(m, "_app_ready", 0x2400)
        elif act == 16:
            s = rng.randrange(12)
            call(m, "_app_link_allowed", s)
            if m.l:
                m.set_memory_block(
                    0x2200,
                    rng.choice((b"Hi", b"A longer message for the chat", b"ok"))
                    + b"\0",
                )
                # resume the message under way, or one older, newer or the same but for the high byte
                seq = last_seq.get(s, 1)
                seq = rng.choice(
                    (0, 1, 2, 3, 5, 8, 255, 256, 511, 512, 65535, seq, seq, seq)
                    + tuple((seq + d) & 0xFFFF for d in (-1, 1, -256, 256))
                )
                last_seq[s] = seq
                if (
                    rng.random() < 0.3
                ):  # the history fails part way: the message stays under way
                    m.history_fail_at = m.history_writes + rng.randrange(1, 3)
                call(m, "_app_receive", stack_args=struct.pack("<BHH", s, seq, 0x2200))
                m.history_fail_at = 0
        elif act == 17:
            call(
                m,
                "_app_action",
                rng.choice((1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 11, 12, 0, 13)),
            )
        elif (
            act == 18
        ):  # FRIENDS and BLOCKED as the files hold them: entries, free ones, contacts known or not
            for l in (0, 1):
                lists[l] = [
                    rng.choice(
                        (serial(rng.randrange(14)), None, None, "00000000000000ff")
                    )
                    for _ in range(rng.choice((0, 1, 3, 8, 32)))
                ]
        elif act == 19:
            for _ in range(rng.randrange(1, 40)):
                call(m, "_app_tick")
                call(m, "_ui_tick")
        elif act == 20:
            m.memory[TABLE["_app_facts"] + 15] = rng.randrange(
                2
            )  # cfg_dirty, as an earlier change leaves it
            m.memory[TABLE["_app_facts"] + 11] = rng.choice(
                (0, 1, 13, 14, 0xF4, 0xF5, 0x80, 0x7F)
            )
            m.memory[TABLE["_app_facts"] + 12] = rng.randrange(8)
            m.memory[TABLE["_app_facts"] + 13] = rng.randrange(8)
        elif act == 21:
            call(
                m,
                "_app_time",
                stack_args=bytes(
                    (rng.choice((0, 5, 23, 24)), rng.randrange(61), rng.randrange(61))
                ),
            )
        elif act == 22:
            for ch in rng.choice(
                (
                    "hello",
                    "A much longer line that fills more than one window of the editor",
                    "ok",
                )
            ):
                key(m, ch, raw=True)
            key(m, rng.choice((13, 8, 9, 12)), raw=True)
        elif (
            act < 26
        ):  # a CONFIG session: SETTINGS, then its tabs to SOUNDS, FRIENDS and BLOCKED
            call(m, "_app_action", 10)
            for _ in range(rng.randrange(5)):
                key(m, rng.choice((9, 9, 8, 6)), raw=True)
            for _ in range(rng.randrange(1, 9)):
                key(
                    m,
                    rng.choice((10, 10, 11, 13, 13, 13, 6, 8, 9, 3, 27, 7, "y")),
                    raw=True,
                )
        elif (
            act < 29
        ):  # a send from an open chat: pending, partial, a failed save or transmit, the id wrapping
            s = rng.randrange(12)
            call(m, "_app_link_allowed", s)
            if m.l:
                facts = TABLE["_app_facts"]
                m.memory[facts + 1] = m.memory[facts + 2] = s
                m.memory[facts + 3] = m.memory[facts + 10] = 0
                if rng.random() < 0.2:
                    m.set_memory_block(
                        TABLE["_next_id"],
                        rng.choice((0xFFFF, 0xFFFE)).to_bytes(2, "little"),
                    )
                if rng.random() < 0.3:
                    m.history_fail_at = m.history_writes + rng.randrange(1, 4)
                for ch in rng.choice(
                    (
                        "hi",
                        "ok",
                        "A message long enough to take two rows of the chat window, and more",
                    )
                ):
                    key(m, ch, raw=True)
                key(m, 13, raw=True)
                if rng.random() < 0.5:
                    m.set_memory_block(
                        0x2200,
                        rng.choice(
                            (
                                b"Back",
                                b"A reply that is long enough to wrap onto a second row",
                            )
                        )
                        + b"\0",
                    )
                    call(
                        m,
                        "_app_receive",
                        stack_args=struct.pack(
                            "<BHH", s, rng.choice((1, 2, 3, 300)), 0x2200
                        ),
                    )
                m.history_fail_at = 0
        elif act == 29:
            seq = word(TABLE["_pending_id"])
            call(
                m,
                "_app_receipt",
                stack_args=struct.pack(
                    "<BH",
                    rng.choice((m.memory[TABLE["_pending_contact"]], 0, 1)),
                    rng.choice((seq, seq, (seq + 1) & 0xFFFF, 0)),
                ),
            )
            if rng.random() < 0.3:
                call(m, "_app_send_failed", rng.choice((0, 10)))
        else:
            call(m, "_contacts_local_state", rng.randrange(3))
            m.memory[TABLE["_app_facts"] + 10] = rng.randrange(3)  # roster_focus
    except AssertionError as error:
        log.append("assert " + str(error)[:50])
    shot(f"{step}:{act}")
