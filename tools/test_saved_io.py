"""Run the linked saved-list writer and its SDK bridge up to the cartridge ROM entry."""

import argparse
import json
from pathlib import Path
import struct

import test_ui as ui
from build import symbols

TARGET, TEMP = "/OUIJAZX.BLK", "/OUIJAZX.BTMP"
HLCALL, IXCALL = 0x3FFA, 0x3FFD
VECTORS = {
    0x3EAE: "OPENDIR",
    0x3EB1: "OPEN",
    0x3EB4: "UNLINK",
    0x3EC6: "COMMIT",
    0x3EC9: "READ",
    0x3ECC: "WRITE",
    0x3ECF: "SEEK",
    0x3ED2: "CLOSE",
    0x3EE4: "RENAME",
    0x3EE7: "SLOT",
}


class CartridgeFiles:
    """One local mount. A shadow, when supplied, stays visible until explicitly unlinked."""

    def __init__(self, m):
        self.files = {}
        self.committed = set()
        self.path = None
        self.shadow = None
        self.fault = None
        self.short = None
        self.rename_fault = None
        self.calls = []
        self.read_sizes = []
        m.sdk_stubs = {}
        for addr in (HLCALL, IXCALL):
            m.set_breakpoint(addr)
            m.sdk_stubs[addr] = (lambda: self.dispatch(m), 2)

    def dispatch(self, m):
        def pathname(ptr):
            return bytes(m.memory[ptr : ptr + 32]).split(b"\0", 1)[0].decode("ascii")

        assert not m.iff1
        op = VECTORS[m.hl if m.pc == HLCALL else m.ix]
        self.calls.append(op)
        m.f &= ~1
        if op == "SLOT":
            assert m.a == 0
        elif op == "OPENDIR":
            m.a, m.f = 2, m.f | 1
        elif op == "UNLINK":
            name = pathname(m.hl)
            if name == TARGET and self.shadow is not None:
                self.shadow = None
            elif name in self.files:
                del self.files[name]
                self.committed.discard(name)
            else:
                m.a, m.f = 2, m.f | 1
        elif op == "OPEN":
            assert self.path is None
            name = pathname(m.hl)
            if m.de == 0x302:
                self.files[name] = b""
            elif name not in self.files:
                m.a, m.f = 2, m.f | 1
                return
            else:
                assert m.de == 1
            self.path, self.pos, m.a = name, 0, 3
        elif op == "COMMIT":
            assert self.path is None and m.de == 0x8000
            self.committed.add(pathname(m.hl))
        elif op == "RENAME":
            old, new = pathname(m.hl), pathname(m.de)
            assert old in self.committed and self.path is None
            if self.rename_fault == "before":
                m.a, m.f = 5, m.f | 1
                return
            self.files[new] = self.files.pop(old)
            self.committed.remove(old)
            self.committed.add(new)
            if self.rename_fault == "after":
                m.a, m.f = 5, m.f | 1
        else:
            assert self.path is not None and m.a == 3
            if self.fault and self.fault[:2] == (op, self.path):
                result = self.fault[2]
                if op == "CLOSE":
                    self.path = None
                if result in ("stall", "overcount"):
                    m.bc = 0 if result == "stall" else m.bc + 1
                else:
                    m.a, m.f = result, m.f | 1
                return
            data = (
                self.shadow
                if self.path == TARGET and self.shadow is not None
                else self.files[self.path]
            )
            if op == "CLOSE":
                self.path = None
            elif op == "SEEK":
                assert m.de == m.hl == 0 and m.bc in (0, 2)
                self.pos = len(data) if m.bc == 2 else 0
                m.de, m.hl = divmod(self.pos, 65536)
            elif op == "WRITE":
                assert self.path in (TEMP, "/OUIJAZX.FTMP", "/OUIJAZX.CTMP", "/OUIJAZX.NTMP", "/OZFR.TMP") and self.pos == len(data)
                self.files[self.path] += bytes(m.memory[m.hl : m.hl + m.bc])
                self.pos += m.bc
            elif op == "READ":
                self.read_sizes.append(m.bc)
                if self.pos == len(data):
                    m.a, m.f = 0x21, m.f | 1
                else:
                    chunk = data[self.pos : self.pos + min(m.bc, self.short or m.bc)]
                    m.set_memory_block(m.de, chunk)
                    m.bc = len(chunk)
                    self.pos += m.bc


