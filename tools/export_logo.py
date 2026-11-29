"""Export dot-free SVG lettering to the banner's 80x16 bitmap (requires PySide6)."""
from pathlib import Path

from PySide6.QtCore import QRectF
from PySide6.QtGui import QImage, QPainter
from PySide6.QtSvg import QSvgRenderer

ROOT = Path(__file__).resolve().parents[1]


def main():
    svg = QSvgRenderer(str(ROOT / "assets/ouija.svg"))
    assert svg.isValid()
    letters = ["letter-" + char for char in "ouija"]
    assert all(svg.elementExists(letter) for letter in letters)
    widths = [svg.boundsOnElement(letter).width() for letter in letters]
    scale = 74 / (sum(widths) + 4 * 26)
    image = QImage(80 * 8, 16 * 8, QImage.Format_RGB32)
    image.fill(0)
    painter = QPainter(image)
    # Give j its own space and the common baseline, so its foot cannot sit under i.
    x = 3
    for letter, width in zip(letters, widths):
        svg.render(painter, letter, QRectF(x * 8, 8, width * scale * 8, 14 * 8))
        x += (width + 26) * scale
    painter.end()
    # Supersample before thresholding to preserve the small curves.
    bits = [sum(max(image.pixelColor(x * 8 + dx, y * 8 + dy).getRgb()[:3])
                for dy in range(8) for dx in range(8)) >= 128 * 64
            for y in range(16) for x in range(80)]
    # Thin the lower bowls from inside to three pixels, keeping stems and the baseline.
    for y in (10, 11):
        for x in range(80):
            bits[y * 80 + x] &= bits[(y - 2) * 80 + x]
    assert not any(bits[:80] + bits[-80:])
    assert all(not bits[y * 80 + x] for y in range(16) for x in (*range(3), *range(77, 80)))
    data = bytes(sum(bits[y * 80 + x + bit] << (7 - bit) for bit in range(8))
                 for y in range(16) for x in range(0, 80, 8))
    assert len(data) == 160 and any(data)
    (ROOT / "assets/logo.bin").write_bytes(data)


if __name__ == "__main__":
    main()
