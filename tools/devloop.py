"""Load a TAP without typing %mount/%fs: FuseX autoboot and cartridge over TNFS.

fusex [TAP]  copies TAP into the FuseX profile prepared by tools/build_fusex.py,
             with boot.zx and autoboot, and opens the emulator. Default TAP:
             build/OuijaZX.tap.
hw [TAP]     writes build/DEV.zx (opens the TAP and starts its BASIC loader) and serves build/ over
             TNFS. The cart's boot.zx mounts that folder and loads DEV.zx, so a
             rebuild or another TAP needs only a reset of the Spectrum.
hw --install-loader  also writes build/DEVBOOT.zx, the cart's boot.zx, once.

FuseX and TNFS come from SpectraNext's tools/dev.py; no client code changes.
"""

import argparse
import os
import subprocess
import sys
from pathlib import Path

from cold import BLACK_SCREEN, _blocks

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
DEFAULT_TAP = BUILD / "OuijaZX.tap"
FUSEX = BUILD / "fusex" / "1.10.0-fusex-0.8-sni"
SLOT = 3
TOKEN_PAUSE, TOKEN_LOAD = 0xF2, 0xEF
NO_AUTOSTART = 0x8000


def zx_integer(value):
    return str(value).encode("ascii") + bytes((0x0E, 0, 0, value & 0xFF, value >> 8, 0))


def basic_line(number, body):
    content = b" " + body + b"\r"
    return number.to_bytes(2, "big") + len(content).to_bytes(2, "little") + content


def tap_block(payload):
    checksum = 0
    for byte in payload:
        checksum ^= byte
    block = payload + bytes((checksum,))
    return len(block).to_bytes(2, "little") + block


def basic_file(name, statements, autostart):
    program = b"".join(basic_line(10 * (i + 1), s) for i, s in enumerate(statements))
    return program_file(name, program, 10 if autostart else NO_AUTOSTART)


def program_file(name, program, start):
    header = (b"\0\0" + name.encode("ascii").ljust(10, b" ") + len(program).to_bytes(2, "little")
              + start.to_bytes(2, "little")
              + len(program).to_bytes(2, "little"))
    return tap_block(header) + tap_block(b"\xff" + program)


def quoted(text):
    if not text.isascii() or '"' in text or not 0 < len(text) <= 64:
        raise SystemExit(f"invalid name for BASIC: {text!r}")
    return b'"' + text.encode("ascii") + b'"'


def dev_loader(tap_name, tap_image=None):
    """Stage 2, served from build/: runs on load and starts TAP from the current slot."""
    tapein = b"%tapein " + quoted(tap_name)
    blocks = _blocks(tap_image) if tap_image else []
    if len(blocks) == 10 and blocks[2][2:12].rstrip() == b"OuijaNeon":
        program = blocks[1][1:-1]
        if program.startswith(b"\0\1") and program[4:5] == b"\xea":
            end = 4 + int.from_bytes(program[2:4], "little")
            main = program[end + 4:-1]
            assert main.startswith(BLACK_SCREEN + b":")
            # Start the same loader from TNFS. Its reader consumes the BASIC pair still on tape.
            # Keep the executable loader below the app scratch even with a long TNFS path.
            dev = (program[:end] + basic_line(10, main[len(BLACK_SCREEN) + 1:])
                   + basic_line(20, BLACK_SCREEN + b":" + tapein)
                   + basic_line(30, bytes((0xEC,)) + zx_integer(10)))  # GO TO 10
            return program_file("DEV", dev, 20)
    return basic_file("DEV", (BLACK_SCREEN, tapein, bytes((TOKEN_LOAD,)) + b' ""'),
                      autostart=True)


def tnfs_url(ip, port=16384):
    return f"tnfs://{ip}/" if port == 16384 else f"tnfs://{ip}:{port}/"


def boot_loader(ip, port=16384):
    """Stage 1, the cart's boot.zx: no autostart here; %save LINE 10 sets it on slot 0."""
    url = tnfs_url(ip, port)
    return basic_file("DEVBOOT", (
        bytes((TOKEN_PAUSE,)) + b" " + zx_integer(150),
        # No %umount: at power-on the slot is empty and %umount stops with "Filesystem not mounted".
        b"%mount " + zx_integer(SLOT) + b"," + quoted(url),
        b"%fs " + zx_integer(SLOT),
        b"%load " + quoted("DEV.zx"),
    ), autostart=False)


