"""Extract the live UI's empty frame and menu from the approved Spectrum SCREEN$."""

from pathlib import Path
import subprocess


def offset(row, scan, col):
    return ((row & 24) << 8) + scan * 256 + (row & 7) * 32 + col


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

    def blank(row, start, stop, attr):
        for scan in range(8):
            pos = offset(row, scan, start)
            frame[pos : pos + stop - start] = bytes(stop - start)
        pos = 6144 + 32 * row + start
        frame[pos : pos + stop - start] = bytes([attr]) * (stop - start)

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

    menu = b"".join(frame[offset(23, s, 1) : offset(23, s, 31)] for s in range(2, 6))
    (build / "v40-menu.bin").write_bytes(menu + frame[-32:])
    # Keep the rounded edge pixels in place; EDIT reveals the row by its attributes.
    frame[-32:] = bytes(32)
    # z88dk's matching compressor and standard Z80 decoder need no resident work buffer.
    source = build / "v40-frame.bin"
    source.write_bytes(frame)
    subprocess.run(
        ["z88dk-zx0", "-f", str(source), str(build / "v40-frame.zx0")], check=True
    )
