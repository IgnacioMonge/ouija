"""Run the real Z80 renderer alone with read-only facts and menu intent sinks."""
import argparse
import json
import shutil
import subprocess

import z80

from build import ROOT, STACK_TOP, symbols, sha256
from test_v40 import pixels, mono_marker, open_menu_pixels
from v40_assets import prepare

OUT = ROOT / "build/renderer-test"


def compile_renderer():
    OUT.mkdir(parents=True, exist_ok=True)
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    inputs = [ROOT / "tests/renderer_fixture.c", ROOT / "tests/renderer_ports.asm", ROOT / "src/ui.c", ROOT / "src/ui_panels.c", ROOT / "src/ui_render.asm",
              *[ROOT / "src" / name for name in ("view.h", "ui.h", "ui_internal.h", "abi.h",
                 "contact_profile.h", "conversation_state.h", "history_row.h", "client_limits.h", "messages.h")],
              *[ROOT / "tools" / name for name in ("test_renderer.py", "test_v40.py", "v40_assets.py", "build.py")],
              *[ROOT / "assets" / name for name in ("ui-v40.screen", "font64.bin")]]
    digests = {path.relative_to(ROOT).as_posix(): sha256(path) for path in inputs}
    prepare(ROOT / "assets/ui-v40.screen", OUT)
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc", "-clib=sdcc_iy",
               "-zorg=24000", "--opt-code-size", "--fomit-frame-pointer", "-Wall",
               "-pragma-define:CRT_ENABLE_STDIO=0", "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ORG_BSS=-1",
               "-pragma-define:CRT_INITIALIZE_BSS=1", "-I../../src", "-Ca-I../../src",
               "../../tests/renderer_fixture.c", "../../tests/renderer_ports.asm", "../../src/ui.c", "../../src/ui_panels.c", "../../src/ui_render.asm",
               "-m", "-o", "Renderer"]
    result = subprocess.run(command, cwd=OUT, capture_output=True, text=True)
    log = result.stdout + result.stderr
    (OUT / "build.log").write_text(log)
    if result.returncode or "warning" in log.lower():
        raise SystemExit(log)
    assert all(sha256(ROOT / name) == digest for name, digest in digests.items()), "source changed during build"
    return symbols(OUT / "Renderer.map"), digests, command


def address(x, y):
    return 0x4000 + ((y & 192) << 5) + ((y & 7) << 8) + ((y & 56) << 2) + x // 8


def invoke(machine, table, name, arg=0):
    spans = [(table["_fixture_view"], 11), (table["_fixture_local_state"], 1)]  # AppView and local state
    before = [bytes(machine.memory[start:start + size]) for start, size in spans]
    machine.set_memory_block(0x1000, b"\xcd" + table[name].to_bytes(2, "little"))
    machine.pc, machine.sp, machine.hl = 0x1000, STACK_TOP & 0xFFFF, arg
    machine.ix, machine.iy = 0x1234, 0x5678
    machine.iff1 = machine.iff2 = 0
    machine.ticks_to_stop = 5_000_000
    while True:
        events = machine.run()
        assert not events & machine._TICKS_LIMIT_HIT, (name, hex(machine.pc))
        if events & machine._BREAKPOINT_HIT:
            assert machine.pc == 0x1003, (name, hex(machine.pc))
            break
    assert (machine.sp, machine.ix, machine.iy) == (STACK_TOP & 0xFFFF, 0x1234, 0x5678), name
    first, last = table["__rodata_compiler_head"], table["__rodata_compiler_tail"]
    assert bytes(machine.memory[first:last]) == machine.readonly, (name, "changed read-only facts")
    if name != "_fixture_setup":
        assert before == [bytes(machine.memory[start:start + size]) for start, size in spans], (name, "mutated session facts")


def machine_for(table, populated):
    machine = z80.Z80Machine()
    machine.set_memory_block(table["__crt_org_code"], (OUT / "Renderer_CODE.bin").read_bytes())
    machine.set_memory_block(table["__BSS_head"], bytes(table["__BSS_UNINITIALIZED_head"] - table["__BSS_head"]))
    machine.set_breakpoint(0x1003)
    machine.readonly = bytes(machine.memory[table["__rodata_compiler_head"]:table["__rodata_compiler_tail"]])
    invoke(machine, table, "_fixture_setup", populated)
    return machine


