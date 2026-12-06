"""Check layer isolation: include allowlists, header ownership, linked symbols and ASM ports.

A module may include only the headers listed for it, and those headers only the ones listed for
them. A header declares no mutable data, and each function is declared by one header only, so a
second header cannot reopen another layer's symbols. Each unit is compiled for the host and its
object is read with nm: it defines no global data outside the renderer's ASM bindings, and every
symbol it needs is declared by a header it is allowed to include, or is in its libc/SDK set.
--cartridge repeats the symbol check on the SDCC objects (z88dk-z80nm), which see what the host
pass cannot: the #ifndef OUIJA_HOST branches and ui.c's inline ASM.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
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
# Persistencia (history, saved), Memoria (memory), UX (ui). app*, link_notices and main compose them.
MODULES = {
    "ui.c": {"ui.h", "ui_internal.h", "view.h", "messages.h"},
    "ui_panels.c": {"ui_internal.h", "view.h", "messages.h"},
    "contacts.c": {"contacts.h", "peer_directory.h", "codec.h", "memory.h"},
    "conversation.c": {"conversation.h", "conversation_ports.h", "history_row.h", "memory.h"},
    "memory.c": {"memory.h"},
    "communication.c": {"communication.h"},
    "net.c": {"peer_directory.h", "client_limits.h", "net.h", "frame.h", "session_events.h",
              "link_events.h", "communication.h", "match_api.h", "codec.h"},
    "match_api.c": {"match_api.h", "codec.h"},
    "history.c": {"history.h", "storage_scratch.h", "memory.h"},
    "saved.c": {"saved_internal.h", "codec.h", "memory.h"},
    "saved_io.c": {"saved_internal.h", "codec.h", "memory.h", "storage_scratch.h"},
    "codec.c": {"codec.h"},
    "sound.c": {"sound.h"},
    "link_notices.c": {"link_events.h", "session_events.h", "messages.h"},
    "main.c": {"ui.h", "app.h", "frame.h", "net.h", "memory.h"},
    "app.c": {"app.h", "view.h", "frame.h", "net.h", "ui.h", "history.h", "contacts.h", "conversation.h",
              "conversation_ports.h", "roster_prefs.h", "saved.h", "session_events.h", "link_events.h",
              "memory.h", "messages.h", "sound.h"},
    "app_ports.c": {"contacts.h", "conversation.h", "peer_directory.h", "roster_prefs.h", "saved.h",
                    "view.h", "conversation_ports.h", "history.h", "memory.h", "net.h", "sound.h"},
}
SDK_USERS = {"net.c", "match_api.c", "history.c", "saved_io.c"}
OVERLAY_UNITS = {"match_api.c", "saved_io.c", "ui_panels.c"}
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
    "saved_internal.h": {"saved.h"},
    "roster_prefs.h": {"abi.h"},
    "view.h": {"contact_profile.h", "conversation_state.h", "history_row.h"},
    "ui.h": {"abi.h"},
    "ui_internal.h": {"ui.h", "client_limits.h"},
    "app.h": {"abi.h"},
    "memory_map.h": {"client_limits.h", "messages.h"},
    "messages.h": set(),
    "memory.h": {"memory_map.h"},
    "sound.h": {"abi.h"},
    "storage_scratch.h": {"client_limits.h"},
}
# Memoria pages; nothing else may. Its C half reaches its ASM half through these, undeclared.
MEMORY_UNITS = {"memory.c", "memory.asm", "memory_map.h"}
MEMORY_ASM = {"memory_page", "memory_writes", "memory_offset", "memory_buffer", "memory_length", "memory_copy", "memory_reserve",
              "memory_pages", "overlay_current"}
SOUND_ASM = {"sound_beep"}
PAGING = re.compile(r"\b(PAGEIN|PAGEOUT|SETPAGE[AB]|PUSHPAGE[AB]|POPPAGE[AB]|RESERVEPAGE|FREEPAGE)\b|"
                    r"(\$|0x)(3FF9|007C|3E33|3E36|3E8[1-9A]|3E9F|3EA2)\b|\b_?memory_(pages?|writes|offset|buffer|length|copy|reserve)\b",
                    re.IGNORECASE)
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
        "__strncpy_chk", "__strcat_chk", "strchr", "memchr", "memchr_callee", "zx_border"}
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
            elif (header, name) == (ASM_DATA_HEADER, "v40_palettes"):
                if not re.search(r"extern\s+const\s+Palette\s+v40_palettes\[\]\s*;", (SRC / header).read_text()):
                    errors.append("The renderer palettes must be read-only")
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


def compile_units(require_sdk, work):
    """Host objects per unit; returns {unit: (defined, undefined)} and units skipped without the SDK."""
    compiler = shutil.which("gcc")
    if not compiler or not shutil.which("nm"):
        raise SystemExit("gcc and nm are required for the layer symbol check")
    sdk = ROOT / "build/sdk"
    config = ROOT / "build/config"
    have_sdk = (sdk / "spxn.h").is_file() and (config / "client_config.h").is_file()
    if require_sdk and not have_sdk:
        raise SystemExit("build/sdk and build/config are missing: run tools/build.py first")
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
        if unit in ("ui.c", "ui_panels.c"):  # gcc cannot read Z80 blocks; the cartridge pass checks them
            text = re.sub(r"__asm\b.*?__endasm\s*;", "", source.read_text(encoding="utf-8"), flags=re.DOTALL)
            text = text.replace("__naked", "")
            source = work / unit
            source.write_text(text, encoding="utf-8")
        obj = work / (unit + ".o")
        flags = [compiler, "-std=c99", "-c", "-DOUIJA_HOST", "-DSPXN_HOST", "-I" + str(SRC),
                 "-I" + str(work / "stub"), "-I" + str(sdk), "-I" + str(config), "-w"]
        result = subprocess.run([*flags, str(source), "-o", str(obj)], capture_output=True, text=True)
        if result.returncode:
            raise SystemExit(f"host compile of {unit} failed:\n{result.stderr}")
        objects[unit] = nm_symbols(obj)
    return objects, skipped


def nm_symbols(obj):
    """Host object: ({name: is_data}, {undefined}). Mach-O prefixes every C name with '_'."""
    out = subprocess.run(["nm", "-P", str(obj)], capture_output=True, text=True, check=True).stdout
    prefixed = sys.platform == "darwin"
    defined, undefined = {}, set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 2:
            continue
        name, kind = parts[0], parts[1]
        if prefixed and name.startswith("_"):
            name = name[1:]
        # MinGW (Windows): .refptr.* are linker-made pointers to extern data, and main calls __main.
        if name.startswith(".refptr.") or name == "__main":
            continue
        if kind == "U":
            undefined.add(name)
        elif kind in "TBDCRGS":  # local (lower-case) symbols are static: not this check's business
            defined[name] = kind != "T"
    if sys.platform == "win32":
        # MinGW emits a read-only pointer for each imported datum. The U symbol
        # is the dependency to check. Its main() also calls the GCC runtime.
        for name in undefined:
            defined.pop(".refptr." + name, None)
        if "main" in defined:
            undefined.discard("__main")
    return defined, undefined


def compile_cartridge(work):
    """The real SDCC objects, cartridge branches and inline ASM included: {unit: (defined, undefined)}."""
    zcc, z80nm = shutil.which("zcc"), shutil.which("z88dk-z80nm")
    if not zcc or not z80nm:
        raise SystemExit("zcc and z88dk-z80nm are required for --cartridge")
    sdk, config = ROOT / "build/sdk", ROOT / "build/config"
    if not (sdk / "spxn.h").is_file():
        raise SystemExit("build/sdk and build/config are missing: run tools/build.py first")
    out = work / "z80"
    out.mkdir()

    def one(unit):
        obj = out / (unit + ".o")
        command = [zcc, "+zx", "-compiler=sdcc", "-clib=sdcc_iy", "-SO3", "--opt-code-size",
                   "-I" + str(SRC), "-I" + str(sdk), "-I" + str(config), "-DSPXINFO_STRING_ONLY",
                   "-DSPXN_OMIT_STATUS", "-DSPXN_OMIT_ACCEPT", "-c", str(SRC / unit), "-o", str(obj)]
        result = subprocess.run(command, cwd=out, capture_output=True, text=True)
        if result.returncode or not obj.is_file():
            raise SystemExit(f"cartridge compile of {unit} failed:\n{result.stdout}{result.stderr}")
        return unit, z80nm_symbols(subprocess.run([z80nm, "-a", str(obj)], capture_output=True,
                                                    text=True, check=True).stdout)

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
        return dict(pool.map(one, sorted(MODULES)))


def z80nm_symbols(listing):
    """z80asm object: ({name: is_data}, {undefined}), C names without SDCC's '_' prefix."""
    defined, undefined = {}, set()
    for name, section in re.findall(r'^\s+G [A=] \$[0-9A-F]+: (\w+) \(section "?([^)"]*)"?\)',
                                    listing, re.MULTILINE):
        defined[c_name(name)] = section.startswith(("bss", "data", "rodata"))
    for name in re.findall(r"^\s+U\s+(\w+)$", listing, re.MULTILINE):
        undefined.add(c_name(name))
    return defined, undefined


