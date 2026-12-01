"""Time linked 48K rendering paths and fingerprint the resulting 6912 screen bytes."""
import hashlib
import json
from build import sha256
from test_ui import BUILD, TABLE, call, key, peer, ready, receive, stubbed_client


def measure():
    """Use the linked app with the test fixture's XFS/network stubs (CPU cycles only)."""
    manifest = json.loads((BUILD / "build.json").read_bytes())
    for name in ("OuijaZX_CODE.bin", "OuijaZX.map"):
        assert sha256(BUILD / name) == manifest["artifact_sha256"][name], ("stale build", name)
    m = stubbed_client()
    results = {}

    def sample(name, fn, *args):
        reads = m.history_reads
        fn(m, *args)
        results[name] = {
            "t_states": 5_000_000 - m.ticks_to_stop,
            "history_reads": m.history_reads - reads,
            "screen_sha256": hashlib.sha256(m.memory[0x4000:0x5B00]).hexdigest(),
        }

    call(m, "_app_init")
    ready(m)
    names = ("Marion", "Zoe", "FELISSA", "adA_Lab", "Daniel", "Max",
             "Alberto", "Pablo", "Carla", "Oona", "Guillermo", "Sam",
             "Nuria", "Yolanda", "Gema", "Ben")
    for slot, name in enumerate(names):
        peer(m, slot, name, slot % 3, int(slot % 5 == 0))
    key(m, 13)
    for seq in range(1, 17):
        receive(m, 0, seq, f"Message {seq:02d} for the scroll test")
    sample("chat_older", call, "_app_key", 128)
    sample("chat_newer", call, "_app_key", 129)
    sample("chat_receive", receive, 0, 17, "A new line in the active chat")
    sample("draft_letter", call, "_app_key", ord("a"))
    sample("contact_next", call, "_app_key", 10)
    for _ in range(10):
        key(m, 10)
    sample("contacts_scroll_down", call, "_app_key", 10)
    for _ in range(11):
        key(m, 11)
    sample("contacts_scroll_up", call, "_app_key", 11)

    for theme in (2, 3, 4, 1):
        sample(f"theme_{theme}", call, "_ui_key", ord(str(theme)))
        assert m.memory[TABLE["_current_theme"]] == theme
        assert results[f"theme_{theme}"]["history_reads"] == 0

    for col in (4, 5):
        m.memory[TABLE["_g_ps64_col"]] = col
        m.memory[TABLE["_g_ps64_y"]] = 20
        call(m, "_print_str64_char", ord("X"))
        sample(f"glyph_col_{col}", call, "_print_str64_char", ord("W"))

    for label in ("blink_quiet", "blink_unread_request"):
        if label == "blink_unread_request":
            receive(m, 1, 1, "Unread")
            call(m, "_app_request", 2)
        # Finish the notice and time the actual phase change with twelve visible rows.
        for _ in range(250):
            call(m, "_ui_tick")
        while m.memory[TABLE["_blink_ticks"]] != 24:
            call(m, "_ui_tick")
        sample(label, call, "_ui_tick")
    return results


if __name__ == "__main__":
    print(json.dumps(measure(), indent=2))