def screen(machine):
    return bytes(machine.memory[0x4000:0x5b00])


def expect_text(machine, text, x, y):
    font = (ROOT / "assets/font64.bin").read_bytes()
    for index, char in enumerate(text):
        packed = font[(ord(char) - 32) * 3:(ord(char) - 32) * 3 + 3]
        rows = [0, *(n for byte in packed for n in (byte >> 4, byte & 15)), 0]
        for dy, bits in enumerate(rows):
            for bit in range(4):
                px = x + index * 4 + bit
                actual = machine.memory[address(px, y + dy)] >> (7 - px % 8) & 1
                assert actual == (bits >> (3 - bit) & 1), (text, px, y + dy)


def verify_renderer(table):
    empty = machine_for(table, 0)
    populated = machine_for(table, 1)
    assert screen(empty) != screen(populated)
    expect_text(populated, "BOB", 200, 56)  # the online favourite leads (T-53)
    expect_text(populated, "ALICE", 200, 40)  # its heading moved to row 4
    expect_text(populated, "ALICE < HELLO FROM ALICE", 12, 40)
    expect_text(populated, "ALICE < SECOND MESSAGE", 12, 48)
    expect_text(populated, "DRAFT", 16, 160)
    # Discovery progress is visible even while the application retains a direct chat.
    font = (ROOT / "assets/font64.bin").read_bytes()
    baseline = screen(populated)
    status_cells = {address(x, y) - 0x4000 for x in range(208, 248, 8) for y in range(8, 16)}
    status_cells |= {6144 + 32 + x for x in range(26, 31)}
    for phase, label in enumerate(("CHECKING", "ADDRESS ", "JOINING ", "RETRYING"), 1):
        populated.memory[table["_fixture_view"] + 9] = phase
        invoke(populated, table, "_ui_render", 2)
        current = screen(populated)
        assert {i for i, (a, b) in enumerate(zip(baseline, current)) if a != b} <= status_cells
        assert populated.memory[0x583E] == 0x46, ("waiting LED", phase)
        for n, char in enumerate(label):
            packed = font[3 * (ord(char) - 32):3 * (ord(char) - 32) + 3]
            rows = [*(v for b in packed for v in (b >> 4, b & 15)), 0, 0]
            for dy, bits in enumerate(rows):
                for dx in range(4):
                    x = 208 + n * 4 + dx
                    assert populated.memory[address(x, 8 + dy)] >> (7 - x % 8) & 1 == bool(bits & (8 >> dx))
    populated.memory[table["_fixture_view"] + 9] = 5
    invoke(populated, table, "_ui_render", 2)
    assert screen(populated) == baseline, "ready phase did not restore operational status"
    populated.memory[table["_fixture_view"] + 9] = 0
    for row in range(5, 17):
        for scan in range(8):
            assert not any(empty.memory[address(8, row * 8 + scan):address(176, row * 8 + scan)]), "empty chat"
    results = {"empty": screen(empty), "populated": screen(populated)}
    invoke(populated, table, "_fixture_menu_key", 7)
    assert populated.memory[table["_ui_menu_visible"]] == 1
    reference = open_menu_pixels((ROOT / "assets/ui-v40.screen").read_bytes())
    assert pixels(screen(populated))[184 * 256:] == reference, "v40 menu rail with STATUS selected"
    results["menu"] = screen(populated)
    invoke(populated, table, "_fixture_menu_key", 13)  # STATUS actions
    invoke(populated, table, "_fixture_menu_key", ord("6"))  # AWAY
    invoke(populated, table, "_fixture_menu_key", 13)
    assert populated.memory[table["_fixture_menu_intent"]] == 2
    assert not populated.memory[table["_ui_menu_visible"]]
    assert populated.memory[table["_fixture_local_state"]] == 0, "renderer must emit, not apply, the intent"
    for theme in (2, 4):
        invoke(populated, table, "_ui_key", ord(str(theme)))
        # Rows in display order: BOB (favourite), ALICE, CAROL, then DAVE offline.
        for row, favorite, state in ((0, 0, 0), (2, 1, 1), (4, 0, 2), (5, 0, 3)):  # headings above
            glyph = bytes(populated.memory[address(192, (5 + row) * 8 + dy)] for dy in range(8))
            assert glyph == mono_marker(favorite, state), ("presence", theme, row)
        results[f"theme-{theme}"] = screen(populated)
    for name, data in results.items():
        (OUT / f"{name}.scr").write_bytes(data)
    return results


