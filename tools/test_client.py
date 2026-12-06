"""Compile the production P2P application model against its network stub."""

from pathlib import Path
import shutil
import subprocess

from test_layers import check_layers

check_layers()
ROOT = Path(__file__).resolve().parents[1]
build = ROOT / "build/host"
build.mkdir(parents=True, exist_ok=True)
compiler = shutil.which("gcc")
if not compiler:
    raise SystemExit("gcc is required for the host client check")
flags = [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-DOUIJA_HOST", "-Isrc"]
for name, sources in (
    ("client", ["src/app.c", "src/app_ports.c", "src/contacts.c", "src/conversation.c", "src/codec.c", "src/memory.c", "src/sound.c"]),
    ("contacts", ["src/contacts.c", "src/codec.c", "src/memory.c"]),
    ("conversation", ["src/conversation.c", "src/memory.c"]),
    ("communication", ["src/communication.c"]),
):
    exe = build / f"test_{name}.exe"
    subprocess.run([*flags, *sources, f"tests/test_{name}.c", "-o", str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], cwd=ROOT, check=True)
