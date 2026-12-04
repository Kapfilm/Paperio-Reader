"""Release-119 document text must reach the translation publication gate."""
import importlib.util
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("extract_zork_strings", ROOT / "scripts/extract_zork_strings.py")
extractor = importlib.util.module_from_spec(spec)
spec.loader.exec_module(extractor)


class ZorkStringExtractionTest(unittest.TestCase):
    def test_formatted_source_heading_does_not_hide_guidebook(self):
        story = (ROOT / "game-store/packages/zork1.z3").read_bytes()
        source = json.loads((ROOT / "game-store/locales/zork1-ru/1dungeon.json").read_text())
        rows, _ = extractor.extract(story, source)
        guide = next(row for row in rows if row["address"] == 71364)
        self.assertTrue(guide["en"].startswith('"\tFlood Control Dam #3\n\nFCD#3 was constructed'))
        self.assertIn("one million dead trees", guide["en"])
        self.assertTrue(guide["en"].endswith("on your right that...."))

    def test_zscii_tab_is_preserved_instead_of_rejecting_document(self):
        story = (ROOT / "game-store/packages/zork1.z3").read_bytes()
        self.assertTrue(extractor.Decoder(story).text(71364).startswith('"\tFlood Control'))

    def test_both_tab_documents_are_required_and_translated(self):
        directory = ROOT / "game-store/locales/zork1-ru"
        locale = json.loads((directory / "locale.json").read_text())
        strings = {row["address"]: row["en"] for row in json.loads((directory / "strings.json").read_text())}
        for address, text in ((71364, "Противопаводковая плотина №3"), (78762, "Универсальная липкая масса")):
            self.assertIn(address, locale["required_addresses"])
            self.assertIn("\t", strings[address])
            self.assertIn(text, locale["strings"][str(address)])
        self.assertEqual(locale["commands"]["matchbook"], "Спичечный коробок")


if __name__ == "__main__":
    unittest.main()
