"""Archive the current build as one complete, hash-checked set in build/native.

Order: tools/build.py -> tools/test_ui.py -> tools/archive.py native.
"""

import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile

from build import ROOT, SDK_LICENSE, sha256

BUILD = ROOT / "build"
FILES = (
    "OuijaZX.tap",
    "OuijaZX_CODE.bin",
    "OuijaZX.map",
    "config/client_config.h",
    "build.json",
    "ui-tests.json",
    f"sdk/{SDK_LICENSE}",
)


def archive(variant):
    if variant != "native":
        raise SystemExit("usage: archive.py native")
    out = BUILD / variant
    if out.resolve().parent != BUILD.resolve():
        raise SystemExit("archive destination must be directly inside build")
    manifests = {name: (BUILD / name).read_bytes() for name in ("build.json", "ui-tests.json")}
    report, tests = (json.loads(manifests[name]) for name in ("build.json", "ui-tests.json"))
    if (
        tests.get("result") != "PASS"
        or tests.get("artifact_sha256") != report["artifact_sha256"]
        or tests.get("source_sha256") != report["source_sha256"]
        or ("test_sha256" in tests and tests["test_sha256"] != sha256(ROOT / "tools/test_ui.py"))
        or (("assets/ui-v40.screen" in report["source_sha256"] or "v40_test_sha256" in tests)
            and tests.get("v40_test_sha256") != sha256(ROOT / "tools/test_v40.py"))
        or ("chat_pages_test_sha256" in tests
            and tests["chat_pages_test_sha256"] != sha256(ROOT / "tools/test_chat_pages.py"))
        or (("assets/ui-v40.screen" in report["source_sha256"] or "ops_test_sha256" in tests)
            and tests.get("ops_test_sha256") != sha256(ROOT / "tools/test_resident_ops.py"))
    ):
        raise SystemExit(
            "ui-tests.json does not certify this build; run tools/test_ui.py first"
        )
    for name, digest in report["source_sha256"].items():
        if sha256(ROOT / name) != digest:
            raise SystemExit(f"source changed since build: {name}")
    expected = {name: report["artifact_sha256"][name] for name in FILES[:3]}
    expected["client_config.h"] = report["config_sha256"]
    expected[SDK_LICENSE] = report["sdk_sha256"][SDK_LICENSE]
    expected.update({name: hashlib.sha256(data).hexdigest() for name, data in manifests.items()})
    work = Path(tempfile.mkdtemp(prefix=f".{variant}-", dir=BUILD))
    staged, backup = work / "new", work / "old"
    committed = False
    try:
        staged.mkdir()
        for name in FILES:
            shutil.copyfile(BUILD / name, staged / Path(name).name)
        for name, digest in expected.items():
            if sha256(staged / name) != digest:
                raise SystemExit(f"archived {name} does not match build.json")
        if out.exists():
            out.rename(backup)
        try:
            staged.rename(out)
        except BaseException:
            if backup.exists():
                try:
                    backup.rename(out)
                except OSError as error:
                    raise OSError(f"previous archive retained at {backup}") from error
            raise
        committed = True
    finally:
        # Keep the old archive recoverable if even the rollback rename fails.
        if committed or not backup.exists():
            shutil.rmtree(work)
    print(
        f"{out.relative_to(ROOT).as_posix()}: {len(FILES)} files, TAP {report['tap_bytes']} B, "
        f"resident {report['resident_bytes']} B, hashes verified"
    )
    return out


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: archive.py native")
    archive(sys.argv[1])


if __name__ == "__main__":
    main()
