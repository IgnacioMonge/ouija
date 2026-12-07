"""Storage-level measures on the linked client: T-states (client side only; ROM entries and XFS
cost zero in this simulator), XFS calls and SRAM paging windows."""
import struct, sys, json
sys.path.insert(0, sys.argv[1])
import test_chat_pages as t
import test_ui as ui
BUFFER = t.BUFFER

def ticks(machine):
    return 5_000_000 - machine.ticks_to_stop

def sample(machine, files, fn):
    files.calls.clear(); c0 = machine.sram_copies
    used = fn()
    return {"t": used, "xfs": list(files.calls), "xfs_n": len(files.calls), "windows": machine.sram_copies - c0}

def write(machine, key, text):
    machine.set_memory_block(BUFFER, text.encode() + b"\0")
    ui.call(machine, "_history_write", iff=1, stack_args=struct.pack("<HH", key, BUFFER))
    assert machine.l == 1
    return ticks(machine)

def read(machine, key):
    ui.call(machine, "_history_read", key, iff=1)
    assert machine.hl
    return ticks(machine)

def page(machine, first, n=12, older=False):
    total = 0
    for k in range(first, first + n):
        total += read(machine, k)
    return total

out = {}
row = "> " + "x" * 40
for extra, label in ((16, "mirror"), (0, "xfs_only")):
    m, files, _ = t.client(extra)
    r = {}
    r["first_write_chat0_row0"] = sample(m, files, lambda: write(m, 0, row))
    r["append_row1"] = sample(m, files, lambda: write(m, 1, row))
    for k in range(2, 64): write(m, k, row)
    r["rewrite_marker_row5"] = sample(m, files, lambda: write(m, 5, "+ " + "x" * 40))
    # first write of a chat far in the file: pads with zero records up to the key
    r["first_write_chat3_row0_pads"] = sample(m, files, lambda: write(m, 3 * 64, row))
    t.discard_window(m)
    r["page12_cold_window"] = sample(m, files, lambda: page(m, 40))
    r["page12_again"] = sample(m, files, lambda: page(m, 40))
    t.discard_window(m)
    r["one_row_read"] = sample(m, files, lambda: read(m, 20))
    def older():
        ui.call(m, "_history_expect_older", iff=1)
        return read(m, 19)
    t.discard_window(m); read(m, 30)
    r["scroll_older_one_row"] = sample(m, files, older)
    out[label] = r
# raw memory_copy overhead: 1-byte and 64-byte reads of region 0
m, files, _ = t.client(16)
for n in (1, 64, 121, 3840):
    ui.call(m, "_memory_read", iff=1, stack_args=struct.pack("<BHHH", 0, 0, BUFFER if n < 3000 else 0x8000, n))
    out[f"memory_read_{n}B_t"] = ticks(m)
import collections
for k,v in out.items():
    if isinstance(v,dict):
        for kk,vv in v.items(): print(k, kk, vv["t"], dict(collections.Counter(vv["xfs"])), "windows", vv["windows"])
    else: print(k, v)