def served_name(tap):
    tap = Path(tap).expanduser().resolve()
    if not tap.is_file():
        raise SystemExit(f"TAP does not exist: {tap}; build it first (tools/build.py)")
    try:
        return tap.relative_to(BUILD.resolve()).as_posix()
    except ValueError:
        raise SystemExit(f"TAP must be under {BUILD} to be served over TNFS: {tap}")


def sdk_dev(spectranext):
    tools = (spectranext / "tools").resolve()
    if not (tools / "dev.py").is_file():
        raise SystemExit(f"SpectraNext not found at {spectranext} (--spectranext)")
    sys.path.insert(0, str(tools))
    import dev
    return dev


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def run_fusex(args):
    tap = Path(args.tap).expanduser().resolve()
    if not tap.is_file():
        raise SystemExit(f"TAP does not exist: {tap}; build it first (tools/build.py)")
    dev = sdk_dev(args.spectranext)
    if sys.platform == "darwin":
        app = FUSEX / "FuseX.app"
        binary, profile = app / "Contents/MacOS/FuseX", FUSEX / "profile/fuse-emulator"
    elif sys.platform == "win32":
        binary, profile = FUSEX / "fuse.exe", FUSEX / "profile"
    else:
        raise SystemExit("FuseX from tools/build_fusex.py exists only for macOS and Windows")
    if not binary.is_file():
        raise SystemExit(f"FuseX not found: {binary}; run tools/build_fusex.py")
    dev.prepare_fusex_profile(binary, profile, test_tap=tap)
    print(f"TAP     : {tap}\nprofile : {profile} (xfs/FUSEX.tap, boot.zx, autoboot)")
    if args.no_launch:
        return
    if sys.platform == "darwin":
        # Info.plist points XDG_CONFIG_HOME at the profile; -n opens a new instance.
        subprocess.Popen(["open", "-n", str(app)])
    else:
        environment = dict(os.environ, USERPROFILE=str(profile))
        subprocess.Popen([str(binary), "--machine", "48", "--speed", "100", "--spectranet"],
                         env=environment, cwd=str(binary.parent))


def run_hw(args):
    name = served_name(args.tap)
    write(BUILD / "DEV.zx", dev_loader(name, (BUILD / name).read_bytes()))
    print(f"build/DEV.zx -> {name}")
    dev = sdk_dev(args.spectranext)
    ip = dev.lan_ip(args.ip)
    if args.install_loader:
        write(BUILD / "DEVBOOT.zx", boot_loader(ip, args.port))
        print("\nOnce, on the Spectrum (cart boot.zx; repeat only if this IP changes):")
        for line in (f'%mount {SLOT},"{tnfs_url(ip, args.port)}"', f"%fs {SLOT}", '%load "DEVBOOT.zx"',
                     "%fs 0", '%save "boot.zx" LINE 10', '%chmod "boot.zx",32768'):
            print(f"  {line}")
        print("Always %chmod: %save over a committed boot.zx only writes RAM, lost at power-off (Q15).")
        print("Without a committed boot.zx, type the first two lines and %load \"DEV.zx\".\n")
    if args.no_serve:
        return
    dev.serve_tnfs(str(BUILD), args.port, ip, args.tnfsd, SLOT)


def parser():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    commands = ap.add_subparsers(dest="command", required=True)
    fusex = commands.add_parser("fusex", help="autoboot TAP in the prepared FuseX")
    fusex.add_argument("tap", nargs="?", default=str(DEFAULT_TAP))
    fusex.add_argument("--no-launch", action="store_true", help="prepare the profile only")
    hw = commands.add_parser("hw", help="serve build/ over TNFS for the cartridge")
    hw.add_argument("tap", nargs="?", default=str(DEFAULT_TAP))
    hw.add_argument("--ip", help="LAN IPv4 the Spectrum reaches (default: detected)")
    hw.add_argument("--port", type=int, default=16384)
    hw.add_argument("--tnfsd", help="tnfsd executable (default: SpectraNext bootstrap-tnfs)")
    hw.add_argument("--install-loader", action="store_true", help="also write build/DEVBOOT.zx")
    hw.add_argument("--no-serve", action="store_true", help="write the loaders only")
    return ap


def main(argv=None):
    args = parser().parse_args(argv)
    (run_fusex if args.command == "fusex" else run_hw)(args)


if __name__ == "__main__":
    main()