def c_name(symbol):
    return symbol[1:] if symbol.startswith("_") else symbol


# SDCC's runtime helpers and z88dk's register-convention libc entry points.
Z80_RUNTIME = re.compile(r"^(_+sdcc\w*|l_\w+|asm_\w+)$")


def z80_libc(name):
    return re.sub(r"_(callee|fastcall)$", "", name) in LIBC


def check_symbols(decls, objects, cartridge=False):
    errors = []
    owners = {}
    where = " (cartridge)" if cartridge else ""
    for unit, (defined, undefined) in objects.items():
        for name, is_data in defined.items():
            port = any(unit == owner and name == target for _, _, owner, target in DATA_PORTS.values())
            if is_data and not (unit == "ui.c" and name in ASM_DATA) and not port:
                errors.append(f"{unit}{where} defines global data {name}; make it static")
            if not is_data:
                owners.setdefault(name, []).append(unit)
        allowed = {name for name, places in decls.items()
                   if any(h in visible_headers(unit) for h, _, _ in places)}
        if unit in SDK_USERS:
            allowed |= {n for n in undefined if n.startswith("spx")}
        if unit == "memory.c":
            allowed |= MEMORY_ASM
        if unit == "sound.c":
            allowed |= SOUND_ASM
        for name in sorted(undefined - allowed - LIBC):
            if cartridge and (Z80_RUNTIME.match(name) or z80_libc(name)):
                continue
            errors.append(f"{unit}{where} uses {name}, not declared by a header it may include")
    for name, units in owners.items():
        if len(units) > 1:
            errors.append(f"{name} is defined by {units}{where}")
    return errors


