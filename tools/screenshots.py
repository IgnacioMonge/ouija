"""README screenshots, taken from the linked Z80 client: no emulator window, no host redraw.
Needs the build in build/ (tools/build.py). Writes the logo, the PNGs and the GIFs of docs/img.
The cast and the conversation are those of the approved v40 scene in tools/test_v40.py,
with a second Alex to show the badge that tells twin names apart.
"""

import z80
from PIL import Image

from test_ui import (
    _TAP,
    LIST,
    LISTS,
    ROOT,
    SCROLL,
    TABLE,
    call,
    chat_at,
    clock,
    key,
    link,
    menu_choose,
    menu_open,
    peer,
    peer_state,
    ready,
    receipt,
    receive,
    screen_address,
    settle_lobby,
    sram_write,
    stubbed_client,
)

OUT = ROOT / "docs/img"
CAST = (
    ("Felissa", 0, 0),
    ("Ada", 1, 1),
    ("Bruno", 2, 0),
    ("Iris", 0, 0),
    ("Nico", 0, 0),
    ("Vega", 2, 1),
    ("Leo", 0, 0),
    ("Mara", 1, 0),
    ("Pixel", 0, 0),
    ("Nora", 0, 1),
    ("Teo", 0, 0),
    ("Luna", 1, 0),
    ("Alex", 0, 0),  # a second Alex: the lobby tells twins apart with a badge
    ("Alex", 1, 0),
    ("Noa", 2, 0),
    ("Max", 0, 1),
)
TALK = (
    (False, "Hi there!"),
    (True, "Hi! Loud and clear."),
    (False, "Got your tape ready?"),
    (
        True,
        "I found it in the blue box with the handwritten label. Side A has the game we used to "
        "play after school.",
    ),
    (
        False,
        "I remember the bird on the stairs. We spent all afternoon in the first room and never "
        "found out what the key was for.",
    ),
    (True, "Mine's rewound. Is yours?"),
)
DRAFT = "Brilliant! I've got the same tape here. Shall we load it together?"
MORE = (
    "The label says SIDE B but the counter starts at 000, so somebody rewound it on purpose.",
    "Load it with the volume at seven. Anything louder and the second block fails.",
    "After the loading screen there is a menu with only one option: ASK.",
    "I typed a question and the planchette moved to the letters by itself.",
)


def render(m):
    """The ULA picture, decoded as test_ui.snapshot does."""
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


def big(image, scale):
    return image.resize((256 * scale, 192 * scale), Image.Resampling.NEAREST)


def save(image, name, scale=2):
    """2x beside text, 3x across the page: GitHub cannot scale pixel art without blurring it."""
    big(image, scale).quantize(16).save(OUT / (name + ".png"), optimize=True)
    print(name + ".png")


def animate(frames, name, scale=2):
    """frames: (image, milliseconds)."""
    images = [big(f, scale) for f, _ in frames]
    images[0].save(
        OUT / (name + ".gif"),
        save_all=True,
        append_images=images[1:],
        duration=[ms for _, ms in frames],
        loop=0,
        optimize=True,
    )
    print(name + ".gif", len(frames), "frames")


def say(m, text):
    """Type and send a message; its receipt arrives at once."""
    for ch in text:
        key(m, ch)
    key(m, 13)
    at = TABLE["_pending_id"]
    receipt(m, 0, int.from_bytes(m.memory[at : at + 2], "little"))


def session():
    """Sixteen contacts, a request from Iris, an unread message from Ada and a chat with Felissa."""
    m = stubbed_client()
    call(m, "_app_init")
    ready(m)
    for slot, (name, presence, favourite) in enumerate(CAST):
        m.set_memory_block(
            TABLE["_saved_is_blocked"], bytes((0x2E, int(name == "Pixel"), 0xC9))
        )
        peer(m, slot, name, presence, favourite)
    for slot in (4, 10, 12, 13, 14, 15):
        peer_state(m, slot, 0, 0)
    call(m, "_app_request", 3)
    link(m, 0)
    clock(m, 14, 23, 9)
    seq = 0
    for incoming, text in TALK:
        if incoming:
            seq += 1
            receive(m, 0, seq, text)
        else:
            say(m, text)
    return m


