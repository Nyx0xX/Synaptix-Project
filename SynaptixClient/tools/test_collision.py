"""Focused offline collision metadata checks. Run with python -B tools/test_collision.py."""

import json
from pathlib import Path
import struct
import unittest
from dataclasses import replace

from convert_rf_assets import DEFAULT_CLIENT_ROOT
from rf_asset_pipeline.binary_readers import (
    BspFace, BspFile, BspMatGroup, EbpFile, EbpWallLine,
    R3Material, R3MaterialLayer, R3mFile, RfBinaryFormatError,
    parse_bsp, parse_ebp, parse_r3m,
)
from rf_asset_pipeline.collision import map_collision


MAPS = DEFAULT_CLIENT_ROOT / "Map"


def _fixture():
    group = BspMatGroup(0x2800, 1, 0, 0, -1, (0, 0, 0), (0, 0, 0), (0, 0, 0), 1, 0)
    bsp = BspFile(
        version=39, directory=[], offset_mismatch_count=0,
        f_vertices=[(0, 0, 0), (1, 2, 3)], vertex_colors=[], uvs=[], lgt_uvs=[],
        faces=[BspFace(3, 0), BspFace(3, 3)], face_ids=[1, 0], vertex_ids=[],
        mat_groups=[group, replace(group, face_start_id=1, mtl_id=-1)],
        root_node=struct.pack("<Ifhh6h", 1, 0, 2, 3, -50, -60, -70, 110, 120, 130),
        collision_membership=b"\x01\x00",
    )
    ebp = EbpFile(
        version=20,
        collision_vertices=[(-431602080.0,) * 3, (10, -20, 30), (20, 10, -70)],
        wall_lines=[EbpWallLine(0, 0, 0, 0, 0, 0), EbpWallLine(0x80000000, 1, 2, 90, 0, 0)],
        entity_defs=[], entity_placements=[],
    )
    return bsp, ebp


