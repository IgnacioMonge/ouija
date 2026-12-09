"""The cold notices page (MEMORY_COLD) and assets page (MEMORY_ASSETS) staged into SRAM
before memory_boot (src/memory_map.h)."""
import re
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MESSAGE_BYTES = 37
COLD_LIMIT = 4096
DEFINE = re.compile(r'^\s*#\s*define\s+(OUIJA_VERSION|OUIJA_URL)\s+"([^"\\]*)"', re.M)
ARROWS = {"ARR_UP": "\x80", "ARR_DN": "\x81", "ARR_LT": "\x82", "ARR_RT": "\x83"}
ENTRY = re.compile(r'X\((\w+),\s*((?:"[^"\\]*"|\b(?:OUIJA_(?:VERSION|URL)|ARR_(?:UP|DN|LT|RT))\b|\s)+)\)')
TOKEN = re.compile(r'"([^"\\]*)"|\b(OUIJA_(?:VERSION|URL)|ARR_(?:UP|DN|LT|RT))\b|\S+')
# BASIC tokens
CLEAR, BORDER, PAPER, INK, CLS, LOAD, CODE, RANDOMIZE, USR, VAL, NOT, PI = (
    0xFD, 0xE7, 0xDA, 0xD9, 0xFB, 0xEF, 0xAF, 0xF9, 0xC0, 0xB0, 0xC3, 0xA7)
BLACK_SCREEN = b":".join(bytes((token, NOT, PI)) for token in (BORDER, PAPER, INK)) + b":" + bytes((CLS,))


def defines(header=ROOT / "src/messages.h"):
    """Read OUIJA_VERSION and OUIJA_URL from the single C definition."""
    values = dict(DEFINE.findall(header.read_text(encoding="ascii")))
    assert "OUIJA_VERSION" in values and "OUIJA_URL" in values, "missing version/URL defines in messages.h"
    return values


def version(header=ROOT / "src/messages.h"):
    return defines(header)["OUIJA_VERSION"]


def url(header=ROOT / "src/messages.h"):
    return defines(header)["OUIJA_URL"]


def _expand(name, expr, values):
    parts = []
    for match in TOKEN.finditer(expr):
        if match.group(1) is not None:
            parts.append(match.group(1))
        elif match.group(2) is not None:
            key = match.group(2)
            parts.append(ARROWS[key] if key in ARROWS else values[key])
        else:
            raise ValueError(f"unsupported message expression for {name}: {expr!r}")
    return "".join(parts)


def catalog(header=ROOT / "src/messages.h"):
    text = header.read_text(encoding="ascii")
    size = int(re.search(r"#define MESSAGE_BYTES (\d+)u", text).group(1))
    assert size == MESSAGE_BYTES, "messages.h and cold.py disagree on the record size"
    values = defines(header)
    entries = ENTRY.findall(text[text.index("#define OUIJA_MESSAGES"):])
    assert entries and len({name for name, _ in entries}) == len(entries)
    out = bytearray()
    for name, expr in entries:
        data = _expand(name, expr, values).encode("latin1")
        assert all(b < 132 for b in data), ("unsupported glyph byte in message", name)
        assert len(data) < MESSAGE_BYTES, ("notice wider than 36 columns", name)
        out += data.ljust(MESSAGE_BYTES, b"\0")
    return bytes(out), len(entries)


def _slot(name, header=ROOT / "src/memory_map.h"):
    return int(re.search(rf"#define {name} (0x[0-9A-Fa-f]+|\d+)u?\b", header.read_text(encoding="ascii")).group(1), 0)


def messages_block():
    texts, _ = catalog()
    assert len(texts) <= COLD_LIMIT, f"cold page {len(texts)} B exceeds {COLD_LIMIT} B"
    return texts


COLD_LOAD = _slot("MEMORY_STACK_FLOOR") - len(messages_block())