def saved_client():
    m = ui.stubbed_client()
    code = (ui.BUILD / "OuijaZX_CODE.bin").read_bytes()
    for symbol, size in (
        ("_saved_set_blocked", 8),
        ("_saved_set_favorite", 8),
        ("_saved_load_all", 8),
        ("_saved_load_config", 8),
        ("_saved_load_name", 8),
        ("_saved_store_name", 8),
        ("_saved_friend_name", 8),
        ("_saved_store_friend", 8),
        ("_saved_save_config", 8),
    ):
        addr = ui.TABLE[symbol]
        start = addr - ui.TABLE["__crt_org_code"]
        m.set_memory_block(addr, code[start : start + size])
    fs = CartridgeFiles(m)
    ui.call(m, "_app_init")
    ui.call(m, "_saved_load_all")
    ui.ready(m)
    return m, fs


def menu_changes():
    m, fs = saved_client()
    ui.peer(m, 0, "Alba")
    for blocked in (True, False, True):
        fs.calls.clear()
        ui.menu_choose(m, 1, 1)
        assert len(fs.calls) == 15 and (ui.trust(m, 0) == 3) == blocked
        assert bool(any(fs.files[TARGET][4:-1])) == blocked

    ui.menu_choose(m, 4, 0)
    ui.key(m, 8)  # CONFIG opens SETTINGS; left goes to BLOCKED list
    fs.calls.clear()
    ui.key(m, 13)
    assert (
        len(fs.calls) == 15 and not any(fs.files[TARGET][4:-1]) and ui.trust(m, 0) != 3
    )
    ui.key(m, 3)
    for favorite in (True, False):
        fs.calls.clear()
        ui.menu_choose(m, 1, 0)
        assert (
            fs.calls.count("RENAME") == (2 if favorite else 1)
            and ("/OZFR00.NAM" in fs.files) == favorite
            and bool(any(fs.files["/OUIJAZX.FAV"][4:-1])) == favorite
        )


def lobby_menu_departure():
    """A completed background lobby must never retarget a prepared persistent edit."""
    for selected_leaves in (False, True):
        m, fs = saved_client()
        ui.peer(m, 0, "Alba")
        ui.peer(m, 1, "Berta")
        ui.key(m, 10)
        ui.menu_choose(
            m, 1, 1
        )  # Berta is persistently blocked before opening Alba's menu.
        assert ui.trust(m, 1) == 3
        if not selected_leaves:
            ui.peer(m, 2, "Carla")
        for _ in range(3):
            if m.memory[ui.TABLE["_selected"]] == 0:
                break
            ui.key(m, 11)
        assert m.memory[ui.TABLE["_selected"]] == 0 and ui.trust(m, 0) == 0
        ui.call(m, "_app_lobby_complete")  # Finish the initial reply.
        before = fs.files[TARGET]
        ui.menu_open(m, 1)
        ui.key(m, 13)
        ui.key(m, "6")  # USER > BLOCK prepared for Alba, without executing it.
        labels = ui.TABLE["_ui_menu_labels"]
        assert bytes(m.memory[labels + 36 : labels + 42]) == b"BLOCK "

        # Feed the next completed reply through the linked application's lobby entrypoints.
        # No keys move the cursor or refresh the prepared action while MATCH changes its rows.
        ui.peer(m, 1, "Berta")
        if not selected_leaves:
            ui.peer(m, 0, "Alba")
        ui.call(m, "_app_lobby_complete")
        ui.call(m, "_app_flush")
        ui.settle_lobby(m)
        selected = m.memory[ui.TABLE["_selected"]]
        assert selected == (1 if selected_leaves else 0), ("lobby fallback", selected)
        assert not ui.facts(m, 0 if selected_leaves else 2) & 1
        if not selected_leaves:
            assert m.memory[ui.TABLE["_ui_menu_visible"]], (
                "unrelated departure lost Alba's menu"
            )
        fs.calls.clear()
        ui.key(m, 13)
        after = fs.files[TARGET]
        live_blocked = ui.trust(m, 1) == 3
        calls = list(fs.calls)
        ui.sram_write(m, ui.LISTS, 0, bytes(ui.LIST * 2))
        ui.call(m, "_saved_load_all")
        assert m.l == 1
        m.set_memory_block(0x2400, b"000000000000000b\0")
        ui.call(m, "_saved_is_blocked", 0x2400)
        assert live_blocked and m.l == 1, "Berta's block must survive a reload"
        if selected_leaves:
            assert after == before and not calls, ("departed target touched XFS", calls)
            assert not m.memory[ui.TABLE["_ui_menu_visible"]]
            notice = ui.TABLE["_notif_buf"]
            assert ui.cstring(bytes(m.memory[notice:notice + 37])) == b"Contact left. Action cancelled"
        else:
            m.set_memory_block(0x2400, b"000000000000000a\0")
            ui.call(m, "_saved_is_blocked", 0x2400)
            assert m.l == 1 and ui.trust(m, 0) == 3, (
                "Alba's existing menu lost its target"
            )
    print(
        "PASS: lobby departure never transfers BLOCK; unrelated departure preserves its target and reload"
    )


