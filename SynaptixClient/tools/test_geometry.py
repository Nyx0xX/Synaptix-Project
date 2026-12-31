"""Focused BSP export regression tests. GLB payloads remain in memory."""
from itertools import permutations
import math
from pathlib import Path
import struct
import unittest

from rf_asset_pipeline.binary_readers import BspFace, BspFile, BspMatGroup
from rf_asset_pipeline.geometry import fan_geometry, normal_groups
from rf_asset_pipeline.gltf_writer import export_bsp_to_glb, unpack_glb


class Sink:
    parent = Path(__file__).resolve().parent

    def write_bytes(self, payload):
        self.payload = payload


def render(points, rings, objects=None, **options):
    faces, groups, slots = [], [], []
    for i, ring in enumerate(rings):
        faces.append(BspFace(len(ring), len(slots)))
        groups.append(BspMatGroup(0x2000, 1, i, i, -1, (-20, -20, -20),
                                  (20, 20, 20), (0., 0., 0.), 1., objects[i] if objects else 0))
        slots.extend(ring)
    bsp = BspFile(39, [], 0, points, [(x/20, y/20, 1., 1.) for x, y, _ in points],
                  [(points[v][0]/10, points[v][1]/10) for v in slots],
                  [(points[v][0]/20, points[v][1]/20) for v in slots],
                  faces, list(range(len(faces))), slots, groups)
    sink = Sink()
    stats = export_bsp_to_glb(bsp, sink, **options)
    doc, blob = unpack_glb(sink.payload)

    def read(index, fmt):
        acc = doc["accessors"][index]
        view = doc["bufferViews"][acc["bufferView"]]
        offset = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        return list(struct.iter_unpack(fmt, blob[offset:offset+acc["count"] * struct.calcsize(fmt)]))

    prims = []
    for mesh in doc["meshes"]:
        for p in mesh["primitives"]:
            attrs = p["attributes"]
            values = {k: read(attrs[k], fmt) for k, fmt in (
                ("POSITION", "<3f"), ("NORMAL", "<3f"), ("TEXCOORD_0", "<2f"),
                ("TEXCOORD_1", "<2f"), ("COLOR_0", "<4f"))}
            values["idx"] = [v for v, in read(p["indices"], "<I")]
            prims.append(values)
    return stats, prims


