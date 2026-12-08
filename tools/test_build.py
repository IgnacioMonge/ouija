"""Fast build guards: source changes across all stages and whole-hour UTC settings."""
import contextlib
from datetime import timedelta
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import build


class BuildGuards(unittest.TestCase):
    def test_sources_changed_during_build(self):
        for stage in ("assets", "overlay", "packing"):
            with self.subTest(stage=stage), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                for name in ("src/main.c", "assets/font64.bin", "assets/ui-v40.screen",
                             "tools/v40_assets.py", "tools/cold.py", "tools/sdk.patch"):
                    path = root / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(b"before")
                # main() also hashes its own module path relative to ROOT.
                fake_script = root / "tools/build.py"
                fake_script.write_bytes(b"build")

                def change(at):
                    if stage == at:
                        (root / "src/main.c").write_bytes(b"after")

                def overlay(*args):
                    change("overlay")
                    return root / "overlay.bin", {}

                def pack(*args):
                    change("packing")
                    return b"cold", b"assets"

                table = {"_overlay_slot": 0x9000, "_ovl_match_bss": 0xA000,
                         "_memory_stage": 0xB000, "__BSS_head": 0xC000,
                         "__BSS_END_tail": 0xC100}
                with contextlib.ExitStack() as stack:
                    for target, value in (("ROOT", root), ("__file__", str(fake_script)),
                                          ("SDK_XFS_PATCH", root / "tools/sdk.patch")):
                        stack.enter_context(patch.object(build, target, value))
                    stack.enter_context(patch("sys.argv", ["build.py", "--utc-offset", "60"]))
                    stack.enter_context(patch.object(build.subprocess, "check_output", return_value=build.SDK_REVISION))
                    stack.enter_context(patch.object(build.subprocess, "run", return_value=SimpleNamespace(
                        returncode=0, stdout="", stderr="")))
                    stack.enter_context(patch.object(build.shutil, "which", return_value="compiler"))
                    stack.enter_context(patch.object(build, "stage_sdk", return_value="archive"))
                    stack.enter_context(patch.object(build, "prepare_v40", side_effect=lambda *args: change("assets")))
                    stack.enter_context(patch.object(build, "symbols", return_value=table))
                    stack.enter_context(patch.object(build, "write_exports"))
                    stack.enter_context(patch.object(build, "build_overlay", side_effect=overlay))
                    stack.enter_context(patch.object(build.cold_page, "tap", side_effect=pack))
                    with self.assertRaisesRegex(SystemExit, "Sources changed during"):
                        build.main()

    def test_utc_offsets(self):
        class FractionalZone:
            @staticmethod
            def now():
                return SimpleNamespace(astimezone=lambda: SimpleNamespace(
                    utcoffset=lambda: timedelta(minutes=330)))

        for args in ([], ["--utc-offset", "330"], ["--utc-offset", "-750"], ["--utc-offset", "900"]):
            with self.subTest(args=args), patch.object(build, "datetime", FractionalZone), \
                    patch("sys.argv", ["build.py", *args]), contextlib.redirect_stderr(io.StringIO()) as stderr:
                with self.assertRaises(SystemExit) as result:
                    build.main()
                self.assertEqual(result.exception.code, 2)
                self.assertIn("multiples of 60", stderr.getvalue())
        for minutes in (-720, 0, 60, 840):
            with self.subTest(minutes=minutes), patch("sys.argv", ["build.py", "--utc-offset", str(minutes)]), \
                    patch.object(build.subprocess, "check_output", side_effect=RuntimeError("validated")):
                with self.assertRaisesRegex(RuntimeError, "validated"):
                    build.main()


if __name__ == "__main__":
    unittest.main()
