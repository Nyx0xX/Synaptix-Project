"""Focused byte witnesses for the two Mountain_Beast rain profiles; no engine."""
import json
import math
import struct
import tempfile
import unittest
from collections import Counter
from pathlib import Path
from unittest.mock import patch

from convert_rf_assets import DEFAULT_CLIENT_ROOT as CLIENT
from rf_asset_pipeline import rain
from rf_asset_pipeline.binary_readers import EbpEntityDef, EbpEntityPlacement, EbpFile, parse_ebp


DROP = Path(__file__).resolve().parents[1]
PACK = CLIENT / "Map/Entity/MapEntity52.rpk"
MAP = CLIENT / "Map/Mountain_Beast/Mountain_Beast.ebp"


class RainTests(unittest.TestCase):
    def test_no_pack_io_for_unrelated_or_unplaced(self):
        defs = [EbpEntityDef(i, particle, name, 400, 5000, 0, 0, (0, 0))
                for i, (particle, name) in enumerate([
                    (True, "other/t_rain02.spt"), (False, "m_tree/spt/t_rain01.spt"),
                    (True, "m_tree/spt/t_rain02.spt")])]
        rows = [EbpEntityPlacement(i, 1, (0, 0, 0), 0, 0) for i in (0, 1)]
        with patch.object(rain, "_sources", side_effect=AssertionError("unnecessary pack scan")):
            result = rain.export_rain(CLIENT, DROP, "unused", EbpFile(20, [], [], rows, defs))
        self.assertEqual(result, dict(rain_emitter_count=0, rain_particle_count=0, rain_profiles=[]))

    @unittest.skipUnless(PACK.exists(), "stock MapEntity52 unavailable")
    def test_disabled_tokens_and_mutated_ranges(self):
        with PACK.open("rb") as stream:
            stream.seek(6643)
            data = stream.read(752)
        self.assertIn(b"pos box rand( -10,10) 0 rand( -1,1)", data)
        self.assertEqual(rain._profile(data.replace(b"-10,10", b"-20,20"))["box_half_xz_m"], [2, .1])
        for before, after in ((b"-start_power", b"start_power"), (b"-y_billboard", b"y_billboard"),
                              (b"num\t3", b"num\t121"), (b"alpha_type 3", b"alpha_type 1"),
                              (b"-10,10", b"-10,11"), (b"end", b"")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                rain._profile(data.replace(before, after))

    @unittest.skipUnless(MAP.exists() and PACK.exists(), "stock Mountain_Beast unavailable")
    def test_stock_placement_join_and_texture(self):
        from PIL import Image

        raw = MAP.read_bytes()
        # Hard offsets from the original directory and 38-byte placement records,
        # independently of the parsed EbpFile consumed by export_rain.
        self.assertEqual(raw[169612:169616], b"\x01\xcd\\m")
        rows = list(struct.iter_unpack("<Hf3f2f6h", raw[299164:299164 + 4591*38]))
        self.assertEqual(rows[0][0:3], (0, 1, 8687))
        self.assertEqual(rows[0][4], -2057)
        counts = Counter(row[0] for row in rows if row[0] < 2)
        self.assertEqual(counts, {0: 182, 1: 488})
        cells = Counter((r[0], math.floor(r[2]*.1/256), math.floor(-r[4]*.1/256))
                        for r in rows if r[0] < 2)
        self.assertEqual(len(cells), 39)
        with tempfile.TemporaryDirectory() as tmp:
            result = rain.export_rain(CLIENT, Path(tmp), MAP.stem, parse_ebp(raw))
            result = json.loads(json.dumps(result, allow_nan=False))
            self.assertEqual((result["rain_emitter_count"], result["rain_particle_count"]), (670, 23304))
            self.assertEqual(len(result["rain_profiles"]), 2)
            for profile in result["rain_profiles"]:
                i = profile["entity_id"]
                self.assertEqual(profile["placements"], counts[i])
                self.assertEqual(profile["source_key"], f"m_tree/spt/t_rain0{2-i}.spt")
                self.assertEqual(profile["entity_file"], "m_tree/t_rain02/t_rain02.r3e")
                self.assertEqual(profile["num"], [120, 3][i])
                self.assertEqual(profile["box_half_xz_m"], [[15, 15], [1, .1]][i])
                self.assertEqual(profile["live_time"] / profile["time_speed"], [3.75, 2.5][i])
                self.assertEqual(profile["gravity_y_m"], -.1)
                self.assertEqual(profile["create_time_epsilon"], .5)
                self.assertEqual(profile["fade_m"], [40, 500])
                self.assertEqual(profile["alpha_type"], 3)
                self.assertEqual(list(zip(*profile["time_alpha_scale"])), [
                    (0, 1, 2, 3, 10), (0, 30, 40, 80, 60),
                    [(.1, .2, .3, .2, .3), (.1, .1, .2, .1, .2)][i]])
            sprite = result["rain_sprite"]
            self.assertEqual(sprite["texture_source"], r".\m_tree\t_rain02\rain02.dds")
            self.assertEqual(sprite["tex_id"], 1)
            self.assertAlmostEqual(sprite["size_m"][0], 3.9519294, places=6)
            self.assertAlmostEqual(sprite["size_m"][1], 3.8607477, places=6)
            self.assertEqual(len(list(Path(tmp).rglob("*.png"))), 1)
            with Image.open(Path(tmp) / sprite["texture_rel"]) as image:
                self.assertEqual(image.size, (256, 256))
                self.assertEqual(image.getextrema(), ((0, 222), (0, 235), (0, 255), (255, 255)))
                # Compare every top-level BC2 endpoint pixel against the pack's
                # raw 565 words; no DDS reader or exporter involved in expected RGB.
                checked = 0
                with PACK.open("rb") as stream:
                    stream.seek(2775183 + 140 + 128)
                    for block in range(4096):
                        alpha, c0, c1, bits = struct.unpack("<QHHI", stream.read(16))
                        self.assertEqual(alpha, 2**64-1)
                        for pixel in range(16):
                            selector = (bits >> (pixel*2)) & 3
                            if selector >= 2:
                                continue
                            c = (c0, c1)[selector]
                            r, g, b = c >> 11, (c >> 5) & 63, c & 31
                            xy = (block % 64 * 4 + pixel % 4, block // 64 * 4 + pixel // 4)
                            self.assertEqual(image.getpixel(xy), (r*8+r//4, g*4+g//16, b*8+b//4, 255))
                            checked += 1
                self.assertGreater(checked, 0)
                print(f"BC2 endpoint pixels checked: {checked}; PNG bytes: {(Path(tmp) / sprite['texture_rel']).stat().st_size}")

    @unittest.skipUnless(MAP.exists() and PACK.exists(), "stock Mountain_Beast unavailable")
    def test_no_generated_sprite_on_missing_source_or_over_budget(self):
        ebp = parse_ebp(MAP.read_bytes())
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaisesRegex(ValueError, "missing MapEntity rain member"):
                rain.export_rain(Path(tmp), Path(tmp), MAP.stem, ebp)
            ebp.entity_placements.append(ebp.entity_placements[0])
            with self.assertRaisesRegex(ValueError, "particle budget"):
                rain.export_rain(CLIENT, Path(tmp), MAP.stem, ebp)
            self.assertFalse(list(Path(tmp).iterdir()))


if __name__ == "__main__":
    unittest.main()
