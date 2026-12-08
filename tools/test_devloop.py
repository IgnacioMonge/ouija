"""Loaders for tools/devloop.py: BASIC bytes, autostart and served paths."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

import devloop

SDK_TOOLS = Path(__file__).resolve().parents[2] / "SpectraNext" / "tools"


def blocks(image):
    out, offset = [], 0
    while offset < len(image):
        size = int.from_bytes(image[offset:offset + 2], "little")
        block = image[offset + 2:offset + 2 + size]
        checksum = 0
        for byte in block:
            checksum ^= byte
        assert checksum == 0, "bad TAP checksum"
        out.append(block[:-1])
        offset += 2 + size
    return out


class LoaderTests(unittest.TestCase):
    def test_dev_loader_autostarts_tapein(self):
        header, data = blocks(devloop.dev_loader("native/OuijaZX.tap"))
        self.assertEqual(header[1:12], b"\0DEV       ")
        self.assertEqual(int.from_bytes(header[14:16], "little"), 10)
        self.assertLess(data.index(devloop.BLACK_SCREEN), data.index(b'%tapein "native/OuijaZX.tap"'))
        self.assertIn(bytes((devloop.TOKEN_LOAD,)) + b' ""', data)

    def test_neon_loader_autostarts_before_tape_and_keeps_basic_reader(self):
        tap = devloop.BUILD / "OuijaZX.tap"
        if not tap.is_file():
            self.skipTest("build a current OuijaZX TAP")
        source = devloop._blocks(tap.read_bytes())
        if len(source) != 10 or source[1][1:3] != b"\0\1":
            self.skipTest("build the neon loader")
        name = "a" * 60 + ".tap"
        header, data = blocks(devloop.dev_loader(name, tap.read_bytes()))
        self.assertEqual(int.from_bytes(header[14:16], "little"), 20)
        rem_end = 5 + int.from_bytes(data[3:5], "little")
        self.assertEqual(data[1:rem_end], source[1][1:rem_end])
        self.assertIn(devloop.BLACK_SCREEN + b':%tapein "' + name.encode() + b'"', data)
        self.assertNotIn(bytes((devloop.TOKEN_LOAD,)) + b' ""', data[rem_end:])
        self.assertGreaterEqual(24575 - 23755 - len(data[1:]), 512)

    def test_boot_loader_has_no_autostart_and_mounts_slot3(self):
        header, data = blocks(devloop.boot_loader("192.168.1.20"))
        self.assertEqual(int.from_bytes(header[14:16], "little"), devloop.NO_AUTOSTART)
        self.assertIn(b'"tnfs://192.168.1.20/"', data)
        self.assertNotIn(b"%umount", data)  # fails at power-on: slot not mounted
        self.assertLess(data.index(b"%mount"), data.index(b"%fs"))
        self.assertLess(data.index(b"%fs"), data.index(b'%load "DEV.zx"'))
        self.assertIn(b'"tnfs://10.0.0.2:2000/"', devloop.boot_loader("10.0.0.2", 2000))

    @unittest.skipUnless((SDK_TOOLS / "build_installer.py").is_file(), "SpectraNext checkout")
    def test_encoding_matches_sdk(self):
        sys.path.insert(0, str(SDK_TOOLS))
        import build_installer as sdk
        statements = (b"%fs " + sdk._zx_integer(3), b'%tapein "A.tap"')
        program = b"".join(sdk._basic_line(10 * (i + 1), s) for i, s in enumerate(statements))
        self.assertEqual(devloop.basic_file("X", statements, autostart=True),
                         sdk._build_image(program, "X"))

    def test_rejects_quotes_and_taps_outside_build(self):
        with self.assertRaises(SystemExit):
            devloop.quoted('a"b')
        with tempfile.TemporaryDirectory() as temporary:
            build = Path(temporary) / "build"
            (build / "native").mkdir(parents=True)
            (build / "native/T.tap").write_bytes(b"x")
            outside = Path(temporary) / "T.tap"
            outside.write_bytes(b"x")
            with patch.object(devloop, "BUILD", build):
                self.assertEqual(devloop.served_name(build / "native/T.tap"), "native/T.tap")
                with self.assertRaises(SystemExit):
                    devloop.served_name(outside)
                with self.assertRaises(SystemExit):
                    devloop.served_name(build / "missing.tap")


if __name__ == "__main__":
    unittest.main()