def config_persistence():
    """Verify OVL_SAVED /OUIJAZX.CFG ENOENT default, OZC2 atomic save/load, OZC1 fallback and zero-XFS toggles."""
    m = ui.z80.Z80Machine()
    ui.load_client(m)
    m.set_breakpoint(0x1003)
    ui.stage_client(m)
    ui.call(m, "_memory_boot")
    fs = CartridgeFiles(m)
    ui.call(m, "_saved_load_config")
    assert m.l == 1
    ui.call(m, "_saved_config")
    utc_minutes = json.loads((ui.BUILD / "build.json").read_text())["utc_offset_minutes"]
    utc_hours = int(utc_minutes / 60)
    utc_hours = utc_hours if -12 <= utc_hours <= 14 else 1
    assert bytes(m.memory[m.hl:m.hl + 6]) == struct.pack("<BbBBBB", 0x1F, utc_hours, 1, 0, 0, 0)

    m.set_memory_block(0x2400, struct.pack("<BbBBBB", 0x0D, -4, 3, 2, 1, 1))
    ui.call(m, "_saved_save_config", 0x2400)
    assert m.l == 1 and fs.committed == {"/OUIJAZX.CFG"} and fs.path is None
    raw = fs.files["/OUIJAZX.CFG"]
    assert len(raw) == 8 and raw[:4] == b"OZC2" and raw[4] == 0x0D and raw[5] == 0xFC and raw[6] == (2 | (2 << 2) | 16 | 32)
    fs.files["/OUIJAZX.CFG"] = raw[:-1] + bytes((raw[-1] ^ 1,))
    ui.call(m, "_saved_load_config")
    assert m.l == 0
    ui.call(m, "_saved_config")
    assert bytes(m.memory[m.hl:m.hl + 6]) == struct.pack("<BbBBBB", 0x0D, -4, 3, 2, 1, 1)

    # Existing OZC2 keeps all preferences, with LOGO ON when its new bit is clear.
    old = bytearray(raw)
    old[6] &= ~0x20
    old[7] ^= 0x20
    fs.files["/OUIJAZX.CFG"] = bytes(old)
    ui.call(m, "_saved_load_config")
    assert m.l == 1
    ui.call(m, "_saved_config")
    assert bytes(m.memory[m.hl:m.hl + 6]) == struct.pack("<BbBBBB", 0x0D, -4, 3, 2, 1, 0)
    for reserved in (0x40, 0x80):
        invalid = bytearray(old)
        invalid[6] |= reserved
        invalid[7] ^= reserved
        fs.files["/OUIJAZX.CFG"] = bytes(invalid)
        ui.call(m, "_saved_load_config")
        assert m.l == 0

    # Legacy OZC1 still loads cleanly while restoring defaults for the new SETTINGS fields.
    ozc1 = bytearray(b"OZC1\x15\x00\x00\x00")
    x = 0
    for b in ozc1[:7]:
        x ^= b
    ozc1[7] = x
    fs.files["/OUIJAZX.CFG"] = bytes(ozc1)
    ui.call(m, "_saved_load_config")
    assert m.l == 1
    ui.call(m, "_saved_config")
    assert bytes(m.memory[m.hl:m.hl + 6]) == struct.pack("<BbBBBB", 0x15, utc_hours, 1, 0, 0, 0)
    # A stored mask the session reads as silence loads as 0: categories without SOUNDS, or SOUNDS alone.
    for stored, loaded in ((0x1E, 0), (0x01, 0), (0x00, 0), (0x03, 0x03), (0x1F, 0x1F)):
        ozc1[4], ozc1[7] = stored, ozc1[7] ^ ozc1[4] ^ stored
        fs.files["/OUIJAZX.CFG"] = bytes(ozc1)
        ui.call(m, "_saved_load_config")
        assert m.l == 1
        ui.call(m, "_saved_config")
        assert m.memory[m.hl] == loaded, ("stored sound mask", stored)

    fs.files["/OUIJAZX.CFG"] = raw
    ui.call(m, "_saved_load_config")
    assert m.l == 1
    ui.call(m, "_saved_config")
    assert bytes(m.memory[m.hl:m.hl + 6]) == struct.pack("<BbBBBB", 0x0D, -4, 3, 2, 1, 1)

    # Zero XFS calls on toggles in SETTINGS/SOUNDS until explicit SAVE.
    m, fs = saved_client()
    ui.menu_choose(m, 4, 0)
    fs.calls.clear(); fs.committed.clear()
    for _ in range(4):
        ui.key(m, 10)
    ui.key(m, 13)  # LOGO OFF in RAM
    assert not fs.calls and not fs.committed
    ui.key(m, 6)  # SETTINGS -> SOUNDS
    fs.calls.clear(); fs.committed.clear()
    ui.key(m, 10)
    ui.key(m, 13)  # toggle CONNECT/DISCNT off
    assert not fs.calls and not fs.committed, "sound toggle must not write XFS before SAVE"
    for _ in range(4):
        ui.key(m, 10)  # move to SAVE row (index 5)
    ui.key(m, 13)  # commit via SAVE
    assert fs.committed == {"/OUIJAZX.CFG"} and fs.files["/OUIJAZX.CFG"][:5] == b"OZC2\x1d"
    assert fs.files["/OUIJAZX.CFG"][6] & 0x20
    ui.call(m, "_saved_config")
    assert m.memory[m.hl] == 0x1D


