"""Open FuseX with real public MATCH and three UDP peers; local STUN fixture."""
import json
import os
import socket
from pathlib import Path
import subprocess
import sys

from build import ROOT, sha256


def main():
    build = ROOT / "build"
    report = json.loads((build / "build.json").read_text())
    if not report.get("lab_fixture"):
        raise SystemExit("Build with tools/build.py --lab first")
    for name, digest in report["source_sha256"].items():
        if sha256(ROOT / name) != digest:
            raise SystemExit(f"Rebuild first: {name} changed")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.bind(("127.0.0.1", report["stun_port"]))
        except OSError:
            raise SystemExit("Local STUN fixture port already in use; close the previous lab first")
    sys.path.insert(0, str(ROOT.parent / "SpectraNext/tools"))
    import dev
    candidates = [root / "build/fusex/1.10.0-fusex-0.8/fuse.exe" for root in
                  (ROOT, ROOT.parent / "NetChessZX")]
    candidates.append(ROOT.parent / "SpectraNext/tools/fusex/1.10.0-fusex-0.8/fuse.exe")
    installed = next((path for path in candidates if path.is_file()), None)
    if installed is None:
        raise SystemExit("FuseX 0.8 required: install with NetChessZX/tools/fusex_ctl.py install")
    binary = dev.require_fusex(str(installed))
    profile = dev.prepare_fusex_profile(binary, build / "fusex-profile-0.8", build / "OuijaZX.tap")
    processes = {}
    try:
        for name, arguments in (
            ("stun", [sys.executable, str(ROOT.parent / "NetChessZX/tools/match_stun.py"), "127.0.0.1", str(report["stun_port"])]),
            ("peers", [sys.executable, "tools/match_peers.py", "--service", report["service"], "--stun-port", str(report["stun_port"]),
                       "--initiate", "1111111111111111"]),
        ):
            with (build / f"{name}.log").open("w") as log:
                processes[name] = subprocess.Popen(arguments, cwd=ROOT, stdout=log,
                    stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
        environment = os.environ.copy()
        environment["USERPROFILE"] = str(profile)
        environment["SPX_MATCH_DEVICE"] = "1111111111111111"
        with (build / "fusex.log").open("w") as log:
            processes["fusex"] = subprocess.Popen([str(binary), "--machine", "48", "--speed", "100",
                "--spectranet"],
                cwd=ROOT, env=environment, stdout=log, stderr=subprocess.STDOUT)
    except Exception:
        for process in processes.values():
            process.terminate()
        raise
    session = {name: process.pid for name, process in processes.items()}
    (build / "lab-session.json").write_text(json.dumps(session, indent=2) + "\n")
    print("FuseX + public MATCH API + three UDP peers; local STUN fixture:", session)


if __name__ == "__main__":
    main()