def rest(m, frames=250):
    """Let a notice expire and the blink reach its lit phase."""
    for _ in range(frames):
        call(m, "_ui_tick")
    while not m.memory[TABLE["_blink_on"]] or m.memory[TABLE["_caret_ticks"]] >= 25:
        call(m, "_ui_tick")
    settle_lobby(m)


def saved_lists(m):
    """The friends and blocked files, as the cartridge holds them: the cast's own serials."""
    m.set_memory_block(TABLE["_lists_ready"], b"\x01\x01")
    for at, magic, slots in ((0, b"OZF2", (1, 5, 9, 15)), (LIST, b"OZB2", (8,))):
        data = bytearray(LIST)
        data[:4] = magic
        for i, slot in enumerate(slots):
            data[4 + i * 8 : 12 + i * 8] = (slot + 10).to_bytes(8, "big")
        for byte in data[: LIST - 1]:
            data[LIST - 1] ^= byte
        sram_write(m, LISTS, at, data)


def neon():
    """The TAP's own loader, frame by frame, as test_ui.neon_loader_test runs it."""
    origin = TABLE["__crt_org_code"]
    m = z80.Z80Machine()
    m.set_memory_block(origin, _TAP[3][1:-1])
    m.set_memory_block(0x0038, b"\xfb\xc9")  # EI; RET for each ROM frame
    m.set_memory_block(0x5FF0, b"\x00\x10")
    m.pc, m.sp, m.iy = origin, 0x5FF0, 0x5C3A
    m.set_breakpoint(0x1000)
    frames = []
    while m.pc != 0x1000:
        assert len(frames) < 500, "the loader never handed over"
        m.ticks_to_stop = 69888
        m.run()
        if m.halted:
            frames.append(render(m))
            m.on_handle_active_int()
    return frames


def connecting():
    """Neon start-up at its own pace, then the three steps of the connection card."""
    frames = []
    for image in neon():
        if frames and frames[-1][0].tobytes() == image.tobytes():
            frames[-1] = (image, frames[-1][1] + 20)
        else:
            frames.append((image, 20))
    frames[-1] = (frames[-1][0], 1500)
    m = stubbed_client()
    call(m, "_app_init")
    shots = []
    m.sdk_stubs = {
        TABLE["_net_identify"]: (
            lambda: (shots.append(render(m)), setattr(m, "hl", 0x2400)),
            2,
        )
    }
    m.set_breakpoint(TABLE["_net_identify"])
    call(m, "_app_connect")
    for phase in (2, 3):
        call(m, "_app_lobby_phase", phase)
        shots.append(render(m))
    animate(frames + [(s, 1300) for s in shots[:-1]] + [(shots[-1], 2500)], "startup")


def chat():
    m = session()
    rest(m)  # the lobby redraws one name a frame
    frames = [(render(m), 1200)]
    for i, ch in enumerate(DRAFT):
        key(m, ch)
        if i % 2:
            frames.append((render(m), 70))
    receive(m, 1, 1, "Hi!")
    rest(m, 8)
    save(render(m), "chat")
    frames.append((render(m), 1500))
    key(m, 13)
    frames.append((render(m), 600))
    at = TABLE["_pending_id"]
    receipt(m, 0, int.from_bytes(m.memory[at : at + 2], "little"))
    frames.append((render(m), 900))
    receive(m, 0, 4, "Yes! Volume at seven. Three, two, one... PLAY.")
    frames.append((render(m), 2500))
    animate(frames, "hero", 3)


