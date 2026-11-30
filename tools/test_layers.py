"""Check layer isolation: include allowlists, header ownership, linked symbols and ASM ports.

A module may include only the headers listed for it, and those headers only the ones listed for
them. A header declares no mutable data, and each function is declared by one header only, so a
second header cannot reopen another layer's symbols. Each unit is compiled for the host and its
object is read with nm: it defines no global data outside the renderer's ASM bindings, and every
symbol it needs is declared by a header it is allowed to include, or is in its libc/SDK set.
"""

import re
import shutil
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
DECL = re.compile(
    r"^\s*([A-Za-z_][\w\s\*]*?)\b([a-z_][a-z0-9_]*)\s*\(([^;{}()]*)\)\s*(__z88dk_fastcall|__z88dk_callee)?\s*;",
    re.MULTILINE,
)
EXTERN_DATA = re.compile(r"^\s*extern\s+(?![^;]*\()([^;]+);", re.MULTILINE)

# Headers outside src/: the SDK, the generated configuration and the C library.
SDK = re.compile(r"^(spx\w*\.h|client_config\.h)$")
SYSTEM = {"string.h", "stddef.h", "stdint.h", "intrinsic.h", "arch/zx.h"}

# Direct includes. Layers: Conexión (net, match_api), Comunicación, Contactos, Conversaciones,
# Persistencia (history, saved), UX (ui). app*, link_notices and main compose them.
MODULES = {
    "ui.c": {"ui.h", "ui_internal.h", "view.h"},
    "contacts.c": {"contacts.h", "peer_directory.h"},
    "conversation.c": {"conversation.h", "conversation_ports.h", "history_row.h"},
    "communication.c": {"communication.h"},
    "net.c": {"peer_directory.h", "client_limits.h", "net.h", "frame.h", "session_events.h",
              "link_events.h", "communication.h", "match_api.h", "codec.h"},
    "match_api.c": {"match_api.h", "codec.h"},
    "history.c": {"history.h"},
    "saved.c": {"saved.h", "codec.h"},
    "codec.c": {"codec.h"},
    "link_notices.c": {"link_events.h", "session_events.h"},
    "main.c": {"ui.h", "app.h", "frame.h"},
    "app.c": {"app.h", "view.h", "frame.h", "net.h", "ui.h", "history.h", "contacts.h", "conversation.h",
              "conversation_ports.h", "roster_prefs.h", "saved.h", "session_events.h", "link_events.h"},
    "app_ports.c": {"contacts.h", "conversation.h", "peer_directory.h", "roster_prefs.h", "saved.h",
                    "view.h", "conversation_ports.h", "history.h"},
}
SDK_USERS = {"net.c", "match_api.c", "history.c", "saved.c"}
HEADERS = {
    "abi.h": set(),
    "client_limits.h": {"abi.h"},
    "codec.h": {"abi.h"},
    "frame.h": set(),
    "contact_profile.h": {"client_limits.h"},
    "conversation_state.h": {"client_limits.h"},
    "history_row.h": {"client_limits.h"},
    "contacts.h": {"contact_profile.h"},
    "peer_directory.h": {"client_limits.h"},
    "conversation.h": {"conversation_state.h"},
    "conversation_ports.h": {"conversation_state.h"},
    "communication.h": {"abi.h", "client_limits.h"},
    "net.h": {"abi.h"},
    "session_events.h": {"abi.h"},
    "link_events.h": {"abi.h"},
    "match_api.h": set(),
    "storage_read.h": {"client_limits.h"},
    "history.h": {"storage_read.h"},
    "saved.h": {"storage_read.h"},
    "roster_prefs.h": {"abi.h"},
    "view.h": {"contact_profile.h", "conversation_state.h", "history_row.h"},
    "ui.h": {"abi.h"},
    "ui_internal.h": {"ui.h", "client_limits.h"},
    "app.h": {"abi.h"},
}
# Data the ASM renderer shares with ui.c, declared in ui_internal.h only.
ASM_DATA_HEADER = "ui_internal.h"
# ROM FRAMES, written only by the ROM interrupt: read-only for every layer.
HARDWARE_DATA = {("frame.h", "rom_frames"), ("frame.h", "rom_frames16")}
# Read-only data ports: alias -> (header declaring it extern const, type, owner unit, target).
# The owner defines the target with no header declaration, so only the const alias reaches it.
DATA_PORTS = {"view_facts": ("view.h", "AppView", "app.c", "app_facts")}
ASM_DATA = {"current_theme", "g_ps64_y", "g_ps64_col", "g_ps64_attr", "ui_menu_labels",
            "ui_menu_visible", "ui_menu_focus", "ui_menu_item", "ui_menu_counts", "chat_cache"}
LIBC = {"memset", "memcpy", "memmove", "memcmp", "strcpy", "strncpy", "strcmp", "strncmp", "strlen",
        "__stack_chk_fail", "__memcpy_chk", "__memmove_chk", "__memset_chk", "__strcpy_chk",
        "__strncpy_chk", "__strcat_chk", "strchr", "zx_border"}
