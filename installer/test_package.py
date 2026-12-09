"""Regression tests for the offline firmware packager (no hardware required)."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

from package import FILES, package


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.build = Path(self.tmp.name) / "build"
        self.build.mkdir()
        self.output = self.build.parent / "firmware.zip"
        self.flash = {
            "flash_files": {hex(offset): source for offset, (source, _) in FILES.items()},
            "extra_esptool_args": {"chip": "esp32p4"},
        }
        for source, dest in FILES.values():
            path = self.build / source
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"\xaa\x50fixture" if dest == "partition-table.bin" else b"\xe9fixture")
        self.write_flash()

    def write_flash(self):
        (self.build / "flasher_args.json").write_text(json.dumps(self.flash))

    def test_archive_and_hashes(self):
        package(self.build, self.output)
        with zipfile.ZipFile(self.output) as archive:
            self.assertIsNone(archive.testzip())
            self.assertEqual(set(archive.namelist()),
                             {dest for _, dest in FILES.values()} | {"README.md", "SHA256SUMS"})
            hashes = dict(line.split()[::-1] for line in archive.read("SHA256SUMS").decode().splitlines())
            self.assertEqual(set(hashes), {dest for _, dest in FILES.values()})
            for source, dest in FILES.values():
                self.assertEqual(archive.read(dest), (self.build / source).read_bytes())
                self.assertEqual(hashes[dest], hashlib.sha256(archive.read(dest)).hexdigest())

    def test_wrong_chip(self):
        self.flash["extra_esptool_args"]["chip"] = "esp32c6"
        self.write_flash()
        with self.assertRaisesRegex(ValueError, "ESP32-P4"):
            package(self.build, self.output)
        self.assertFalse(self.output.exists())

    def test_wrong_offset(self):
        self.flash["flash_files"]["0x3000"] = self.flash["flash_files"].pop("0x2000")
        self.write_flash()
        with self.assertRaisesRegex(ValueError, "flash layout"):
            package(self.build, self.output)
        self.assertFalse(self.output.exists())

    def test_invalid_headers(self):
        for source, dest in FILES.values():
            with self.subTest(dest=dest):
                path = self.build / source
                original = path.read_bytes()
                path.write_bytes(b"bad")
                with self.assertRaises(ValueError):
                    package(self.build, self.output)
                self.assertFalse(self.output.exists())
                path.write_bytes(original)

    def test_missing_segment(self):
        (self.build / "airspace_personal.bin").unlink()
        with self.assertRaises(FileNotFoundError):
            package(self.build, self.output)
        self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
