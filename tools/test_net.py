"""Compile the production MATCH/UDP transport against a scripted SDK boundary."""
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
build = ROOT / "build/host"
build.mkdir(parents=True, exist_ok=True)
compiler = shutil.which("gcc")
if not compiler:
    raise SystemExit("gcc is required for the host network check")
flags = [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-DOUIJA_HOST", "-DSPXN_HOST",
         "-Isrc", "-Ibuild/sdk"]
config = (ROOT / "build/config/client_config.h").read_text(encoding="ascii")
for lab in (0, 1):
    for custom_name in ("", "Ignacio"):
        tag = f"{lab}_{custom_name or 'default'}"
        fixture = build / f"net-config-{tag}"
        fixture.mkdir(exist_ok=True)
        text = re.sub(r"(?m)^#define OUIJA_LAB .*", f"#define OUIJA_LAB {lab}", config)
        text = re.sub(r'(?m)^#define OUIJA_NAME .*', f'#define OUIJA_NAME "{custom_name}"', text)
        (fixture / "client_config.h").write_text(text, encoding="ascii")
        exe = build / f"test_net_{tag}.exe"
        subprocess.run([*flags, "-I" + str(fixture), "tests/test_net.c", "src/codec.c", "-o", str(exe)], cwd=ROOT, check=True)
        subprocess.run([str(exe)], cwd=ROOT, check=True)
for name in ("match_api", "history"):
    exe = build / f"test_{name}.exe"
    extra = ["src/codec.c"] if name == "match_api" else []
    subprocess.run([*flags, f"src/{name}.c", f"tests/test_{name}.c", *extra, "-o", str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], cwd=ROOT, check=True)