class CollisionMetadata(unittest.TestCase):
    def test_six_bounds_reflect_z_and_reverse_extrema(self):
        bsp, ebp = _fixture()
        result = map_collision(bsp, ebp)
        self.assertEqual(result["bounds_source"], "bsp_node_1")
        self.assertEqual(result["bounds_rf"], {
            "min_x": -50, "min_y": -60, "min_z": -70, "max_x": 110, "max_y": 120, "max_z": 130,
        })
        self.assertEqual(result["bounds_m"], {
            "min_x": -5, "min_y": -6, "min_z": -13, "max_x": 11, "max_y": 12, "max_z": 7,
        })
        self.assertEqual(json.loads(json.dumps(result, allow_nan=False)), result)

    def test_wall_is_relative_with_two_different_base_heights(self):
        bsp, ebp = _fixture()
        result = map_collision(bsp, ebp)
        wall, = result["wall_lines"]
        self.assertEqual(wall["id"], 1)
        self.assertEqual(wall["attr"], 0x80000000)
        self.assertEqual(wall["start_m"], [1, -2, -3])
        self.assertEqual(wall["end_m"], [2, 1, 7])
        self.assertEqual(wall["height_m"], 9)
        self.assertEqual(result["wall_height_mode"], "relative_to_each_endpoint_y")
        self.assertIsNone(wall["leaf_referenced"])
        self.assertEqual(result["wall_probe_y_offset_rf"], 16)

    def test_material_flags_are_not_bsp_group_flags_or_material_header_flags(self):
        bsp, _ = _fixture()
        for layers, expected in [
            ([], 0), ([0x8000], 0), ([0x40000], 32), ([0, 0x8000], 32),
            ([0x20000], 64), ([0x20090, 0x8090], 96), ([0, 0x20000, 0x8000], 0),
        ]:
            with self.subTest(layers=layers):
                mat = R3Material("unclassified", 0x20000, -1, 1.0,
                                 [R3MaterialLayer(1, 0, 0, bits) for bits in layers])
                groups = map_collision(bsp, None, R3mFile(1.1, [mat]))["groups"]
                self.assertEqual(groups[0]["material_face_flags"], expected)
                self.assertEqual(groups[0]["height_skip_by_material"], expected in (64, 96))
                self.assertEqual(groups[1]["material_face_flags"], 0)  # -1 never indexes last
                self.assertEqual([g["collision_face_count"] for g in groups], [0, 1])

    def test_missing_data_remains_distinguishable_from_zero(self):
        bsp, _ = _fixture()
        result = map_collision(replace(bsp, root_node=bytes(24), collision_membership=b""), None)
        self.assertEqual(result["bounds_source"], "bsp_float_vertices")
        self.assertIsNone(result["groups"][0]["height_skip_by_material"])
        self.assertIsNone(result["groups"][0]["collision_face_count"])
        self.assertEqual(result["wall_lines"], [])
        self.assertEqual(result["height_query"]["max_step_rf"], 25)
        self.assertEqual(result["height_query"]["min_half_window_rf"], 23)
        self.assertAlmostEqual(result["height_query"]["half_window_per_step_rf"], 1.73)

    def test_bad_wall_or_membership_is_not_silently_dropped(self):
        bsp, ebp = _fixture()
        for change in ({"start_v": 0}, {"end_v": 3}, {"front": 2}, {"height": float("nan")}):
            with self.subTest(change=change), self.assertRaises(RfBinaryFormatError):
                bad = replace(ebp.wall_lines[1], **change)
                map_collision(bsp, replace(ebp, wall_lines=[ebp.wall_lines[0], bad]))
        with self.assertRaises(RfBinaryFormatError):
            map_collision(replace(bsp, collision_membership=b"\x01"), ebp)
        with self.assertRaises(RfBinaryFormatError):
            map_collision(replace(bsp, root_node=b"\x01" * 23), ebp)

    @unittest.skipUnless((MAPS / "lobby/lobby.bsp").is_file(), "stock lobby assets not present")
    def test_stock_lobby_raw_offsets_and_leaf_filter(self):
        base = MAPS / "lobby/lobby"
        bp, ep = base.with_suffix(".bsp"), base.with_suffix(".ebp")
        raw, ext = bp.read_bytes(), ep.read_bytes()
        self.assertEqual(raw[113984:113996].hex(), "82fdc4fc76fd7f024d018302")
        self.assertEqual(ext[1448:1464].hex(), "00000000010002000000484302001600")
        bsp = parse_bsp(raw)
        data = map_collision(bsp, parse_ebp(ext), parse_r3m(base.with_suffix(".r3m").read_bytes()),
                             bsp_path=bp, ebp_path=ep)
        self.assertEqual(data["bounds_rf"]["min_y"], -828)
        self.assertEqual(data["bounds_rf"]["max_z"], 643)
        walls = data["wall_lines"]
        self.assertEqual((len(walls), sum(w["leaf_referenced"] for w in walls)), (86, 45))
        self.assertEqual(sum(g["collision_face_count"] for g in data["groups"]), 19585)
        self.assertAlmostEqual(walls[0]["start_m"][1] + walls[0]["height_m"], 7.3483734131)
        self.assertAlmostEqual(walls[0]["end_m"][1] + walls[0]["height_m"], 6.4713394165)
        self.assertEqual((walls[0]["front"], walls[0]["back"]), (2, 22))
        json.dumps(data, allow_nan=False)

    @unittest.skipUnless((MAPS / "bastiellar_lotronA/bastiellar_lotronA.r3m").is_file(),
                         "stock bastiellar_lotronA assets not present")
    def test_stock_high_attr_does_not_override_leaf_reference_or_material_flags(self):
        base = MAPS / "bastiellar_lotronA/bastiellar_lotronA"
        ep = base.with_suffix(".ebp")
        materials = base.with_suffix(".r3m").read_bytes()
        self.assertEqual(materials[730:734].hex(), "00000200")
        self.assertEqual(materials[3436:3440].hex(), "90800000")
        # Read just the two source group material IDs, not the entire render mesh.
        bsp, _ = _fixture()
        with base.with_suffix(".bsp").open("rb") as stream:
            for i, offset in enumerate((8094994, 8096212)):
                stream.seek(offset + 8)
                mtl, = struct.unpack("<h", stream.read(2))
                bsp.mat_groups[i] = replace(bsp.mat_groups[i], mtl_id=mtl)
        data = map_collision(bsp, parse_ebp(ep.read_bytes()), parse_r3m(materials), ebp_path=ep)
        self.assertEqual([g["material_face_flags"] for g in data["groups"]], [0x40, 0x60])
        self.assertEqual(data["wall_lines"][0]["attr"], 0x40000000)
        self.assertTrue(data["wall_lines"][0]["leaf_referenced"])


if __name__ == "__main__":
    unittest.main()
