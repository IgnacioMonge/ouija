"""Boot the built client TAP in FuseX with the Z80 side of firmware 1.4, on a private Win32
desktop (never shown), through LOAD "" as on the cartridge, and capture what it shows.

usage: boot_client.py <tap> <out dir> [seconds after LOAD]"""
import ctypes, importlib.util, shutil, sys, threading, time
from ctypes import wintypes
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("probe", HERE / "fusex_probe.py")
probe = importlib.util.module_from_spec(spec); spec.loader.exec_module(probe)


def run(tape, out, wait):
    fuse = probe.install()
    flash = (probe.FIRMWARE / "z80/flash.bin").read_bytes()
    profile = HERE / "profile-client"
    shutil.rmtree(profile, ignore_errors=True)
    (profile / "xfs").mkdir(parents=True)
    (profile / "spectranet.rom").write_bytes(flash)
    pid, desk, stop = probe.launch(fuse, "48", profile, tape)
    try:
        ctypes.WinDLL("user32").SetThreadDesktop(wintypes.HANDLE(desk))
        sys.path.insert(0, str(probe.CTL))
        import fusex_ctl
        time.sleep(20)
        fusex_ctl.keys_windows(pid, ["E", "WAIT:4000"])       # leave the boot-time index for 48 BASIC
        fusex_ctl.shot_windows(pid, str(out / "client-basic.png"))
        fusex_ctl.keys_windows(pid, ["J", "CTRL+P", "CTRL+P", "ENTER"])
        for at in (wait, 15, 20):
            time.sleep(at)
            fusex_ctl.shot_windows(pid, str(out / f"client-{int(time.time()) % 100000}.png"))
    finally:
        stop()


if __name__ == "__main__":
    out = Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
    worker = threading.Thread(target=run, args=(Path(sys.argv[1]), out, float(sys.argv[3]) if len(sys.argv) > 3 else 25.0))
    worker.start(); worker.join()
