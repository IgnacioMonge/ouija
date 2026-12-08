"""Welcome, connection phases and the lobby without an open chat; one screen hash per step."""
import hashlib, sys
sys.path.insert(0, "tools")
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import state
from test_ui import TABLE, call, clock, key, peer, ready, receive, stubbed_client
m = stubbed_client()
for spec in sys.argv[2:]:
    sym, off, val = spec.split(","); m.memory[TABLE[sym] + int(off)] = int(val)
def shot(tag):
    print(tag, hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16], state(m), flush=True)
call(m, "_app_init"); shot("init")
def identify(): m.hl = 0x2400
m.sdk_stubs = {TABLE["_net_identify"]: (identify, 2)}
m.set_breakpoint(TABLE["_net_identify"])
call(m, "_app_connect"); shot("connect")
for phase in range(1, 5):
    if phase != 1: call(m, "_app_lobby_phase", phase)
    shot(f"phase{phase}")
    for theme in "2341":
        call(m, "_ui_key", ord(theme)); shot(f"phase{phase}-theme{theme}")
    for _ in range(60): call(m, "_ui_tick")
    shot(f"phase{phase}-ticks")
ready(m); shot("ready")
clock(m, 9, 5, 59); shot("clock")
for slot, name in enumerate(("Ada", "Bob_Longname", "C")):
    peer(m, slot, name, slot, int(slot == 0)); shot(f"peer{slot}")
for theme in "2341":
    call(m, "_ui_key", ord(theme)); shot(f"lobby-theme{theme}")
receive(m, 1, 1, "Unread while no chat is open"); shot("unread")
for k in (10, 10, 11, 134, 10, 13, 3):
    key(m, k); shot(f"key{k}")
for _ in range(120): call(m, "_ui_tick")
shot("ticks")
call(m, "_app_disconnect", 0); shot("disconnect")
for theme in "2341":
    call(m, "_ui_key", ord(theme)); shot(f"off-theme{theme}")
# main.c's boot error: clears $5000..$57FF only (the cold block's rows stay), then one ikkle line at row 22.
for text in (b"No cartridge", b"", b"SRAM: 0123456789 abcdefghij ABCDEFGHIJ .,:;!?-+/()", b"W" * 64):
    m.set_memory_block(0x4000, bytes((i * 7 + 3) & 255 for i in range(6912)))
    m.set_memory_block(0x2200, text + b"\0")
    call(m, "_ui_boot_error", 0x2200); shot(f"boot-error{len(text)}")
