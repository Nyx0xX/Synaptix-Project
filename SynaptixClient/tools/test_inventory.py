"""Focused offline checks: python -B tools/test_inventory.py -v from the drop."""
import struct
import unittest

import rf_census as raw
from rf_asset_pipeline.binary_readers import (
    RfBinaryFormatError, parse_bsp, parse_ebp, parse_r3m, parse_spr,
)
from rf_asset_pipeline.collision import map_collision, surface_policies

MAPS = raw.CLIENT / "Map"


def raw_materials():
    # Header flags deliberately set: only layer flags may affect the face.
    cases = [(), (0x40000,), (0, 0x8000), (0x20000,), (0x60000,), (0x60000, 0x8000)]
    data = bytearray.fromhex("cd cc 8c 3f 06 00 00 00")
    for mid, flags in enumerate(cases):
        data += struct.pack("<IIi4x128s", len(flags), 0x60000, -1, f"m{mid}".encode())
        for bits in flags:
            data += struct.pack("<14xI28x", bits)
    return bytes(data)


def raw_map():
    # Two 25-byte leaves share face 4. Face 0 is drawn but never in a leaf.
    payloads = {
        1: struct.pack("<7I", 1, 2, 3, 4, 4, 5, 6),
        2: bytes(48),
        3: struct.pack("<xHI18xxHI18x", 4, 0, 3, 4),
        45: struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 0, 1),
        49: struct.pack("<HI", 3, 0)*7,
        50: struct.pack("<7I", 1, 0, 2, 4, 5, 3, 6),
        51: struct.pack("<3I", 0, 1, 2),
        52: b"".join(struct.pack("<HHIhh30x", 0x60, 1, i, mid, -1)
                     for i, mid in enumerate([0, 1, 2, 3, 4, 5, -1])),
    }
    data = bytearray(684)
    struct.pack_into("<I", data, 0, 39)
    for section, block in sorted(payloads.items()):
        struct.pack_into("<II", data, 4 + 8*section, len(data), len(block))
        data += block
    return bytes(data)


