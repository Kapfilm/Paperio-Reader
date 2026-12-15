#!/usr/bin/env python3
"""Validate the external, presentation-only Zork II reference layout."""
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ReferenceMapTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.layout = json.loads((ROOT / 'game-store/locales/zork2-ru/map-layout.json').read_text())
        cls.rows = cls.layout['rooms']
        cls.by_name = {r['symbol']: r for r in cls.rows}

    def test_all_packaged_rooms_are_present_once(self):
        package = json.loads((ROOT / 'game-store/apps/zork2-ru/data.json').read_text())
        self.assertEqual({r['id'] for r in self.rows}, {p[0] for p in package['atlas']['places']})
        self.assertEqual(len(self.rows), 86)
        self.assertEqual(len(self.by_name), len(self.rows))
        self.assertEqual(len({r['id'] for r in self.rows}), len(self.rows))
        self.assertEqual(len({(r['x'], r['y']) for r in self.rows}), len(self.rows))
        self.assertEqual(self.layout['story'], {'release': 63, 'serial': '860811', 'checksum': 17554})

    def test_carousel_neighbours_keep_reference_bearings(self):
        center = self.by_name['CAROUSEL-ROOM']
        self.assertEqual(center['id'], 144)
        for name, dx, dy in [('MARBLE-HALL', 0, -1), ('STREAM-PATH', 1, -1),
                             ('TOPIARY-ROOM', 1, 0), ('RIDDLE-ROOM', 1, 1),
                             ('MENHIR-ROOM', 0, 1), ('COBWEBBY-CORRIDOR', -1, 1),
                             ('ROOM-8', -1, 0), ('COOL-ROOM', -1, -1)]:
            row = self.by_name[name]
            sign = lambda v: (v > 0) - (v < 0)
            self.assertEqual((sign(row['x'] - center['x']), sign(row['y'] - center['y'])), (dx, dy))

    def test_room_cards_have_a_full_stride_of_space(self):
        # The renderer projects two logical units to one card plus its gutter.
        for i, first in enumerate(self.rows):
            for second in self.rows[i + 1:]:
                distance = max(abs(first['x'] - second['x']), abs(first['y'] - second['y']))
                self.assertGreaterEqual(distance, 2, (first['symbol'], second['symbol']))

    def test_shapes_and_separate_maze_rooms(self):
        for symbol in ('CAROUSEL-ROOM', 'MAGNET-ROOM', 'WELL-BOTTOM', 'WELL-TOP', 'GAZEBO-ROOM'):
            self.assertEqual(self.by_name[symbol]['shape'], 'round')
        for i in range(1, 10):
            self.assertEqual(self.by_name[f'DIAMOND-{i}']['shape'], 'angled')
        for row in self.rows:
            self.assertIn(row['shape'], ('rectangle', 'round', 'angled'))
            self.assertLessEqual(abs(row['x']), 32)
            self.assertLessEqual(abs(row['y']), 32)

    def test_lava_landmarks_follow_reference(self):
        lava, view, ice = (self.by_name[k] for k in ('LAVA-TUBE', 'VOLCANO-VIEW', 'GLACIER-ROOM'))
        self.assertEqual(lava['id'], 184)
        self.assertEqual(view['id'], 117)
        self.assertEqual(ice['id'], 161)
        self.assertLess(view['x'], lava['x'])
        self.assertEqual(view['y'], lava['y'])
        self.assertLess(lava['y'], ice['y'])


if __name__ == '__main__':
    unittest.main()
