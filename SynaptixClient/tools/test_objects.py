"""Focused BSP dynamic-object tests, including reading the emitted glTF accessors."""
from dataclasses import replace
import math
import struct
import unittest

from rf_asset_pipeline.binary_readers import RfBinaryFormatError
from rf_asset_pipeline.bsp_objects import add_object_motion, object_local_xyz, parse_objects
from rf_asset_pipeline.gltf_writer import _BinBuilder


def record(frames=0):
    # Individual writes at documented offsets, not the reader's packed format.
    data = bytearray(88)
    struct.pack_into("<H", data, 0, 0xC000)
    struct.pack_into("<i", data, 4, frames)
    struct.pack_into("<3f", data, 20, 2, 3, 4)
    struct.pack_into("<4f", data, 32, 0, 0, 0, 1)
    struct.pack_into("<3f", data, 48, 10, -20, 30)
    struct.pack_into("<4f", data, 60, 1, 2, 3, 4)
    return data


def tagged(oid):
    return {"mesh": 0, "extras": {"rf_object_id": oid}}


def values(bb, i):
    acc = bb.accessors[i]
    view = bb.buffer_views[acc["bufferView"]]
    size = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[acc["type"]]
    start = view["byteOffset"]
    data = bb.buf[start:start + view["byteLength"]]
    return list(struct.iter_unpack(f"<{size}f", data))