RENDERER_EXTERNS = {
    "_g_ps64_y", "_g_ps64_col", "_g_ps64_attr", "_current_theme",
    "___sdcc_enter_ix", "asm_dzx0_standard",
    "_spectrum_render_menu", "_ui_menu_labels",
}


def strip_comments(text):
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL))


def direct_includes(path):
    return [(kind, name) for kind, name in INCLUDE.findall(strip_comments(path.read_text(encoding="utf-8")))]


def check_includes():
    errors = []
    actual_c = {p.name for p in SRC.glob("*.c")}
    if actual_c != set(MODULES):
        errors.append(f"C source coverage mismatch: {sorted(actual_c ^ set(MODULES))}")
    actual_h = {p.name for p in SRC.glob("*.h")}
    if actual_h != set(HEADERS):
        errors.append(f"header coverage mismatch: {sorted(actual_h ^ set(HEADERS))}")
    for table in (MODULES, HEADERS):
        for name, allowed in table.items():
            path = SRC / name
            if not path.is_file():
                continue
            for kind, inc in direct_includes(path):
                if inc in SYSTEM or (SDK.match(inc) and (name in SDK_USERS or name == "match_api.h")):
                    continue
                if inc not in allowed:
                    errors.append(f"{name} includes {inc}, outside its allowlist")
    return errors


def header_declarations():
    """name -> [(header, kind, signature)] for functions and extern data."""
    decls = {}
    for header in sorted(SRC.glob("*.h")):
        text = strip_comments(header.read_text(encoding="utf-8"))
        for ret, name, params, cc in DECL.findall(text):
            ret_norm = " ".join(ret.replace("*", " * ").split())
            if ret_norm.startswith("typedef") or ret_norm.startswith("#"):
                continue
            ret_norm = re.sub(r"^extern\s+", "", ret_norm)
            plist = [normalize_param(p) for p in params.split(",") if p.strip()]
            if plist == ["void"]:
                plist = []
            decls.setdefault(name, []).append((header.name, "function", (ret_norm, tuple(plist), cc or "")))
        for body in EXTERN_DATA.findall(text):
            for item in body.split(","):
                match = re.search(r"([A-Za-z_]\w*)\s*(\[[^\]]*\])*\s*$", item.strip())
                if match:
                    decls.setdefault(match.group(1), []).append((header.name, "data", None))
    return decls


def normalize_param(param):
    tokens = param.replace("*", " * ").split()
    if len(tokens) > 1 and tokens[-1] != "*" and re.fullmatch(r"[A-Za-z_]\w*", tokens[-1]):
        tokens = tokens[:-1]
    return " ".join(tokens)


def check_headers(decls):
    errors = []
    for name, places in decls.items():
        headers = sorted({h for h, _, _ in places})
        if len(headers) > 1:
            errors.append(f"{name} is declared by {headers}: one header owns each symbol")
        for header, kind, _ in places:
            if kind == "data" and (header, name) in HARDWARE_DATA:
                text = (SRC / header).read_text()
                if not (re.search(rf"extern\s+OUIJA_ROM_SYSVAR\s[^;]*\b{name}\b", text)
                        and re.search(r"#else\s*\n\s*#define OUIJA_ROM_SYSVAR const volatile", text)):
                    errors.append(f"{header} must declare {name} const volatile on the cartridge")
            elif kind == "data" and name in DATA_PORTS:
                port_header, kind_type = DATA_PORTS[name][:2]
                text = (SRC / header).read_text()
                if header != port_header or not re.search(rf"extern\s+const\s+{kind_type}\s+{name}\s*;", text):
                    errors.append(f"{header} must declare {name} as extern const {kind_type}")
            elif kind == "data" and not (header == ASM_DATA_HEADER and name in ASM_DATA):
                errors.append(f"{header} declares mutable data {name}; expose a function instead")
    return errors


def visible_headers(module):
    pending, seen = list(MODULES[module]), set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        pending.extend(HEADERS.get(name, ()))
    return seen


def compile_units(require_sdk):
    """Host objects per unit; returns {unit: path} and the units skipped for lack of the SDK."""
    compiler = shutil.which("gcc")
    nm = shutil.which("nm")
    if not compiler or not nm:
        raise SystemExit("gcc and nm are required for the layer symbol check")
    sdk = ROOT / "build/sdk"
    config = ROOT / "build/config"
    have_sdk = (sdk / "spxn.h").is_file() and (config / "client_config.h").is_file()
    if require_sdk and not have_sdk:
        raise SystemExit("build/sdk and build/config are missing: run tools/build.py first")
    work = Path(tempfile.mkdtemp(prefix="ouija-layers-"))
    stub = work / "stub" / "arch"
    stub.mkdir(parents=True)
    (stub / "zx.h").write_text("void zx_border(unsigned char colour);\n", encoding="ascii")
    (work / "stub" / "intrinsic.h").write_text("#define intrinsic_di()\n", encoding="ascii")
    objects, skipped = {}, []
    for unit in sorted(MODULES):
        source = SRC / unit
        if unit in SDK_USERS and not have_sdk:
            skipped.append(unit)
            continue
        if unit == "ui.c":
            text = re.sub(r"__asm\b.*?__endasm\s*;", "", source.read_text(encoding="utf-8"), flags=re.DOTALL)
            text = text.replace("__naked", "")
            source = work / "ui.c"
            source.write_text(text, encoding="utf-8")
        obj = work / (unit + ".o")
        flags = [compiler, "-std=c99", "-c", "-DOUIJA_HOST", "-DSPXN_HOST", "-I" + str(SRC),
                 "-I" + str(work / "stub"), "-I" + str(sdk), "-I" + str(config), "-w"]
        result = subprocess.run([*flags, str(source), "-o", str(obj)], capture_output=True, text=True)
        if result.returncode:
            raise SystemExit(f"host compile of {unit} failed:\n{result.stderr}")
        objects[unit] = obj
    return objects, skipped