class GeometryTests(unittest.TestCase):
    def test_weld_preserves_thin_nonzero_triangle_and_duplicate_corner(self):
        points = [(0,0,0), (.1,0,0), (0,5,0), (0,0,0)]
        stats, prims = render(points, [(0,1,2), (3,1,2)])
        self.assertEqual(stats["faces_emitted"], 2)
        self.assertEqual(stats["exact_duplicate_welds"], 1)
        self.assertEqual(stats["unsafe_welds_rejected"], 1)
        self.assertEqual(stats["spatial_drift_welds"], 0)
        self.assertEqual(prims[0]["POSITION"], prims[1]["POSITION"])
        self.assertEqual(len(set(prims[0]["POSITION"])), 3)

    def test_near_boundary_still_welds_and_smooths_across_materials(self):
        pts = [(0,0,0), (0,0,20), (-10,0,10), (0,0,0), (.08,-.04,20.08), (10,-4,10)]
        stats, (a,b) = render(pts, [(2,1,0), (3,4,5)])
        self.assertEqual(stats["spatial_drift_welds"], 1)
        for i,j in ((1,1),(2,0)):
            self.assertEqual(a["POSITION"][i], b["POSITION"][j])
            self.assertEqual(a["NORMAL"][i], b["NORMAL"][j])
            self.assertGreater(a["NORMAL"][i][0], .1)
        self.assertNotEqual(a["TEXCOORD_0"][1], b["TEXCOORD_0"][1])

    def test_first_and_closing_edge_splits_remove_long_edges(self):
        pts = [(0,0,0), (20,0,0), (0,20,0), (5,0,0), (15,0,0),
               (0,10,0), (10,-5,0), (-5,10,0)]
        rings = [(0,1,2), (4,3,6), (0,5,7)]
        stats, prims = render(pts, rings)
        self.assertEqual(stats["t_junction_splits"], 3)
        self.assertEqual(stats["triangles"], 6)
        left = prims[0]
        p, idx = left["POSITION"], left["idx"]
        self.assertEqual(len(idx), 12)
        area2 = 0.
        for k in range(0,len(idx),3):
            a,b,c = [p[j] for j in idx[k:k+3]]
            signed = (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
            self.assertLess(signed, 0)
            area2 -= signed
            for u,v in ((a,b),(b,c),(c,a)):
                self.assertFalse((u[0] == v[0] == 0 or u[1] == v[1] == 0) and math.dist(u,v) == 2.)
        self.assertAlmostEqual(area2, 4.)
        j = p.index((1.5,0.,0.))
        self.assertEqual(left["TEXCOORD_0"][j], (1.5,0.))
        self.assertEqual(left["TEXCOORD_1"][j], (.75,0.))
        self.assertEqual(left["COLOR_0"][j], (.75,0.,1.,1.))

    def test_no_split_across_object_boundary(self):
        pts = [(0,0,0),(20,0,0),(0,20,0),(10,0,0),(10,-5,0)]
        stats, _ = render(pts, [(0,1,2),(3,0,4)], objects=[0,1])
        self.assertEqual(stats["t_junction_splits"], 0)
        self.assertEqual(stats["triangles"], 2)

    def test_degenerate_fan_preserves_remaining_triangle_and_corner_uv(self):
        pts = [(0,0,0),(10,0,0),(20,0,0),(0,20,0)]
        stats, (p,) = render(pts, [(0,1,2,3),(0,1,2)])
        self.assertEqual(stats["degenerate_triangles_removed"], 2)
        self.assertEqual(stats["faces_emitted"], 1)
        self.assertEqual(p["idx"], [0,3,2])
        self.assertEqual(p["TEXCOORD_0"][2], (2.,0.))
        self.assertEqual(p["NORMAL"][0], (0.,0.,-1.))

    def test_hard_crease_cannot_split_closest_pair_by_material_order(self):
        def at(degrees):
            return math.sin(math.radians(degrees)), math.cos(math.radians(degrees)), 0.
        a,b,c = at(0), at(54.8), at(55.2)
        for order in permutations([a,b,c]):
            normals = normal_groups([(n,1.) for n in order], math.cos(math.radians(55.)))
            self.assertEqual(normals[b], normals[c])
            self.assertNotEqual(normals[a], normals[b])
            self.assertAlmostEqual(math.dist(normals[b], at(55)), 0.)

    def test_rounding_reversal_compared_to_rf_direction(self):
        # accretia.bsp face 35472, section 45 records 60338, 60337, 60339.
        raw = [struct.unpack("<3f",bytes.fromhex(v)) for v in (
            "dc84b4c30e0b31c37ebd31c4","882075c30a0b31c37cbd31c4","987ebcc30e0b31c37fbd31c4")]
        rounded = [struct.unpack("<3f",struct.pack("<3f",x*.1,y*.1,-z*.1)) for x,y,z in raw]
        n, idx, removed, corrected = fan_geometry(raw, rounded, .1)
        self.assertEqual((removed,corrected), (0,1))
        self.assertEqual(idx, [(0,2,1)])
        self.assertGreater(n[1], 0.)

    def test_surface_cap_and_reflected_fan(self):
        pts = [(0,0,0),(10,0,0),(10,0,10),(0,0,10)]
        stats, prims = render(pts, [(0,1,2,3)]*65)
        self.assertEqual(stats["max_surfaces_in_any_mesh"], 64)
        self.assertEqual(stats["meshes"], 2)
        self.assertEqual(len(prims), 65)
        self.assertEqual(prims[-1]["idx"], [0,2,1,0,3,2])
        self.assertEqual(prims[-1]["POSITION"][2], (1.,0.,-1.))


if __name__ == "__main__":
    unittest.main()
