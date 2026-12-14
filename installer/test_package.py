"""Regression tests for the offline firmware packager (no hardware required)."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
import zipfile
from unittest.mock import patch

from package import FILES, package


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.build = Path(self.tmp.name) / "build"
        self.build.mkdir()
        self.output = self.build.parent / "firmware.zip"
        self.flash = {
            "flash_settings": {"flash_size": "32MB", "flash_mode": "dio", "flash_freq": "80m"},
            "flash_files": {hex(offset): source for offset, (source, _) in FILES.items()},
            "extra_esptool_args": {"chip": "esp32p4"},
        }
        for source, dest in FILES.values():
            path = self.build / source
            path.parent.mkdir(parents=True, exist_ok=True)
            if dest == "partition-table.bin":
                entries = b"".join(struct.pack("<HBBII16sI", 0x50aa, *row, 0) for row in (
                    (1, 2, 36864, 24576, b"nvs"), (1, 1, 61440, 4096, b"phy_init"),
                    (0, 0, 65536, 8388608, b"factory"),
                    (1, 0x81, 0x810000, 16 * 1024**2, b"mapcache")))
                digest = hashlib.md5(entries, usedforsecurity=False).digest()
                path.write_bytes((entries + b"\xeb\xeb" + b"\xff"*14 + digest).ljust(3072, b"\xff"))
            else:
                header = bytearray(24)
                header[0], header[1], header[2], header[3], header[12], header[23] = 233, 1, 2, 95, 18, 1
                struct.pack_into("<HH", header, 15, 1, 199)
                if dest == "bootloader.bin":
                    segment = b"P".ljust(80, b"\0")
                else:
                    segment = struct.pack("<I44x32s176x", 0xabcd5432, b"airspace_personal")
                path.write_bytes(self.image(header, segment))
        (self.build / "config").mkdir()
        (self.build / "config/sdkconfig.json").write_text(json.dumps({
            "IDF_TARGET": "esp32p4", "ESP32P4_REV_MIN_FULL": 1, "ESP32P4_REV_MAX_FULL": 199,
            "BOOTLOADER_OFFSET_IN_FLASH": 8192, "PARTITION_TABLE_OFFSET": 32768,
            "ESPTOOLPY_FLASHMODE": "dio", "ESPTOOLPY_FLASHFREQ": "80m",
            "PARTITION_TABLE_FILENAME": "partitions.csv", "ESPTOOLPY_FLASHSIZE": "32MB"}))
        self.write_flash()

    @staticmethod
    def image(header, segment):
        checksum = 0xef
        for byte in segment:
            checksum ^= byte
        image = header + struct.pack("<II", 0x40000000, len(segment)) + segment
        image += bytes((15 - len(image)) % 16) + bytes([checksum])
        return image + hashlib.sha256(image).digest()

    def test_descriptor_identity_and_extent(self):
        self.output.write_bytes(b"previous")
        for offset, length, name in ((0x2000, 76, None), (0x10000, 252, None),
                                     (0x10000, 256, b"other_project"),
                                     (0x10000, 256, b"airspace_personal_test")):
            with self.subTest(offset=offset, length=length, name=name):
                path = self.build / FILES[offset][0]
                original = path.read_bytes()
                segment = bytearray(original[32:32 + length])
                if name:
                    struct.pack_into("32s", segment, 48, name)
                path.write_bytes(self.image(original[:24], segment))
                try:
                    with self.assertRaises(ValueError):
                        package(self.build, self.output)
                    self.assertEqual(self.output.read_bytes(), b"previous")
                finally:
                    path.write_bytes(original)

    def test_descriptor_must_belong_to_first_segment(self):
        self.output.write_bytes(b"previous")
        for offset in (0x2000, 0x10000):
            with self.subTest(offset=offset):
                path = self.build / FILES[offset][0]
                original = path.read_bytes()
                image = bytearray(original[:24])
                image[1] = 2
                # Empty first segment, then a load address matching the magic.
                image += struct.pack("<II", 0x40000000, 0)
                image += original[32:36] + struct.pack("<I", 4)
                image += bytes(4) + bytes(3) + bytes([0xef])
                path.write_bytes(image + hashlib.sha256(image).digest())
                try:
                    with self.assertRaises(ValueError):
                        package(self.build, self.output)
                    self.assertEqual(self.output.read_bytes(), b"previous")
                finally:
                    path.write_bytes(original)

    def test_spi_header_with_valid_digest(self):
        self.output.write_bytes(b"previous")
        for offset in (0x2000, 0x10000):
            path = self.build / FILES[offset][0]
            original = path.read_bytes()
            for index, value in ((2, 0), (3, 0x50)):
                with self.subTest(offset=offset, index=index):
                    image = bytearray(original[:-32])
                    image[index] = value
                    path.write_bytes(image + hashlib.sha256(image).digest())
                    with self.assertRaises(ValueError):
                        package(self.build, self.output)
                    self.assertEqual(self.output.read_bytes(), b"previous")
            path.write_bytes(original)

    def test_spi_configuration(self):
        config = self.build / "config/sdkconfig.json"
        for path, field, value in (
            (config, "ESPTOOLPY_FLASHMODE", "qio"),
            (config, "ESPTOOLPY_FLASHFREQ", "40m"),
            (self.build / "flasher_args.json", "flash_mode", "qio"),
            (self.build / "flasher_args.json", "flash_freq", "40m"),
        ):
            with self.subTest(field=field):
                original = path.read_text()
                data = json.loads(original)
                data.get("flash_settings", data)[field] = value
                path.write_text(json.dumps(data))
                with self.assertRaises(ValueError):
                    package(self.build, self.output)
                path.write_text(original)

    def set_profile(self, low, high):
        config = self.build / "config/sdkconfig.json"
        data = json.loads(config.read_text())
        data.update(ESP32P4_REV_MIN_FULL=low, ESP32P4_REV_MAX_FULL=high)
        config.write_text(json.dumps(data))
        for offset in (0x2000, 0x10000):
            path = self.build / FILES[offset][0]
            image = bytearray(path.read_bytes()[:-32])
            struct.pack_into("<HH", image, 15, low, high)
            path.write_bytes(image + hashlib.sha256(image).digest())

    def test_release_filename_matches_image_profile(self):
        for low, high, correct, wrong in ((1, 199, "early", "rev3"), (300, 399, "rev3", "early")):
            self.set_profile(low, high)
            valid = self.output.with_name(f"airspace-personal-7b-{correct}.zip")
            package(self.build, valid)
            self.assertTrue(zipfile.is_zipfile(valid))
            for name in (f"airspace-personal-7b-{wrong}.zip", f"AIRSPACE-PERSONAL-7B-{wrong}.ZIP"):
                with self.subTest(profile=correct, name=name):
                    output = self.output.with_name(name)
                    output.write_bytes(b"previous")
                    with self.assertRaisesRegex(ValueError, "filename"):
                        package(self.build, output)
                    self.assertEqual(output.read_bytes(), b"previous")

    def test_extracted_profile(self):
        for low, high, label in ((1, 199, "early"), (300, 399, "rev3")):
            self.set_profile(low, high)
            package(self.build, self.output)
            with zipfile.ZipFile(self.output) as archive:
                self.assertIn("Package profile **" + label + "**", archive.read("README.md").decode())

    def test_mixed_revision_with_valid_hash(self):
        for offset in (0x2000, 0x10000):
            with self.subTest(offset=offset):
                path = self.build / FILES[offset][0]
                good = path.read_bytes()
                image = bytearray(good[:-32])
                struct.pack_into("<HH", image, 15, 300, 399)
                path.write_bytes(image + hashlib.sha256(image).digest())
                with self.assertRaisesRegex(ValueError, "revision range"):
                    package(self.build, self.output)
                self.assertFalse(self.output.exists())
                path.write_bytes(good)

    def test_invalid_profile_preserves_archive(self):
        config = self.build / "config/sdkconfig.json"
        original = json.loads(config.read_text())
        self.output.write_bytes(b"previous")
        for key, value in (("IDF_TARGET", "esp32c6"), ("ESP32P4_REV_MIN_FULL", True),
                           ("ESP32P4_REV_MAX_FULL", 199.0), ("ESP32P4_REV_MAX_FULL", 399),
                           ("ESP32P4_REV_MIN_FULL", None)):
            with self.subTest(key=key, value=value):
                config.write_text(json.dumps({**original, key: value}))
                with self.assertRaisesRegex(ValueError, "revision profile"):
                    package(self.build, self.output)
                self.assertEqual(self.output.read_bytes(), b"previous")

    def test_corrupt_payloads(self):
        for source, dest in FILES.values():
            path = self.build / source
            good = path.read_bytes()
            for index in (12, 28, 32, 47, -1):
                with self.subTest(dest=dest, index=index):
                    bad = bytearray(good)
                    bad[index] ^= 1
                    path.write_bytes(bad)
                    with self.assertRaises(ValueError):
                        package(self.build, self.output)
                    path.write_bytes(good)

    def test_valid_digest_wrong_layout(self):
        path = self.build / FILES[0x8000][0]
        data = bytearray(path.read_bytes())
        data[73] ^= 1
        data[144:160] = hashlib.md5(data[:128], usedforsecurity=False).digest()
        path.write_bytes(data)
        with self.assertRaises(ValueError):
            package(self.build, self.output)

    def test_flash_size_and_config(self):
        self.flash["flash_settings"]["flash_size"] = "4MB"
        self.write_flash()
        with self.assertRaises(ValueError):
            package(self.build, self.output)
        self.flash["flash_settings"]["flash_size"] = "32MB"
        self.write_flash()
        (self.build / "config/sdkconfig.json").write_text("{}")
        with self.assertRaises(ValueError):
            package(self.build, self.output)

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

    def test_repeatable_bytes(self):
        package(self.build, self.output)
        first = self.output.read_bytes()
        with patch("zipfile.time.localtime", return_value=(2030, 1, 2, 3, 4, 6, 0, 0, 0)):
            package(self.build, self.output)
        self.assertEqual(hashlib.sha256(first).digest(),
                         hashlib.sha256(self.output.read_bytes()).digest())

    def test_duplicate_offsets(self):
        manifest = self.build / "flasher_args.json"
        original = manifest.read_text()
        for key in ("0x2000", "0x02000"):
            with self.subTest(key=key):
                manifest.write_text(original.replace('"0x2000":',
                    f'"{key}": "other.bin", "0x2000":'))
                with self.assertRaises(ValueError):
                    package(self.build, self.output)
                self.assertFalse(self.output.exists())

    def test_oversized_segments(self):
        for offset, limit in [(0x2000, 0x6000), (0x8000, 0x1000), (0x10000, 8 * 1024**2)]:
            with self.subTest(offset=offset):
                path = self.build / FILES[offset][0]
                original = path.read_bytes()
                with path.open("ab") as stream:
                    stream.truncate(limit + 1)
                with self.assertRaises(ValueError):
                    package(self.build, self.output)
                self.assertFalse(self.output.exists())
                path.write_bytes(original)

    def test_failed_verification_preserves_last_archive(self):
        self.output.write_bytes(b"previous")
        with patch.object(zipfile.ZipFile, "testzip", return_value="bad.bin"):
            with self.assertRaises(ValueError):
                package(self.build, self.output)
        self.assertEqual(self.output.read_bytes(), b"previous")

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