def offline_favourite_names():
    serial = b"000000000000000a"
    path = "/OZFR00.NAM"

    def announce(m, text):
        m.set_memory_block(0x2200, serial + b"\0")
        m.set_memory_block(0x2220, text + b"\0")
        ui.call(m, "_app_peer", stack_args=struct.pack("<HHB", 0x2200, 0x2220, 1))
        assert m.l == 0
        ui.call(m, "_app_flush")
        ui.settle_lobby(m)

    def shown(m):
        return ui.cstring(bytes(ui.contact(m, 0, 2, 13)))

    def restart(files):
        m, fs = saved_client()
        fs.files.update(files)
        fs.short = 3
        ui.call(m, "_app_connect")
        assert ui.facts(m, 0) & 19 == 17
        return m, fs

    m, fs = saved_client()
    announce(m, b"Ada")
    assert not fs.committed
    ui.menu_choose(m, 1, 0)
    assert path in fs.committed
    announce(m, b"Felissa")
    fs.calls.clear()
    announce(m, b"")
    announce(m, b"Felissa")
    ui.call(m, "_peer_list_begin")
    ui.call(m, "_app_lobby_complete")
    assert not fs.calls and shown(m) == b"Felissa" and ui.facts(m, 0) & 19 == 17

    m, fs = restart(fs.files)
    assert shown(m) == b"Felissa"
    ui.ready(m); ui.call(m, "_app_flush"); ui.settle_lobby(m)
    from test_v40 import row_slot
    row = 5 + next(i for i in range(12) if row_slot(m, i) == 0)
    ui.expect_pixels(m, ui.text_reference("FELISSA", 200, row * 8))
    ui.menu_choose(m, 4, 0)
    ui.key(m, 6); ui.key(m, 6)
    ui.expect_pixels(m, ui.text_reference("000000000000000A FELISSA", 20, 48))
    # Directory loss must not lose the saved name or enter OVL_SAVED from OVL_PANELS.
    for clear in ("forget", "disconnect"):
        m, fs = restart(fs.files)
        ui.ready(m); ui.call(m, "_app_flush"); ui.settle_lobby(m)
        if clear == "forget":
            ui.menu_choose(m, 1, 2)
        else:
            ui.menu_choose(m, 0, 0); ui.key(m, "y")
        assert not ui.facts(m, 0), (clear, "directory was not cleared")
        fs.calls.clear()
        ui.call(m, "_app_flush")
        ui.menu_choose(m, 4, 0)
        ui.key(m, 6); ui.key(m, 6)
        ui.expect_pixels(m, ui.text_reference("000000000000000A FELISSA", 20, 48))
        assert not fs.calls, "FRIENDS fallback must use SRAM without XFS"
    m, fs = restart(fs.files)
    ui.ready(m); ui.call(m, "_app_flush"); ui.settle_lobby(m)
    ui.menu_choose(m, 4, 0); ui.key(m, 6); ui.key(m, 6)
    originals = fs.files.copy()
    fs.fault = ("WRITE", "/OZFR.TMP", 5)
    announce(m, b"Ada again")
    ui.expect_pixels(m, ui.text_reference("000000000000000A ADA AGAIN", 20, 48))
    assert fs.files[path] == originals[path] and ui.facts(m, 0) & 16
    m.set_memory_block(0x2240, b"Other notice\0")
    ui.call(m, "_ui_notify_now", 0x2240)
    fs.calls.clear()
    announce(m, b"Ada again")
    assert fs.calls.count("WRITE") == 1 and fs.files[path] == originals[path], "unchanged name retries a failed save"
    notice = ui.TABLE["_notif_buf"]
    assert ui.cstring(bytes(m.memory[notice:notice + 37])) == b"Other notice", "retry must not repeat its failure notice"
    fs.fault = None
    fs.calls.clear()
    announce(m, b"Ada again")
    assert fs.calls.count("RENAME") == 1 and fs.files[path] != originals[path]
    assert fs.files[path][8:].split(b"\0", 1)[0] == b"Ada again"
    fs.calls.clear()
    announce(m, b"Ada again")
    assert not fs.calls, "a successfully persisted identical name must not access XFS"
    # Existing lists gain names on their next sighting. Corrupt or mismatched records never relabel another favourite.
    for record in (None, b"bad", originals[path][:-1] + bytes([originals[path][-1] ^ 1]),
                   bytes([1, 1]) + originals[path][2:]):
        files = originals.copy()
        if record is None: del files[path]
        else: files[path] = record
        m, fs = restart(files)
        assert shown(m) == serial[:12]
        announce(m, b"Felissa")
        m, fs = restart(fs.files)
        assert shown(m) == b"Felissa"
    print("PASS: favourite add, rename, offline, cold restart, FRIENDS pixels, legacy lists and slot identity")