def assets_block(build):
    frame_slot, theme_slot = _slot("MEMORY_FRAME_SLOT"), _slot("MEMORY_THEME_SLOT")
    frame = (Path(build) / "v40-frame.zx0").read_bytes()
    assert len(frame) <= frame_slot, f"v40 frame {len(frame)} B exceeds its {frame_slot} B slot"
    data = frame.ljust(frame_slot, b"\0")
    for theme in range(1, 5):
        plane = (Path(build) / f"v40-attrs-{theme}.zx0").read_bytes()
        assert len(plane) <= theme_slot, f"theme {theme} plane {len(plane)} B exceeds {theme_slot} B"
        data += plane.ljust(theme_slot, b"\0")
    menu = (Path(build) / "v40-menu.bin").read_bytes()
    assert len(menu) == _slot("MEMORY_MENU_BYTES"), "menu strip size"
    data += menu
    assert len(data) <= COLD_LIMIT, f"assets page {len(data)} B exceeds {COLD_LIMIT} B"
    return data


def _blocks(data):
    out, pos = [], 0
    while pos < len(data):
        size = int.from_bytes(data[pos:pos + 2], "little")
        out.append(data[pos + 2:pos + 2 + size])
        pos += size + 2
    return out


def _tap_block(payload):
    checksum = 0
    for byte in payload:
        checksum ^= byte
    block = payload + bytes((checksum,))
    return len(block).to_bytes(2, "little") + block


def _number(value):
    return bytes((VAL,)) + b'"' + str(value).encode("ascii") + b'"'


def _code_tap(name, payload, load=COLD_LOAD):
    header = (b"\0\3" + name.encode("ascii").ljust(10)[:10]
              + len(payload).to_bytes(2, "little") + load.to_bytes(2, "little") + (32768).to_bytes(2, "little"))
    return _tap_block(header) + _tap_block(b"\xff" + payload)


def neon_block(build, origin):
    """Use the live banner for the captions and the original wordmark for the first pulses."""
    from v40_assets import offset
    screen = (ROOT / "assets/ui-v40.screen").read_bytes()
    pixels, inks = bytearray(), bytearray()
    for scan in range(8):
        for row in range(3):
            for col in range(1, 17):
                attr = screen[6144 + row * 32 + col]
                ink, paper = attr & 7, (attr >> 3) & 7
                assert not (ink and paper), "wordmark expects one colour on black"
                bits = screen[offset(row, scan, col)]
                pixels.append(bits ^ (255 if paper else 0))
                if scan == 0:
                    inks.append(0x40 | ink | paper)
    banner = (build / "v40-frame.bin").read_bytes()
    caption = bytes(screen[pos] ^ banner[pos] for scan in range(2, 6)
                    for pos in range(offset(2, scan, 1), offset(2, scan, 9)))
    (build / "neon-caption.bin").write_bytes(caption)
    (build / "neon-pixels.bin").write_bytes(pixels)
    (build / "neon-inks.bin").write_bytes(inks)
    (build / "neon.asm").write_text(
        f'org {origin}\ndefc OWNER = {_slot("MEMORY_OWNER")}\n'
        'INCLUDE "../src/load_neon.asm"\nINCLUDE "../src/memory_release.asm"\n', encoding="ascii")
    subprocess.run(["z88dk-z80asm", "-b", "-o=neon.bin", "neon.asm"], cwd=build, check=True)
    return _code_tap("OuijaNeon", (build / "neon.bin").read_bytes(), origin)


