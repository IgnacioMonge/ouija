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
