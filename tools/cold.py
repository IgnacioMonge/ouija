"""The cold page: the notice catalogue (src/messages.h) and the compressed v40 frame, the data
Memoria keeps in cartridge SRAM instead of the resident image (src/memory_map.h).

block() lays it out as memory_boot expects: MESSAGE_BYTES per text in catalogue order, then the
ZX0 frame at MEMORY_FRAME_AT, the four ZX0 theme attribute planes from MEMORY_THEMES_AT and the
raw menu strip at MEMORY_MENU_AT. tap() turns appmake's TAP into the shipped one: its loader also
blacks out the screen and, after the CODE block, loads this block at MEMORY_COLD_LOAD ($4000).
The ROM prints each "Bytes:" header on the lower two lines, so the block keeps to the first two
thirds of the display file and nothing writes it between its load and memory_boot."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MESSAGE_BYTES = 37
COLD_LOAD, COLD_LIMIT = 0x4000, 4096
ENTRY = re.compile(r'X\((\w+), "([^"\\]*)"\)')
# BASIC tokens
CLEAR, BORDER, PAPER, INK, CLS, LOAD, CODE, RANDOMIZE, USR, VAL, NOT, PI = (
    0xFD, 0xE7, 0xDA, 0xD9, 0xFB, 0xEF, 0xAF, 0xF9, 0xC0, 0xB0, 0xC3, 0xA7)


def catalog(header=ROOT / "src/messages.h"):
    text = header.read_text(encoding="ascii")
    size = int(re.search(r"#define MESSAGE_BYTES (\d+)u", text).group(1))
    assert size == MESSAGE_BYTES, "messages.h and cold.py disagree on the record size"
    entries = ENTRY.findall(text[text.index("#define OUIJA_MESSAGES"):])
    assert entries and len({name for name, _ in entries}) == len(entries)
    out = bytearray()
    for name, message in entries:
        data = message.encode("ascii")
        assert len(data) < MESSAGE_BYTES, ("notice wider than 36 columns", name)
        out += data.ljust(MESSAGE_BYTES, b"\0")
    return bytes(out), len(entries)


def _slot(name, header=ROOT / "src/memory_map.h"):
    return int(re.search(rf"#define {name} (\d+)u", header.read_text(encoding="ascii")).group(1))


def block(build):
    texts, _ = catalog()
    frame_slot, theme_slot = _slot("MEMORY_FRAME_SLOT"), _slot("MEMORY_THEME_SLOT")
    frame = (Path(build) / "v40-frame.zx0").read_bytes()
    assert len(frame) <= frame_slot, f"v40 frame {len(frame)} B exceeds its {frame_slot} B slot"
    data = texts + frame.ljust(frame_slot, b"\0")
    for theme in range(1, 5):
        plane = (Path(build) / f"v40-attrs-{theme}.zx0").read_bytes()
        assert len(plane) <= theme_slot, f"theme {theme} plane {len(plane)} B exceeds {theme_slot} B"
        data += plane.ljust(theme_slot, b"\0")
    menu = (Path(build) / "v40-menu.bin").read_bytes()
    assert len(menu) == _slot("MEMORY_MENU_BYTES"), "menu strip size"
    data += menu
    assert len(data) <= COLD_LIMIT, f"cold page {len(data)} B exceeds {COLD_LIMIT} B"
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


def tap(build, name="OuijaZX"):
    """Rewrite build/<name>.tap in place and return the cold block it carries."""
    path = Path(build) / f"{name}.tap"
    header, _, code_header, code = _blocks(path.read_bytes())
    assert header[:2] == b"\0\0" and code_header[:2] == b"\0\3", "unexpected appmake TAP"
    origin = int.from_bytes(code_header[14:16], "little")
    zero = bytes((NOT, PI))
    line = (bytes((CLEAR,)) + _number(origin - 1) + b":" + bytes((BORDER,)) + zero + b":"
            + bytes((PAPER,)) + zero + b":" + bytes((INK,)) + zero + b":" + bytes((CLS,)) + b":"
            + bytes((LOAD,)) + b'""' + bytes((CODE,)) + b":" + bytes((LOAD,)) + b'""' + bytes((CODE,))
            + b":" + bytes((RANDOMIZE, USR)) + _number(origin) + b"\r")
    program = (10).to_bytes(2, "big") + len(line).to_bytes(2, "little") + line
    basic = (b"\0\0" + header[2:12] + len(program).to_bytes(2, "little") + (10).to_bytes(2, "little")
             + len(program).to_bytes(2, "little"))
    cold = block(build)
    cold_header = (b"\0\3" + b"OuijaCold ".ljust(10) + len(cold).to_bytes(2, "little")
                   + COLD_LOAD.to_bytes(2, "little") + (32768).to_bytes(2, "little"))
    path.write_bytes(_tap_block(basic) + _tap_block(b"\xff" + program) + _tap_block(code_header[:-1])
                     + _tap_block(code[:-1]) + _tap_block(cold_header) + _tap_block(b"\xff" + cold))
    return cold