class BspObjects(unittest.TestCase):
    def test_layout_and_byte_offsets(self):
        data = record(60)
        struct.pack_into("<3i", data, 8, 1, 1, 2)
        struct.pack_into("<3i", data, 76, 24, 4, 40)
        keys = b"pad!" + struct.pack("<5f", -1, 0, 0, 0, 1) + struct.pack("<4f", 0.5, 3, 5, 7)
        keys += struct.pack("<8f", 0, 1, 2, 3, 0, 0, 0, 1) + struct.pack("<8f", 60, 4, 5, 6, 0, 0, 0, 1)
        obj, = parse_objects(data, keys)
        self.assertEqual((obj.flag, obj.parent, obj.frames), (49152, 0, 60))
        self.assertEqual(obj.scale_quat, (0, 0, 0, 1))
        self.assertEqual(obj.pos_track, ((0.5, 3, 5, 7),))
        self.assertEqual(obj.rot_track, ((-1, 0, 0, 0, 1),))
        self.assertEqual(obj.scale_track, ((0, 1, 2, 3), (60, 4, 5, 6)))
        self.assertEqual(parse_objects(b"", b""), ())

    def test_in_place_rest_without_tracks(self):
        nodes = [{"children": [1, 2]}, tagged(0), tagged(1)]
        original = nodes[2]
        self.assertEqual(add_object_motion(parse_objects(record(), b""), nodes, _BinBuilder(), .1), [])
        self.assertIs(nodes[2], original)
        self.assertEqual(nodes[:2], [{"children": [1, 2]}, tagged(0)])
        self.assertEqual(nodes[2]["translation"], [1, 3, 2])
        self.assertEqual(nodes[2]["scale"], [2, 4, 3])
        self.assertEqual(nodes[2]["rotation"], [v / math.sqrt(30) for v in (-1, -3, 2, 4)])

    def test_split_targets_position_duplicate_and_hold(self):
        data = record(60)
        struct.pack_into("<i", data, 8, 3)
        keys = struct.pack("<4f", 0, 2, 4, 6) + struct.pack("<4f", 30, 8, 10, 12)*2
        objects = parse_objects(record() + data, keys)
        self.assertEqual(len(objects[1].pos_track), 3)
        nodes = [tagged(2), tagged(1), tagged(2), {"children": [0, 1, 2]}]
        bb = _BinBuilder()
        clip, = add_object_motion(objects, nodes, bb, .5)
        self.assertEqual(clip["name"], "BSP_2")
        self.assertEqual(clip["channels"], [
            {"sampler": 0, "target": {"node": i, "path": "translation"}} for i in (0, 2)
        ])
        sampler, = clip["samplers"]
        self.assertEqual(sampler["interpolation"], "LINEAR")
        self.assertEqual(values(bb, sampler["input"]), [(0,), (1,), (2,)])
        self.assertEqual(values(bb, sampler["output"]), [(1, 3, -2), (4, 6, -5), (4, 6, -5)])
        acc = bb.accessors[sampler["input"]]
        self.assertEqual((acc["min"], acc["max"]), ([0], [2]))

    def test_negative_preroll_and_antipodes(self):
        data = record(30)
        struct.pack_into("<i", data, 12, 3)
        keys = struct.pack("<5f", -1, 0, 0, 0, 1) + struct.pack("<5f", 4, 0, 1, 0, 0)
        keys += struct.pack("<5f", 30, 0, -1, 0, 0)
        bb = _BinBuilder()
        clip, = add_object_motion(parse_objects(data, keys), [tagged(1)], bb, 1)
        self.assertEqual(clip["channels"][0]["target"], {"node": 0, "path": "rotation"})
        sampler, = clip["samplers"]
        t = values(bb, sampler["input"])
        self.assertEqual((t[0], t[-1]), ((0,), (1,)))
        self.assertAlmostEqual(t[1][0], 4/30)
        first, middle, last = values(bb, sampler["output"])
        self.assertAlmostEqual(first[2], math.sin(math.pi/10))
        self.assertAlmostEqual(first[3], math.cos(math.pi/10))
        self.assertEqual(middle, (0, 0, 1, 0))
        self.assertEqual(last, middle)

    def test_oriented_scale_local_residual(self):
        obj, = parse_objects(record(), b"")
        self.assertEqual(object_local_xyz(obj, 1, 2, 3), (1, 2, 3))
        # A 45-degree Z scale axis yields [[2.5, .5], [.5, 2.5]] in XY.
        obj = replace(obj, scale_quat=(0, 0, math.sin(math.pi/8), math.cos(math.pi/8)))
        x, y, z = object_local_xyz(obj, 1, 0, 1)
        self.assertAlmostEqual(2*x, 2.5)
        self.assertAlmostEqual(3*y, .5)
        self.assertAlmostEqual(4*z, 4)

    def test_independent_loops_share_no_targets_or_clock(self):
        first, = parse_objects(record(15), b"")
        first = replace(first, pos_track=((0, 0, 0, 0), (15, 1, 2, 3)),
                        scale_track=((0, 1, 1, 1), (15, 2, 3, 4)))
        second = replace(first, frames=90, pos_track=(), scale_track=(),
                         rot_track=((0, 0, 0, 0, 1), (90, 0, 0, 1, 0)))
        bb = _BinBuilder()
        bb.push_accessor(bytes(12), 5126, 1, "VEC3")
        a, b = add_object_motion((first, second), [tagged(2), tagged(1)], bb, .1)
        self.assertEqual([a["name"], b["name"]], ["BSP_1", "BSP_2"])
        self.assertEqual([c["target"] for c in a["channels"]],
                         [{"node": 1, "path": "translation"}, {"node": 1, "path": "scale"}])
        self.assertEqual(values(bb, a["samplers"][1]["output"])[-1], (2, 4, 3))
        self.assertEqual(values(bb, a["samplers"][0]["input"])[-1], (.5,))
        self.assertEqual(values(bb, b["samplers"][0]["input"])[-1], (3,))
        self.assertEqual(values(bb, 0), [(0, 0, 0)])

    def test_invalid_inputs_do_not_silently_lose_tracks(self):
        with self.assertRaises(RfBinaryFormatError):
            parse_objects(record()[:-1], b"")
        for count, offset in ((-1, 0), (1, -1), (1, 1), (2, 0)):
            data = record(30)
            struct.pack_into("<i", data, 8, count)
            struct.pack_into("<i", data, 76, offset)
            with self.subTest(count=count, offset=offset), self.assertRaises(RfBinaryFormatError):
                parse_objects(data, bytes(16))
        data = record(30)
        struct.pack_into("<i", data, 8, 2)
        for last in (math.nan, -1):
            with self.assertRaises(RfBinaryFormatError):
                parse_objects(data, bytes(16) + struct.pack("<4f", last, 0, 0, 0))
        with self.assertRaises(RfBinaryFormatError):
            add_object_motion((), [tagged(1)], _BinBuilder(), .1)


if __name__ == "__main__":
    unittest.main()
