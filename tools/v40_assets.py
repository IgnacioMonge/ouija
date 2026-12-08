"""Extract the live UI's empty frame and menu from the approved Spectrum SCREEN$."""

from pathlib import Path
import subprocess

from cold import version


def offset(row, scan, col):
    return ((row & 24) << 8) + scan * 256 + (row & 7) * 32 + col


# Ink 0..7, chat bar, contacts bar, selected contact. Used by the Z80 and the frame.
PALETTES = (
    (0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47, 0x69,0x4E,0x4F),  # SPCTNX
    (0x00,0x04,0x44,0x44,0x44,0x04,0x44,0x04, 0x20,0x20,0x20),  # TERMNL
    (0x09,0x0F,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F, 0x29,0x39,0x29),  # COMNDR
    (0x3F,0x38,0x38,0x38,0x38,0x38,0x38,0x38, 0x07,0x07,0x07),  # ALTOX
)


# Bottom rail tabs, each label at Ikkle column 4 + 10 * tab (taboption_find_tab). The approved
# mockup reads STATUS USER THEME CONFIG HELP ABOUT; VIEW joins and INFO groups HELP and ABOUT
# (user decision 2026-12-07), so tabs 2..5 are drawn here with the client's Ikkle font.
MENU_TABS = ("STATUS", " USER ", " VIEW ", "THEME ", "CONFIG", " INFO ")  # as the root labels


def ikkle_font(root=Path(__file__).resolve().parent.parent):
    lines = (root / "src/ui_render.asm").read_text().split("ikkle_packed:\n", 2)[2].splitlines()
    data = []
    for line in lines:
        line = line.split(";")[0].strip()
        if not line.upper().startswith("DEFB"):
            break
        data += [int(v, 16) for v in line[4:].split(",")]
    return bytes(data)


def relabel_menu(screen, font=None):
    """Draw tabs 2..5 of row 23 (scans 2..5) in place; tabs 0 and 1 keep the mockup's pixels."""
    font = font or ikkle_font()
    def nibble(col, scan, value):
        pos = offset(23, scan, col // 2)
        shift = 0 if col & 1 else 4
        screen[pos] = (screen[pos] & ~(15 << shift) & 255) | (value << shift)
    for tab in range(6):
        start = 4 + 10 * tab
        if tab >= 2:
            for col in range(start - 2, start + 8):
                for scan in range(2, 6):
                    nibble(col, scan, 0)
        for n, char in enumerate(MENU_TABS[tab]):
            at = (ord(char) - 32) * 2
            rows = (font[at] >> 4, font[at] & 15, font[at + 1] >> 4, font[at + 1] & 15)
            for scan, bits in enumerate(rows, start=2):
                if tab < 2:
                    assert screen[offset(23, scan, (start + n) // 2)] >> (0 if (start + n) & 1 else 4) & 15 == bits, \
                        ("mockup tab position", tab, char)
                else:
                    nibble(start + n, scan, bits)
    return screen


def frame_colour(source, palette):
    ink, paper = source & 7, (source >> 3) & 7
    if not paper:
        return palette[ink]
    if ink:
        return palette[9 if paper == 1 else 8]
    attr = palette[paper]
    return (attr & 0xC0) | ((attr & 7) << 3) | ((attr >> 3) & 7)


def compress(build, name, data):
    source = build / (name + ".bin")
    source.write_bytes(data)
    subprocess.run(["z88dk-zx0", "-f", str(source), str(build / (name + ".zx0"))], check=True)


def prepare(reference: Path, build: Path):
    frame = bytearray(reference.read_bytes())
    if len(frame) != 6912:
        raise ValueError("v40 reference must contain bitmap and attributes")

    # "IS ANYONE THERE?" from the approved Ikkle4 mockup. XOR preserves the
    # logo and its mixed INK/PAPER polarity across the last two glyph pixels.
    subtitle = (
        "9c 76 57 67 1d 5d dd c0",
        "98 55 75 56 09 d9 58 c0",
        "84 75 25 54 09 51 90 00",
        "9c 55 27 57 09 5d 5c 80",
    )
    for scan, row in enumerate(subtitle, start=2):
        pos = offset(2, scan, 1)
        for col, mask in enumerate(bytes.fromhex(row)):
            frame[pos + col] ^= mask

    # The A ends at x=119, the exclamation starts at x=124. Keep the dev suffix lowercase.
    label = version()
    assert 0 < len(label) <= 8, "version must fit between the J and the exclamation"
    font = ikkle_font()
    lowercase = {"d": 0x1357, "e": 0x0363, "v": 0x0552}
    for col, ch in enumerate(label, start=30 - len(label)):
        if ch in lowercase:
            glyph = lowercase[ch]
        else:
            assert 32 <= ord(ch) < 96, f"unsupported banner character {ch!r}"
            at = (ord(ch) - 32) * 2
            glyph = int.from_bytes(font[at:at + 2], "big")
        for scan in range(4):
            nibble = glyph >> (12 - 4 * scan) & 15
            frame[offset(2, scan + 2, col // 2)] ^= nibble << (0 if col & 1 else 4)

    def blank(row, start, stop, attr):
        for scan in range(8):
            pos = offset(row, scan, start)
            frame[pos : pos + stop - start] = bytes(stop - start)
        pos = 6144 + 32 * row + start
        frame[pos : pos + stop - start] = bytes([attr]) * (stop - start)

    # Left-align CONTACTS to match the 5 px inner margin of the CHAT title (H1).
    for scan in range(1, 7):
        pos = offset(3, scan, 24)
        bits = int.from_bytes(frame[pos : pos + 7], "big")
        frame[pos : pos + 7] = ((bits << 11) & ((1 << 56) - 1)).to_bytes(7, "big")

    # Keep the original border cells, logo, CONTACTS title, input prompt and menu.
    blank(1, 27, 31, 0x47)
    blank(2, 27, 31, 0x47)
    blank(3, 1, 22, 0x68)
    for row in range(5, 17):
        blank(row, 1, 22, 0x47)
        blank(row, 24, 31, 0x47)
    blank(18, 1, 22, 0x69)
    blank(18, 24, 31, 0x4E)
    blank(20, 2, 31, 0x47)
    blank(21, 1, 31, 0x47)

    relabel_menu(frame, font)
    menu = b"".join(frame[offset(23, s, 1) : offset(23, s, 31)] for s in range(2, 6))
    (build / "v40-menu.bin").write_bytes(menu + frame[-32:])
    # Keep the rounded edge pixels in place; EDIT reveals the row by its attributes.
    frame[-32:] = bytes(32)
    compress(build, "v40-frame", frame)
    (build / "v40-palettes.bin").write_bytes(b"".join(bytes(p) for p in PALETTES))
    # EDIT owns row 23. Preserve the other 736 cells' original ink/paper polarity.
    for theme, palette in enumerate(PALETTES, 1):
        attrs = bytes(frame_colour(value, palette) for value in frame[6144:-32])
        compress(build, f"v40-attrs-{theme}", attrs)
