"""T-states of one overlay load on the linked client: the copy-gate mode that copies the whole
slot (0, as before) against the one that copies the overlay's own length (8). Client side only:
the cartridge calls cost nothing in this simulator; the firmware adds 437 T per window.

Usage: python measure-overlay-copy.py <repo>/tools"""
import json, sys
sys.path.insert(0, sys.argv[1])
import test_ui as ui

LIMIT = 5_000_000
machine = ui.z80.Z80Machine()
ui.load_client(machine)
machine.set_breakpoint(0x1003)
ui.stage_client(machine)
ui.call(machine, "_memory_boot")
T = ui.TABLE
out = {}
for index, name in enumerate(("match", "saved", "panels")):
    raw = (ui.BUILD / f"ovl_{name}.bin").read_bytes()
    row = {"bytes": len(raw)}
    for mode, label in ((0, "whole_slot"), (8, "own_length")):
        machine.set_memory_block(T["_overlay_slot"], b"\xEE" * 3840)
        machine.memory[T["_memory_page"]] = machine.memory[T["_memory_pages"] + ui.OVERLAY_PAGES + index]
        machine.memory[T["_memory_writes"]] = mode
        machine.set_memory_block(T["_memory_offset"], (0).to_bytes(2, "little"))
        machine.set_memory_block(T["_memory_buffer"], T["_overlay_slot"].to_bytes(2, "little"))
        machine.set_memory_block(T["_memory_length"], (3840).to_bytes(2, "little"))
        ui.call(machine, "_memory_copy")
        slot = bytes(machine.memory[T["_overlay_slot"]:T["_overlay_slot"] + 3840])
        assert slot[:len(raw)] == raw
        assert slot[len(raw):] == (bytes(3840 - len(raw)) if mode == 0 else b"\xEE" * (3840 - len(raw)))
        row[label] = LIMIT - machine.ticks_to_stop
    out[name] = row
print(json.dumps(out, indent=1))
