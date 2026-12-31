"""Focused, in-memory regression tests for character/weapon GLB output."""
import struct
import unittest
from pathlib import Path
from unittest.mock import patch

from rf_asset_pipeline import binary_readers as b, gltf_writer as g


def matrix(x=0, sx=1, sy=1, sz=1):
    return (sx,0,0,0, 0,sy,0,0, 0,0,sz,0, x,0,0,1)


def record(name, parent="NULL", local=matrix(), world=matrix(), third=matrix()):
    raw = bytearray(693)
    struct.pack_into("<100s100s48f", raw, 0, name.encode(), parent.encode(), *world, *local, *third)
    return b.parse_object_record(raw)


def mesh(rec, *helpers):
    vertices = [b.SkinnedVertex(p, (0,0,2), (0,1), (0,0,0,0), (1,0,0,0))
                for p in ((0,0,0),(1,0,0),(0,1,0))]
    return b.MeshFile(False, [b.MeshObject(rec, [], vertices, [0,1,2])] +
                      [b.MeshObject(h, [], [], []) for h in helpers])


class RigTests(unittest.TestCase):
    def export(self, fn, *args):
        with patch.object(Path, "write_bytes") as sink:
            fn(*args, Path(__file__).with_suffix(".glb"))
        self.doc, self.blob = g.unpack_glb(sink.call_args.args[0])
        return self.doc

    def read(self, index, fmt):
        a = self.doc["accessors"][index]
        view = self.doc["bufferViews"][a["bufferView"]]
        off = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from("<"+fmt, self.blob, off+i*struct.calcsize("<"+fmt)) for i in range(a["count"])]

    def test_sparse_clock_mirror_gate_and_rest_padding(self):
        sk = b.SkeletonFile([b.SkeletonBone(record("a", third=matrix(0,-2,-3,-4)), -1)])
        pos = [b.AniVec3Key((x,0,0), t) for t,x in [(0,0),(320,1),(320,2)]]
        rot = [b.AniRotKey((0,0,0,w), t) for t,w in [(160,-1),(320,1)]]
        tr = b.AniTrack("A",1,640,rot,pos,[],[])
        other = b.AniTrack("a",1,480,[],[],[b.AniVec3Key((3,4,5),0)],[])
        gated = b.AniTrack("a",0,480,rot,pos,[],[])
        clips = [("Run", b.AniFile(2,[tr,tr])), ("Hit", b.AniFile(2,[gated,other]))]
        doc = self.export(g.export_character_to_glb, sk, mesh(record("body")), clips)
        for i,anim in enumerate(doc["animations"]):
            self.assertEqual(len(anim["channels"]), 3)
            for c in anim["channels"]:
                s = anim["samplers"][c["sampler"]]
                times = [v[0] for v in self.read(s["input"], "f")]
                self.assertEqual(times[0],0)
                self.assertAlmostEqual(times[-1],(.096,.064)[i])
                self.assertTrue(all(a < z for a,z in zip(times,times[1:])))
                path = c["target"]["path"]
                if path == "rotation":
                    q = self.read(s["output"],"4f")
                    self.assertEqual(abs(q[0][3 if i else 0]),1)
                    self.assertTrue(all(v == q[0] for v in q))
                elif path == "scale":
                    self.assertEqual(self.read(s["output"],"3f")[0], (3,4,5) if i else (-2,3,4))
                else:
                    self.assertEqual([p[0] for p in self.read(s["output"],"3f")], [0,0] if i else [1,2,2])

    def test_rigid_chain_and_baked_winding(self):
        sk = b.SkeletonFile([b.SkeletonBone(record("root"),-1),
                             b.SkeletonBone(record("hand","root",matrix(5),matrix(5)),0)])
        m = mesh(record("part","dummy",matrix(1,-1),matrix(99)), record("Dummy","Hand",matrix(2)))
        doc = self.export(g.export_character_to_glb,sk,m,[])
        p = doc["meshes"][0]["primitives"][0]
        self.assertEqual(self.read(p["attributes"]["POSITION"],"3f")[0], (8,0,0))
        self.assertEqual(self.read(p["attributes"]["JOINTS_0"],"4H")[0], (1,0,0,0))
        self.assertEqual(self.read(p["indices"],"I"), [(0,),(2,),(1,)])
        self.assertEqual(self.read(doc["skins"][0]["inverseBindMatrices"],"16f")[1][12], -5)

    def test_unbaked_weapon_parent_and_socket(self):
        m = mesh(record("blade","W00",matrix(1,-1)), record("W00","Bip01 R Finger0",matrix(2)),
                 record("Effect1","blade",matrix(3)))
        doc = self.export(g.export_weapon_to_glb,m)
        nodes = {n["name"]: n for n in doc["nodes"]}
        self.assertEqual(nodes["WeaponAttachmentRoot"]["extras"]["parent_bone"],"Bip01 R Finger0")
        self.assertEqual(doc["nodes"][nodes["W00"]["children"][0]]["name"], "blade")
        self.assertEqual(doc["nodes"][nodes["blade"]["children"][0]]["name"], "effect1")
        self.assertEqual(nodes["blade"]["scale"][0],-1)
        p = doc["meshes"][0]["primitives"][0]
        self.assertEqual(self.read(p["indices"],"I"), [(0,),(1,),(2,)])
        self.assertEqual(self.read(p["attributes"]["NORMAL"],"3f")[0], (0,0,1))

    def test_invalid_triangles_rejected(self):
        m = mesh(record("W00"))
        m.objects[0].indices[-1] = 3
        with self.assertRaises(b.RfBinaryFormatError):
            self.export(g.export_weapon_to_glb,m)


if __name__ == "__main__":
    unittest.main()
