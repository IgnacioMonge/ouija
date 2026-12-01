"""Archive replacement failures must preserve the previous variant."""
import contextlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import archive


class ArchiveTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.build = self.root / "build"
        (self.build / "config").mkdir(parents=True)
        (self.build / "sdk").mkdir()
        (self.root / "src").mkdir()
        (self.root / "tools").mkdir()
        (self.root / "src/main.c").write_bytes(b"source")
        (self.root / "tools/test_ui.py").write_bytes(b"test script")
        (self.root / "tools/test_v40.py").write_bytes(b"v40 oracle")
        (self.root / "tools/test_resident_ops.py").write_bytes(b"cartridge regression cases")
        for name in archive.FILES[:4]:
            (self.build / name).write_bytes(name.encode())
        license_path = self.build / "sdk" / archive.SDK_LICENSE
        license_path.write_bytes(b"license")
        self.report = {
            "source_sha256": {"src/main.c": archive.sha256(self.root / "src/main.c")},
            "artifact_sha256": {name: archive.sha256(self.build / name) for name in archive.FILES[:3]},
            "config_sha256": archive.sha256(self.build / "config/client_config.h"),
            "sdk_sha256": {archive.SDK_LICENSE: archive.sha256(license_path)},
            "tap_bytes": 123,
            "resident_bytes": 100,
        }
        self.tests = {
            "result": "PASS",
            "v40_test_sha256": archive.sha256(self.root / "tools/test_v40.py"),
            "ops_test_sha256": archive.sha256(self.root / "tools/test_resident_ops.py"),
            "artifact_sha256": self.report["artifact_sha256"].copy(),
            "source_sha256": self.report["source_sha256"].copy(),
            "test_sha256": archive.sha256(self.root / "tools/test_ui.py"),
        }
        self.write_manifests()
        self.out = self.build / "native"
        self.out.mkdir()
        self.previous = {Path(name).name: b"previous:" + name.encode() for name in archive.FILES}
        for name, data in self.previous.items():
            (self.out / name).write_bytes(data)
        for name, value in (("ROOT", self.root), ("BUILD", self.build)):
            active = patch.object(archive, name, value)
            active.start()
            self.addCleanup(active.stop)
        quiet = contextlib.redirect_stdout(io.StringIO())
        quiet.__enter__()
        self.addCleanup(quiet.__exit__, None, None, None)

    def write_manifests(self):
        for name, value in (("build.json", self.report), ("ui-tests.json", self.tests)):
            (self.build / name).write_text(json.dumps(value), encoding="utf-8")

    def assert_previous(self, path=None):
        path = self.out if path is None else path
        self.assertEqual({p.name: p.read_bytes() for p in path.iterdir()}, self.previous)

    def test_rejects_variants(self):
        for variant in ("lab", "..", ".", "", "other", "native/..", "../native", str(self.root)):
            with self.subTest(variant=variant), self.assertRaises(SystemExit):
                archive.archive(variant)
            self.assert_previous()

    def test_rejects_resolved_escape(self):
        resolve = Path.resolve
        def escaped(path):
            return self.root / "outside/native" if path == self.out else resolve(path)
        with patch.object(Path, "resolve", escaped), self.assertRaises(SystemExit):
            archive.archive("native")
        self.assert_previous()

    def test_success(self):
        out = archive.archive("native")
        self.assertEqual(out, self.out)
        self.assertEqual({p.name: p.read_bytes() for p in out.iterdir()},
                         {Path(name).name: (self.build / name).read_bytes() for name in archive.FILES})
        self.assertFalse(list(self.build.glob(".*-*")))

    def test_cpu_manifest_must_certify_build(self):
        for field, value in (("result", "FAIL"), ("artifact_sha256", {}),
                             ("source_sha256", {}), ("test_sha256", "stale")):
            original = self.tests[field]
            with self.subTest(field=field):
                self.tests[field] = value
                self.write_manifests()
                with self.assertRaises(SystemExit):
                    archive.archive("native")
                self.assert_previous()
            self.tests[field] = original

    def test_v40_reference_requires_visual_certificate(self):
        path = self.root / "assets/ui-v40.screen"
        path.parent.mkdir()
        path.write_bytes(b"reference")
        for manifest in (self.report, self.tests):
            manifest["source_sha256"]["assets/ui-v40.screen"] = archive.sha256(path)
        for key in ("v40_test_sha256", "ops_test_sha256"):
            digest = self.tests.pop(key)
            self.write_manifests()
            with self.subTest(key=key), self.assertRaises(SystemExit):
                archive.archive("native")
            self.assert_previous()
            self.tests[key] = digest

    def test_older_manifest_without_script_hash(self):
        del self.tests["test_sha256"]
        self.write_manifests()
        archive.archive("native")

    def test_changed_source_config_artifact_or_script_preserves_previous(self):
        for name in ("src/main.c", "build/config/client_config.h", "build/OuijaZX.tap",
                     "tools/test_ui.py", "tools/test_v40.py", "tools/test_resident_ops.py", f"build/sdk/{archive.SDK_LICENSE}"):
            with self.subTest(name=name):
                path = self.root / name
                original = path.read_bytes()
                path.write_bytes(b"changed")
                with self.assertRaises(SystemExit):
                    archive.archive("native")
                self.assert_previous()
                path.write_bytes(original)

    def test_copy_failure_preserves_previous(self):
        copy = archive.shutil.copyfile
        def fail(source, target):
            if Path(source).name == "build.json":
                raise OSError("copy failed")
            return copy(source, target)
        with patch.object(archive.shutil, "copyfile", fail), self.assertRaises(OSError):
            archive.archive("native")
        self.assert_previous()
        self.assertFalse(list(self.build.glob(".native-*")))

    def test_corrupt_staged_copy_preserves_previous(self):
        copy = archive.shutil.copyfile
        def corrupt(source, target):
            copy(source, target)
            if Path(source).name == "build.json":
                Path(target).write_bytes(b"corrupt")
        with patch.object(archive.shutil, "copyfile", corrupt), self.assertRaises(SystemExit):
            archive.archive("native")
        self.assert_previous()

    def test_rename_failure_preserves_previous(self):
        rename = Path.rename
        for failed_name in ("native", "new"):
            def fail(path, target):
                if path.name == failed_name:
                    raise OSError("rename failed")
                return rename(path, target)
            with self.subTest(name=failed_name), patch.object(Path, "rename", fail), self.assertRaises(OSError):
                archive.archive("native")
            self.assert_previous()
            self.assertFalse(list(self.build.glob(".native-*")))

    def test_rollback_failure_keeps_recoverable_previous(self):
        rename = Path.rename
        def fail(path, target):
            if path.name in ("new", "old"):
                raise OSError("rename failed")
            return rename(path, target)
        with patch.object(Path, "rename", fail), self.assertRaisesRegex(OSError, "previous archive retained at"):
            archive.archive("native")
        backups = list(self.build.glob(".native-*/old"))
        self.assertEqual(len(backups), 1)
        self.assert_previous(backups[0])


if __name__ == "__main__":
    unittest.main()
