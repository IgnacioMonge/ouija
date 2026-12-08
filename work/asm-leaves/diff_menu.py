"""Drive the bottom menu, the notices, the themes and the panels' context bar; one hash per step."""

import hashlib, random, sys

sys.path.insert(0, "tools")
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import seed_foreign, state
from test_ui import TABLE, call, clock, key, link, peer, ready, receive, stubbed_client

m = stubbed_client()
seed_foreign(m)
call(m, "_app_init")
ready(m)
names = (
    "Marion",
    "Zoe",
    "FELISSA_LONG",
    "adA_Lab",
    "Daniel",
    "Max",
    "Alberto",
    "Pablo",
)
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot % 5 == 0))
for slot in (1, 3):
    receive(m, slot, 1, "Unread")
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[TABLE[sym] + int(off)] = int(val)
rng = random.Random(20261213)
# What the interface keeps besides the screen. The palette is a pointer: its distance to the table is what compares.
STATICS = (
    ("_notif_buf", 41),
    ("_ask_on", 1),
    ("_notif_slide_len", 1),
    ("_notif_slide_pos", 1),
    ("_notif_timeout", 1),
    ("_idle_hint", 1),
    ("_input_from", 1),
    ("_input_to", 1),
    ("_caret_ticks", 1),
    ("_dirty_row", 1),
    ("_dirty_mark", 2),
    ("_current_theme", 1),
    ("_ui_menu_visible", 1),
    ("_ui_menu_focus", 1),
    ("_ui_menu_item", 1),
    ("_blink_on", 1),
    ("_blink_ticks", 1),
    ("_notice_glyph", 1),
    ("_input_window", 1),
    ("_input_break", 1),
    ("_lobby_top", 1),
    ("_app_facts", 16),
    ("_ui_c", 194),
    ("consumed_row_df", 2),  # the confirmation keys the menu took from the keyboard reader
)
RESET = ("_blink_ticks", "_caret_ticks", "_input_window", "_input_break", "_lobby_top", "_input_from", "_input_to",
         "_notif_timeout", "_notif_slide_len", "_notif_slide_pos", "_ask_on", "_idle_hint", "_notice_glyph", "_notif_buf",
         "_current_theme", "_blink_on", "_dirty_row", "_palette")
NOTICES = (
    "",
    "A",
    "Saved",
    "Zoe wants to chat",
    "Zoe",
    "Marion",
    "x" * 39,
    "y" * 40,
    "z" * 41,
    "w" * 90,
    "Message not delivered",
    "Zoe wants to chat with you now, answer Y or N",
    "lower UPPER 123 !?",
)
MENU_KEYS = (
    7,
    3,
    27,
    32,
    13,
    8,
    9,
    10,
    11,
    53,
    54,
    55,
    56,
    0x81,
    0x82,
    0x83,
    0x84,
    65,
    0,
    255,
    49,
    12,
)


def shot(tag, extra=""):
    h = hashlib.sha256()
    for symbol, size in STATICS:
        h.update(bytes(m.memory[TABLE[symbol] : TABLE[symbol] + size]))
    at = TABLE["_palette"]
    h.update(
        (
            (m.memory[at] | m.memory[at + 1] << 8) - TABLE["_v40_palettes"] & 0xFFFF
        ).to_bytes(2, "little")
    )
    h.update(bytes(m.memory[0x5C48:0x5C49]))
    print(
        tag,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        h.hexdigest()[:12],
        state(m),
        m.memory[TABLE["_app_facts"] + 3],
        extra,
        flush=True,
    )
    # The keyboard reader lets go of the keys the menu took: each step shows only its own.
    m.set_memory_block(TABLE["consumed_row_df"], bytes(2))


def notice():
    if rng.random() < 0.25:
        return rng.randrange(1, 0x5B)  # a reference to the message table
    m.set_memory_block(0x2300, rng.choice(NOTICES).encode("ascii") + b"\0")
    return 0x2300