def nm_symbols(obj):
    out = subprocess.run(["nm", "-P", str(obj)], capture_output=True, text=True, check=True).stdout
    defined, undefined = {}, set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 2:
            continue
        name, kind = parts[0], parts[1]
        if kind == "U":
            undefined.add(name)
        else:
            defined[name] = kind
    return defined, undefined


def check_symbols(decls, objects):
    errors = []
    owners = {}
    for unit, obj in objects.items():
        defined, undefined = nm_symbols(obj)
        for name, kind in defined.items():
            port = any(unit == owner and name == target for _, _, owner, target in DATA_PORTS.values())
            if kind in "BDCRGS" and not (unit == "ui.c" and name in ASM_DATA) and not port:
                errors.append(f"{unit} defines global data {name} ({kind}); make it static")
            if kind == "T":
                owners.setdefault(name, []).append(unit)
        allowed = {name for name, places in decls.items()
                   if any(h in visible_headers(unit) for h, _, _ in places)}
        if unit in SDK_USERS:
            allowed |= {n for n in undefined if n.startswith("spx")}
        for name in sorted(undefined - allowed - LIBC):
            errors.append(f"{unit} uses {name}, not declared by a header it may include")
    for name, units in owners.items():
        if len(units) > 1:
            errors.append(f"{name} is defined by {units}")
    return errors


def check_renderer():
    renderer = (SRC / "ui_render.asm").read_text(encoding="utf-8")
    externs = set()
    for line in re.findall(r"^\s*EXTERN\s+(.+)$", renderer, re.MULTILINE | re.IGNORECASE):
        externs.update(sym.strip() for sym in line.split(",") if sym.strip())
    unexpected = externs - RENDERER_EXTERNS
    return [f"ui_render.asm EXTERN outside allowlist: {sorted(unexpected)}"] if unexpected else []


def check_resident_ports(decls):
    errors = []
    asm = (SRC / "resident_ports.asm").read_text(encoding="utf-8")
    pairs = re.findall(r"^\s*defc\s+_(\w+)\s*=\s*_(\w+)\s*$", asm, re.MULTILINE | re.IGNORECASE)
    if not pairs:
        return ["No defc bindings found in resident_ports.asm"]
    sig = {name: places[0][2] for name, places in decls.items() if places[0][1] == "function"}
    for alias, target in pairs:
        if alias in DATA_PORTS:
            _, kind_type, owner, expected = DATA_PORTS[alias]
            source = (SRC / owner).read_text()
            if target != expected or not re.search(rf"^{kind_type}\s+{target}\s*;", source, re.MULTILINE):
                errors.append(f"resident_ports data {alias} must alias {owner}'s {kind_type} {expected}")
            if any(re.search(rf"\b{target}\b", h.read_text()) for h in SRC.glob("*.h")):
                errors.append(f"{target} must stay undeclared: readers use the const alias {alias}")
            continue
        if alias not in sig or target not in sig:
            errors.append(f"Missing C declaration for resident_ports binding {alias} = {target}")
            continue
        a_ret, a_params, a_cc = sig[alias]
        t_ret, t_params, t_cc = sig[target]
        if a_cc != t_cc:
            errors.append(f"Calling convention mismatch: {alias} ({a_cc}) != {target} ({t_cc})")
        if a_params != t_params:
            errors.append(f"Parameter mismatch: {alias}{a_params} != {target}{t_params}")
        if a_ret != t_ret and a_ret != f"const {t_ret}":
            errors.append(f"Return type mismatch: {alias} ({a_ret}) != {target} ({t_ret})")
    return errors


def check_layers(require_sdk=False):
    decls = header_declarations()
    objects, skipped = compile_units(require_sdk)
    errors = (check_includes() + check_headers(decls) + check_symbols(decls, objects)
              + check_renderer() + check_resident_ports(decls))
    if errors:
        raise AssertionError("layer isolation broken:\n  " + "\n  ".join(errors))
    note = f" (symbols not checked for {', '.join(skipped)}: run tools/build.py)" if skipped else ""
    print(f"PASS: include allowlists, header ownership, linked symbols, ASM EXTERN and resident_ports ABI{note}")


if __name__ == "__main__":
    import sys
    check_layers(require_sdk="--require-sdk" in sys.argv)