def check_renderer():
    renderer = (SRC / "ui_render.asm").read_text(encoding="utf-8")
    externs = set()
    for line in re.findall(r"^\s*EXTERN\s+(.+)$", renderer, re.MULTILINE | re.IGNORECASE):
        externs.update(sym.strip() for sym in line.split(",") if sym.strip())
    unexpected = externs - RENDERER_EXTERNS
    return [f"ui_render.asm EXTERN outside allowlist: {sorted(unexpected)}"] if unexpected else []


def check_paging():
    """Only Memoria selects a page, reserves one or reaches its copy routine."""
    errors = []
    for path in sorted([*SRC.glob("*.c"), *SRC.glob("*.h"), *SRC.glob("*.asm")]):
        if path.name in MEMORY_UNITS:
            continue
        text = path.read_text(encoding="utf-8")
        if path.suffix != ".asm":
            text = strip_comments(text)
        else:
            text = re.sub(r";[^\n]*", "", text)
        for match in PAGING.finditer(text):
            errors.append(f"{path.name} pages ({match.group(0)}): only Memoria may")
    return errors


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


def check_overlays(objects):
    """Overlays run in one shared RAM slot and may never call each other."""
    errors = []
    defined_by = {
        name: unit
        for unit in OVERLAY_UNITS
        if unit in objects
        for name, is_data in objects[unit][0].items()
        if not is_data
    }
    for unit in sorted(OVERLAY_UNITS):
        if unit not in objects:
            continue
        for name in sorted(objects[unit][1]):
            owner = defined_by.get(name)
            if owner and owner != unit:
                errors.append(f"{unit} calls {owner}'s {name}; overlays may not nest")
    return errors


def check_layers(require_sdk=False, cartridge=False):
    """cartridge=True also compiles every unit with SDCC: the cartridge-only branches
    (#ifndef OUIJA_HOST) and ui.c's inline ASM are invisible to the host pass."""
    decls = header_declarations()
    with tempfile.TemporaryDirectory(prefix="ouija-layers-") as tmp:
        work = Path(tmp)
        objects, skipped = compile_units(require_sdk, work)
        errors = (check_includes() + check_headers(decls) + check_symbols(decls, objects)
                  + check_overlays(objects) + check_renderer() + check_resident_ports(decls) + check_paging())
        if cartridge:
            cart_objects = compile_cartridge(work)
            errors += check_symbols(decls, cart_objects, cartridge=True) + check_overlays(cart_objects)
    if errors:
        raise AssertionError("layer isolation broken:\n  " + "\n  ".join(errors))
    note = f" (symbols not checked for {', '.join(skipped)}: run tools/build.py)" if skipped else ""
    scope = "host and cartridge objects" if cartridge else "host objects"
    print(f"PASS: include allowlists, header ownership, linked symbols ({scope}), ASM EXTERN, resident_ports ABI "
          f"and paging confined to Memoria{note}")


if __name__ == "__main__":
    check_layers(require_sdk="--require-sdk" in sys.argv, cartridge="--cartridge" in sys.argv)