def walk():
    """The keys of one whole choice: open, a group, its list, an action."""
    keys = [] if m.memory[TABLE["_ui_menu_visible"]] else [7]
    keys += [rng.choice((9, "8"))] * rng.randrange(6) + [13] + [rng.choice((10, "6"))] * rng.randrange(5)
    return keys + [13] * (rng.random() < 0.9)


def direct(k):
    call(m, "_ui_menu_key", ord(k) if isinstance(k, str) else k)
    got = f"{m.hl & 255},"
    for _ in range(8):
        call(m, "_taboption_tick")
    return got


shot("start")
for step in range(int(sys.argv[1])):
    act, extra = rng.randrange(20), ""
    try:
        if act == 0:
            for _ in range(rng.randrange(1, 7)):
                key(m, rng.choice((7, 8, 9, 10, 11, "5", "6", "7", "8", 13, 13, 8, 9)), raw=True)
        elif act < 3:  # a whole choice through the application, which obeys it: states, lists, themes and panels
            for k in walk():
                key(m, k, raw=True)
        elif act == 3:
            for _ in range(rng.randrange(1, 4)):
                extra += direct(rng.choice(MENU_KEYS))
        elif act == 4:  # the same choice asked of the menu alone: what it answers is the action
            for k in walk():
                extra += direct(k)
        elif act == 5:
            call(m, "_ui_notify", notice())
        elif act == 6:
            call(m, "_ui_notify_now", notice())
        elif act == 7:
            call(m, "_ui_request", notice())
        elif act == 8:
            call(m, "_ui_ask", rng.randrange(2))
        elif act == 9:
            call(
                m,
                "_ui_key",
                rng.choice(
                    (48, 49, 50, 51, 52, 53, 49, 50, 51, 52, rng.randrange(256))
                ),
            )
        elif act < 12:
            for _ in range(rng.choice((1, 3, 20, 60, 130, 260))):
                call(m, "_ui_tick")
        elif act == 12:
            call(m, "_ui_render", rng.choice((1, 2, 4, 8, 16, 32, 64, 10, 12, 127)))
        elif act == 13:
            call(m, "_ui_input_dirty", rng.randrange(256))
            call(m, "_ui_render", 8)
        elif act == 14:
            call(m, "_ui_menu_shown")
            extra += f"shown{m.hl & 255},"
            if rng.random() < 0.5:
                call(m, "_ui_menu_hide")
        elif act == 15:
            key(m, 3, raw=True)
            for _ in range(rng.randrange(1, 5)):
                key(m, rng.choice((10, 11)), raw=True)
            key(m, 13, raw=True)
            if m.memory[TABLE["_selected"]] < len(names):
                link(m, m.memory[TABLE["_selected"]])
        elif act == 16:
            for ch in rng.choice(
                (
                    "hello",
                    "A much longer line that fills more than one window of the editor, twice over",
                    "ok",
                )
            ):
                key(m, ch, raw=True)
            if rng.random() < 0.5:
                key(m, 13, raw=True)
        elif act == 17:
            slot = rng.randrange(len(names))
            receive(m, slot, rng.randrange(2, 60000), rng.choice(NOTICES[2:9]))
        elif act == 18:
            if rng.random() < 0.15:
                for symbol in RESET:  # whatever they held, ui_init leaves each as at power-on
                    m.memory[TABLE[symbol]] = rng.randrange(256)
                call(m, "_ui_init")
                shot(f"{step}:init")
                call(m, "_ui_render", 16)
            else:
                clock(m, rng.randrange(24), rng.randrange(60), rng.randrange(60))
        else:
            m.memory[TABLE["_app_facts"]] = rng.randrange(2)
            m.memory[TABLE["_app_facts"] + 9] = rng.randrange(7)
            call(m, "_ui_render", rng.choice((4, 16)))
    except AssertionError as error:
        extra += "assert " + str(error)[:50]
    for _ in range(rng.randrange(0, 14)):
        call(m, "_ui_tick")
    shot(f"{step}:{act}", extra)
