"""Fill $5DC0-$5FC9, open the cartridge NMI menu in hidden FuseX, leave it, check the pattern.
usage: fusex-nmi.py [keys that leave the NMI menu, comma separated]   (G is Exit)

fusex-nmi.asm (z88dk-z80asm -b gives fusex-nmi.bin) runs like the client: own stack, IM1, never
back to BASIC. The driver reads the attribute colour and the frame counter from captures."""
import ctypes
import json
import shutil
import sys
import threading
import time
from ctypes import wintypes

import importlib.util
from pathlib import Path

_spec = importlib.util.spec_from_file_location("fp", Path(__file__).with_name("fusex-probe.py"))
fp = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(fp)

CLEAR, LOAD, CODE, RANDOMIZE, USR = 0xFD, 0xEF, 0xAF, 0xF9, 0xC0


def tap(code):
    line = (bytes((CLEAR,)) + fp.number(0x5FFF) + b":" + bytes((LOAD,)) + b'""' + bytes((CODE,)) + b":"
            + bytes((RANDOMIZE, USR)) + fp.number(0x8000) + b"\r")
    program = (10).to_bytes(2, "big") + len(line).to_bytes(2, "little") + line
    size = len(program).to_bytes(2, "little")
    return (fp.block(b"\0\0" + b"nmi       " + size + (10).to_bytes(2, "little") + size) + fp.block(b"\xff" + program)
            + fp.block(b"\0\3" + b"nmi       " + len(code).to_bytes(2, "little") + (0x8000).to_bytes(2, "little")
                       + (0x8000).to_bytes(2, "little")) + fp.block(b"\xff" + code))


def menu_items(user32, menu, path=""):
    for i in range(user32.GetMenuItemCount(menu)):
        text = ctypes.create_unicode_buffer(128)
        user32.GetMenuStringW(menu, i, text, 128, 0x400)
        sub = user32.GetSubMenu(menu, i)
        if sub:
            yield from menu_items(user32, sub, path + text.value + " > ")
        else:
            yield path + text.value, user32.GetMenuItemID(menu, i)


def look(shot, scale=2):
    """(paper colour of attribute row 0 as RGB, the 8 pixels of the byte at $4000)."""
    _, _, image = fp.png_rgb(shot)
    bits = 0
    for x in range(8):
        px, py = (32 + x) * scale + 1, 24 * scale + 1
        r, g, b = image[py][px * 3:px * 3 + 3]
        bits = bits << 1 | (r + g + b < 96)   # black ink on green or red paper
    px, py = (32 + 100) * scale + 1, (24 + 4) * scale + 1
    return tuple(image[py][px * 3:px * 3 + 3]), bits


def run(leave):
    fuse = fp.install()
    flash = (fp.FIRMWARE / "z80/flash.bin").read_bytes()
    profile = fp.HERE / "profile-nmi"
    shutil.rmtree(profile, ignore_errors=True)
    (profile / "xfs").mkdir(parents=True)
    (profile / "spectranet.rom").write_bytes(flash)
    tape = fp.HERE / "nmi.tap"
    tape.write_bytes(tap((fp.HERE / "fusex-nmi.bin").read_bytes()))
    pid, desk, stop = fp.launch(fuse, "48", profile, tape)
    try:
        user32 = ctypes.WinDLL("user32")
        user32.SetThreadDesktop(wintypes.HANDLE(desk))
        user32.GetMenu.restype = wintypes.HANDLE
        user32.GetSubMenu.restype = wintypes.HANDLE
        user32.GetMenu.argtypes = [wintypes.HWND]
        user32.GetSubMenu.argtypes = [wintypes.HANDLE, ctypes.c_int]
        user32.GetMenuItemCount.argtypes = [wintypes.HANDLE]
        user32.GetMenuItemID.argtypes = [wintypes.HANDLE, ctypes.c_int]
        user32.GetMenuStringW.argtypes = [wintypes.HANDLE, wintypes.UINT, wintypes.LPWSTR, ctypes.c_int, wintypes.UINT]
        sys.path.insert(0, str(fp.CTL))
        import fusex_ctl

        time.sleep(20)
        fusex_ctl.keys_windows(pid, ["E", "WAIT:4000", "J", "CTRL+P", "CTRL+P", "ENTER", "WAIT:5000"])
        out = {}
        fusex_ctl.shot_windows(pid, str(fp.HERE / "nmi-1-running.png"))
        out["running"] = look(fp.HERE / "nmi-1-running.png")
        hwnd = fusex_ctl.main_window(pid)
        items = dict(menu_items(user32, user32.GetMenu(hwnd)))
        nmi = [(k, v) for k, v in items.items() if "NMI" in k.upper()]
        out["nmi_menu_item"] = nmi
        user32.PostMessageW(hwnd, 0x0111, nmi[0][1], 0)  # WM_COMMAND
        time.sleep(4)
        fusex_ctl.shot_windows(pid, str(fp.HERE / "nmi-2-menu.png"))
        if leave:
            fusex_ctl.keys_windows(pid, leave + ["WAIT:3000"])
            fusex_ctl.shot_windows(pid, str(fp.HERE / "nmi-3-back.png"))
            out["back"] = look(fp.HERE / "nmi-3-back.png")
            time.sleep(1.3)
            fusex_ctl.shot_windows(pid, str(fp.HERE / "nmi-4-later.png"))
            out["later"] = look(fp.HERE / "nmi-4-later.png")
        print(json.dumps(out, indent=1))
    finally:
        stop()


if __name__ == "__main__":
    worker = threading.Thread(target=run, args=(sys.argv[1].split(",") if len(sys.argv) > 1 else [],))
    worker.start()
    worker.join()
