"""Vertex normals must follow the triangle winding, in the converter and in the exported GLBs.

Godot turns the normal of a back face around on two-sided materials, so a normal that goes
against the winding is lit from the wrong side, also where a part is modelled inside out.
"""
from array import array
from concurrent.futures import ProcessPoolExecutor
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

from rf_asset_pipeline import binary_readers as b, gltf_writer as g

GENERATED = Path(os.environ.get("RF_GENERATED_DIR") or
                 Path(__file__).resolve().parents[1] / "godot" / "assets" / "generated")
SAMPLE = 48  # triangles per primitive
INDEX_TYPES = {5121: "B", 5123: "H", 5125: "I"}

CUBE = [(x, y, z) for x in (-1., 1.) for y in (-1., 1.) for z in (-1., 1.)]
FACES = [(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1),
         (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)]


def follows_winding(positions, normals, triangles):
    """Area-weighted share of triangles whose normals follow the winding: +1 all, -1 none."""
    good = total = 0.0
    for tri in triangles:
        p, q, r = (positions[i] for i in tri)
        u, v = [q[k] - p[k] for k in range(3)], [r[k] - p[k] for k in range(3)]
        face = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        area = sum(c * c for c in face) ** 0.5
        dot = sum(face[k] * sum(normals[i][k] for i in tri) for k in range(3))
        total += area
        good += area if dot > 0 else -area if dot < 0 else 0.0
    return good, total


def read_doc(data):
    size, = struct.unpack_from("<I", data, 12)
    return json.loads(data[20:20 + size]), 28 + size


def has_mirrored_two_sided_part(doc):
    """Godot lights such a part from behind, see `gltf_writer.bake_mirrored_nodes`."""
    stack = [(idx, 1) for scene in doc.get("scenes", ()) for idx in scene["nodes"]]
    while stack:
        idx, sign = stack.pop()
        node = doc["nodes"][idx]
        for c in node.get("scale", ()):
            sign = -sign if c < 0 else sign
        if sign < 0 and "mesh" in node and "skin" not in node:
            for prim in doc["meshes"][node["mesh"]]["primitives"]:
                if "material" in prim and doc["materials"][prim["material"]].get("doubleSided"):
                    return True
        stack.extend((child, sign) for child in node.get("children", ()))
    return False