def scroll():
    """The scroll mark: four dots on the frame's right line, only while the history moves."""
    m = session()
    for seq, text in enumerate(MORE, 10):
        receive(m, 0, seq, text)
    rest(m)
    frames = [(render(m), 1200)]
    for code, pause in (
        (128, 1000),
        (129, 300),
    ):  # to the oldest row, then back to the newest
        while True:
            before = m.memory[chat_at(m, 0, SCROLL)]
            key(m, code)
            if m.memory[chat_at(m, 0, SCROLL)] == before:
                break
            frames.append((render(m), 110))
        frames[-1] = (frames[-1][0], pause)
    for _ in range(45):  # the mark goes 45 frames after the last scroll
        call(m, "_scroll_mark_tick")
    frames.append((render(m), 1200))
    animate(frames, "scroll")


def themes():
    m = session()
    for ch in DRAFT:
        key(m, ch)
    rest(m)
    shots = []
    for theme in "1234":
        call(m, "_ui_key", ord(theme))
        shots.append(render(m))
    animate([(s, 1600) for s in shots], "themes")
    # One screen, four slanted bands: every theme draws the same pixels in its own palette.
    split = Image.new("RGB", (256, 192))
    for y in range(192):
        for x in range(256):
            band = min(3, max(0, (x + (96 - y) // 4) // 64))
            split.putpixel((x, y), shots[band].getpixel((x, y)))
    save(split, "themes", 3)


def lobby_and_menu():
    m = session()
    key(m, 3)  # BREAK: from the editor to the contact list
    while m.memory[TABLE["_selected"]] != 3:  # Iris, who is asking
        key(m, 11)
    rest(m, 8)
    save(render(m), "request")
    while m.memory[TABLE["_selected"]] != 6:  # Leo, in the lobby
        key(m, 10)
    rest(m)
    menu_open(m, 1)
    key(m, 13)
    save(render(m), "menu")
    key(m, 3)
    for _ in range(16):
        key(m, 10)
    rest(m)
    save(render(m), "lobby")


def panels():
    m = session()
    m.set_memory_block(0x2400, b"Ignacio\0")
    call(m, "_net_set_alias", 0x2400)
    saved_lists(m)
    rest(m)
    menu_choose(m, 4, 0)
    for name in (
        "config-settings",
        "config-sounds",
        "config-friends",
    ):
        save(render(m), name)
        key(m, 6)
    key(m, 3)
    menu_choose(m, 5, 0)
    save(render(m), "help")
    key(m, 6)
    save(render(m), "about")


def logo():
    """The wordmark and its caption as the last neon frame draws them, without the banner's version
    label, as pixel rectangles: one SVG for a dark page and one for a light page."""
    last = neon()[-1].crop((64, 88, 192, 112))  # where the loader centres the mark
    picture = Image.eval(
        last, lambda level: 255 if level else 0
    )  # the frame is not BRIGHT
    left, top, right, bottom = picture.getbbox()
    for name, inks in (
        (
            "logo-dark",
            {
                (255, 255, 255): "#f0f3f6",
                (0, 255, 255): "#00e5ff",
                (255, 255, 0): "#ffe600",
            },
        ),
        (
            "logo-light",
            {
                (255, 255, 255): "#1f2328",
                (0, 255, 255): "#0097b2",
                (255, 255, 0): "#e09b00",
            },
        ),
    ):
        rects = []
        for y in range(top, bottom):
            x = left
            while x < right:
                colour = picture.getpixel((x, y))
                run = x
                while run < right and picture.getpixel((run, y)) == colour:
                    run += 1
                if colour != (0, 0, 0):
                    rects.append(
                        f'<rect x="{x - left}" y="{y - top}" width="{run - x}" height="1" fill="{inks[colour]}"/>'
                    )
                x = run
        width, height = right - left, bottom - top
        (OUT / (name + ".svg")).write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" width="{width * 4}" '
            f'height="{height * 4}" shape-rendering="crispEdges" role="img" aria-label="OUI-JA! Is anyone there?">'
            + "".join("\n" + rect for rect in rects)
            + "\n</svg>\n",
            encoding="utf-8",
            newline="\n",
        )
        print(name + ".svg", width, "x", height, len(rects), "rects")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for scene in (logo, connecting, chat, scroll, themes, lobby_and_menu, panels):
        scene()


if __name__ == "__main__":
    main()
