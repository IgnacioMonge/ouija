"""Build FuseX 1.10.0-fusex-0.8 with the emulator fixes in tools/fusex (Windows, MSYS2).

The official release resolves names for the Spectranext controller without filling
its TLS SNI cache, so HTTPS to MATCH fails in the emulator although the cartridge
works. The fix belongs to the emulator, not to OUI-JA!. Output:
build/fusex/1.10.0-fusex-0.8-sni/fuse.exe.
"""

import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = "1.10.0-fusex-0.8"
COMMIT = "8af56cc309c3376e2acaa9bbbe4a08a89e165ae9"
REPOSITORY = "https://github.com/speccytools/fusex.git"
SUBMODULES = ("3rdparty/libspectrum", "3rdparty/mbedtls", "3rdparty/libssh2")
PATCHES = sorted((ROOT / "tools" / "fusex").glob("*.patch"))
SOURCE = ROOT / "build" / "fusex-src" / VERSION
INSTALL = ROOT / "build" / "fusex" / f"{VERSION}-sni"
MSYS2 = Path(os.environ.get("MSYS2_ROOT", r"C:\msys64"))


def run(command, cwd=ROOT):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run([str(part) for part in command], cwd=cwd, check=True)


def main():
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


if __name__ == "__main__":
    main()
