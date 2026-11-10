"""Firmware validation must finish before touching either platform's installed ROMs."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import build_fusex as build


class FirmwareTests(unittest.TestCase):
    def test_validated_images_and_corrupt_firmware(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            firmware = root / "firmware"
            (firmware / "z80").mkdir(parents=True)
            (firmware / "manifest.json").write_text(json.dumps({"romfs": []}))
            (firmware / "z80/flash.bin").write_bytes(b"flash")
            (firmware / "z80/controller_page48.bin").write_bytes(b"controller")
            images = {"spectranet.rom": b"flash", "spxcontroller.bin": b"controller",
                      "spxromfs.bin": build.romfs_image(firmware)}
            hashes = {name: hashlib.sha256(data).hexdigest() for name, data in images.items()}
            for platform, directory in (("darwin", "FuseX.app/Contents/Resources"), ("win32", "roms")):
                with self.subTest(platform=platform), patch.object(build.sys, "platform", platform), \
                        patch.object(build, "INSTALL", root / platform), \
                        patch.object(build, "FIRMWARE_SHA256", hashes):
                    destination = root / platform / directory
                    destination.mkdir(parents=True)
                    build.install_firmware(firmware)
                    for name, data in images.items():
                        self.assertEqual((destination / name).read_bytes(), data)
                    (firmware / "z80/controller_page48.bin").write_bytes(b"corrupt")
                    for name in images:
                        (destination / name).write_bytes(b"previous")
                    with self.assertRaises(SystemExit):
                        build.install_firmware(firmware)
                    for name in images:
                        self.assertEqual((destination / name).read_bytes(), b"previous")
                    (firmware / "z80/controller_page48.bin").write_bytes(b"controller")


if __name__ == "__main__":
    unittest.main()
