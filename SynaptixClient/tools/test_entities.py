"""Focused placement, archive, manifest and animated GLB checks (no engine)."""
import json
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import convert_rf_assets as c
from rf_asset_pipeline.gltf_writer import unpack_glb

MAP = c.DEFAULT_CLIENT_ROOT / "Map"


class EntityTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="entities_")
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)

    def test_contract_neutralc_72(self):
        witness = bytes.fromhex("07009a99193f00505145cd0c9e4300a0b5c50000204166669b42b20bdbff81e76b11030381eb")
        if MAP.exists():
            data = (MAP / "neutralC/NeutralC.ebp").read_bytes()
            self.assertEqual(data[605136:605174], witness)
        _, scale, x, y, z, rx, ry, *_ = struct.unpack("<Hf3f2f6h", witness)
        p, (a, b), s = c.rf_ebp_placement_to_godot_trs((x, y, z), rx, ry, scale)
        # Coordinate contract lines 109-111: local (10,20,30) RF units.
        u, v, w = s, 2*s, -3*s
        v, w = v*math.cos(a)-w*math.sin(a), v*math.sin(a)+w*math.cos(a)
        u, w = u*math.cos(b)+w*math.sin(b), -u*math.sin(b)+w*math.cos(b)
        for base, offset, target in zip(p, (u,v,w), (336.96338, 32.47920, 581.36421)):
            self.assertAlmostEqual(base+offset, target, places=4)
        with self.assertRaises(ValueError):
            c.rf_ebp_placement_to_godot_trs((math.nan, 0, 0), rx, ry, scale)

    def test_all_references_and_orphans(self):
        loose = self.tmp / "Map/Entity/Zone"
        loose.mkdir(parents=True)
        (loose / "Rain.SPT").write_bytes(b"num 3")
        entries = [(1, b"\\zone\\rain.spt"), (0, b"missing.r3e"), (1, b"unused.spt"), (1, b"absent.spt")]
        defs = b"".join(struct.pack("<BB62sffHHff", t, 205, name, 10, 20, 0, 1, 0, 0)
                        for t, name in entries)
        rows = b"".join(struct.pack("<Hf3f2f6h", i, 1, 10, 20, 30, 0, 90, *range(6))
                        for i in (0, 1, 0, 7, 3))
        hdr = bytearray(388)
        struct.pack_into("<I", hdr, 0, 20)
        struct.pack_into("<II", hdr, 36, 388, len(defs))
        struct.pack_into("<II", hdr, 220, 388+len(defs), len(rows))
        ebp = self.tmp / "demo.ebp"
        ebp.write_bytes(hdr + defs + rows)
        c._export_map_ebp_entities(self.tmp, self.tmp, "demo", ebp)
        manifest = json.loads((self.tmp / "demo_entities.json").read_text())
        refs = manifest["references"]
        self.assertEqual([r["status"] for r in refs],
                         ["particle_reference", "missing", "unplaced", "missing", "orphan"])
        self.assertEqual(refs[0]["exists_byte"], 205)
        self.assertEqual(refs[0]["source"]["storage"], "loose")
        self.assertEqual(refs[0]["placement_indices"], [0, 2])
        self.assertEqual(refs[0]["instances"][0], [1, 2, -3, 0, -math.pi/2, 1])
        # A basename containing "rain" is not a stock emitter binding.
        self.assertEqual(manifest["rain_emitter_count"], 0)
        self.assertEqual(manifest["rain_profiles"], [])
        self.assertEqual(manifest["skipped_particle_placements"], 3)
        self.assertEqual(manifest["missing_placements"], 2)
        self.assertEqual(sorted(i for r in refs for i in r["placement_indices"]), list(range(5)))

    def test_refuse_truncated_or_cross_section_r3e(self):
        data = bytearray(88 + 38 + 88)
        struct.pack_into("<I", data, 0, 113)
        struct.pack_into("<II", data, 8, 88, 38)
        struct.pack_into("<II", data, 72, 126, 88)
        self.assertEqual(len(c.parse_r3e(data).objects), 1)
        struct.pack_into("<i", data, 126 + 8, 1)
        with self.assertRaisesRegex(ValueError, "track exceeds"):
            c.parse_r3e(data)
        struct.pack_into("<II", data, 72, 124, 88)
        with self.assertRaisesRegex(ValueError, "invalid range"):
            c.parse_r3e(data)

    def test_rpk_spans_and_cycles(self):
        archive = self.tmp / "tiny.rpk"
        data = bytearray(struct.pack("<fI2I2i", 1.0, 2, 1, 0, -1, 0))
        data += struct.pack("<58xHI", 1, 0)
        data += struct.pack("<52si8x", b"t.spt", -1) + b"end"
        archive.write_bytes(data)
        index = c.RpkArchiveIndex(c.RpkArchiveIndex.index_single_rpk(archive))
        self.assertEqual(index.read("t.spt"), b"end")
        archive.write_bytes(data[:-1])
        with self.assertRaisesRegex(ValueError, "truncated member"):
            index.read("t.spt")
        for offset, value in [(8, 0), (8, 2), (84, 2), (140, 1)]:
            damaged = data.copy()
            struct.pack_into("<I", damaged, offset, value)
            archive.write_bytes(damaged)
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                c.RpkArchiveIndex.index_single_rpk(archive)

    def export(self, key):
        pack = c._get_cached_rpk_index(MAP / "Entity")
        raw = pack.read(key)
        self.assertEqual(struct.unpack_from("<I", raw)[0], 113)
        out = self.tmp / "model.glb"
        c.export_r3e_to_glb(c.parse_r3e(raw), out)
        doc, buf = unpack_glb(out.read_bytes())
        def values(index, fmt):
            acc = doc["accessors"][index]
            view = doc["bufferViews"][acc["bufferView"]]
            start = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
            return list(struct.iter_unpack(fmt, buf[start:start+struct.calcsize(fmt)*acc["count"]]))
        return doc, values

    @unittest.skipUnless(MAP.exists(), "stock map assets needed")
    def test_bird_bat_and_butterfly(self):
        for zone, name, frames, count in (("e_neutrala", "b_bird", 1000, 201),
                                         ("e_cauldron01", "bat", 200, 41), ("e_neutralb", "nabi01", 160, 33)):
            doc, values = self.export(f"{zone}/{name}/{name}.r3e")
            root = doc["nodes"][doc["scenes"][0]["nodes"][0]]
            self.assertAlmostEqual(root["rotation"][0], -math.sqrt(.5))
            anim = doc["animations"][0]
            self.assertEqual(anim["name"], "DefaultLoop")
            for channel in anim["channels"]:
                sampler = anim["samplers"][channel["sampler"]]
                times = values(sampler["input"], "<f")
                self.assertEqual(len(times), count)
                self.assertAlmostEqual(times[-1][0], frames/30, places=5)
                self.assertTrue(all(a < b for a,b in zip(times, times[1:])))
                if channel["target"]["path"] == "rotation":
                    qs = values(sampler["output"], "<4f")
                    self.assertTrue(all(abs(math.hypot(*q)-1) < 1e-5 for q in qs))
                    self.assertTrue(all(sum(x*y for x,y in zip(a,b)) >= -1e-6 for a,b in zip(qs, qs[1:])))
                elif channel["target"]["node"] == 0:
                    spans = [max(col)-min(col) for col in zip(*values(sampler["output"], "<3f"))]
                    self.assertGreater(min(spans[:2]), spans[2])

    @unittest.skipUnless(MAP.exists(), "stock map assets needed")
    def test_mixed_static_y_up_and_cycle_duration(self):
        doc, values = self.export("e_field/ma_flag_04/ma_flag_04.r3e")
        roots = [doc["nodes"][i] for i in doc["scenes"][0]["nodes"]]
        pole = next(n for n in roots if n["name"] == "R3EStaticRoot")
        self.assertNotIn("rotation", pole)
        verts = [p for prim in doc["meshes"][pole["mesh"]]["primitives"]
                 for p in values(prim["attributes"]["POSITION"], "<3f")]
        self.assertAlmostEqual(max(v[1] for v in verts), 3.41, places=1)
        doc, values = self.export("e_gr/acc-gr-entity03/acc-gr-entity03.r3e")
        s = doc["animations"][0]["samplers"][0]
        self.assertAlmostEqual(values(s["input"], "<f")[-1][0], 243/30, places=5)
        keys = values(s["output"], "<3f")
        self.assertEqual(keys[-1], keys[-2])


if __name__ == "__main__":
    unittest.main()
