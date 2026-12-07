"""Compile the production MATCH/UDP transport against a scripted SDK boundary."""
from pathlib import Path
import re
import shutil
import subprocess

from test_layers import check_layers

# This suite already needs the SDK and config, so every unit is checked; with z88dk on PATH
# (as after tools/build.py) the SDCC objects too, cartridge-only branches and inline ASM included.
check_layers(require_sdk=True, cartridge=shutil.which("zcc") is not None)
ROOT = Path(__file__).resolve().parents[1]
build = ROOT / "build/host"
build.mkdir(parents=True, exist_ok=True)
compiler = shutil.which("gcc")
if not compiler:
    raise SystemExit("gcc is required for the host network check")
flags = [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-DOUIJA_HOST", "-DSPXN_HOST",
         "-Isrc", "-Ibuild/sdk"]
exe = build / "test_sdk_stream.exe"
subprocess.run([*flags, "-DSPXN_OMIT_STATUS", "-DSPXN_OMIT_ACCEPT",
                "build/sdk/spxn.c", "tests/test_sdk_stream.c", "-o", str(exe)], cwd=ROOT, check=True)
subprocess.run([str(exe)], cwd=ROOT, check=True)
config = (ROOT / "build/config/client_config.h").read_text(encoding="ascii")
for custom_name in ("", "Ignacio"):
    tag = custom_name or "default"
    fixture = build / f"net-config-{tag}"
    fixture.mkdir(exist_ok=True)
    flags_config = config.replace("#define OUIJA_FIXED_NAME 1\n", "")
    text = re.sub(r'(?m)^#define OUIJA_NAME .*', f'#define OUIJA_NAME "{custom_name}"', flags_config)
    if custom_name:
        text = '#define OUIJA_FIXED_NAME 1\n' + text
    (fixture / "client_config.h").write_text(text, encoding="ascii")
    exe = build / f"test_net_{tag}.exe"
    subprocess.run([*flags, "-I" + str(fixture), "tests/test_net.c", "src/communication.c", "src/saved.c", "src/saved_io.c", "src/codec.c", "src/link_notices.c", "src/memory.c", "-o", str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], cwd=ROOT, check=True)
    exe = build / f"test_connection_{tag}.exe"
    subprocess.run([*flags, "-I" + str(fixture), "src/net.c", "tests/test_connection.c", "src/codec.c", "-o", str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], cwd=ROOT, check=True)
for name in ("match_api", "history", "saved"):
    exe = build / f"test_{name}.exe"
    extra = {"match_api": ["src/codec.c"], "history": ["src/memory.c"],
             "saved": ["src/saved_io.c", "src/codec.c", "src/memory.c"]}.get(name, [])
    cfg_inc = ["-Ibuild/config"] if name == "saved" else []
    subprocess.run([*flags, *cfg_inc, f"src/{name}.c", f"tests/test_{name}.c", *extra, "-o", str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], cwd=ROOT, check=True)
