"""Count the SRAM pages RESERVEPAGE hands out and probe $7FFD banking, in FuseX with the
Z80 side of firmware 1.4-5217bab9. FuseX runs on a private Win32 desktop (never shown).

usage: fusex-probe.py 48|128 [seconds to wait for boot] [keys that reach 48 BASIC, comma separated]

After boot the 48K run sits in the Spectranet Index (E leaves it); the 128K run sits in the
Spectranext menu (DOWN x5, ENTER picks "48 BASIC").

fusex-probe.asm (z88dk-z80asm -b gives fusex-probe.bin) goes in a TAP behind a BASIC loader that prints 112 result bytes. The driver posts
LOAD "" to the hidden window, captures it with PrintWindow and decodes the printed digits by
matching the 48K ROM font, so no byte is read by eye. FuseX's GDB server cannot be used on
this Windows build: it fails at start with WSANOTINITIALISED (10093).
"""
import ctypes
import hashlib
import json
import os
import shutil
import struct
import sys
import threading
import time
import zlib
from ctypes import wintypes
from pathlib import Path

HERE = Path(__file__).resolve().parent
STOCK = Path(r"C:/dev/OuijaZX/build/fusex/1.10.0-fusex-0.8")
FIRMWARE = Path(r"C:/dev/SpectraNext/build/firmware/1.4-5217bab9")
TOOLS = Path(r"C:/dev/OuijaZX/.claude/worktrees/memory-audit-34361e/tools")
CTL = Path(r"C:/dev/NetChessZX/tools")
FX = HERE / "fx"
RES, RES_BYTES = 0x9000, 0x70
CLEAR, LOAD, CODE, RANDOMIZE, USR, FOR, TO, PRINT, PEEK, NEXT, VAL = 0xFD, 0xEF, 0xAF, 0xF9, 0xC0, 0xEB, 0xCC, 0xF5, 0xBE, 0xF3, 0xB0


def block(payload):
    checksum = 0
    for byte in payload:
        checksum ^= byte
    return (len(payload) + 1).to_bytes(2, "little") + payload + bytes((checksum,))


def number(value):
    return bytes((VAL,)) + b'"' + str(value).encode() + b'"'


def tap(code):
    line = (bytes((CLEAR,)) + number(0x7FFF) + b":" + bytes((LOAD,)) + b'""' + bytes((CODE,)) + b":"
            + bytes((RANDOMIZE, USR)) + number(0x8000) + b":"
            + bytes((FOR,)) + b"i=" + number(RES) + bytes((TO,)) + number(RES + RES_BYTES - 1) + b":"
            + bytes((PRINT, PEEK)) + b'i;" ";:' + bytes((NEXT,)) + b"i\r")
    program = (10).to_bytes(2, "big") + len(line).to_bytes(2, "little") + line
    size = len(program).to_bytes(2, "little")
    return (block(b"\0\0" + b"probe     " + size + (10).to_bytes(2, "little") + size) + block(b"\xff" + program)
            + block(b"\0\3" + b"probe     " + len(code).to_bytes(2, "little") + (0x8000).to_bytes(2, "little")
                    + (0x8000).to_bytes(2, "little")) + block(b"\xff" + code))


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
        ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
        ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD), ("dwXCountChars", wintypes.DWORD),
        ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
        ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
        ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE),
    ]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE),
                ("dwProcessId", wintypes.DWORD), ("dwThreadId", wintypes.DWORD)]


def install():
    """A private FuseX copy whose roms/ hold the Z80 side of firmware 1.4."""
    if not (FX / "fuse.exe").is_file():
        shutil.copytree(STOCK, FX)
    sys.path.insert(0, str(TOOLS))
    import build_fusex

    build_fusex.INSTALL = FX
    build_fusex.install_firmware(FIRMWARE)
    return FX / "fuse.exe"


def launch(fuse, machine, profile, tape):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    user32.CreateDesktopW.restype = wintypes.HANDLE
    user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p,
                                      wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    name = f"ouijazx-audit-{os.getpid()}"
    desk = user32.CreateDesktopW(name, None, None, 0, 0x10000000, None)  # GENERIC_ALL
    if not desk:
        raise ctypes.WinError(ctypes.get_last_error())
    env = {**os.environ, "USERPROFILE": str(profile), "HOME": str(profile)}
    env_block = "".join(f"{k}={v}\0" for k, v in env.items()) + "\0"
    command = (f'"{fuse}" --machine {machine} --speed 100 --spectranet --no-spectranet-disable '
               f'--no-auto-load --no-autosave-settings --no-sound --traps --tape "{tape}"')
    si = STARTUPINFOW()
    si.cb = ctypes.sizeof(si)
    si.lpDesktop = name
    pi = PROCESS_INFORMATION()
    kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p,
                                        wintypes.BOOL, wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR,
                                        ctypes.POINTER(STARTUPINFOW), ctypes.POINTER(PROCESS_INFORMATION)]
    ok = kernel32.CreateProcessW(None, ctypes.create_unicode_buffer(command), None, None, False,
                                 0x400, env_block, str(fuse.parent), ctypes.byref(si), ctypes.byref(pi))
    if not ok:
        raise ctypes.WinError(ctypes.get_last_error())

    def stop():
        kernel32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
        kernel32.TerminateProcess(pi.hProcess, 0)
        kernel32.CloseHandle(pi.hProcess)
        kernel32.CloseHandle(pi.hThread)
        user32.CloseDesktop(wintypes.HANDLE(desk))

    return pi.dwProcessId, desk, stop


