"""Every player body must come out of the normal preset conversion with a `Death` clip."""

from __future__ import annotations

import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import convert_rf_assets as cra

PLAYER_DATA = cra.DEFAULT_CLIENT_ROOT / "Character" / "Player"


def clip_names(glb: Path) -> list[str]:
    data = glb.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    return [clip["name"] for clip in json.loads(data[20:20 + length]).get("animations", [])]


@unittest.skipUnless(PLAYER_DATA.is_dir(), "original player data not present")
class DeathClipTests(unittest.TestCase):
    def convert(self, code: str, folder: str) -> list[str]:
        record = cra.convert_player_preset(cra.DEFAULT_CLIENT_ROOT, Path(folder), code)
        return clip_names(Path(folder) / record["glb_file"])

    def test_every_body_has_a_death_clip(self):
        with tempfile.TemporaryDirectory() as folder:
            for code in cra.PLAYER_PRESETS:
                with self.subTest(body=code):
                    self.assertEqual(self.convert(code, folder)[-1], "Death")

    def test_a_missing_death_animation_stops_the_conversion(self):
        real = cra.RfsDirectoryResolver.resolve_bytes

        def without_death(resolver, name, *args, **kwargs):
            return None if "_DEAD1_" in name else real(resolver, name, *args, **kwargs)

        with tempfile.TemporaryDirectory() as folder:
            with mock.patch.object(cra.RfsDirectoryResolver, "resolve_bytes", without_death):
                with self.assertRaises(FileNotFoundError):
                    self.convert("BM", folder)
            self.assertEqual(list(Path(folder).rglob("*.glb")), [])


if __name__ == "__main__":
    unittest.main()
