#!/usr/bin/env python3
"""Stage the GitHub Pages site: the landing page and both Spectranext resources.

usage: pages.py [--spectranext PATH] [--out build/pages]

The site root is a direct-launch resource (remote boot.zx loads OUIJA.TAP from
the mount) and `install/` is the SDK's guided installer, which copies OUIJA.TAP
to slot 0 and adds the local OUIJA.ZX launcher. Both take the archived public
TAP from build/native, so run tools/build.py and tools/archive.py native first.
"""

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from cold import version  # noqa: E402

MANIFEST = ROOT / "packaging/spectranext/installer.json"
LANDING = ROOT / "packaging/pages/index.html"
TAP = ROOT / "build/native/OuijaZX.tap"


def run(*args):
    subprocess.run([sys.executable, *map(str, args)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    parser.add_argument("--out", type=Path, default=ROOT / "build/pages")
    args = parser.parse_args()
    sdk_tools = args.spectranext.resolve() / "tools"
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    if manifest["version"] != version():
        sys.exit(
            f"installer.json says {manifest['version']}, OUIJA_VERSION is {version()}"
        )
    if not TAP.is_file():
        sys.exit(f"missing {TAP}: run tools/build.py and tools/archive.py native")
    built = json.loads((TAP.parent / "build.json").read_text(encoding="utf-8"))
    if (built["version"], built["service"]) != (version(), "ouijazx.v1"):
        sys.exit(f"build/native holds {built['version']} for {built['service']}: rebuild the public TAP")
    if args.out.exists() and any(args.out.iterdir()):
        sys.exit(f"{args.out} must be new or empty")

    staging = ROOT / "build/pages-direct"
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    sys.path.insert(0, str(sdk_tools))
    from build_installer import build_compact_tape_launcher

    launch = manifest["launch"]["tap"]
    (staging / "boot.zx").write_bytes(
        build_compact_tape_launcher(launch, manifest["stem"])
    )
    (staging / "resource.json").write_text(
        json.dumps(
            {
                "resource": manifest["resource"],
                "version": manifest["version"],
                "minimum_firmware": manifest["minimum_firmware"],
                "files": [
                    {"source": "boot.zx", "name": "boot.zx"},
                    {"source": str(TAP), "name": launch},
                ],
            },
            indent=2,
        ),
        encoding="utf-8",
    )

    run(sdk_tools / "package_resource.py", staging / "resource.json", args.out)
    run(
        sdk_tools / "build_installer.py",
        MANIFEST,
        args.out / "install",
        "--preview",
        ROOT / "build/installer-preview.png",
    )
    shutil.copyfile(LANDING, args.out / "index.html")
    # Licences ride along as host extras, outside index.txt and the SPXI package.
    for folder in (args.out, args.out / "install"):
        shutil.copyfile(ROOT / "LICENSE", folder / "LICENSE")
        shutil.copyfile(sdk_tools.parent / "LICENSE", folder / "SpectraNext-LICENSE.txt")
    print(f"site staged in {args.out}")


if __name__ == "__main__":
    main()