class TestInventory(unittest.TestCase):
    def test_water_aliases_and_leaf_membership(self):
        data, table = raw_map(), raw_materials()
        stats = raw.bsp(data, raw.materials(table))["stats"]
        bsp = parse_bsp(data)
        groups = map_collision(bsp, None, parse_r3m(table))["groups"]
        self.assertEqual(bsp.collision_membership, b"\0\1\1\1\1\1\1")
        self.assertEqual([g["collision_face_count"] for g in groups], [1, 0, 1, 1, 1, 1, 1])
        self.assertEqual([g["material_face_flags"] for g in groups],
                         [0, 0x20, 0x20, 0x40, 0x60, 0x60, 0])
        self.assertEqual(stats["all"]["leaf_references"], 7)
        self.assertEqual(stats["all"]["leaf_faces"], 6)
        self.assertEqual(stats["water_bit"]["leaf_faces"], 3)
        self.assertEqual(stats["height_candidates"]["leaf_faces"], 3)
        self.assertEqual(stats["skip"]["leaf_faces"],
                         sum(g["collision_face_count"] for g in groups if g["height_skip_by_material"]))

    def test_bad_leaf_reference(self):
        data = bytearray(raw_map())
        struct.pack_into("<I", data, 684, 7)
        with self.assertRaises(ValueError):
            raw.bsp(data, None)
        with self.assertRaises(RfBinaryFormatError):
            parse_bsp(data)

    def test_bad_geometry_components(self):
        data = bytearray(raw_map())
        xyz_offset = struct.unpack_from("<I", data, 4 + 8 * 45)[0]
        struct.pack_into("<f", data, xyz_offset, float("nan"))
        with self.assertRaisesRegex(RfBinaryFormatError, "non-finite"):
            parse_bsp(data)
        data = bytearray(388 + 38)
        struct.pack_into("<I", data, 0, 20)
        struct.pack_into("<II", data, 4 + 8 * 27, 388, 38)
        struct.pack_into("<f", data, 390, float("inf"))
        with self.assertRaisesRegex(RfBinaryFormatError, "non-finite"):
            parse_ebp(data)

    @unittest.skipUnless(MAPS.is_dir(), "client assets unavailable")
    def test_displaced_and_missing_tables(self):
        for rel, displaced, count in [("Dungeon00/dungeon00.bsp", 10, 36037),
                                      ("Feisil_Sectia/feisil_sectia.BSP", 0, 19535)]:
            with self.subTest(path=rel):
                data = (MAPS / rel).read_bytes()
                probe = raw.bsp(data, None)
                bsp = parse_bsp(data)
                self.assertEqual(len(probe["displaced"]), displaced)
                self.assertEqual(bsp.offset_mismatch_count, displaced)
                self.assertEqual(probe["stats"]["all"]["leaf_faces"], count)
                self.assertEqual(sum(bsp.collision_membership), count)
                if rel.startswith("Feisil"):
                    self.assertEqual(probe["stats"]["unknown"]["leaf_faces"], count)
                    self.assertTrue(all(g["material_face_flags"] is None
                                        for g in map_collision(bsp, None)["groups"]))

    @unittest.skipUnless(MAPS.is_dir(), "client assets unavailable")
    def test_lobby_walls(self):
        path = MAPS / "lobby/lobby.ebp"
        data = path.read_bytes()
        probe = raw.ebp(data)
        bsp = parse_bsp(path.with_suffix(".bsp").read_bytes())
        walls = map_collision(bsp, parse_ebp(data), ebp_path=path)["wall_lines"]
        self.assertEqual((probe["walls_ex_sentinel"], probe["leaf_walls"]), (86, 45))
        self.assertEqual(len(walls), 86)
        self.assertEqual(sum(w["leaf_referenced"] for w in walls), 45)

    @unittest.skipUnless(MAPS.is_dir(), "client assets unavailable")
    def test_material_witnesses(self):
        # Independent byte positions, including names a fluid substring search mislabels.
        for rel, pos, mid, name, flags, mask in [
            ("Etherfall/Etherfall.r3m", 2478, 13, "seal_rubber_13", [0], 0),
            ("Cauldron01/Cauldron01.r3m", 1528, 8, "v_lava_01_8", [0], 0),
            ("Cauldron01/Cauldron01.r3m", 15300, 80, "cave_water_80", [0x90, 0x8090], 0x20),
            ("Elan/elan.r3m", 8, 0, "010_0", [0x20090, 0x8090], 0x60),
            ("Elan/elan.r3m", 17194, 89, "water_fall_89", [0x20020, 0x20, 0x20], 0x40),
        ]:
            with self.subTest(material=name):
                data = (MAPS / rel).read_bytes()
                self.assertEqual(data[pos+16:pos+16+len(name)], name.encode())
                self.assertEqual([int.from_bytes(data[p:p+4], "little")
                                  for p in range(pos+158, pos+158+46*len(flags), 46)], flags)
                self.assertEqual(raw.materials(data)[mid][2:], (flags, pos))
                parsed = parse_r3m(data)
                self.assertEqual([layer.flags for layer in parsed.materials[mid].layers], flags)
                policy = surface_policies(parsed)[name]
                self.assertEqual(policy["face_flags"], mask)
                if name == "seal_rubber_13":
                    self.assertEqual(raw.name_rules(name), ("water", True))
                    self.assertFalse(policy["fluid"])

    @unittest.skipUnless((raw.CLIENT / "SpriteImage").is_dir(), "client assets unavailable")
    def test_sprite_image_payloads(self):
        files = sorted((raw.CLIENT / "SpriteImage").rglob("*.spr"))
        self.assertEqual(len(files), 318)
        actions = frames = payload = anomalies = 0
        for path in files:
            with self.subTest(path=path):
                data = path.read_bytes()
                probe = raw.spr(data)
                sprite = parse_spr(data)
                self.assertEqual([len(a.frames) for a in sprite.actions], probe["frame_counts"])
                pos = 8
                for action in sprite.actions:
                    pos += 4
                    for frame in action.frames:
                        self.assertEqual(struct.unpack_from("<6I", data, pos),
                                         (frame.d3d_format, frame.org_width, frame.org_height,
                                          frame.width, frame.height, len(frame.pixels)))
                        pos += 24
                        self.assertEqual(frame.pixels, data[pos:pos+len(frame.pixels)])
                        pos += len(frame.pixels)
                self.assertEqual(pos, len(data))
                actions += probe["actions"]
                frames += probe["frames"]
                payload += probe["payload_bytes"]
                anomalies += len(probe["anomalies"])
        self.assertEqual((actions, frames, payload, anomalies), (640, 4810, 361885184, 1))

    def test_spr_probe_rejects_wrong_size_truncation_and_suffix(self):
        one = struct.pack("<fII4s5I", 1.1, 1, 1, b"DXT1", 4, 4, 4, 4, 8) + bytes(8)
        self.assertEqual(raw.spr(one)["frames"], 1)
        for bad in (one[:-1], one+b"x", one[:32]+struct.pack("<I", 4)+bytes(4)):
            with self.assertRaises(ValueError):
                raw.spr(bad)
            with self.assertRaises(RfBinaryFormatError):
                parse_spr(bad)


if __name__ == "__main__":
    unittest.main()
