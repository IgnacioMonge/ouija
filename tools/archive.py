"""Archive the current build as one complete, hash-checked variant set.

Order: tools/build.py [--lab] -> tools/test_ui.py -> tools/archive.py <dir>.
"""

import json
from pathlib import Path
import shutil
import sys

from build import ROOT, sha256

BUILD = ROOT / "build"
FILES = (
    "OuijaZX.tap",
    "OuijaZX_CODE.bin",
    "OuijaZX.map",
    "config/client_config.h",
    "build.json",
    "ui-tests.json",
)


def main():
    if len(sys.argv) != 2 or Path(sys.argv[1]).name != sys.argv[1]:
        raise SystemExit("usage: archive.py <variant-dir-name>, e.g. lab or native")
    report = json.loads((BUILD / "build.json").read_text(encoding="utf-8"))
    tests = json.loads((BUILD / "ui-tests.json").read_text(encoding="utf-8"))
    if (
        tests.get("result") != "PASS"
        or tests.get("artifact_sha256") != report["artifact_sha256"]
    ):
        raise SystemExit(
            "ui-tests.json does not certify this build; run tools/test_ui.py first"
        )
    for name, digest in report["source_sha256"].items():
        if sha256(ROOT / name) != digest:
            raise SystemExit(f"source changed since build: {name}")
    out = BUILD / sys.argv[1]
    if out.exists():
        shutil.rmtree(out)
    out.mkdir()
    for name in FILES:
        shutil.copyfile(BUILD / name, out / Path(name).name)
    expected = {**report["artifact_sha256"], "client_config.h": report["config_sha256"]}
    for name, digest in expected.items():
        if sha256(out / name) != digest:
            raise SystemExit(f"archived {name} does not match build.json")
    print(
        f"{out.relative_to(ROOT).as_posix()}: {len(FILES)} files, TAP {report['tap_bytes']} B, "
        f"resident {report['resident_bytes']} B, hashes verified"
    )


if __name__ == "__main__":
    main()
