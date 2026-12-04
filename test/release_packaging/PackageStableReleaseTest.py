"""Release scope must not leak a firmware image for another model."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[2] / "scripts/package_stable_release.py"
VERSION = "2.3.5"
MARKER = b"CrossPoint version: " + VERSION.encode() + b"\0"


class PackageStableReleaseTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.build = self.root / "build"
        self.dist = self.root / "dist"
        self.firmware("x4c_release", MARKER + b"classic application")

    def firmware(self, environment, data):
        directory = self.build / environment
        directory.mkdir(parents=True, exist_ok=True)
        (directory / "firmware.bin").write_bytes(data)

    def run_package(self, scope="1"):
        return subprocess.run([sys.executable, str(SCRIPT)], capture_output=True, text=True, env={
            **os.environ, "CROSSPOINT_RELEASE_VERSION": VERSION,
            "CROSSPOINT_RELEASE_CLASSIC_ONLY": scope, "PLATFORMIO_BUILD_DIR": str(self.build),
            "CROSSPOINT_DIST_DIR": str(self.dist), "GITHUB_SHA": "a" * 40,
        })

    def test_classic_scope_uses_only_classic_images_and_complete_hashes(self):
        result = self.run_package()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual({path.name for path in self.dist.iterdir()}, {
            "firmware-x4-classic.bin", "firmware-x4c.bin", "firmware-manifest.json", "SHA256SUMS",
        })
        manifest = json.loads((self.dist / "firmware-manifest.json").read_text())
        self.assertEqual(manifest["version"], VERSION)
        self.assertEqual(manifest["source_commit"], "a" * 40)
        self.assertEqual(manifest["file"], "firmware-x4-classic.bin")
        self.assertEqual(manifest["devices"], ["X4 Classic"])
        for application in manifest["applications"]:
            data = (self.dist / application["file"]).read_bytes()
            self.assertEqual(application["devices"], ["X4 Classic"])
            self.assertFalse(application["hardware_tested"])
            self.assertEqual(application["bytes"], len(data))
            self.assertEqual(application["sha256"], hashlib.sha256(data).hexdigest())
        hashed = set()
        for line in (self.dist / "SHA256SUMS").read_text().splitlines():
            digest, name = line.split("  ")
            self.assertEqual(digest, hashlib.sha256((self.dist / name).read_bytes()).hexdigest())
            hashed.add(name)
        self.assertEqual(hashed, {"firmware-x4-classic.bin", "firmware-x4c.bin", "firmware-manifest.json"})

    def test_missing_classic_binary_cannot_package_a_release(self):
        (self.build / "x4c_release/firmware.bin").unlink()
        self.assertNotEqual(self.run_package().returncode, 0)

    def test_wrong_version_and_diagnostic_firmware_are_rejected(self):
        for data in (b"CrossPoint version: 2.3.4\0", MARKER + b"/paperio-x4-display.log"):
            self.firmware("x4c_release", data)
            self.assertNotEqual(self.run_package().returncode, 0)

    def test_classic_partition_limit_is_enforced(self):
        self.firmware("x4c_release", MARKER + bytes(0x7E0000))
        result = self.run_package()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("exceeds", result.stderr)

    def test_stale_generic_assets_are_not_silently_published_or_deleted(self):
        self.dist.mkdir()
        (self.dist / "firmware.bin").write_bytes(b"old generic application")
        result = self.run_package()
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual((self.dist / "firmware.bin").read_bytes(), b"old generic application")

    def test_unknown_scope_cannot_fall_back_to_all_devices(self):
        self.assertNotEqual(self.run_package("true").returncode, 0)

    def test_all_devices_mode_remains_available(self):
        self.firmware("gh_release", MARKER + b"universal")
        self.firmware("x3_release", MARKER + b"x3")
        self.firmware("x4_release", MARKER + b"x4")
        for name in ("bootloader.bin", "partitions.bin", "firmware.elf", "firmware.map"):
            (self.build / "gh_release" / name).write_bytes(name.encode())
        result = self.run_package("0")
        self.assertEqual(result.returncode, 0, result.stderr)
        manifest = json.loads((self.dist / "firmware-manifest.json").read_text())
        self.assertEqual(len(manifest["applications"]), 5)
        self.assertEqual(manifest["file"], "firmware.bin")
        self.assertTrue((self.dist / f"firmware-Paperio-Reader-{VERSION}.bin").is_file())
        self.assertTrue((self.dist / "firmware-x3.bin").is_file())
        self.assertTrue((self.dist / "firmware-x4.bin").is_file())


if __name__ == "__main__":
    unittest.main()
