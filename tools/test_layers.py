"""Check layer dependencies, ASM imports, and resident_ports.asm ABI parity."""

import re
from pathlib import Path


SRC = Path(__file__).resolve().parents[1] / "src"
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
DECL = re.compile(
    r"^\s*([A-Za-z_][\w\s\*]*?)\b([a-z_][a-z0-9_]*)\s*\(([^;{}()]*)\)\s*(__z88dk_fastcall|__z88dk_callee)?\s*;",
    re.MULTILINE,
)


def includes(source):
    pending, seen = [source], set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        path = SRC / name
        if path.is_file():
            pending.extend(INCLUDE.findall(path.read_text(encoding="utf-8")))
    return seen


def normalize_param(param):
    tokens = param.replace("*", " * ").split()
    if len(tokens) > 1 and tokens[-1] != "*" and re.fullmatch(r"[A-Za-z_]\w*", tokens[-1]):
        tokens = tokens[:-1]
    return " ".join(tokens)


def normalize_ret(ret):
    return " ".join(ret.replace("*", " * ").split())


def header_decls():
    decls = {}
    for header in sorted(SRC.glob("*.h")):
        text = re.sub(r"/\*.*?\*/", "", header.read_text(encoding="utf-8"), flags=re.DOTALL)
        for ret, name, params, cc in DECL.findall(text):
            ret_norm = normalize_ret(ret)
            if ret_norm == "extern" or ret_norm.startswith("typedef "):
                continue
            ret_norm = re.sub(r"^extern\s+", "", ret_norm)
            plist = [normalize_param(p) for p in params.split(",") if p.strip()]
            if plist == ["void"]:
                plist = []
            decls[name] = (ret_norm, tuple(plist), cc or "")
    return decls


def check_resident_ports(decls):
    asm = (SRC / "resident_ports.asm").read_text(encoding="utf-8")
    pairs = re.findall(r"^\s*defc\s+_(\w+)\s*=\s*_(\w+)\s*$", asm, re.MULTILINE | re.IGNORECASE)
    if not pairs:
        raise AssertionError("No defc bindings found in resident_ports.asm")
    for alias, target in pairs:
        if alias not in decls or target not in decls:
            raise AssertionError(f"Missing C declaration for resident_ports binding {alias} = {target}")
        a_ret, a_params, a_cc = decls[alias]
        t_ret, t_params, t_cc = decls[target]
        if a_cc != t_cc:
            raise AssertionError(f"Calling convention mismatch: {alias} ({a_cc}) != {target} ({t_cc})")
        if a_params != t_params:
            raise AssertionError(f"Parameter mismatch: {alias}{a_params} != {target}{t_params}")
        if a_ret != t_ret and a_ret != f"const {t_ret}":
            raise AssertionError(f"Return type mismatch: {alias} ({a_ret}) != {target} ({t_ret})")


def check_layers():
    if (SRC / "client_types.h").exists():
        raise AssertionError("client_types.h must remain deleted")
    ui = {"ui.h", "view.h", "app.h"}
    storage = {"saved.h", "history.h", "storage_read.h", "spxf.h"}
    transport = {"net.h", "communication.h", "peer_directory.h", "match_api.h"}
    forbidden = {
        "ui.c": transport | storage | {"app.h", "contacts.h", "conversation.h", "conversation_ports.h",
                                       "session_events.h", "link_events.h", "roster_prefs.h", "codec.h"},
        "contacts.c": ui | storage | {"net.h", "communication.h", "match_api.h", "conversation.h",
                                      "conversation_state.h", "session_events.h"},
        "conversation.c": ui | transport | storage | {"contacts.h", "session_events.h"},
        "communication.c": ui | storage | {"contacts.h", "conversation.h", "net.h", "peer_directory.h",
                                           "session_events.h", "match_api.h"},
        "net.c": ui | storage | {"conversation.h", "contacts.h"},
        "match_api.c": ui | storage | {"contacts.h", "conversation.h", "communication.h", "net.h",
                                       "peer_directory.h", "session_events.h", "link_events.h"},
        "saved.c": ui | transport | {"contacts.h", "conversation.h", "history.h", "session_events.h", "link_events.h"},
        "history.c": ui | transport | {"contacts.h", "conversation.h", "saved.h", "session_events.h", "link_events.h"},
        "codec.c": ui | storage | transport | {"contacts.h", "conversation.h", "session_events.h", "link_events.h"},
        "link_notices.c": ui | storage | transport | {"contacts.h", "conversation.h"},
        "main.c": storage | transport | {"contacts.h", "conversation.h"},
        "app.c": {"match_api.h", "communication.h", "peer_directory.h"},
        "app_ports.c": {"ui.h", "net.h", "match_api.h", "communication.h"},
    }
    actual_c = {p.name for p in SRC.glob("*.c")}
    if actual_c != set(forbidden):
        raise AssertionError(f"test_layers.py C source coverage mismatch: {sorted(actual_c ^ set(forbidden))}")
    for source, denied in forbidden.items():
        deps = includes(source)
        unexpected = deps & denied
        if source not in ("net.c", "match_api.c", "saved.c", "history.c"):
            unexpected.update(name for name in deps if name.startswith("spx"))
        if unexpected:
            raise AssertionError(f"{source} reaches forbidden headers: {sorted(unexpected)}")
    renderer = (SRC / "ui_render.asm").read_text(encoding="utf-8")
    externs = set()
    for line in re.findall(r"^\s*EXTERN\s+(.+)$", renderer, re.MULTILINE | re.IGNORECASE):
        externs.update(sym.strip() for sym in line.split(",") if sym.strip())
    allowed_externs = {
        "_g_ps64_y", "_g_ps64_col", "_g_ps64_attr", "_current_theme",
        "___sdcc_enter_ix", "asm_dzx0_standard", "_frame_wait", "_ui_yield",
        "_spectrum_render_menu", "_ui_menu_labels",
    }
    unexpected_externs = externs - allowed_externs
    if unexpected_externs:
        raise AssertionError(f"ui_render.asm EXTERN outside allowlist: {sorted(unexpected_externs)}")
    check_resident_ports(header_decls())
    print("PASS: layer dependency boundaries, ASM EXTERN allowlist, and resident_ports ABI")


if __name__ == "__main__":
    check_layers()
