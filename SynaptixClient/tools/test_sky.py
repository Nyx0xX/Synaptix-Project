"""Focused sky contracts. Run with python -B tools/test_sky.py; no generated files."""
from collections import Counter
import math
from pathlib import Path
import struct
import unittest
from unittest.mock import patch

import convert_rf_assets as converter
from rf_asset_pipeline.binary_readers import RfBinaryFormatError, parse_r3x
from rf_asset_pipeline.gltf_writer import _sky_suffix_order, unpack_glb


DROP = Path(__file__).resolve().parents[1]
MAPS = next((p / "RFO_AoP_415/Client/Map" for p in DROP.parents
             if (p / "RFO_AoP_415/Client/Map").is_dir()), None)


class SkyContracts(unittest.TestCase):
    def test_r3x_bounds_and_flags(self):
        for size in (1028, 1036):
            data = bytearray(size)
            struct.pack_into("<fIffIffI", data, 0, 1.1, 0x28, 1, 2, 3, 4, 5, 6)
            struct.pack_into("<128sII128sII", data, 260, b"a.spt", 1, 999, b"b.spt", 2, 7)
            env = parse_r3x(bytes(data))
            self.assertFalse(env.fog1_enabled)
            self.assertTrue(env.fog2_enabled)
            self.assertEqual((env.env1_path, env.env1_id, env.env2_path, env.env2_id, env.ex_flags),
                             ("a.spt", 1, "b.spt", 2, 7))
            data[4] = 0
            env = parse_r3x(bytes(data))
            self.assertEqual((env.env1_path, env.env2_id, env.ex_flags), ("", 0, 7))
            for invalid in (data[:32], data[:-1], data + b"x", struct.pack("<f", math.nan) + data[4:]):
                with self.assertRaises(RfBinaryFormatError):
                    parse_r3x(bytes(invalid))
            struct.pack_into("<If", data, 4, 4, math.inf)
            with self.assertRaises(RfBinaryFormatError):
                parse_r3x(bytes(data))

    def test_suffix_and_reverse_z_contract(self):
        self.assertEqual(_sky_suffix_order("cloud_thing_00012", 1), 12)
        for invalid in ("cloud", "cloud_2a", "cloud_٢", "cloud_-3", "cloud_"):
            self.assertEqual(_sky_suffix_order(invalid, 42), 42)
        for name in ("rf_sky_dome", "rf_sky_dome_add"):
            shader = (DROP / "godot/shaders" / (name + ".gdshader")).read_text(encoding="utf8")
            self.assertIn("CLIP_SPACE_FAR * clip_pos.w", shader)
            self.assertIn("depth_draw_never", shader)
            self.assertNotIn("depth_test_disabled", shader)
            self.assertNotIn("TIME *", shader)

    @unittest.skipUnless(MAPS, "RF map corpus not installed")
    def test_r3x_corpus(self):
        counts = Counter()
        for path in MAPS.glob("*/*.r3x"):
            raw = path.read_bytes()
            env = parse_r3x(raw)
            counts[len(raw)] += 1
            counts["fog1"] += env.fog1_enabled
            counts["fog2"] += env.fog2_enabled
            counts["lens"] += env.lens_flare_enabled
            counts["weather"] += bool(env.env1_path)
            self.assertEqual(env.ex_flags, int.from_bytes(raw[528:532], "little"))
            if path.parent.name == "Mountain_Beast":
                self.assertEqual((env.flags, env.fog1_start, env.fog1_end, env.fog1_argb, env.env1_id),
                                 (6, 1000, 9000, 0xff59606a, 0))
        self.assertEqual(counts, {1036: 45, 1028: 7, "fog1": 43, "fog2": 4, "lens": 7, "weather": 11})

    @unittest.skipUnless(MAPS, "RF map corpus not installed")
    def test_sky_exports_against_raw_materials(self):
        # Exercise R3T reads and real GLB serialization. Skip image encoding and
        # capture one map at a time instead of creating an output directory.
        counts = Counter()
        captured = {}

        def capture(path, blob):
            captured[path.name] = unpack_glb(blob)[0]
            return len(blob)

        def skip_encoding(_dds, path):
            return path.with_suffix(".png"), False

        with patch.object(Path, "mkdir", lambda *a, **kw: None), patch.object(Path, "write_bytes", capture), \
                patch.object(converter, "transcode_dds_with_alpha_probe", skip_encoding):
            for bsp in MAPS.glob("*/*.bsp"):
                folder = bsp.parent
                captured.clear()
                records = converter._export_map_sky_domes(folder, DROP / "evidence", folder.name)
                counts["maps"] += 1
                if len(records) == 2:
                    self.assertEqual([r["kind"] for r in records], ["sky2", "sky"])
                for rec in records:
                    counts[rec["kind"]] += 1
                    counts["tracks"] += len(rec["uv_tracks"])
                    for e in rec.get("weather_emitters", []):
                        counts[e["status"]] += 1
                        if folder.name.startswith("Platform"):
                            self.assertTrue(e["night"])
                            self.assertEqual(e["amount"], [15, 500][e["slot"] - 1])
                        if folder.name == "resources":
                            self.assertEqual((e["id"], e["amount"]), (2, 800))
                    if folder.name == "Medicallab":
                        self.assertEqual(rec["quarantined_files"], [{"file": "Newcamp_Asky.r3t", "reason": "empty_r3t"}])
                    if folder.name == "Mountain_Beast":
                        self.assertEqual((rec["kind"], rec["stats"]["materials"]), ("sky", 18))
                        self.assertEqual(rec["uv_tracks"]["8_0"], {"frames": 16, "fps": 179 / 256})
                    glb = captured[Path(rec["glb_rel"]).name]
                    mesh = next(p for p in folder.glob("*/*.r3e") if p.stem == rec["name"])
                    self._check_layers(mesh, glb, counts)
        print("Sky corpus:", dict(counts))
        self.assertEqual((counts["maps"], counts["sky"], counts["sky2"]), (53, 45, 15))
        self.assertEqual((counts["ready"], counts["missing_spt"]), (12, 3))
        self.assertEqual((counts["passes"], counts["scroll"], counts["extra"], counts["night"]), (747, 235, 55, 84))

    def _check_layers(self, mesh, glb, counts):
        # Independent byte oracle for sub_8FDAC0: R3M suffix -> ALL matching
        # R3E groups (section 7). Do not call the pipeline's material readers.
        data = mesh.with_suffix(".r3m").read_bytes()
        r3e = mesh.read_bytes()
        start, size = struct.unpack_from("<II", r3e, 64)
        groups = [mid for faces, mid in struct.iter_unpack("<H4xh14x", r3e[start:start + size]) if faces]
        mats = []
        cursor = 8
        while cursor < len(data):
            length, flags = struct.unpack_from("<II", data, cursor)
            name = data[cursor + 16:cursor + 144].split(b"\0")[0]
            cursor += 144
            layers = [data[cursor + 46*i:cursor + 46*(i+1)] for i in range(length)]
            cursor += 46 * length
            mats.append((int(name.split(b"_")[-1]), flags, layers))
        ids = [g for target, _, _ in mats for g in groups if target == g]
        if mesh.stem.lower() == "mountain_beastsky":
            self.assertEqual(ids, [2, 13, 8, 5, 6, 7, 9, 10, 3, 4, 11, 12, 1, 14, 0])
        counts["old_order_mismatches"] += ids != sorted(groups, key=lambda i: mats[i][0])
        passes = [glb["materials"][pr["material"]] for pr in glb["meshes"][0]["primitives"]]
        rank = 0
        for mid in ids:
            for li, layer in enumerate(mats[mid][2]):
                material = passes[rank]
                label = material["name"]
                flags = struct.unpack_from("<I", layer, 14)[0]
                u, v, rot = struct.unpack_from("<hhh", layer, 22)
                if not flags & 48:
                    u = v = 0
                if not flags & 64:
                    rot = 0
                self.assertIn(f"__SU{u}__SV{v}__ROT{rot}__MID{mid}__L{li}", label)
                self.assertTrue(label.endswith(f"__ORD{rank:02d}"), (mesh.name, label, rank))
                texture = material["pbrMetallicRoughness"]["baseColorTexture"]["index"]
                image = glb["images"][glb["textures"][texture]["source"]]
                slot = struct.unpack_from("<i", layer, 2)[0]
                self.assertIn(f"_{slot:02d}_", image["uri"])
                self.assertEqual("__NIGHT" in label, bool(mats[mid][1] & 8))
                if u or v:
                    self.assertEqual(material["extras"]["uv_scroll"], [u / 1024, v / 1024])
                    counts["scroll"] += 1
                counts["rotation"] += bool(rot)
                counts["extra"] += li > 0
                counts["night"] += "__NIGHT" in label
                rank += 1
        self.assertEqual(len(passes), rank)
        counts["passes"] += rank


if __name__ == "__main__":
    unittest.main()
