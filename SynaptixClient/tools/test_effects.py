import io
import struct
import unittest

from rf_asset_pipeline import effects as fx


class EffectsTests(unittest.TestCase):
    def test_rpk_negative_size_and_bad_child(self):
        def pack(child):
            return (struct.pack("<IIIIii", 0x3F800000, 2, 0, child, -1, 0)
                    + struct.pack("<52siHHI", b".\\", 0, 2, 1, 1)
                    + struct.pack("<52siHHI", b"x.spt", -123, 5, 0, 0)
                    + b"end")
        entry, = fx._members(io.BytesIO(pack(1)))
        self.assertEqual((entry["offset"], entry["size"], entry["path"]), (152, 3, "x.spt"))
        for child in (0, 2):
            with self.assertRaises(ValueError):
                list(fx._members(io.BytesIO(pack(child))))

    def test_eff_variable_stride_and_separate_namespaces(self):
        a = bytearray(172)
        struct.pack_into("<HB", a, 0, 172, 2)
        struct.pack_into("<fffI", a, 84, 1, 2, 3, 136)
        struct.pack_into("<I", a, 144, 77)
        a[152:155] = b"P01"
        b = bytearray(176)
        struct.pack_into("<H", b, 0, 176)
        struct.pack_into("<I", b, 172, 42)
        x, y = fx._eff(io.BytesIO(a + b))
        self.assertEqual(x["object"], "P01")
        self.assertEqual([(s["table"], s["index"]) for s in x["slots"]],
                         [("particle", 136), ("entity", 77)])
        self.assertNotIn("u32_172", x)
        self.assertEqual((y["offset"], y["u32_172"]), (172, 42))
        for malformed in (a[:-1], a + b"\0", b"\0\0", b"\xff\xff"):
            with self.assertRaises(ValueError):
                list(fx._eff(io.BytesIO(malformed)))

    def test_profile_not_ordinal(self):
        result = fx._profile(b"[PARTICLE_INFO]\r\nMAXPARTICLE=1\r\n[PARTICLE1]\r\n"
                             b"INDEX = 3071 ; note\r\nPARTICLE=.\\Chef\\x.spt\r\n", "Particle")
        row, = result["rows"]
        self.assertEqual((row["section"], row["index"], row["absaxis"]), (1, 3071, 1))
        self.assertTrue(row["in_range"])

    def test_registry_hex_duplicates_and_skips(self):
        result = fx._registry(b"[MagcicSptList]\r\n;8 x.spt\r\n0X2 \\\\Skill\\a.SPT ;a\r\n"
                              b"3\r\n2 \\\\Skill\\b.spt\r\n0XF08030E00 c.spt", True)
        self.assertEqual(result["rows"][0]["key"], "effect/skill/a.spt")
        self.assertEqual(result["rows"][1]["prior_line"], 3)
        self.assertEqual([r["line"] for r in result["rejected"]], [4, 6])
        with self.assertRaises(ValueError):
            fx._registry(b"[MagicSptList]\n2 b.spt", True)

    def test_scripts_preserve_order_and_split_path(self):
        row = fx._script(b"[MagicTrack]\ntime 0\nentity_id 10\ntime 0\nmagic_light\n"
                         b"entity_id 11\nend\nentity_id 12")
        self.assertEqual([r["entity_id"] for r in row["refs"]], [10, 11])
        self.assertEqual([i[1] for i in row["directives"]].count("time"), 2)
        row = fx._script(b"[Particle]\r\nentity_file \r\n.\\Effect\\A.R3E\r\nend\r\n")
        self.assertEqual(row["refs"][0]["key"], "effect/a.r3e")

    def test_chef_tables(self):
        item, = fx._table(b"A10300 41 0 0 0 0 0", "ItemEffectList.txt")
        self.assertEqual(item["item"], 0xA10300)
        self.assertEqual(item["patterns"][0], 41)
        recall, = fx._table(b"0 5 .\\Chef\\a.eff", "recall.ini")
        self.assertEqual((recall["index"], recall["level"]), (0, 5))
        rows = fx._table(b"1 0 0 0 0 0 0 0 0 0\n" * 2100, "PatternList.txt")
        self.assertTrue(rows[2098]["in_range"])
        self.assertFalse(rows[2099]["in_range"])


if __name__ == "__main__":
    unittest.main()