def png_rgb(path):
    data = Path(path).read_bytes()
    width, height = struct.unpack(">II", data[16:24])
    at, raw = 8, b""
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind == b"IDAT":
            raw += data[at + 8:at + 8 + size]
        at += 12 + size
    raw = zlib.decompress(raw)
    return width, height, [raw[y * (width * 3 + 1) + 1:(y + 1) * (width * 3 + 1)] for y in range(height)]


def decode(path, rows=22):
    """Text of the 32x22 upper screen, matched cell by cell against the 48K ROM font."""
    font = (FX / "roms/48.rom").read_bytes()[0x3D00:0x4000]
    glyphs = {font[i * 8:i * 8 + 8]: chr(32 + i) for i in range(96)}
    width, _, image = png_rgb(path)
    scale = width // 320
    text = []
    for row in range(rows):
        line = ""
        for col in range(32):
            cell = bytearray()
            for y in range(8):
                bits = 0
                for x in range(8):
                    px = (32 + col * 8 + x) * scale + scale // 2
                    py = (24 + row * 8 + y) * scale + scale // 2
                    r, g, b = image[py][px * 3:px * 3 + 3]
                    bits = bits << 1 | (r + g + b < 384)
                cell.append(bits)
            line += glyphs.get(bytes(cell), "?")
        text.append(line)
    return scale, text


def run(machine, boot, to_basic):
    fuse = install()
    flash = (FIRMWARE / "z80/flash.bin").read_bytes()
    assert (FX / "roms/spectranet.rom").read_bytes() == flash
    profile = HERE / f"profile-{machine}"
    shutil.rmtree(profile, ignore_errors=True)
    (profile / "xfs").mkdir(parents=True)
    (profile / "spectranet.rom").write_bytes(flash)  # unpatched: no autoboot edit
    tape = HERE / "probe.tap"
    tape.write_bytes(tap((HERE / "fusex-probe.bin").read_bytes()))
    pid, desk, stop = launch(fuse, machine, profile, tape)
    try:
        ctypes.WinDLL("user32").SetThreadDesktop(wintypes.HANDLE(desk))
        sys.path.insert(0, str(CTL))
        import fusex_ctl

        time.sleep(boot)
        fusex_ctl.shot_windows(pid, str(HERE / f"boot-{machine}.png"))
        fusex_ctl.keys_windows(pid, to_basic)  # leave the boot-time index or menu for 48 BASIC
        fusex_ctl.shot_windows(pid, str(HERE / f"basic-{machine}.png"))
        fusex_ctl.keys_windows(pid, ["J", "CTRL+P", "CTRL+P", "ENTER"])
        time.sleep(8)
        shot = HERE / f"result-{machine}.png"
        fusex_ctl.shot_windows(pid, str(shot))
        scale, text = decode(shot)
        echo = next((i for i, line in enumerate(text) if line.startswith("Bytes:")), -1)  # loader echo
        values = "".join(text[echo + 1:]).split()
        report = {"machine": machine, "firmware_flash_sha256": hashlib.sha256(flash).hexdigest(),
                  "scale": scale, "screen": [line.rstrip() for line in text if line.strip()]}
        if len(values) >= RES_BYTES and all(v.isdigit() for v in values[:RES_BYTES]):
            r = [int(v) for v in values[:RES_BYTES]]
            count = r[1]
            report.update(
                ran=r[0] == 0xAA,
                pages_handed_out=count,
                pages=" ".join(f"${p:02X}" for p in r[0x30:0x30 + count]),
                owner_table_3FD4_at_entry=" ".join(f"{b:02X}" for b in r[0x10:0x10 + 23]),
                c000_on_entry=f"${r[2]:02X}",
                bank1_read_back=f"${r[3]:02X}",
                sram_copy_from_c000_with_bank3=f"${r[4]:02X}",
                c000_after_cartridge_calls=f"${r[5]:02X}",
                bank1_again=f"${r[6]:02X}",
                bank0_again=f"${r[7]:02X}",
            )
        print(json.dumps(report, indent=1))
    finally:
        stop()


if __name__ == "__main__":
    worker = threading.Thread(target=run, args=(sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 20.0,
                                                  (sys.argv[3] if len(sys.argv) > 3 else "E,WAIT:4000").split(",")))
    worker.start()
    worker.join()