def compare_client(results):
    # Import only after the caller has produced a final, stable native binary.
    import test_ui as native
    report = json.loads((native.BUILD / "build.json").read_text())
    for name, digest in report["artifact_sha256"].items():
        assert sha256(native.BUILD / name) == digest, ("stale native artifact", name)
    for name, digest in report["source_sha256"].items():
        assert sha256(ROOT / name) == digest, ("stale native source", name)
    empty = native.stubbed_client()
    native.call(empty, "_app_init")
    assert screen(empty) == results["empty"], "empty renderer/native SCREEN$ mismatch"
    model = native.stubbed_client()
    native.call(model, "_app_init"); native.ready(model)
    for slot, (name, state, favorite) in enumerate((("ALICE", 0, 0), ("BOB", 1, 1), ("CAROL", 2, 0), ("DAVE", 0, 0), ("EVE", 0, 0))):
        native.peer(model, slot, name, state, favorite)
    native.peer_state(model, 3, 0, 0)
    native.peer_state(model, 4, 0, 0)
    native.call(model, "_contacts_set_linked", stack_args=bytes((0, 1)))
    native.call(model, "_contacts_block", stack_args=bytes((4, 1)))
    model.set_memory_block(native.TABLE["_selected"], b"\0")
    model.set_memory_block(native.TABLE["_view"], b"\0")
    facts = native.TABLE["_facts"]  # trust 2 in bits 5-6 of slot 0's resident byte
    model.memory[facts] = model.memory[facts] & 0x9F | 2 << 5
    native.receive(model, 0, 1, "HELLO FROM ALICE")
    native.receive(model, 0, 2, "SECOND MESSAGE")
    for char in "DRAFT":
        native.key(model, char)
    native.clock(model, 14, 23, 9)
    native.call(model, "_ui_init"); native.call(model, "_ui_render", 16)
    assert screen(model) == results["populated"], "populated renderer/native SCREEN$ mismatch"
    native.key(model, 7)
    assert screen(model) == results["menu"], "menu renderer/native SCREEN$ mismatch"
    return {"empty": 6912, "populated": 6912, "menu": 6912}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare-client", action="store_true", help="compare against final native app build via test_ui")
    args = parser.parse_args()
    table, digests, command = compile_renderer()
    forbidden = ("_app_", "_net_", "_communication_", "_conversation_", "_contacts_", "_spxn_", "_spxf_")
    assert not any(name.startswith(forbidden) for name in table), "live module linked into renderer fixture"
    assert not {"_history_read", "_history_write", "_saved_load_all"} & table.keys()
    results = verify_renderer(table)
    comparison = compare_client(results) if args.compare_client else {}
    report = {"source_sha256": digests, "command": command,
              "artifact_sha256": {name: sha256(OUT / name) for name in ("Renderer_CODE.bin", "Renderer.map")},
              "resident_bytes": (OUT / "Renderer_CODE.bin").stat().st_size,
              "screens": {name: sha256(OUT / f"{name}.scr") for name in results},
              "native_SCREEN_bytes_compared": comparison,
              "checks": ["read-only facts preserved", "empty state", "populated chat and draft", "approved v40 menu", "menu intent without mutation", "four visible presence states in TERMNL/ALTOX"],
              "hardware": "PENDING"}
    (OUT / "verification.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS: standalone real Z80 renderer, empty/chat/draft/menu/intents/presence" + ("; three full native SCREEN$ matches" if comparison else ""))


if __name__ == "__main__":
    main()