def read_glb(data):
    """Yield (positions, normals, triangles) for a sample of each primitive."""
    doc, base = read_doc(data)

    def view(index):
        acc = doc["accessors"][index]
        part = doc["bufferViews"][acc["bufferView"]]
        return base + part.get("byteOffset", 0) + acc.get("byteOffset", 0), part.get("byteStride", 12), acc

    for mesh in doc.get("meshes", ()):
        for prim in mesh["primitives"]:
            attrs = prim["attributes"]
            if "NORMAL" not in attrs or prim.get("mode", 4) != 4:
                continue
            p_at, p_step, p_acc = view(attrs["POSITION"])
            n_at, n_step, _ = view(attrs["NORMAL"])
            if "indices" in prim:
                i_at, _, i_acc = view(prim["indices"])
                ids = array(INDEX_TYPES[i_acc["componentType"]])
                ids.frombytes(data[i_at:i_at + i_acc["count"] * ids.itemsize])
            else:
                ids = range(p_acc["count"])
            count = len(ids) // 3
            tris = [tuple(ids[3 * t:3 * t + 3]) for t in range(0, count, max(1, count // SAMPLE))]
            used = {i for tri in tris for i in tri}
            yield ({i: struct.unpack_from("<3f", data, p_at + i * p_step) for i in used},
                   {i: struct.unpack_from("<3f", data, n_at + i * n_step) for i in used}, tris)


def inverted(path):
    all_good = all_area = 0.0
    data = Path(path).read_bytes()
    if has_mirrored_two_sided_part(read_doc(data)[0]):
        return path
    for sample in read_glb(data):
        good, area = follows_winding(*sample)
        if good < -0.5 * area:
            return path
        all_good, all_area = all_good + good, all_area + area
    return path if all_good < -0.1 * all_area else None


def record(verts, faces, mirrored=False, name=b"W00", parent=b"NULL", x=0., two_sided=False):
    raw = bytearray(693)
    matrix = (-1. if mirrored else 1., 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1)
    struct.pack_into("<100s100s48f3H", raw, 0, name, parent, *(matrix * 3), verts, faces, 0)
    raw[639] = two_sided
    return bytes(raw)


def msh(mesh08, sign, mirrored=False):
    """A cube whose normals on disk point outward (sign +1) or inward (-1)."""
    normal = [tuple(sign * c / 3 ** 0.5 for c in p) for p in CUBE]
    head = record(8, 12, mirrored)
    if mesh08:
        verts = b"".join(struct.pack("<3f3f4h3f2f3f", *p, 1, 0, 0, 0, 0, 0, 0, *n, 0, 0, 1, 0, 0)
                         for p, n in zip(CUBE, normal))
        return (b"MESH08" + struct.pack("<H", 1) + head + struct.pack("<H", 8) + verts
                + struct.pack("<37H", 36, *(i for f in FACES for i in f)) + struct.pack("<H", 0))
    verts = b"".join(struct.pack("<3fI3f", *p, 0, *n) for p, n in zip(CUBE, normal))
    return struct.pack("<H", 1) + head + verts + b"".join(struct.pack("<3I76x", *f) for f in FACES)


class NormalTests(unittest.TestCase):
    def test_reader_gives_outward_normals_for_every_disk_variant(self):
        for mesh08 in (True, False):
            for sign in (-1, 1):
                with self.subTest(mesh08=mesh08, disk="outward" if sign > 0 else "inward"):
                    obj = b.parse_msh(msh(mesh08, sign)).objects[0]
                    for v in obj.vertices:
                        self.assertGreater(sum(p * n for p, n in zip(v.pos, v.normal)), 1.7)

    def test_unclear_piece_keeps_the_rf_rule(self):
        # The same triangle from both sides with shared normals has no majority.
        tri = [(0., 0., 0.), (1., 0., 0.), (0., 1., 0.)]
        self.assertFalse(b._disk_normals_point_outward(tri, [(0., 0., 1.)] * 3, [0, 1, 2, 0, 2, 1]))

    def test_exporters_keep_normals_on_the_winding_side(self):
        skeleton = b.parse_bn(struct.pack("<H", 1) + record(0, 0))
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "cube.glb"
            for mesh08 in (True, False):
                for mirrored in (False, True):
                    mesh = b.parse_msh(msh(mesh08, -1, mirrored))
                    for name, export in (
                        ("weapon", lambda: g.export_weapon_to_glb(mesh, out)),
                        ("character", lambda: g.export_character_to_glb(skeleton, [mesh], [], out)),
                    ):
                        with self.subTest(exporter=name, mesh08=mesh08, mirrored=mirrored):
                            export()
                            good, area = follows_winding(*next(read_glb(out.read_bytes())))
                            self.assertAlmostEqual(good, area)

    def test_mirrored_two_sided_part_is_baked_and_stays_in_place(self):
        socket = record(0, 0, name=b"effect1", parent=b"W00", x=5.)
        for two_sided in (False, True):
            with self.subTest(two_sided=two_sided), tempfile.TemporaryDirectory() as tmp:
                raw = bytearray(msh(False, -1))
                raw[:2] = struct.pack("<H", 2)
                raw[2:2 + 693] = record(8, 12, mirrored=True, x=10., two_sided=two_sided)
                out = Path(tmp) / "mirrored.glb"
                stats = g.export_weapon_to_glb(b.parse_msh(bytes(raw) + socket), out)
                data = out.read_bytes()
                doc, _ = read_doc(data)
                node = {n["name"]: n for n in doc["nodes"]}
                part, dummy = node["W00"], node["effect1"]
                self.assertEqual(part["scale"][0], 1. if two_sided else -1.)
                self.assertFalse(has_mirrored_two_sided_part(doc))
                # RF world position of the socket: 5 * -1 + 10
                self.assertEqual(dummy["translation"][0] * part["scale"][0] + part["translation"][0], 5.)
                self.assertEqual(stats["effect_sockets"]["effect1"], dummy["translation"])
                good, area = follows_winding(*next(read_glb(data)))
                self.assertAlmostEqual(good, area)

    def test_no_generated_glb_has_inverted_normals(self):
        files = sorted(map(str, GENERATED.rglob("*.glb")))
        if not files:
            self.skipTest("no exported assets here")
        with ProcessPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as pool:
            bad = [p for p in pool.map(inverted, files, chunksize=32) if p]
        names = [Path(p).relative_to(GENERATED).as_posix() for p in bad]
        self.assertEqual(len(bad), 0, f"{len(bad)} of {len(files)} GLB files are inverted, e.g. {names[:5]}")


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    unittest.main()
