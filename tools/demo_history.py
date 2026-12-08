"""Frozen inputs for the historical offline UI studies; production uses tools/build.py."""
import importlib.util
import io
import subprocess
import tarfile

from build import ROOT, sha256

DEMO_REVISION = "b7a236db38e23bdb403f35c2607cb1d6d9aa51e9"


def stage(out, revision, paths):
    """Materialize immutable Git inputs beneath this demo's output directory."""
    revision = subprocess.check_output(
        ["git", "rev-parse", revision + "^{commit}"], cwd=ROOT, text=True).strip()
    archive = subprocess.check_output(["git", "archive", revision, *paths], cwd=ROOT)
    target = out / "historical"
    target.mkdir(parents=True, exist_ok=True)
    with tarfile.open(fileobj=io.BytesIO(archive)) as source:
        source.extractall(target, filter="data")
    return target, revision


def module(path):
    spec = importlib.util.spec_from_file_location("demo_" + path.stem, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def inputs(root):
    return {path.relative_to(ROOT).as_posix(): sha256(path)
            for path in sorted(root.rglob("*")) if path.is_file() and "__pycache__" not in path.parts}


def visual_helpers(out):
    return module(out / "historical/tools/test_v40.py")


def assets(out):
    frozen = module(out / "historical/tools/cold.py")
    return frozen.block(out)[len(frozen.catalog()[0]):]
