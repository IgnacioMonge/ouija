"""Compile the production P2P application model against its network stub."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
build = ROOT / "build/host"
build.mkdir(parents=True, exist_ok=True)
compiler = shutil.which("gcc")
if not compiler:
    raise SystemExit("gcc is required for the host client check")
subprocess.run([compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-DOUIJA_HOST", "-DSPXN_HOST",
                "-Isrc", "-Ibuild/sdk", "src/app.c", "tests/test_client.c",
                "-o", str(build / "test_client.exe")], cwd=ROOT, check=True)
subprocess.run([str(build / "test_client.exe")], cwd=ROOT, check=True)
