"""Reproduce the history, endpoint and nonce measurements of dossier §31.22.

Run after tools/build.py. Pass build/lan or an archived directory containing
the TAP, CODE.bin, map and build.json to measure that binary instead.
"""

import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import test_ui as ui


def elapsed_tstates(machine):
    return 5_000_000 - (machine.ticks_to_stop & 0xFFFFFF)


def endpoints(machine):
    def compare(first, second, alias=False):
        machine.set_memory_block(0x2300, first)
        machine.set_memory_block(0x2320, second)
        addresses = struct.pack("<HH", 0x2300, 0x2300 if alias else 0x2320)
        ui.call(machine, "_same_endpoint", stack_args=addresses)
        assert machine.l == (alias or first[:6] == second[:6])
        return elapsed_tstates(machine)

    for seed in (0, 1, 127, 255):
        first = bytes([seed]) * 8
        for index in range(6):
            for value in range(256):
                second = bytearray(first)
                second[index] = value
                second[6:] = bytes((23, 19))
                compare(first, second)
        compare(first, first, alias=True)
    return [compare(bytes(8), other) for other in (bytes(8), b"1" + bytes(7))]


def history(machine):
    times = []
    for chat in range(12):
        ui.call(machine, "_conversation_open", chat)
        assert machine.l == 1
        machine.memory[ui.TABLE["_conversation_states"] + 6 * chat + 4] = 126
    for row in range(12 * 128):
        machine.history_rows[row] = str(row).encode() + b"\0"
    for chat in range(12):
        for row in range(256):
            ui.call(machine, "_conversation_line", stack_args=bytes((chat, row)))
            expected = str(chat * 128 + ((126 + row) & 127)).encode() + b"\0"
            assert (
                bytes(machine.memory[machine.hl : machine.hl + len(expected)])
                == expected
            )
            if chat in (0, 11) and row == 3:
                times.append(elapsed_tstates(machine))
    for slot in range(12, 128):
        reads = machine.history_reads
        ui.call(machine, "_conversation_line", stack_args=bytes((slot, slot)))
        assert machine.memory[machine.hl] == 0 and machine.history_reads == reads
    return times


def nonces(machine):
    def word(state):
        state = state or 1
        state ^= (state << 24) & 0xFFFFFFFF
        state ^= state >> 25
        return (state ^ (state << 3)) & 0xFFFFFFFF

    times, tokens = [], {}
    for index, slot in enumerate((0, 5, 12, 19, 31, 42, 51, 60, 74, 89, 101, 110, 127)):
        base = ui.TABLE["_links"] + 30 * index
        tokens[slot] = bytes(((slot + 11) * 9 + 37 * j) & 255 for j in range(16))
        machine.set_memory_block(base + 8, tokens[slot])
        machine.memory[base + 25] = slot + 1
    for slot in range(128):
        for ticks, port, seed in (
            (0, 0, 0),
            (65535, 65535, 0xFFFFFFFF),
            (0xF001, 0x01FF, 0xFFFF),
            (447 * slot + 1, 49 * slot + 72, 0x8BC2E71F),
        ):
            machine.set_memory_block(ui.TABLE["_ticks"], struct.pack("<H", ticks))
            machine.set_memory_block(
                ui.TABLE["_public_address"] + 4, struct.pack("<H", port)
            )
            state_at = ui.TABLE["_random_state"]
            machine.set_memory_block(state_at, struct.pack("<I", seed))
            state = seed ^ (ticks << 16) ^ port
            for byte in tokens.get(slot, bytes(16)):
                state = word(state ^ byte)
            state = word(state)
            ui.call(machine, "_connection_nonce", slot)
            assert (machine.de << 16 | machine.hl) == (state | 1)
            assert bytes(machine.memory[state_at : state_at + 4]) == struct.pack(
                "<I", state
            )
            if slot in (0, 127) and ticks == 0xF001:
                times.append(elapsed_tstates(machine))
    return times


if __name__ == "__main__":
    if len(sys.argv) > 1:
        ui.BUILD = Path(sys.argv[1]).resolve()
    report = json.loads((ui.BUILD / "build.json").read_text())
    for name, digest in report["artifact_sha256"].items():
        assert ui.sha256(ui.BUILD / name) == digest, name
    ui.TABLE.update(ui.symbols(ui.BUILD / "OuijaZX.map"))
    blocks = ui.cold._blocks((ui.BUILD / "OuijaZX.tap").read_bytes())
    ui.STAGE, ui.COLD = (blocks[index][1:-1] for index in (7, 9))
    machine = ui.stubbed_client()
    for check, entry, following in (
        (history, "_conversation_line", "_delivery"),
        (endpoints, "_same_endpoint", "_fail"),
        (nonces, "_connection_nonce", "_net_set_state"),
    ):
        print(f"{entry}: {ui.TABLE[following] - ui.TABLE[entry]} B, {check(machine)} T")
