"""Stack depth of the firmware's paging calls, in hidden FuseX with the 1.4 ROM (48K).
The BASIC loader prints the result bytes; the capture is decoded against the 48K ROM font."""
import ctypes
import hashlib
import json
import shutil
import sys
import threading
import time
from ctypes import wintypes

import fusex_probe as fp


def run():
    fuse = fp.install()
    flash = (fp.FIRMWARE / "z80/flash.bin").read_bytes()
    profile = fp.HERE / "profile-stack"
    shutil.rmtree(profile, ignore_errors=True)
    (profile / "xfs").mkdir(parents=True)
    (profile / "spectranet.rom").write_bytes(flash)
    tape = fp.HERE / "stack.tap"
    tape.write_bytes(fp.tap((fp.HERE / "fusex-stack.bin").read_bytes()))
    pid, desk, stop = fp.launch(fuse, "48", profile, tape)
    try:
        ctypes.WinDLL("user32").SetThreadDesktop(wintypes.HANDLE(desk))
        sys.path.insert(0, str(fp.CTL))
        import fusex_ctl

        time.sleep(20)
        fusex_ctl.keys_windows(pid, ["E", "WAIT:4000", "J", "CTRL+P", "CTRL+P", "ENTER"])
        time.sleep(8)
        shot = fp.HERE / "stack-result.png"
        fusex_ctl.shot_windows(pid, str(shot))
        _, text = fp.decode(shot)
        echo = next((i for i, line in enumerate(text) if line.startswith("Bytes:")), -1)
        values = "".join(text[echo + 1:]).split()
        report = {"firmware_flash_sha256": hashlib.sha256(flash).hexdigest(),
                  "screen": [line.rstrip() for line in text if line.strip()]}
        if len(values) >= 5 and all(v.isdigit() for v in values[:5]):
            r = [int(v) for v in values[:5]]
            report.update(ran=r[0] == 0xAA, page=f"${r[1]:02X}",
                          reserve_window_stack_bytes=r[2] + 1, copy_window_stack_bytes=r[3] + 1,
                          free_window_stack_bytes=r[4] + 1)
        print(json.dumps(report, indent=1))
    finally:
        stop()


if __name__ == "__main__":
    worker = threading.Thread(target=run)
    worker.start()
    worker.join()
