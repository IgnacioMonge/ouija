"""Capture the scroll mark from the linked Z80 client (2026-12-07): no overlay, the client
draws it. Drives the scene of tools/test_v40.py up to ui-v40-contacts-scroll, then scrolls the
chat to the top of its history and back. Writes scroll-mark.gif, scroll-mark.png (rest / half
way / top of the history) and scroll-mark-zoom.png. The idea comes from SPX Browser in
Spectranext firmware beta 2.1-9ba5a90d (spx-browser-2.1-scrollbar.png). Needs the LAN-profile
build in build/.
"""
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent
sys.path.insert(0, str(OUT.parents[1] / "tools"))
from PIL import Image  # noqa: E402
import test_ui  # noqa: E402
import test_v40  # noqa: E402
from test_ui import COUNT, SCROLL, call, chat_at, key, receive, screen_address, settle_lobby  # noqa: E402

EXTRA = [
    "The label says SIDE B but the counter starts at 000, so somebody rewound it on purpose.",
    "Load it with the volume at seven. Anything louder and the second block fails.",
    "After the loading screen there is a menu with only one option: ASK.",
    "I typed a question and the planchette moved to the letters by itself.",
    "It spelled your name. Then it spelled the name of the street where we grew up.",
    "Are you still there? Your light went yellow.",
]


def render(m):
    """Decode the screen as test_ui.snapshot does."""
    screen = bytes(m.memory[0x4000:0x5B00])
    pixels = []
    for y in range(192):
        for x in range(256):
            attr = screen[6144 + (y // 8) * 32 + x // 8]
            bit = screen[screen_address(x, y) - 0x4000] >> (7 - x % 8) & 1
            colour = attr & 7 if bit else attr >> 3 & 7
            level = 255 if attr & 64 else 192
            pixels.append(tuple(level if colour & c else 0 for c in (2, 4, 1)))
    image = Image.new("RGB", (256, 192))
    image.putdata(pixels)
    return image


class Done(Exception):
    pass


def scene(m, name):
    if name != "ui-v40-contacts-scroll":
        return
    frames = []  # (image, milliseconds, label)

    def rest(ms=900):
        for _ in range(45):  # the mark goes 45 frames after the last scroll
            call(m, "_scroll_mark_tick")
        frames.append((render(m), ms, "rest"))

    rest(1200)
    for j, text in enumerate(EXTRA):
        receive(m, 0, 200 + j, text)
    settle_lobby(m)
    rest()
    print("chat rows", m.memory[chat_at(m, 0, COUNT)])
    while True:  # older, one row a key, to the top of the history
        before = m.memory[chat_at(m, 0, SCROLL)]
        key(m, 128)
        if m.memory[chat_at(m, 0, SCROLL)] == before:
            break
        frames.append((render(m), 110, "chat"))
    frames.append((render(m), 1000, "chat-top"))
    rest()
    while m.memory[chat_at(m, 0, SCROLL)]:  # and back to the newest row
        key(m, 129)
        frames.append((render(m), 110, "chat"))
    frames.append((render(m), 1000, "chat"))
    rest(1200)
    raise Done(frames)


def main():
    test_ui.snapshot = scene  # also keeps the test's own PNGs out of build/
    try:
        test_v40.check_v40()
    except Done as done:
        frames = done.args[0]
    else:
        raise SystemExit("scene not reached")
    big = [f.resize((768, 576), Image.Resampling.NEAREST) for f, _, _ in frames]
    big[0].save(OUT / "scroll-mark.gif", save_all=True, append_images=big[1:],
                duration=[ms for _, ms, _ in frames], loop=0)
    moving = [f for f, _, label in frames if label == "chat"]
    pick = [frames[0][0], moving[len(moving) // 4], next(f for f, _, label in frames if label == "chat-top")]
    sheet = Image.new("RGB", (3 * 512 + 16, 384), (40, 40, 40))
    for i, f in enumerate(pick):
        sheet.paste(f.resize((512, 384), Image.Resampling.NEAREST), (i * 520, 0))
    sheet.save(OUT / "scroll-mark.png")
    zoom = Image.new("RGB", (2 * 128 + 8, 512), (40, 40, 40))
    for i, f in enumerate(pick[1:]):
        zoom.paste(f.crop((164, 24, 196, 152)).resize((128, 512), Image.Resampling.NEAREST), (i * 136, 0))
    zoom.save(OUT / "scroll-mark-zoom.png")
    print(len(frames), "frames")


main()
