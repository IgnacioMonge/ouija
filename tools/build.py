"""Build OuijaZX for public Spectranext MATCH and persistent peer UDP."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from datetime import datetime

from v40_assets import prepare as prepare_v40
import cold as cold_page

ROOT = Path(__file__).resolve().parents[1]
SDK_REVISION = "7b5440e0a7e3b79a823c659c86620b797e21520a"
SDK_HEADERS = (
    "spxn.h",
    "spxn_rom.h",
    "spxn_stream.h",
    "spxtls.h",
    "spxudp.h",
    "spxinfo.h",
    "spxf.h",
)
SDK_LICENSE = "SpectraNext-LICENSE.txt"
SDK_XFS_PATCH = ROOT / "tools/spectranext-save.patch"
Z80_FLAGS = (
    "+zx",
    "-vn",
    "-SO3",
    "-compiler=sdcc",
    "-clib=sdcc_iy",
    "--opt-code-size",
    "--max-allocs-per-node200000",
    "--fomit-frame-pointer",
    "-Wall",
)
# The stack ends at the top of memory, over the UDG area the client never prints from.
STACK_TOP, STACK_BYTES = 0x10000, 512
OVERLAY_SLOT_BYTES, OVL_MATCH_BSS_BYTES, OVL_REGION_FIRST = 3840, 768, 3
OVERLAY_STUBS = {
    "_match_api_start", "_match_api_request_buffer", "_match_api_poll", "_match_api_reply", "_match_api_close",
    "_saved_load_all", "_saved_remove", "_saved_set_favorite", "_saved_set_blocked",
    "_saved_load_config", "_saved_save_config", "_saved_load_name", "_saved_store_name", "_saved_friend_name", "_saved_store_friend",
    "_ui_draw_panel", "_ui_draw_name",
}
OVERLAY_SPECS = (
    ("match", "src/match_api.c",
     ("_match_api_start", "_match_api_request_buffer", "_match_api_poll", "_match_api_reply", "_match_api_close"),
     (), True, OVL_MATCH_BSS_BYTES),
    ("saved", "src/saved_io.c",
     ("_saved_load_all", "_saved_remove", "_saved_set_favorite", "_saved_set_blocked",
      "_saved_load_config", "_saved_save_config", "_saved_load_name", "_saved_store_name", "_saved_friend_name", "_saved_store_friend"),
     ("-lsdk/spectranext.lib",), False, 0),
    ("panels", "src/ui_panels.c",
     ("_ui_draw_panel", "_ui_draw_name"),
     (), False, 0),
)


def symbols(path):
    return {name: int(value, 16) for name, value in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)", path.read_text(), re.M)}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stage_sdk(sdk, build):
    make = shutil.which("make")
    if not make:
        raise SystemExit("GNU make must be on PATH to build spectranext.lib")
    archive = subprocess.check_output(
        [
            "git",
            "-C",
            str(sdk),
            "archive",
            SDK_REVISION,
            "LICENSE",
            "driver",
            "tools/build_library_output.py",
        ]
    )
    staged = build / "sdk"
    staged.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".spx-", dir=build) as directory:
        root = Path(directory)
        with tarfile.open(fileobj=io.BytesIO(archive)) as source:
            source.extractall(root, filter="data")
        subprocess.run(["git", "apply", "--directory=" + root.relative_to(ROOT).as_posix(),
                        str(SDK_XFS_PATCH)], cwd=ROOT, check=True)
        driver = root / "driver"
        # code_driver precedes code_compiler in the ZX CRT, leaving MATCH above contended RAM.
        cflags = " ".join((*Z80_FLAGS, "--codeseg=code_driver", "-I."))
        command = [
            make,
            "-j4",
            "library",
            f"CFLAGS={cflags}",
            f'PYTHON="{Path(sys.executable).as_posix()}"',
        ]
        result = subprocess.run(command, cwd=driver, capture_output=True, text=True)
        log = result.stdout + result.stderr
        (build / "sdk-build.log").write_text(log, encoding="utf-8")
        if result.returncode or "warning" in log.lower():
            raise SystemExit(log)
        for name in SDK_HEADERS:
            shutil.copyfile(driver / name, staged / name)
        # tools/test_net.py compiles the stream state machine for the host from these.
        for name in ("spxn.c", "spxn_internal.h"):
            shutil.copyfile(driver / name, staged / name)
        shutil.copytree(driver / "lib/spxn", staged / "lib/spxn", dirs_exist_ok=True)
        shutil.copyfile(
            driver / "build/lib/spectranext.lib", staged / "spectranext.lib"
        )
        shutil.copyfile(root / "LICENSE", staged / SDK_LICENSE)
    return hashlib.sha256(archive).hexdigest()


def write_exports(map_path, out_path):
    lines = []
    for name, addr in re.findall(r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)\s*;\s*addr,\s*public\b",
                                 map_path.read_text(encoding="utf-8"), re.M):
        if name in OVERLAY_STUBS:
            continue
        if name.startswith("__") and not name.startswith("___"):
            continue
        lines.append(f"PUBLIC {name}\ndefc {name} = ${addr.upper()}")
    out_path.write_text("\n".join(lines) + "\n", encoding="ascii")


def build_overlay(compiler, z80asm, build, slot_addr, match_bss_addr, spec, region):
    name, src_rel, entries, libs, uses_match_bss, bss_limit = spec
    obj_name = f"ovl_{name}.o"
    cc_cmd = [compiler, *Z80_FLAGS, "-Isdk", "-Iconfig", "-c", f"../{src_rel}", "-o", obj_name]
    cc_res = subprocess.run(cc_cmd, cwd=build, capture_output=True, text=True)
    cc_log = cc_res.stdout + cc_res.stderr
    (build / f"ovl_{name}-cc.log").write_text(cc_log, encoding="utf-8")
    if cc_res.returncode or "warning" in cc_log.lower():
        raise SystemExit(cc_log)

    entry_asm = build / f"ovl_{name}_entry.asm"
    bss_org = match_bss_addr if uses_match_bss else 0
    lines = [
        "SECTION code_ovl_jump",
        f"org ${slot_addr:04X}",
        f"EXTERN {', '.join(entries)}",
        *[f"    jp {sym}" for sym in entries],
        "SECTION code_compiler",
        "SECTION code_user",
        "SECTION code_driver",
        "SECTION rodata_compiler",
        "SECTION rodata_user",
        "SECTION rodata_driver",
        "SECTION data_compiler",
        "SECTION data_user",
        "SECTION bss_compiler",
        f"org ${bss_org:04X}",
        "SECTION bss_user",
    ]
    entry_asm.write_text("\n".join(lines) + "\n", encoding="ascii")

    ld_cmd = [z80asm, "-b", "-m", f"-o=ovl_{name}", entry_asm.name, obj_name, "ovl_exports.asm", *libs]
    ld_res = subprocess.run(ld_cmd, cwd=build, capture_output=True, text=True)
    ld_log = ld_res.stdout + ld_res.stderr
    (build / f"ovl_{name}-ld.log").write_text(ld_log, encoding="utf-8")
    if ld_res.returncode or "warning" in ld_log.lower():
        raise SystemExit(ld_log)

    ovl_map = build / f"ovl_{name}.map"
    ovl_table = symbols(ovl_map)
    for forbidden in ("__data_compiler_size", "__data_user_size", "__code_home_size", "__code_crt_init_size"):
        if ovl_table.get(forbidden, 0) != 0:
            raise SystemExit(f"Overlay {name} has non-zero {forbidden}: {ovl_table[forbidden]} B")
    bss_bytes = ovl_table.get("__bss_compiler_size", 0) + ovl_table.get("__bss_user_size", 0)
    if bss_bytes > bss_limit:
        raise SystemExit(f"Overlay {name} BSS {bss_bytes} B exceeds limit {bss_limit} B")

    raw_bin = build / f"ovl_{name}_code_ovl_jump.bin"
    data = raw_bin.read_bytes()
    if len(data) > OVERLAY_SLOT_BYTES:
        raise SystemExit(f"Overlay {name} code {len(data)} B exceeds {OVERLAY_SLOT_BYTES} B slot")
    out_bin = build / f"ovl_{name}.bin"
    out_bin.write_bytes(data)
    for extra in build.glob(f"ovl_{name}_*.bin"):
        extra.unlink()
    return out_bin, {"name": name, "bytes": len(data), "bss_bytes": bss_bytes, "sram_region": region}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    parser.add_argument("--name", default="", help="display name; default cartridge MATCH name")
    parser.add_argument("--service", default="ouijazx.v1")
    parser.add_argument("--stun", default="stun.l.google.com", help="STUN host")
    parser.add_argument("--stun-port", type=int, default=19302)
    parser.add_argument("--utc-offset", type=int,
                        default=int(datetime.now().astimezone().utcoffset().total_seconds() // 60),
                        help="UTC offset in minutes, -720..840 in multiples of 60; default local offset (fractional-hour zones require an explicit whole-hour override)")
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_]{0,12}", args.name):
        parser.error("name must contain at most 12 letters, digits or underscores")
    if not re.fullmatch(r"[a-z0-9._-]{1,32}", args.service):
        parser.error("service must be 1..32 lowercase letters, digits, dots, underscores or hyphens")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,63}", args.stun) or not 1 <= args.stun_port <= 65535:
        parser.error("invalid STUN endpoint")
    if not -720 <= args.utc_offset <= 840 or args.utc_offset % 60:
        parser.error("UTC offset must be -720..840 minutes in multiples of 60")
    sdk = args.spectranext.resolve()
    revision = subprocess.check_output(
        ["git", "-C", str(sdk), "rev-parse", f"{SDK_REVISION}^{{commit}}"], text=True).strip()
    if revision != SDK_REVISION:
        raise SystemExit(f"SDK revision must be {SDK_REVISION}, found {revision}")
    compiler = shutil.which("zcc")
    z80asm = shutil.which("z88dk-z80asm")
    if not compiler or not z80asm:
        raise SystemExit("z88dk zcc and z88dk-z80asm must be on PATH")
    build = ROOT / "build"
    config = build / "config"
    config.mkdir(parents=True, exist_ok=True)
    name_flag = "#define OUIJA_FIXED_NAME 1\n" if args.name else ""
    (config / "client_config.h").write_text(
        f'{name_flag}#define OUIJA_NAME "{args.name}"\n#define OUIJA_SERVICE "{args.service}"\n'
        f'#define OUIJA_STUN_HOST "{args.stun}"\n#define OUIJA_STUN_PORT {args.stun_port}\n'
        f'#define OUIJA_UTC_OFFSET {args.utc_offset}\n', encoding="ascii")
    patch_digest = sha256(SDK_XFS_PATCH)
    sdk_archive_sha256 = stage_sdk(sdk, build)
    command = [compiler, *Z80_FLAGS, "-startup=31", "-zorg=24576",
               "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ENABLE_STDIO=0",
               "-pragma-define:CRT_ON_EXIT=0x10001",
               f"-pragma-define:CRT_STACK_SIZE={STACK_BYTES}", f"-pragma-define:REGISTER_SP={STACK_TOP & 0xFFFF}",
               # BSS follows the code in RAM but not in the TAP: the CRT zeroes it at start.
               "-pragma-define:CRT_ORG_BSS=-1", "-pragma-define:CRT_INITIALIZE_BSS=1",
               # The first 8.0 KB ($6000..$7FFF) load in contended RAM: the network and SDK wrappers, leaving UI
               # above contended RAM while cold overlays run in _overlay_slot above $8000.
               "-Isdk", "-Iconfig", "../src/main.c", "../src/net.c", "../src/communication.c", "../src/link_notices.c",
               "../src/saved.c", "../src/ui.c", "../src/app.c", "../src/app_ports.c", "../src/contacts.c",
               "../src/conversation.c", "../src/codec.c", "../src/history.c", "../src/memory.c", "../src/sound.c",
               "../src/frame.asm", "../src/ui_render.asm", "../src/resident_ports.asm", "../src/memory.asm",
               "../src/codec.asm", "../src/sound.asm", "../src/overlay_stubs.asm", "-lsdk/spectranext.lib", "-m", "-o", "OuijaZX", "-create-app"]
    sources = [*sorted((ROOT / "src").glob("*")), ROOT / "assets/font64.bin",
               ROOT / "assets/ui-v40.screen", ROOT / "tools/v40_assets.py", ROOT / "tools/cold.py",
               SDK_XFS_PATCH, Path(__file__).resolve()]
    source_hashes = {p.relative_to(ROOT).as_posix(): sha256(p) for p in sources}
    if source_hashes[SDK_XFS_PATCH.relative_to(ROOT).as_posix()] != patch_digest:
        raise SystemExit("SDK patch changed during compilation; rebuild the final tree")
    prepare_v40(ROOT / "assets/ui-v40.screen", build)
    result = subprocess.run(command, cwd=build, capture_output=True, text=True)
    log = result.stdout + result.stderr
    (build / "build.log").write_text(log, encoding="utf-8")
    if result.returncode or "warning" in log.lower():
        raise SystemExit(log)
    if any(sha256(ROOT / name) != digest for name, digest in source_hashes.items()):
        raise SystemExit("Sources changed during compilation; rebuild the final tree")
    map_path = build / "OuijaZX.map"
    table = symbols(map_path)
    slot_addr = table["_overlay_slot"]
    match_bss_addr = table["_ovl_match_bss"]
    stage_addr = table["_memory_stage"]
    if slot_addr < 0x8000:
        raise SystemExit(f"Overlay slot must link at or above $8000, found ${slot_addr:04X}")
    write_exports(map_path, build / "ovl_exports.asm")
    overlay_bins, overlay_reports = [], []
    for index, spec in enumerate(OVERLAY_SPECS):
        ovl_bin, ovl_report = build_overlay(
            compiler, z80asm, build, slot_addr, match_bss_addr, spec, OVL_REGION_FIRST + index
        )
        overlay_bins.append(ovl_bin)
        overlay_reports.append(ovl_report)
    if table["__BSS_END_tail"] > cold_page.COLD_LOAD and not (
        table["__BSS_UNINITIALIZED_head"] <= slot_addr <= cold_page.COLD_LOAD
        and slot_addr + OVERLAY_SLOT_BYTES == table["__BSS_END_tail"]
    ):
        raise SystemExit("Only the uninitialized overlay slot may overlap the boot catalogue")
    cold, assets = cold_page.tap(build, stage_addr, overlay_bins, table["__BSS_head"], STACK_TOP - STACK_BYTES)
    if any(sha256(ROOT / name) != digest for name, digest in source_hashes.items()):
        raise SystemExit("Sources changed during final packing; rebuild the final tree")
    match_code_start = slot_addr
    end = table["__BSS_END_tail"]
    floor = STACK_TOP - STACK_BYTES
    if end > floor:
        raise SystemExit(f"Resident/BSS overlaps the reserved stack: {end:#06x}")
    version = subprocess.run([compiler, "-v"], capture_output=True, text=True)
    report = {
        "target": "Classic ZX Spectrum 48K / Spectranext cartridge",
        "version": cold_page.version(),
        "sdk_revision": revision,
        "transport": "public MATCH HTTPS + persistent peer UDP",
        "service": args.service, "stun_host": args.stun, "stun_port": args.stun_port,
        "name": args.name, "utc_offset_minutes": args.utc_offset,
        "config_sha256": sha256(config / "client_config.h"),
        "compiler_version": next(line for line in version.stderr.splitlines() if line.startswith("zcc - ")),
        "command": command,
        "source_sha256": source_hashes,
        "sdk_archive_sha256": sdk_archive_sha256,
        "sdk_sha256": {
            name: sha256(build / "sdk" / name)
            for name in (*SDK_HEADERS, "spectranext.lib", SDK_LICENSE)
        },
        "match_code_start": match_code_start,
        "overlay_slot": slot_addr,
        "overlay_slot_bytes": OVERLAY_SLOT_BYTES,
        "tap_bytes": (build / "OuijaZX.tap").stat().st_size,
        "resident_bytes": (build / "OuijaZX_CODE.bin").stat().st_size,
        "origin": table["__crt_org_code"], "bss_end": end,
        "bss_bytes": end - table["__BSS_head"],
        "headroom_to_stack": floor - end,
        "cold_page_bytes": len(cold),
        "assets_page_bytes": len(assets),
        "stack_top": STACK_TOP, "stack_reserved_bytes": STACK_BYTES,
        "stack_high_water": "NOT MEASURED", "overlays": overlay_reports,
        "hardware": "PENDING",
    }
    report["artifact_sha256"] = {name: sha256(build / name) for name in
                                 ("OuijaZX.tap", "OuijaZX_CODE.bin", "OuijaZX.map")}
    (build / "build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    ovl_summary = ", ".join(f"{o['name']}={o['bytes']}B(bss {o['bss_bytes']}B)" for o in overlay_reports)
    print(f"TAP {report['tap_bytes']} B; resident {report['resident_bytes']} B; "
          f"BSS end ${end:04X}; headroom to stack {floor - end} B; stack {STACK_BYTES} B; "
          f"cold page {len(cold)} B; assets {len(assets)} B; overlays {len(overlay_reports)} ({ovl_summary})")


if __name__ == "__main__":
    main()