def publication_errors():
    """The linked saves distinguish rejected, published, and unreadable RENAME outcomes."""
    for symbol, path, old, intended in (
        ("_saved_store_name", "/OUIJAZX.NAM", b"Old\0", b"Published\0"),
        ("_saved_save_config", "/OUIJAZX.CFG", bytes((31, 1, 1, 0, 0, 0)), bytes((13, -4 & 255, 3, 2, 1, 1))),
    ):
        m, fs = saved_client()
        fs.rename_fault = "before"
        m.set_memory_block(0x2400, intended)
        ui.call(m, symbol, 0x2400)
        assert m.l == 0 and path not in fs.files, (symbol, "ENOENT is known unpublished")
        for outcome, fault, expected in (("before", None, 0), ("after", None, 1),
                                         ("after", "READ", 2), ("after", "CLOSE", 2)):
            m, fs = saved_client()
            m.set_memory_block(0x2400, old)
            ui.call(m, symbol, 0x2400)
            assert m.l == 1
            previous = fs.files[path]
            fs.rename_fault = outcome
            fs.fault = (fault, path, 5) if fault else None
            m.set_memory_block(0x2400, intended)
            ui.call(m, symbol, 0x2400)
            assert m.l == expected, (symbol, outcome, fault, m.l)
            assert (fs.files[path] == previous) == (outcome == "before")
            assert fs.path is None
    print("PASS: alias/CFG rejected, published-after-error and unverifiable publication")


