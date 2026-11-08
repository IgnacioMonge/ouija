"""Build the standalone 48K layout study with the existing OuijaZX renderer."""
import json
from pathlib import Path
import shutil
import subprocess

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols


def main():
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    inputs = ["specs/mockups/split-view.c", "src/ui_render.asm", "src/ui.h",
              "assets/font64.bin", "assets/themes.bin", "tools/build_mockup.py", "tools/build.py"]
    hashes = {name: sha256(ROOT / name) for name in inputs}
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc",
               "-clib=sdcc_iy", "-zorg=24000", "--opt-code-size", "--fomit-frame-pointer",
               "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ENABLE_STDIO=0",
               f"-pragma-define:CRT_STACK_SIZE={STACK_BYTES}", f"-pragma-define:REGISTER_SP={STACK_TOP}",
               "-Wall", "-I../src", "../specs/mockups/split-view.c",
               "../src/ui_render.asm", "-m", "-o", "OuijaZX-Mockup", "-create-app"]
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
        "command": command, "source_sha256": hashes, "artifact_sha256": artifacts,
        "tap_bytes": (build / "OuijaZX-Mockup.tap").stat().st_size,
        "resident_bytes": (build / "OuijaZX-Mockup_CODE.bin").stat().st_size,
        "origin": table["__crt_org_code"], "bss_bytes": end - table["__BSS_head"],
        "bss_end": end, "headroom_to_stack": STACK_TOP - STACK_BYTES - end,
        "stack_top": STACK_TOP, "stack_reserved_bytes": STACK_BYTES, "overlays": [],
        "hardware": "PENDING",
    }
    (build / "mockup-build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    shutil.copyfile(build / "OuijaZX-Mockup.tap", ROOT / "specs/mockups/OuijaZX-Mockup.tap")
    print(f"Mockup TAP {report['tap_bytes']} B; resident {report['resident_bytes']} B; "
          f"BSS {report['bss_bytes']} B ending ${end:04X}; stack 512 B; no overlays")


if __name__ == "__main__":
    main()
