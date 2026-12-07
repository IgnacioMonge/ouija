"""Extra render timings the stock tools/bench_render.py does not sample (review scratch).

Same fixture as bench_render: linked client, XFS/network stubbed, CPU T-states only,
no ULA contention. Prints JSON: t_states and the SHA256 of the 6912 screen bytes.
"""

import hashlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from test_ui import TABLE, call, key, link, peer, ready, receive, receipt, stubbed_client  # noqa: E402

UI_ALL, UI_CHAT = 16, 4
# Sixteen rows that share almost nothing column by column, unlike bench_render's.
LINES = (
    "Hi! Are you there?", "Yes, just got home.", "Did the cartridge arrive today or not",
    "It did. Flashed 1.4 and it boots fine", "Great - try the LAN build tonight?",
    "OK", "Which STUN server do I point it at", "192.168.0.211 port 3478, same as mine",
    "Connected. I can see you in the lobby!", "Sending a long one to test the wrap",
    "ZX Spectrum 48K with 64 columns, wow", "The scroll is smooth on my CRT too",
    "brb", "Back. Did you see the new theme?", "ALTOX looks best with the green ink",
    "Agreed, keeping it. Talk tomorrow, bye!",
)


def measure():
    m = stubbed_client()
    results = {}

    def sample(name, fn, *args):
        fn(m, *args)
        results[name] = {
            "t_states": 5_000_000 - m.ticks_to_stop,
            "screen_sha256": hashlib.sha256(m.memory[0x4000:0x5B00]).hexdigest(),
            "cache_sha256": hashlib.sha256(
                m.memory[TABLE["_chat_cache"] : TABLE["_chat_cache"] + 12 * 43]
            ).hexdigest(),
        }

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
    for seq in range(1, 17):
        receive(m, 1, seq, LINES[seq - 1])

    # One received row of 40 body columns, and a 120-character message (several rows at once).
    sample("receive_full_row", receive, 0, 17, "ABCDEFGHIJKLMNOPQRSTUVWXYZ")
    sample(
        "receive_3_rows",
        receive,
        0,
        18,
        "The quick brown fox jumps over the lazy dog " * 2
        + "and again over the lazy dog ok",
    )
    # Send one message and acknowledge it: a one-character change on a drawn row.
    for ch in "hello":
        key(m, ch)
    sample("send_enter", call, "_app_key", 13)
    sample("ack_marker", receipt, 0, 1)
    # Whole chat panel repaints.
    sample("repaint_all", call, "_ui_render", UI_ALL)
    sample("repaint_chat_same", call, "_ui_render", UI_CHAT)
    # Room switch between two full chats: BREAK, move to the contact, ENTER.
    def goto(slot):
        call(m, "_app_key", 3)
        for k in (10,) * 16 + (11,) * 16:
            if m.memory[TABLE["_selected"]] == slot:
                break
            call(m, "_app_key", k)
        assert m.memory[TABLE["_selected"]] == slot

    goto(1)
    call(m, "_app_key", 13)  # a request: the chat opens when the link comes up
    link(m, 1)
    assert m.memory[TABLE["_view"]] == 1
    goto(0)
    sample("room_switch_to_0", call, "_app_key", 13)
    goto(1)
    sample("room_switch_to_1", call, "_app_key", 13)
    assert m.memory[TABLE["_view"]] == 1 and not m.memory[TABLE["_roster_focus"]]
    for _ in range(2):
        call(m, "_app_key", 128)
    sample("older_distinct", call, "_app_key", 128)
    sample("newer_distinct", call, "_app_key", 129)
    for _ in range(2):
        call(m, "_app_key", 129)
    # Raw scroll kernels on the live screen; the panel is repainted after each.
    for name, routine, arg in (
        ("smz_up_1", "_scroll_main_zone", 1),
        ("smz_up_3", "_scroll_main_zone", 3),
        ("smz_down_1", "_scroll_main_zone", 0),
        ("lobby_up", "_scroll_lobby_pixels", 1),
        ("lobby_down", "_scroll_lobby_pixels", 0),
    ):
        sample(name, call, routine, arg)
        call(m, "_ui_render", UI_ALL)
    # Glyph kernel paths: row-cache hit and miss, glyph and space, both nibbles.
    for label, ch in (("glyph", "W"), ("space", " ")):
        for col in (4, 5):
            m.memory[TABLE["_g_ps64_col"]] = col
            m.memory[TABLE["_g_ps64_y"]] = 20
            call(m, "_print_str64_char", ord("X"))
            sample(f"{label}_hit_col_{col}", call, "_print_str64_char", ord(ch))
            call(m, "_ui_reset_cache")
            sample(f"{label}_miss_col_{col}", call, "_print_str64_char", ord(ch))
    call(m, "_ui_render", UI_ALL)
    return results


if __name__ == "__main__":
    print(json.dumps(measure(), indent=2))
