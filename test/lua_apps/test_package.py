#!/usr/bin/env python3
"""Package format/metadata checks, independent of firmware/network access."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("lua_packager", ROOT / "scripts/build_lua_game_package.py")
packager = importlib.util.module_from_spec(spec)
spec.loader.exec_module(packager)


class PackageTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.app = Path(self.temp.name)
        self.manifest = json.loads((ROOT / "game-store/apps/yoga/manifest.json").read_text())
        (self.app / "main.lua").write_text("function init() end\n", encoding="utf-8")
        self.write_manifest()

    def write_manifest(self):
        (self.app / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")

    def test_actual_package_contains_entire_external_program(self):
        for game_id, title in (("yoga", "Йога"), ("fifteen", "Пятнашки"), ("kakuro", "Какуро"), ("sudoku", "Судоку"), ("sokoban", "Сокобан"), ("hangman", "Виселица"), ("delve", "Delve: Подземелье")):
            app = ROOT / "game-store/apps" / game_id
            a, catalog = packager.build_package(app)
            b, second = packager.build_package(app)
            self.assertEqual(a, b)
            self.assertEqual(catalog, second)
            magic, api, source_bytes, manifest_bytes = struct.unpack_from("<4sIII", a)
            self.assertEqual((magic, api), (b"PGA1", 1))
            self.assertEqual(len(a), 16 + source_bytes + manifest_bytes)
            self.assertEqual(a[16:16 + source_bytes], (app / "main.lua").read_bytes())
            manifest = json.loads(a[16 + source_bytes:].decode("utf-8"))
            self.assertEqual(manifest["id"], game_id)
            self.assertEqual(manifest["title"], title)
            self.assertEqual(catalog["sha256"], hashlib.sha256(a).hexdigest())
            self.assertEqual(catalog["bytes"], len(a))
            self.assertTrue(catalog["url"].endswith("/" + game_id + "-" + catalog["version"] + ".pga"))

    def test_rejects_bad_identifiers_and_entry_traversal(self):
        for field, value in (("id", "../yoga"), ("id", "bad/id"), ("entry", "../main.lua"), ("runtime", "native"), ("api", 2), ("api", True)):
            previous = self.manifest[field]
            self.manifest[field] = value
            self.write_manifest()
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                packager.build_package(self.app)
            self.manifest[field] = previous

    def test_rejects_bytecode_invalid_encoding_and_oversized_source(self):
        for source in (b"\x1bLua\0binary", b"\xff", b"", b"a" * (128 * 1024 + 1)):
            (self.app / "main.lua").write_bytes(source)
            with self.subTest(size=len(source)), self.assertRaises((ValueError, UnicodeDecodeError)):
                packager.build_package(self.app)

    def test_manifest_limits_are_utf8_bytes(self):
        self.manifest["title"] = "я" * 81
        self.write_manifest()
        with self.assertRaises(ValueError):
            packager.build_package(self.app)


if __name__ == "__main__":
    unittest.main()
