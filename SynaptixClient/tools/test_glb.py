"""Focused GLB container, writer and verifier probes. No original RF assets needed."""
from base64 import b64decode
from contextlib import redirect_stdout, redirect_stderr
import io
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

from rf_asset_pipeline.glb_check import check_glb, main
from rf_asset_pipeline.gltf_writer import RfBinaryFormatError, _BinBuilder, pack_glb, unpack_glb


PNG = b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUB"
                "AScY42YAAAAASUVORK5CYII=")
WEBP = b64decode("UklGRiIAAABXRUJQVlA4IBYAAAAwAQCdASoBAAEADsD+JaQAA3AAAAAA")


def triangle():
    b = _BinBuilder()
    b.push_accessor(struct.pack("<9f", 0, 0, 0, .1, 0, 0, 0, .1, 0), 5126, 3, "VEC3", 34962,
                    [0, 0, 0], [.1, .1, 0])
    b.push_accessor(struct.pack("<3f", 0, 0, 1) * 3, 5126, 3, "VEC3", 34962)
    b.push_accessor(struct.pack("<6f", 0, 0, 1, 0, 0, 1), 5126, 3, "VEC2", 34962)
    b.push_accessor(struct.pack("<3H", 0, 1, 2), 5123, 3, "SCALAR", 34963)
    prim = {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}
    return {
        "asset": {"version": "2.0"}, "buffers": [{"byteLength": len(b.buf)}],
        "bufferViews": b.buffer_views, "accessors": b.accessors, "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}], "meshes": [{"primitives": [prim]}],
        "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "images": [{"uri": "tex/a #.png"}], "textures": [{"source": 0}],
    }, bytes(b.buf)


class Container(unittest.TestCase):
    def test_logical_bin_and_json_only(self):
        for size in range(8):
            with self.subTest(size=size):
                raw = bytes(range(size))
                packed = pack_glb({"asset": {"version": "2.0"}}, raw)
                self.assertEqual(len(packed) % 4, 0)
                self.assertEqual(unpack_glb(packed)[1], raw)
                off = 20 + struct.unpack_from("<I", packed, 12)[0]
                self.assertEqual(len(packed) - off, 8 + size + (-size % 4) if size else 0)

    def test_malformed_chunks(self):
        valid = pack_glb({"asset": {"version": "2.0"}}, b"x")
        off = len(valid) - 12
        for field, value in ((0, 0), (4, 1), (8, 0), (12, 1), (12, 0xfffffff0),
                             (16, 0), (off, 3), (off, 8), (off + 4, 0)):
            buf = bytearray(valid)
            struct.pack_into("<I", buf, field, value)
            with self.subTest(field=field, value=value), self.assertRaises(RfBinaryFormatError):
                unpack_glb(bytes(buf))
        for bad in (valid[:-1], valid[:-1] + b"!", valid.replace(b'"asset"', b'""asset')):
            with self.assertRaises(RfBinaryFormatError):
                unpack_glb(bad)
        for extra, ok in ((b"hi", False), (valid[off:], False), (b"\0\0\0\0FUTR", True)):
            buf = bytearray(valid + extra)
            struct.pack_into("<I", buf, 8, len(buf))
            if ok:
                self.assertEqual(unpack_glb(bytes(buf))[1], b"x")
            else:
                with self.assertRaises(RfBinaryFormatError):
                    unpack_glb(bytes(buf))

    def test_invalid_inputs(self):
        with self.assertRaises(RfBinaryFormatError):
            pack_glb({"extras": float("nan")}, b"")
        with self.assertRaises(RfBinaryFormatError):
            pack_glb({"buffers": [{"byteLength": 8}]}, b"x")
        b = _BinBuilder()
        for args in ((b"", 5126, 0, "VEC3"), (bytes(4), 5126, 1, "VEC3"),
                     (struct.pack("<f", float("inf")), 5126, 1, "SCALAR"),
                     (bytes(4), 5126, 1, "SCALAR", 34963),
                     (bytes(4), 5126, 1, "SCALAR", None, [1, 2])):
            with self.assertRaises(RfBinaryFormatError):
                b.push_accessor(*args)
        self.assertFalse(b.buffer_views or b.buf or b.accessors)
        b.push_accessor(b"abc", 5121, 3, "SCALAR", 34963)
        b.push_accessor(bytes(4), 5126, 1, "SCALAR")
        self.assertEqual(b.buffer_views[0]["byteLength"], 3)
        self.assertEqual(b.buffer_views[1]["byteOffset"], 4)

    def test_extension_does_not_mutate_or_duplicate(self):
        for suffix, ext in (("WEBP", "EXT_texture_webp"), ("dds", "MSFT_texture_dds")):
            doc, blob = triangle()
            doc["images"][0]["uri"] = "tex\\a%20#%." + suffix
            doc["extensionsUsed"] = ["KHR_materials_unlit"]
            packed = pack_glb(doc, blob)
            parsed, _ = unpack_glb(packed)
            self.assertEqual(doc["textures"], [{"source": 0}])
            self.assertEqual(parsed["textures"], [{"extensions": {ext: {"source": 0}}}])
            self.assertEqual(parsed["images"][0]["uri"], "tex/a%20%23%25." + suffix)
            self.assertEqual(parsed["extensionsUsed"], ["KHR_materials_unlit", ext])
            self.assertEqual(parsed["extensionsRequired"], [ext])
            self.assertEqual(pack_glb(parsed, blob), packed)