def tap(build, stage_addr, overlay_bins, stage_load, stack_floor, name="OuijaZX"):
    """Rewrite build/<name>.tap in place and return (cold_block, assets_block)."""
    path = Path(build) / f"{name}.tap"
    header, _, code_header, code = _blocks(path.read_bytes())
    assert header[:2] == b"\0\0" and code_header[:2] == b"\0\3", "unexpected appmake TAP"
    assert len(overlay_bins) == _slot("MEMORY_OVL_COUNT"), "expected three overlay binaries"
    slot_limit = _slot("OVERLAY_SLOT_BYTES")
    origin = int.from_bytes(code_header[14:16], "little")
    build = Path(build)
    (build / "read-code.asm").write_text(
        f'defc stage_entry = {stage_addr}\n'
        'INCLUDE "../src/load_block.asm"\n', encoding="ascii")
    subprocess.run(["z88dk-z80asm", "-b", "-o=read-code.bin", "read-code.asm"], cwd=build, check=True)
    rem = b"\xea" + (build / "read-code.bin").read_bytes() + b"\r"
    # PROG is movable. The first REM holds the reader, five bytes from PROG.
    peek, let = bytes((0xBE,)), bytes((0xF1,))
    # A single VAL keeps the long-path TNFS loader below the BASIC stack limit.
    reader = bytes((VAL,)) + b'"' + peek + b'23635+256*' + peek + b'23636+5"'
    load_code = bytes((RANDOMIZE, USR)) + b"l"
    usr = bytes((USR,)) + _number(origin)
    run_client = bytes((RANDOMIZE,)) + usr  # logo first, then the resident at the same origin
    stage = bytes((RANDOMIZE, USR)) + b"(l+" + _number(2) + b")"
    line = b":".join((BLACK_SCREEN, bytes((CLEAR,)) + _number(origin - 1), let + b"l=" + reader,
                      load_code, run_client, load_code, load_code, stage, load_code, run_client)) + b"\r"
    program = (b"\x00\x01" + len(rem).to_bytes(2, "little") + rem
               + b"\x00\x0a" + len(line).to_bytes(2, "little") + line)
    assert origin - 1 - (23755 + len(program)) >= 512, (
        f"BASIC loader ({len(program)} B) leaves only {origin - 1 - (23755 + len(program))} B below CLEAR {origin - 1}"
    )
    # Buffers in the RAM the loader leaves behind (memory_map.h) stay clear of its program and of the code.
    assert _slot("LOW_RAM_END") == origin, f"LOW_RAM_END is not the origin {origin:#06x}"
    assert _slot("LOW_RAM_SCRATCH") >= 23755 + len(program), "LOW_RAM_SCRATCH overlaps the BASIC loader"
    basic = (b"\0\0" + header[2:12] + len(program).to_bytes(2, "little") + (10).to_bytes(2, "little")
             + len(program).to_bytes(2, "little"))
    cold = messages_block()
    assets = assets_block(build)
    staged = [assets]
    for ovl_path in overlay_bins:
        ovl = Path(ovl_path)
        data = ovl.read_bytes()
        assert len(data) <= slot_limit, f"{ovl_path} ({len(data)} B) exceeds {slot_limit} B"
        # The page carries the overlay's length after its slot: _overlay_enter copies only that many bytes.
        image = ovl.with_suffix(".page")
        image.write_bytes(data.ljust(slot_limit, b"\0") + len(data).to_bytes(2, "little"))
        zx0_path = ovl.with_suffix(".zx0")
        subprocess.run(["z88dk-zx0", "-f", str(image), str(zx0_path)], check=True)
        zdata = zx0_path.read_bytes()
        assert 0 < len(zdata) <= slot_limit, f"{zx0_path} ({len(zdata)} B) invalid"
        staged.append(zdata)
    stage_blob = b"".join(len(part).to_bytes(2, "little") for part in staged) + b"".join(staged)
    assert COLD_LOAD + len(cold) == stack_floor, "boot catalogue must end at the reserved stack"
    assert stage_load + len(stage_blob) <= stack_floor, (
        f"staged blob ({len(stage_blob)} B at ${stage_load:04X}) overlaps the tape descriptor at ${stack_floor:04X}"
    )
    tap_bytes = bytearray(_tap_block(basic) + _tap_block(b"\xff" + program)
                          + neon_block(build, origin) + _tap_block(code_header[:-1]) + _tap_block(code[:-1]))
    tap_bytes += _code_tap("OuijaStg", stage_blob, load=stage_load)
    tap_bytes += _code_tap("OuijaCold", cold)
    path.write_bytes(tap_bytes)
    return cold, assets
