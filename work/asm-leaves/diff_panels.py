"""Draw the six panels of the PANELS overlay over random lists and settings; print one hash per step."""

import hashlib, pathlib, random, re, sys

sys.path.insert(0, "tools")
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diffstate import seed_foreign, state
from test_ui import (
    LIST,
    LISTS,
    TABLE,
    call,
    key,
    menu_choose,
    peer,
    ready,
    sram_write,
    stubbed_client,
)

m = stubbed_client()
seed_foreign(m)
call(m, "_app_init")
ready(m)
names = ("Ada", "Bob_Longname", "C", "Daniel", "Guillermo_II", "Zoe")
for slot, name in enumerate(names):
    peer(m, slot, name, slot % 3, int(slot == 0))
FACTS, CACHE, READY = TABLE["_app_facts"], TABLE["_chat_cache"], TABLE["_lists_ready"]
rng = random.Random(20261211)


def lists():
    """Both saved lists: none, a few or all 32 entries, some of them serials of known contacts."""
    for at, magic in ((0, b"OZF2"), (LIST, b"OZB2")):
        data = bytearray(LIST)
        data[:4] = magic
        fill = rng.choice((0, 0.1, 0.3, 0.6, 1))
        for i in range(32):
            if rng.random() < fill:
                data[4 + i * 8 : 12 + i * 8] = rng.choice(
                    (rng.randrange(10, 16), rng.randrange(16, 4000))
                ).to_bytes(8, "big")
        for byte in data[: LIST - 1]:
            data[LIST - 1] ^= byte
        sram_write(m, LISTS, at, data)
    m.set_memory_block(READY, bytes(rng.choice((1, 1, 1, 0, 2)) for _ in range(2)))


def shot(tag):
    print(
        tag,
        hashlib.sha256(bytes(m.memory[0x4000:0x5B00])).hexdigest()[:16],
        hashlib.sha256(bytes(m.memory[CACHE : CACHE + 12 * 43])).hexdigest()[:10],
        bytes(m.memory[FACTS + 3 : FACTS + 5]).hex(),
        state(m),
        flush=True,
    )


lists()
menu_choose(m, 4, 0)  # CONFIG opens SETTINGS: the overlay is in its slot from here on
# A mutation goes in once the overlay is loaded; no step loads another overlay over it.
OVL = {
    n: int(v, 16)
    for n, v in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)",
        pathlib.Path("build/ovl_panels.map").read_text(),
        re.M,
    )
}
for spec in sys.argv[2:]:
    sym, off, val = spec.split(",")
    m.memory[OVL[sym] + int(off)] = int(val)
shot("start")
for step in range(int(sys.argv[1])):
    act = rng.randrange(10)
    try:
        if (
            act < 4
        ):  # any panel, any entry, any settings: the facts as the application could leave them and beyond
            if rng.random() < 0.5:
                lists()
            m.memory[FACTS + 3] = rng.choice((1, 1, 2, 2, 3, 4, 5, 6, 7, 200))
            m.memory[FACTS + 4] = rng.choice(
                (0, 1, 2, 3, 4, 5, 7, 8, 9, 20, 31, 32, 40, 255)
            )
            m.memory[FACTS + 11] = (
                rng.choice((rng.randrange(-12, 15), rng.randrange(-128, 128))) & 255
            )
            m.memory[FACTS + 12] = rng.choice((1, 2, 3, 4, 0, 5))
            m.memory[FACTS + 13] = rng.randrange(5)
            m.memory[FACTS + 14] = rng.randrange(3)
            m.memory[FACTS + 15] = rng.randrange(2)
            call(m, "_saved_config")
            m.memory[m.hl] = rng.randrange(32)
            if rng.random() < 0.3:
                m.memory[TABLE["_current_theme"]] = rng.randrange(1, 5)
            call(m, "_ui_render", rng.choice((16, 16, 4)))
        elif (
            act < 8
        ):  # the keys of the panels, except ENTER on a saved list: that loads the SAVED overlay
            if not 1 <= m.memory[FACTS + 3] <= 6:
                m.memory[FACTS + 3], m.memory[FACTS + 4] = 5, 0
                call(m, "_ui_render", 16)
            for _ in range(rng.randrange(1, 6)):
                k = rng.choice((6, 8, 10, 11, 10, 11, 13))
                if k == 13 and m.memory[FACTS + 3] < 3:
                    continue
                key(m, k, raw=True)
        elif act == 8 and rng.random() < 0.5:
            # a footer row whose cache or ink no longer says what is on screen must be drawn again
            row = rng.choice((10, 11))
            if rng.random() < 0.25: m.memory[0x58A1 + row * 32] ^= 0x47
            else: m.memory[CACHE + row * 43 + rng.choice((39, 40, 42))] ^= rng.choice((1, 0x6F, 0xFF))
            call(m, "_ui_render", 4)     # UI_ALL would forget the whole cache first
        elif act == 8:
            call(m, "_ui_render", rng.choice((16, 4, 1, 2, 8)))
        else:
            for _ in range(rng.randrange(1, 30)):
                call(m, "_ui_tick")
    except AssertionError as error:
        print("assert", step, act, str(error)[:60])
    shot(f"{step}:{act}")
