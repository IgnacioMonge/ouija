"""Build the offline, keyboard-driven CONFIG mockup (SETTINGS/FRIENDS/BLOCKED) for FuseX or a 48K Spectrum."""

import json
import shutil
import subprocess

from build import ROOT, STACK_BYTES, STACK_TOP, sha256, symbols
from v40_assets import prepare


def main():
    out = ROOT / "build" / "config-demo"
    out.mkdir(parents=True, exist_ok=True)
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    prepare(ROOT / "assets/ui-v40.screen", out)
    sources = [
        "specs/mockups/config-demo.c",
        "src/app.c",
        "src/app_ports.c",
        "src/contacts.c",
        "src/codec.c",
        "src/codec.asm",
        "src/conversation.c",
        "specs/mockups/demo_memory.c",
        "specs/mockups/demo_cold.asm",
        "src/ui.c",
        "src/frame.asm",
        "src/ui_render.asm",
        "src/resident_ports.asm",
    ]
    inputs = sources + [
        "src/app.h",
        "src/link_events.h",
        "src/peer_directory.h",
        "src/contact_profile.h",
        "src/client_limits.h",
        "src/conversation_ports.h",
        "src/conversation_state.h",
        "src/roster_prefs.h",
        "src/abi.h",
        "src/contacts.h",
        "src/memory.h",
        "src/memory_map.h",
        "src/messages.h",
        "src/codec.h",
        "src/conversation.h",
        "src/frame.h",
        "src/net.h",
        "src/saved.h",
        "src/storage_read.h",
        "src/session_events.h",
        "src/view.h",
        "src/history.h",
        "src/ui.h",
        "src/ui_internal.h",
        "src/history_row.h",
        "assets/ui-v40.screen",
        "assets/font64.bin",
        "tools/v40_assets.py",
        "tools/build.py",
        "tools/build_config_demo.py",
    ]
    digests = {name: sha256(ROOT / name) for name in inputs}
    command = [
        compiler,
        "+zx",
        "-vn",
        "-SO3",
        "-startup=31",
        "-compiler=sdcc",
        "-clib=sdcc_iy",
        "-zorg=24000",
        "--opt-code-size",
        "--fomit-frame-pointer",
        "-pragma-define:CRT_ENABLE_STDIO=0",
        "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
        "-pragma-define:CLIB_STDIO_HEAP_SIZE=0",
        "-pragma-define:CRT_ORG_BSS=-1",
        "-pragma-define:CRT_INITIALIZE_BSS=1",
        f"-pragma-define:CRT_STACK_SIZE={STACK_BYTES}",
        f"-pragma-define:REGISTER_SP={STACK_TOP}",
        "-I.",
        "-I../../src",
        "-Ca-I../../src",
        "-Wall",
        *["../../" + name for name in sources],
        "-m",
        "-o",
        "ConfigMockup",
        "-create-app",
    ]
    result = subprocess.run(command, cwd=out, capture_output=True, text=True)
    log = result.stdout + result.stderr
    if result.returncode or "warning" in log.lower():
        raise SystemExit(log)
    table = symbols(out / "ConfigMockup.map")
    end = table["__BSS_END_tail"]
    headroom = STACK_TOP - STACK_BYTES - end
    if headroom < 0 or any(
        sha256(ROOT / name) != digest for name, digest in digests.items()
    ):
        raise SystemExit(
            "Config mockup exceeds its RAM budget or its inputs changed during the build"
        )
    report = dict(
        source_sha256=digests,
        tap_bytes=(out / "ConfigMockup.tap").stat().st_size,
        resident_bytes=(out / "ConfigMockup_CODE.bin").stat().st_size,
        bss_bytes=end - table["__BSS_head"],
        bss_end=end,
        headroom_to_stack=headroom,
        stack_reserved_bytes=STACK_BYTES,
        overlays=[],
        tap_sha256=sha256(out / "ConfigMockup.tap"),
    )
    (out / "build.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8"
    )
    print(out / "ConfigMockup.tap")


if __name__ == "__main__":
    main()
