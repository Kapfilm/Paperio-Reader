import hashlib
import json
import struct
import unittest

from build_game_store_package import build


class GamePackageTest(unittest.TestCase):
    def setUp(self):
        self.story = bytearray(128)
        self.story[0] = 3
        for offset, value in ((4, 80), (6, 82), (14, 64), (26, 64)):
            self.story[offset:offset + 2] = value.to_bytes(2, "big")
        self.story = bytes(self.story)
        self.locale = dict(schema=1, language="ru", story_sha256=hashlib.sha256(self.story).hexdigest(),
                           strings={"84": "Вы стоите у белого дома."}, required_addresses=[84], reviewed=True)

    def test_bundle_roundtrip_and_utf8(self):
        data = build(self.story, self.locale)
        n, size = struct.unpack("<II", data[4:12])
        self.assertEqual(data[:4], b"PGT1")
        self.assertEqual(data[12:12+n], self.story)
        self.assertEqual(len(data), 12+n+size)
        self.assertEqual(json.loads(data[12+n:])["strings"], self.locale["strings"])

    def test_cannot_publish_wrong_story_translation(self):
        self.locale["story_sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "another story"):
            build(self.story, self.locale)

    def test_incomplete_translation_rejected(self):
        self.locale["required_addresses"].append(86)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            build(self.story, self.locale)

    def test_unreviewed_translation_rejected(self):
        self.locale["reviewed"] = False
        with self.assertRaisesRegex(ValueError, "not been reviewed"):
            build(self.story, self.locale)

    def test_draft_must_still_be_valid(self):
        self.locale["strings"] = {"99999": "Текст"}
        with self.assertRaisesRegex(ValueError, "address"):
            build(self.story, self.locale, require_complete=False)


if __name__ == "__main__":
    unittest.main()
