"""Ensure that the plugin uses the exact approved markup and design."""

import hashlib
from pathlib import Path
import unittest


class WebAssetTest(unittest.TestCase):
    def test_approved_artwork(self):
        asset = Path(__file__).resolve().parents[1] / 'ui' / 'shooter-kit.html'
        self.assertEqual(hashlib.sha256(asset.read_bytes()).hexdigest(),
                         'b198294982429c42fbea83fff670ca2727da60cedca4068ba179349ab60fa999')


if __name__ == '__main__':
    unittest.main()
