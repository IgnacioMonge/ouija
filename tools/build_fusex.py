"""Build FuseX 1.10.0-fusex-0.8 with the emulator fixes in tools/fusex (Windows, MSYS2).

The official release resolves names for the Spectranext controller without filling
its TLS SNI cache, so HTTPS to MATCH fails in the emulator although the cartridge
works. It also ships firmware 1.2-f844ddb7, so its roms/ get the Z80 side of 1.4-5217bab9,
which SpectraNext's tools/firmware_ref.py unpacks. These fixes belong to the emulator, not
to OUI-JA!. Output: build/fusex/1.10.0-fusex-0.8-sni/fuse.exe. --roms-only keeps fuse.exe.
"""

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = "1.10.0-fusex-0.8"
COMMIT = "8af56cc309c3376e2acaa9bbbe4a08a89e165ae9"
FIRMWARE = "1.4-5217bab9"
FIRMWARE_SHA256 = {
    "spectranet.rom": "28b8635603a9f6424e00cbf6ab04d594160915a8089f14b14a05c461300ad918",
    "spxcontroller.bin": "9cefc599ae59070559b28f1ab2c35c6248500f53a5a06d3d5cc020e98120b0e7",
    "spxromfs.bin": "71ca87fb4d89c7393c2761907216104dd975d13e9faea9c403f40b46b5921023",
}
REPOSITORY = "https://github.com/speccytools/fusex.git"
SUBMODULES = ("3rdparty/libspectrum", "3rdparty/mbedtls", "3rdparty/libssh2")
PATCHES = sorted((ROOT / "tools" / "fusex").glob("*.patch"))
SOURCE = ROOT / "build" / "fusex-src" / VERSION
INSTALL = ROOT / "build" / "fusex" / f"{VERSION}-sni"
MSYS2 = Path(os.environ.get("MSYS2_ROOT", r"C:\msys64"))


def run(command, cwd=ROOT):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run([str(part) for part in command], cwd=cwd, check=True)


def romfs_image(firmware):
    """FuseX's SNRF image, from the table and files that firmware_ref.py unpacked."""
    rows = json.loads((firmware / "manifest.json").read_text(encoding="utf-8"))["romfs"]
    table, data = b"", b""
    for row in rows:
        table += (
            row["dir"].encode().ljust(0x80, b"\0")
            + row["name"].encode().ljust(0x40, b"\0")
            + struct.pack("<4I", row["type"], row["offset"], row["size"], row["mtime"])
        )
        if row["type"] == 1:
            data += (
                firmware / "romfs" / row["dir"].lstrip("/") / row["name"]
            ).read_bytes()
    header = struct.pack(
        "<4sHHIII", b"SNRF", 1, 0xD0, len(rows), 20 + len(table), len(data)
    )
    return header + table + data


def install_firmware(spectranext):
    firmware = spectranext / "build" / "firmware" / FIRMWARE
    if not firmware.is_dir():
        raise SystemExit(f"{firmware} is missing: unpack it with tools/firmware_ref.py")
    images = {
        "spectranet.rom": (firmware / "z80/flash.bin").read_bytes(),
        "spxcontroller.bin": (firmware / "z80/controller_page48.bin").read_bytes(),
        "spxromfs.bin": romfs_image(firmware),
    }
    for name, image in images.items():
        if hashlib.sha256(image).hexdigest() != FIRMWARE_SHA256[name]:
            raise SystemExit(f"{name} from {firmware} is not firmware {FIRMWARE}")
    for name, image in images.items():
        (INSTALL / "roms" / name).write_bytes(image)
    print(f"FuseX ROMs: firmware {FIRMWARE}")


def build():
    if not SOURCE.is_dir():
        # LF checkout: build_win32.sh runs under MSYS2 bash.
        run(
            [
                "git",
                "clone",
                "--config",
                "core.autocrlf=false",
                "--depth",
                "1",
                "--branch",
                VERSION,
                REPOSITORY,
                SOURCE,
            ]
        )
        run(
            [
                "git",
                "-c",
                "core.autocrlf=false",
                "submodule",
                "update",
                "--init",
                "--recursive",
                "--depth",
                "1",
                *SUBMODULES,
            ],
            SOURCE,
        )
    head = subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=SOURCE, text=True
    ).strip()
    if head != COMMIT:
        raise SystemExit(f"unexpected FuseX commit {head}")
    for patch in PATCHES:
        applied = (
            subprocess.run(
                ["git", "apply", "--reverse", "--check", str(patch)],
                cwd=SOURCE,
                capture_output=True,
            ).returncode
            == 0
        )
        if not applied:
            run(["git", "apply", patch], SOURCE)
    run(
        [
            MSYS2 / "usr" / "bin" / "env.exe",
            "MSYSTEM=UCRT64",
            "CHERE_INVOKING=1",
            MSYS2 / "usr" / "bin" / "bash.exe",
            "--login",
            "-c",
            "./build_win32.sh",
        ],
        SOURCE,
    )
    # configure.ac at this tag still says 1.10.0-fusex-0.2: find the directory, not the name.
    built = sorted(SOURCE.glob("fusex-*-win32/fuse.exe"))
    if len(built) != 1:
        raise SystemExit(f"expected one fusex-*-win32/fuse.exe, found {built}")
    shutil.rmtree(INSTALL, ignore_errors=True)
    shutil.copytree(built[0].parent, INSTALL)
    print(f"FuseX {VERSION} + {len(PATCHES)} patch(es): {INSTALL / 'fuse.exe'}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    parser.add_argument(
        "--roms-only", action="store_true", help="keep the built fuse.exe"
    )
    args = parser.parse_args()
    if not args.roms_only:
        build()
    install_firmware(args.spectranext)


if __name__ == "__main__":
    main()