def name_persistence():
    path = "/OUIJAZX.NAM"
    m, fs = saved_client()
    ui.call(m, "_saved_load_name")
    assert not m.hl
    fs.short = 2

    def effective():
        ui.call(m, "_net_name")
        return ui.cstring(bytes(m.memory[m.hl:m.hl + 13]))

    def store(text):
        m.set_memory_block(0x2400, text + b"\0")
        ui.call(m, "_app_store_name", 0x2400)
        return m.l

    name = b"Luz de Neon!"
    ui.menu_choose(m, 4, 0)
    for _ in range(5): ui.key(m, 10)
    ui.key(m, 13)
    for _ in effective(): ui.key(m, 12, raw=True)
    for ch in name: ui.key(m, ch, raw=True)
    ui.key(m, 13)
    assert effective() == name
    ui.key(m, 3)  # return from SETTINGS to the lobby
    ui.expect_pixels(m, ui.title_reference(name.decode("ascii")))
    assert fs.files == {path: name + b"\0"} and fs.committed == {path}
    fs.fault = ("WRITE", "/OUIJAZX.NTMP", 5)
    assert not store(b"Nuevo") and effective() == name and fs.files[path] == name + b"\0"
    fs.fault = None
    for invalid in (b"1234567890123", b"Lu\"z", b"Lu\\z", b"Lu\x01z"):
        assert not store(invalid) and effective() == name and fs.files[path] == name + b"\0"
    # Start another client with the same cartridge files and a freshly identified default.
    previous = fs.files.copy()
    m, fs = saved_client()
    fs.files.update(previous)
    fs.short = 2
    m.set_memory_block(ui.TABLE["_default_name"], b"Cartucho\0")
    ui.call(m, "_app_prepare_storage")
    assert m.l == 1 and effective() == name

    assert store(b"") == 1 and effective() == b"Cartucho" and fs.files[path] == b"\0"
    ui.call(m, "_saved_load_name")
    assert m.hl and not m.memory[m.hl]
    for malformed in (b"", b"Missing NUL", b"A\0B\0", b"1234567890123\0", b'Bad"\0', b"Bad\\\0", b"\x7f\0"):
        fs.files[path] = malformed
        ui.call(m, "_saved_load_name")
        assert not m.hl and fs.path is None, malformed
    print("PASS: Ouija-only alias saves, survives restart, rejects damaged files and clears to the cartridge name")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--baseline", type=Path, help="measure a previously archived build"
    )
    args = parser.parse_args()
    if args.baseline:
        ui.BUILD = args.baseline
        ui.TABLE.update(symbols(ui.BUILD / "OuijaZX.map"))
    if (ui.BUILD / "ovl_saved.map").is_file():
        ui.TABLE["_spxf_replace_atomic"] = symbols(ui.BUILD / "ovl_saved.map")[
            "_spxf_replace_atomic"
        ]
    m = ui.z80.Z80Machine()
    ui.load_client(m)
    m.set_breakpoint(0x1003)
    if not args.baseline:
        ui.stage_client(m)
    else:
        m.set_memory_block(ui.cold.COLD_LOAD, ui.COLD)
    ui.call(m, "_memory_boot")
    fs = CartridgeFiles(m)
    ui.call(m, "_saved_load_all")
    assert m.l == 1
    serial = "0123456789abcdef"
    m.set_memory_block(0x2400, serial.encode() + b"\0")
    for block in (1, 0):
        fs.calls.clear()
        fs.read_sizes.clear()
        m.set_memory_block(ui.STACK_FLOOR, b"\xa5" * ui.STACK_BYTES)
        ui.call(m, "_saved_set_blocked", stack_args=struct.pack("<HB", 0x2400, block))
        stack = ui.STACK_BYTES - next(
            i for i, b in enumerate(m.memory[ui.STACK_FLOOR : ui.STACK_TOP]) if b != 0xA5
        )
        assert m.l == 1 and fs.committed == {TARGET} and fs.path is None
        assert (
            fs.calls.count("WRITE")
            == fs.calls.count("COMMIT")
            == fs.calls.count("RENAME")
            == 1
        )
        data = fs.files[TARGET]
        assert len(data) == ui.LIST and data[:4] == b"OZB2"
        assert data[4:12] == (bytes.fromhex(serial) if block else bytes(8))
        print(
            f"{'BLOCK' if block else 'UNBLCK'}: {len(fs.calls)} XFS, READ {fs.read_sizes}, "
            f"SEEK {fs.calls.count('SEEK')}, CPU {5_000_000 - (m.ticks_to_stop & 0xFFFFFF)} T, stack {stack} B"
        )
        if not args.baseline:
            assert (
                len(fs.calls) == 15
                and fs.read_sizes == [261, 261]
                and fs.calls.count("SEEK") == 2
            )
        # Clear live SRAM, then reconstruct the state from the committed file.
        ui.sram_write(m, ui.LISTS, 0, bytes(ui.LIST * 2))
        ui.call(m, "_saved_load_all")
        assert m.l == 1
        ui.call(m, "_saved_is_blocked", 0x2400)
        assert m.l == block
    if args.baseline:
        return

    # A list edited outside may repeat a serial: it leaves with every copy, by contact or by entry.
    for by_entry in (0, 1):
        data = bytearray(b"OZB2" + bytes(ui.LIST - 4))
        data[4 + 2 * 8:4 + 3 * 8] = data[4 + 5 * 8:4 + 6 * 8] = bytes.fromhex(serial)
        for b in data[:-1]:
            data[-1] ^= b
        fs.files[TARGET] = bytes(data)
        ui.call(m, "_saved_load_all")
        assert m.l == 1
        ui.call(m, "_saved_is_blocked", 0x2400)
        assert m.l == 1
        if by_entry:
            ui.call(m, "_saved_remove", stack_args=struct.pack("<BB", 1, 5))
        else:
            ui.call(m, "_saved_set_blocked", stack_args=struct.pack("<HB", 0x2400, 0))
        assert m.l == 1
        ui.sram_write(m, ui.LISTS, 0, bytes(ui.LIST * 2))
        ui.call(m, "_saved_load_all")
        assert m.l == 1
        ui.call(m, "_saved_is_blocked", 0x2400)
        assert m.l == 0, ("a repeated serial survived its removal", by_entry)

    # Challenge the linked transaction directly so application recovery cannot mask a bad return.
    for ptr, name in ((0x2400, TARGET), (0x2420, TEMP)):
        m.set_memory_block(ptr, name.encode() + b"\0")

    def replace(payload):
        m.set_memory_block(0x2500, payload)
        ui.call(
            m,
            "_spxf_replace_atomic",
            stack_args=struct.pack("<4H", 0x2400, 0x2420, 0x2500, len(payload)),
        )
        return m.hl

    payload = bytes(range(256)) + b"final"
    for length in (0, 1, 255, 256, 257, 261, 262, 522):
        data = (payload * 2)[:length]
        assert replace(data) == 0 and fs.files[TARGET] == data
    fs.short = 59
    assert replace(payload) == 0 and fs.files[TARGET] == payload
    fs.short = None
    for shadow in (
        b"",
        payload[:-1],
        payload + b"!",
        payload[:-1] + b"!",
        payload + bytes(65536),
    ):
        fs.shadow = shadow
        assert (
            replace(payload) == 0 and fs.shadow is None and fs.files[TARGET] == payload
        )
    for op, fault in (
        ("READ", "overcount"),
        ("READ", "stall"),
        ("READ", 0x21),
        ("READ", 5),
        ("SEEK", 5),
        ("CLOSE", 5),
    ):
        fs.fault = (op, TARGET, fault)
        fs.shadow = payload
        assert (
            replace(payload) in (0xFFF9, 0xFFFF)
            and fs.shadow == payload
            and fs.path is None
        )
    fs.shadow = None
    fs.fault = ("READ", TEMP, 5)
    assert (
        replace(b"changed") == 0xFFFF
        and fs.files[TARGET] == payload
        and fs.files[TEMP] == b"changed"
    )
    menu_changes()
    config_persistence()
    publication_errors()
    name_persistence()
    offline_favourite_names()
    lobby_menu_departure()
    print(
        "PASS: USER/CONFIG edits, persisted reload, short reads, length/byte mismatches and I/O failures"
    )


if __name__ == "__main__":
    main()
