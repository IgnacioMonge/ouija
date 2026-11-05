"""Build OuijaZX for public Spectranext MATCH and persistent peer UDP."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
from datetime import datetime

ROOT = Path(__file__).resolve().parents[1]
SDK_REVISION = "766095a71b72f19ec0efd5635c3d150d6b6bdb83"
SDK_FILES = ("spxn.c", "spxn.h", "spxn_internal.h", "spxn_rom.h", "spxn_rom.asm",
             "spxresolve.c", "spxtls.c", "spxtls.h", "spxn_stream.c", "spxn_stream.h",
             "spxudp.c", "spxudp.h", "spxinfo.c", "spxinfo.h", "spxf.c", "spxf.h", "spxf_replace.asm")


def symbols(path):
    return {name: int(value, 16) for name, value in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)", path.read_text(), re.M)}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    parser.add_argument("--lab", action="store_true", help="local STUN fixture, real public MATCH API")
    parser.add_argument("--name", default="", help="display name; default cartridge MATCH name")
    parser.add_argument("--service", default="ouijazx.v1")
    parser.add_argument("--stun", help="STUN host; default stun.l.google.com, or loopback with --lab")
    parser.add_argument("--stun-port", type=int, default=19302)
    parser.add_argument("--utc-offset", type=int,
                        default=int(datetime.now().astimezone().utcoffset().total_seconds() // 60))
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_]{0,12}", args.name):
        parser.error("name must contain at most 12 letters, digits or underscores")
    if not re.fullmatch(r"[a-z0-9._-]{1,32}", args.service):
        parser.error("service must be 1..32 lowercase letters, digits, dots, underscores or hyphens")
    args.stun = args.stun or ("127.0.0.1" if args.lab else "stun.l.google.com")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,253}", args.stun) or not 1 <= args.stun_port <= 65535:
        parser.error("invalid STUN endpoint")
    if not -720 <= args.utc_offset <= 840:
        parser.error("UTC offset must be -720..840 minutes")
    sdk = args.spectranext.resolve()
    revision = subprocess.check_output(["git", "-C", str(sdk), "rev-parse", "HEAD"], text=True).strip()
    if revision != SDK_REVISION:
        raise SystemExit(f"SDK revision must be {SDK_REVISION}, found {revision}")
    subprocess.run(["git", "-C", str(sdk), "diff", "--exit-code", "HEAD", "--",
                    *("driver/" + name for name in SDK_FILES)], check=True)
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    build = ROOT / "build"
    config = build / "config"
    config.mkdir(parents=True, exist_ok=True)
    (config / "client_config.h").write_text(
        f'#define OUIJA_NAME "{args.name}"\n#define OUIJA_SERVICE "{args.service}"\n'
        f'#define OUIJA_STUN_HOST "{args.stun}"\n#define OUIJA_STUN_PORT {args.stun_port}\n'
        f'#define OUIJA_UTC_OFFSET {args.utc_offset}\n#define OUIJA_LAB {int(args.lab)}\n', encoding="ascii")
    staged_sdk = build / "sdk"
    staged_sdk.mkdir(parents=True, exist_ok=True)
    for name in SDK_FILES:
        shutil.copyfile(sdk / "driver" / name, staged_sdk / name)
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc",
               "-clib=sdcc_iy", "-zorg=24000", "--opt-code-size", "--fomit-frame-pointer",
               "-Cc--Werror", "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ENABLE_STDIO=0",
               "-pragma-define:CRT_STACK_SIZE=512", "-pragma-define:REGISTER_SP=65368",
               "-Wl,--gc-sections", "-Wall", "-Isdk", "-Iconfig", "../src/main.c", "../src/ui.c",
               "../src/app.c", "../src/net.c", "../src/match_api.c", "../src/history.c",
               "../src/ui_render.asm", "sdk/spxn.c", "sdk/spxn_rom.asm",
               "sdk/spxresolve.c", "sdk/spxtls.c", "sdk/spxn_stream.c", "sdk/spxudp.c",
               "sdk/spxinfo.c", "sdk/spxf.c", "sdk/spxf_replace.asm", "-DSPXINFO_STRING_ONLY",
               "-m", "-o", "OuijaZX", "-create-app"]
    sources = [*sorted((ROOT / "src").glob("*")), ROOT / "assets/font64.bin",
               ROOT / "assets/themes.bin", Path(__file__).resolve()]
    source_hashes = {p.relative_to(ROOT).as_posix(): sha256(p) for p in sources}
    result = subprocess.run(command, cwd=build, capture_output=True, text=True)
    (build / "build.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    if result.returncode:
        raise SystemExit(result.stdout + result.stderr)
    if any(sha256(ROOT / name) != digest for name, digest in source_hashes.items()):
        raise SystemExit("Sources changed during compilation; rebuild the final tree")
    table = symbols(build / "OuijaZX.map")
    end = table["__BSS_END_tail"]
    if end > 0xF500:
        raise SystemExit(f"Resident/BSS overlaps reserved RX area: {end:#06x}")
    sources = [*sorted((ROOT / "src").glob("*")), ROOT / "assets/font64.bin",
               ROOT / "assets/themes.bin", Path(__file__).resolve()]
    version = subprocess.run([compiler, "-v"], capture_output=True, text=True)
    report = {
        "target": "Classic ZX Spectrum 48K / Spectranext cartridge",
        "sdk_revision": revision,
        "transport": "public MATCH HTTPS + persistent peer UDP",
        "service": args.service, "stun_host": args.stun, "stun_port": args.stun_port,
        "name": args.name, "lab_fixture": args.lab, "utc_offset_minutes": args.utc_offset,
        "config_sha256": sha256(config / "client_config.h"),
        "compiler_version": next(line for line in version.stderr.splitlines() if line.startswith("zcc - ")),
        "command": command,
        "source_sha256": source_hashes,
        "sdk_sha256": {name: sha256(staged_sdk / name) for name in SDK_FILES},
        "tap_bytes": (build / "OuijaZX.tap").stat().st_size,
        "resident_bytes": (build / "OuijaZX_CODE.bin").stat().st_size,
        "origin": table["__crt_org_code"], "bss_end": end,
        "bss_bytes": end - table["__BSS_head"],
        "headroom_to_reserved_rx": 0xF500 - end,
        "reserved_rx_base": 0xF500,
        "stack_top": 0xFF58, "stack_reserved_bytes": 512,
        "stack_high_water": "NOT MEASURED", "overlays": [],
        "hardware": "PENDING",
    }
    report["artifact_sha256"] = {name: sha256(build / name) for name in
                                 ("OuijaZX.tap", "OuijaZX_CODE.bin", "OuijaZX.map")}
    (build / "build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"TAP {report['tap_bytes']} B; resident {report['resident_bytes']} B; "
          f"BSS end ${end:04X}; headroom to $F500 {0xF500 - end} B; stack 512 B; overlays 0")


if __name__ == "__main__":
    main()
