"""Build the standalone 48K layout study with its original five-tab renderer."""
import json
import shutil
import subprocess

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols
from demo_history import inputs as frozen_inputs, stage


def main():
    build = ROOT / "build/mockup"
    build.mkdir(parents=True, exist_ok=True)
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    # The historical study depends on the pre-v40 menu ABI and scroll geometry.
    renderer_rev = "fd08676125ad177253934f84b5acd5e465815bcd"
    renderer = build / "mockup-renderer"
    renderer.mkdir(exist_ok=True)
    for name in ("ui.h", "ui_render.asm"):
        blob = subprocess.check_output(["git", "show", f"{renderer_rev}:src/{name}"], cwd=ROOT)
        (renderer / name).write_bytes(blob)
    inputs = ["specs/mockups/split-view.c", "build/mockup/mockup-renderer/ui_render.asm", "build/mockup/mockup-renderer/ui.h",
              "assets/font64.bin", "assets/themes.bin", "tools/build_mockup.py", "tools/build.py",
              "tools/demo_history.py"]
    hashes = {name: sha256(ROOT / name) for name in inputs}
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc",
               "-clib=sdcc_iy", "-zorg=24000", "--opt-code-size", "--fomit-frame-pointer",
               "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ENABLE_STDIO=0",
               f"-pragma-define:CRT_STACK_SIZE={STACK_BYTES}", f"-pragma-define:REGISTER_SP={STACK_TOP}",
               "-Wall", "-Imockup-renderer", "-Ca-I..", "../../specs/mockups/split-view.c",
               "mockup-renderer/ui_render.asm", "-m", "-o", "OuijaZX-Mockup", "-create-app"]
    result = subprocess.run(command, cwd=build, capture_output=True, text=True)
    (build / "mockup-build.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    if result.returncode:
        raise SystemExit(result.stdout + result.stderr)
    assert all(sha256(ROOT / name) == digest for name, digest in hashes.items()), "Sources changed during build"
    table = symbols(build / "OuijaZX-Mockup.map")
    end = table["__BSS_END_tail"]
    assert end <= STACK_TOP - STACK_BYTES, "Resident overlaps the reserved stack"
    artifacts = {name: sha256(build / name) for name in
                 ("OuijaZX-Mockup.tap", "OuijaZX-Mockup_CODE.bin", "OuijaZX-Mockup.map")}
    report = {
        "target": "Classic ZX Spectrum 48K; standalone UI mockup, no SDK or network",
        "renderer_revision": renderer_rev,
        "command": command, "source_sha256": hashes, "artifact_sha256": artifacts,
        "tap_bytes": (build / "OuijaZX-Mockup.tap").stat().st_size,
        "resident_bytes": (build / "OuijaZX-Mockup_CODE.bin").stat().st_size,
        "origin": table["__crt_org_code"], "bss_bytes": end - table["__BSS_head"],
        "bss_end": end, "headroom_to_stack": STACK_TOP - STACK_BYTES - end,
        "stack_top": STACK_TOP, "stack_reserved_bytes": STACK_BYTES, "overlays": [],
        "hardware": "PENDING",
    }
    (build / "mockup-build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    build_golden(compiler, build / "golden")
    print(f"Mockup TAP {report['tap_bytes']} B; resident {report['resident_bytes']} B; "
          f"BSS {report['bss_bytes']} B ending ${end:04X}; stack 512 B; no overlays")


def build_golden(compiler, out):
    # The tracked TAP belongs to T-25, before the later renderer/layout fixes.
    frozen, revision = stage(out, "2fbd9cba8a1d0641e119acdb4f1e00f5eda76645",
                             ["src/ui.h", "src/ui_render.asm", "specs/mockups/split-view.c",
                              "assets/font64.bin", "assets/themes.bin", "tools/test_mockup.py"])
    hashes = frozen_inputs(frozen)
    for path in ("tools/build_mockup.py", "tools/demo_history.py", "tools/build.py"):
        hashes[path] = sha256(ROOT / path)
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc",
               "-clib=sdcc_iy", "-zorg=24000", "--opt-code-size", "--fomit-frame-pointer",
               "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0", "-pragma-define:CLIB_STDIO_HEAP_SIZE=0",
               "-pragma-define:CRT_ENABLE_STDIO=0", "-pragma-define:CRT_STACK_SIZE=512",
               "-pragma-define:REGISTER_SP=65368", "-Wall", "-Ihistorical/src", "-Ca-Ihistorical/src",
               "historical/specs/mockups/split-view.c", "historical/src/ui_render.asm",
               "-m", "-o", "OuijaZX-Mockup", "-create-app"]
    result = subprocess.run(command, cwd=out, capture_output=True, text=True)
    (out / "mockup-build.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    if result.returncode:
        raise SystemExit(result.stdout + result.stderr)
    if any(sha256(ROOT / name) != digest for name, digest in hashes.items()):
        raise SystemExit("Historical mockup inputs changed during build")
    table = symbols(out / "OuijaZX-Mockup.map")
    reference = ROOT / "specs/mockups/OuijaZX-Mockup.tap"
    if (out / "OuijaZX-Mockup.tap").read_bytes() != reference.read_bytes():
        raise SystemExit("T-25 rebuild differs from the tracked reference; reference left untouched")
    report = {
        "historical_revision": revision, "command": command, "source_sha256": hashes,
        "artifact_sha256": {name: sha256(out / name) for name in
                            ("OuijaZX-Mockup.tap", "OuijaZX-Mockup_CODE.bin", "OuijaZX-Mockup.map")},
        "reference_sha256": sha256(reference),
        "origin": table["__crt_org_code"], "hardware": "PENDING",
    }
    (out / "mockup-build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
