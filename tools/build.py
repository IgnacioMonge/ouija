"""Build OuijaZX for public Spectranext MATCH and persistent peer UDP."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
from datetime import datetime

from v40_assets import prepare as prepare_v40

ROOT = Path(__file__).resolve().parents[1]
SDK_REVISION = "86c059710fe4776a9748bc84567e473639867168"
SDK_FILES = ("spxn.c", "spxn.h", "spxn_internal.h", "spxn_rom.h", "spxn_rom.asm",
             "spxresolve.c", "spxtls.c", "spxtls.h", "spxn_stream.c", "spxn_stream.h",
             "spxudp.c", "spxudp.h", "spxinfo.c", "spxinfo.h", "spxf.c", "spxf.h", "spxf_replace.asm")
# Never called by the client. z88dk links whole objects, so the staged copy drops them.
SDK_UNUSED = {
    "spxf.c": ("spxf_open_count", "spxf_open_raw", "spxf_close_all", "spxf_unlink", "spxf_mkdir",
               "spxf_rmdir", "spxf_rename", "spxf_commit", "path_ixcall", "prime_mount", "path_bad",
               "spxf_opendir", "spxf_readdir", "spxf_closedir"),
    "spxn.c": ("spxn_connect", "spxn_internal_adopt_stream", "spxn_internal_stream_fd",
               "spxn_listen", "spxn_accept", "spxn_accept_single", "spxn_proof_listen_fd"),
}
STACK_TOP, STACK_BYTES = 0xFF58, 512


def symbols(path):
    return {name: int(value, 16) for name, value in re.findall(
        r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)", path.read_text(), re.M)}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def drop_functions(source, names):
    """Cut whole function definitions from C source; a missing name stops the build."""
    text = source.decode("latin-1")
    for name in names:
        head = re.search(rf"^(?:static )?[\w ]+?\b{name}\([^;{{]*\)[^;{{]*\{{", text, re.M)
        if not head:
            raise SystemExit(f"SDK function {name} not found at {SDK_REVISION}")
        end, depth = head.end(), 1
        while depth:
            depth += {"{": 1, "}": -1}.get(text[end], 0)
            end += 1
        text = text[:head.start()] + text[end:]
    return text.encode("latin-1")


def stage_sdk(name, source):
    """Specialize only the pinned SDK copy: OuijaZX never owns a TCP listener."""
    source = drop_functions(source, SDK_UNUSED.get(name, ()))
    if name != "spxn.c":
        return source
    text = source.decode("latin-1")
    replacements = (
        ("static uint8_t listen_fd;\n", ""),
        ("static uint8_t have_listen;\n", ""),
        ("    if (state == ST_LISTENING) fd = listen_fd;\n"
         "    else if (state >= ST_CONNECTED) fd = conn_fd;\n",
         "    if (state >= ST_CONNECTED) fd = conn_fd;\n"),
        ("    if (state >= ST_CONNECTED) bits &= (uint8_t)~SPXN_POLLCON;\n"
         "    if (state >= ST_CONNECTED && (bits & SPXN_POLLIN)) poll_in = 1;\n",
         "    bits &= (uint8_t)~SPXN_POLLCON;\n"
         "    if (bits & SPXN_POLLIN) poll_in = 1;\n"),
        ("    /* Listener first: closing any socket re-listens a deferred ($40)\n"
         "       listener on the freed bank, which would only be closed again. */\n"
         "    if (have_listen) {\n"
         "        rom_close(listen_fd);\n"
         "        have_listen = 0;\n"
         "    }\n", ""),
    )
    for before, after in replacements:
        if text.count(before) != 1:
            raise SystemExit(f"SDK client specialization mismatch in {name} at {SDK_REVISION}: {before!r}")
        text = text.replace(before, after)
    return text.encode("latin-1")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    parser.add_argument("--name", default="", help="display name; default cartridge MATCH name")
    parser.add_argument("--service", default="ouijazx.v1")
    parser.add_argument("--stun", default="stun.l.google.com", help="STUN host")
    parser.add_argument("--stun-port", type=int, default=19302)
    parser.add_argument("--utc-offset", type=int,
                        default=int(datetime.now().astimezone().utcoffset().total_seconds() // 60))
    args = parser.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_]{0,12}", args.name):
        parser.error("name must contain at most 12 letters, digits or underscores")
    if not re.fullmatch(r"[a-z0-9._-]{1,32}", args.service):
        parser.error("service must be 1..32 lowercase letters, digits, dots, underscores or hyphens")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,63}", args.stun) or not 1 <= args.stun_port <= 65535:
        parser.error("invalid STUN endpoint")
    if not -720 <= args.utc_offset <= 840:
        parser.error("UTC offset must be -720..840 minutes")
    sdk = args.spectranext.resolve()
    revision = subprocess.check_output(
        ["git", "-C", str(sdk), "rev-parse", f"{SDK_REVISION}^{{commit}}"], text=True).strip()
    if revision != SDK_REVISION:
        raise SystemExit(f"SDK revision must be {SDK_REVISION}, found {revision}")
    compiler = shutil.which("zcc")
    if not compiler:
        raise SystemExit("z88dk zcc must be on PATH")
    build = ROOT / "build"
    config = build / "config"
    config.mkdir(parents=True, exist_ok=True)
    (config / "client_config.h").write_text(
        f'#define OUIJA_NAME "{args.name}"\n#define OUIJA_SERVICE "{args.service}"\n'
        f'#define OUIJA_STUN_HOST "{args.stun}"\n#define OUIJA_STUN_PORT {args.stun_port}\n'
        f'#define OUIJA_UTC_OFFSET {args.utc_offset}\n', encoding="ascii")
    staged_sdk = build / "sdk"
    staged_sdk.mkdir(parents=True, exist_ok=True)
    for name in SDK_FILES:
        blob = subprocess.check_output(["git", "-C", str(sdk), "show", f"{SDK_REVISION}:driver/{name}"])
        (staged_sdk / name).write_bytes(stage_sdk(name, blob))
    command = [compiler, "+zx", "-vn", "-SO3", "-startup=31", "-compiler=sdcc",
               "-clib=sdcc_iy", "-zorg=24000", "--opt-code-size", "--max-allocs-per-node50000", "--fomit-frame-pointer",
               "-pragma-define:CLIB_MALLOC_HEAP_SIZE=0",
               "-pragma-define:CLIB_STDIO_HEAP_SIZE=0", "-pragma-define:CRT_ENABLE_STDIO=0",
               f"-pragma-define:CRT_STACK_SIZE={STACK_BYTES}", f"-pragma-define:REGISTER_SP={STACK_TOP}",
               # BSS follows the code in RAM but not in the TAP: the CRT zeroes it at start.
               "-pragma-define:CRT_ORG_BSS=-1", "-pragma-define:CRT_INITIALIZE_BSS=1",
               # The first 8.7 KB load in contended RAM: the network and the SDK wrappers, not the
               # UI nor (T-36) the MATCH parser, which loops over every byte of a reply.
               "-Wall", "-Isdk", "-Iconfig", "../src/main.c", "../src/net.c", "../src/communication.c", "../src/link_notices.c", "../src/saved.c", "sdk/spxinfo.c",
               "sdk/spxresolve.c", "sdk/spxtls.c", "sdk/spxn_stream.c", "sdk/spxn.c", "sdk/spxf.c",
               "../src/match_api.c", "../src/ui.c", "../src/app.c", "../src/app_ports.c", "../src/contacts.c", "../src/conversation.c", "../src/codec.c", "../src/history.c",
               "../src/frame.asm", "../src/ui_render.asm", "../src/resident_ports.asm", "sdk/spxn_rom.asm", "sdk/spxudp.c",
               "sdk/spxf_replace.asm", "-DSPXINFO_STRING_ONLY",
               "-DSPXN_OMIT_STATUS", "-DSPXN_OMIT_ACCEPT", "-m", "-o", "OuijaZX", "-create-app"]
    prepare_v40(ROOT / "assets/ui-v40.screen", build)
    sources = [*sorted((ROOT / "src").glob("*")), ROOT / "assets/font64.bin",
               ROOT / "assets/ui-v40.screen", ROOT / "tools/v40_assets.py",
               Path(__file__).resolve()]
    source_hashes = {p.relative_to(ROOT).as_posix(): sha256(p) for p in sources}
    result = subprocess.run(command, cwd=build, capture_output=True, text=True)
    log = result.stdout + result.stderr
    (build / "build.log").write_text(log, encoding="utf-8")
    if result.returncode or "warning" in log.lower():
        raise SystemExit(log)
    if any(sha256(ROOT / name) != digest for name, digest in source_hashes.items()):
        raise SystemExit("Sources changed during compilation; rebuild the final tree")
    table = symbols(build / "OuijaZX.map")
    end = table["__BSS_END_tail"]
    floor = STACK_TOP - STACK_BYTES
    if end > floor:
        raise SystemExit(f"Resident/BSS overlaps the reserved stack: {end:#06x}")
    version = subprocess.run([compiler, "-v"], capture_output=True, text=True)
    report = {
        "target": "Classic ZX Spectrum 48K / Spectranext cartridge",
        "sdk_revision": revision,
        "transport": "public MATCH HTTPS + persistent peer UDP",
        "service": args.service, "stun_host": args.stun, "stun_port": args.stun_port,
        "name": args.name, "utc_offset_minutes": args.utc_offset,
        "config_sha256": sha256(config / "client_config.h"),
        "compiler_version": next(line for line in version.stderr.splitlines() if line.startswith("zcc - ")),
        "command": command,
        "source_sha256": source_hashes,
        "sdk_dropped": SDK_UNUSED,
        "sdk_sha256": {name: sha256(staged_sdk / name) for name in SDK_FILES},
        "tap_bytes": (build / "OuijaZX.tap").stat().st_size,
        "resident_bytes": (build / "OuijaZX_CODE.bin").stat().st_size,
        "origin": table["__crt_org_code"], "bss_end": end,
        "bss_bytes": end - table["__BSS_head"],
        "headroom_to_stack": floor - end,
        "stack_top": STACK_TOP, "stack_reserved_bytes": STACK_BYTES,
        "stack_high_water": "NOT MEASURED", "overlays": [],
        "hardware": "PENDING",
    }
    report["artifact_sha256"] = {name: sha256(build / name) for name in
                                 ("OuijaZX.tap", "OuijaZX_CODE.bin", "OuijaZX.map")}
    (build / "build.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"TAP {report['tap_bytes']} B; resident {report['resident_bytes']} B; "
          f"BSS end ${end:04X}; headroom to stack {floor - end} B; stack {STACK_BYTES} B; overlays 0")


if __name__ == "__main__":
    main()