class Verify(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(prefix="glb_test_")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.path = self.root / "nested" / "mesh.GLB"
        self.tex = self.path.parent / "tex"
        self.tex.mkdir(parents=True)
        (self.tex / "a #.png").write_bytes(PNG)
        self.doc, self.blob = triangle()

    def check(self):
        self.path.write_bytes(pack_glb(self.doc, self.blob))
        return check_glb(self.path, self.root)

    def test_png_and_cli(self):
        out = io.StringIO()
        with redirect_stdout(out), redirect_stderr(out):
            self.assertEqual(main([str(self.root)]), 2)
            self.assertEqual(self.check()["image/png"], 1)
            self.assertEqual(main([str(self.root)]), 0)
            (self.root / "bad.glb").write_bytes(b"bad")
            self.assertEqual(main([str(self.root)]), 1)
        self.assertIn("files=2 failed=1 passed=1", out.getvalue())
        self.assertEqual(self.doc["accessors"][0]["max"][0], struct.unpack("<f", struct.pack("<f", .1))[0])

    def test_webp_and_fallback(self):
        (self.tex / "w.webp").write_bytes(WEBP)
        self.doc["images"].append({"uri": "tex/w.webp"})
        self.doc["textures"][0]["source"] = 1
        self.assertEqual(self.check()["extension_only"], 1)
        self.doc["textures"][0] = {"source": 0, "extensions": {"EXT_texture_webp": {"source": 1}}}
        with self.assertRaisesRegex(ValueError, "EXT_texture_webp"):
            self.check()
        self.doc["extensionsUsed"] = ["EXT_texture_webp"]
        self.assertEqual(self.check()["extension_only"], 0)
        self.doc["textures"][0].pop("source")
        with self.assertRaisesRegex(ValueError, "must be required"):
            self.check()

    def test_bad_paths_and_mislabeled_images(self):
        (self.tex / "wrong.png").write_bytes(WEBP)
        for uri in ("tex/a #.PNG", "tex/wrong.png", "tex/missing.png", "tex/%2E%2E/../../bad.png",
                    "https://example.invalid/a.png", "/invalid.png"):
            self.doc["images"][0]["uri"] = uri
            with self.subTest(uri=uri), self.assertRaisesRegex(ValueError, "images"):
                self.check()

    def test_rejects_nonorthogonal_or_unsigned_tangent(self):
        original = self.blob + b"\0\0"
        self.doc["bufferViews"].append(dict(buffer=0, byteOffset=len(original), byteLength=48, target=34962))
        self.doc["accessors"].append(dict(bufferView=4, count=3, type="VEC4", componentType=5126))
        self.doc["buffers"][0]["byteLength"] = len(original) + 48
        self.doc["meshes"][0]["primitives"][0]["attributes"]["TANGENT"] = 4
        for axis in [(0, 0, 1, 1), (1, 0, 0, 0), (2, 0, 0, -1)]:
            self.blob = original + struct.pack("<4f", *axis) * 3
            with self.assertRaisesRegex(ValueError, "TANGENT"):
                self.check()
        self.blob = original + struct.pack("<4f", 1, 0, 0, -1) * 3
        self.assertEqual(self.check()["tangent_vertices"], 3)

    def test_invalid_binary(self):
        original = self.blob
        for offset, replacement, error in ((0, struct.pack("<f", float("nan")), "non-finite"),
                                           (36, bytes(12), "NORMAL"), (96, b"\x03\0", "index")):
            self.blob = original[:offset] + replacement + original[offset + len(replacement):]
            with self.subTest(offset=offset), self.assertRaisesRegex(ValueError, error):
                self.check()

    def test_invalid_views_and_references(self):
        for array, index, key, value in (("bufferViews", 0, "byteOffset", 1),
                                         ("bufferViews", 0, "byteStride", 10),
                                         ("bufferViews", 3, "byteLength", 7),
                                         ("bufferViews", 3, "target", 34962),
                                         ("accessors", 0, "max", [0, 0, 0]),
                                         ("accessors", 1, "count", 2),
                                         ("accessors", 1, "bufferView", -1),
                                         ("nodes", 0, "mesh", 1)):
            self.doc, self.blob = triangle()
            self.doc[array][index][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.check()


if __name__ == "__main__":
    unittest.main()
