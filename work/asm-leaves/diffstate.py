"""The state the screen does not show: contact facts, chat states, pending send and the history log."""
import hashlib
from test_ui import TABLE
STATE = (("_facts", 128), ("_hashes", 128), ("_order_clean", 1), ("_seen", 16), ("_known_count", 1), ("_favorites_only", 1),
         ("_names", 1), ("_shown_slot", 1), ("_conversation_states", 72), ("_owners", 12), ("_receiving", 48),
         ("_pending_row", 1), ("_pending_id", 2), ("_pending_contact", 1), ("_next_id", 2))
def state(m):
    h = hashlib.sha256()
    for symbol, size in STATE: h.update(bytes(m.memory[TABLE[symbol]:TABLE[symbol] + size]))
    for key in sorted(getattr(m, "history_rows", {})): h.update(key.to_bytes(2, "little") + m.history_rows[key])
    return h.hexdigest()[:10]
def seed_foreign(m):
    """The differentials stub the network, so the BSS of net.c is zero in all of them, and a mutated address that lands there
    reads an empty string that passes for the real one. Fill it: fixed bytes per symbol, the same in the build compared with.
    All but the local name, which net_name reads for the status bar."""
    import pathlib, random, re
    found = sorted((int(at, 16), name) for name, at in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+) ; addr, \w+, , net_c, bss_compiler", pathlib.Path("build/OuijaZX.map").read_text(), re.M))
    for (at, name), (end, _) in zip(found, found[1:]):
        if name != "_name": m.set_memory_block(at, random.Random(name).randbytes(end - at))
