"""Focused map material checks; all transient files live under the drop evidence directory."""
import io
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

import convert_rf_assets as c
from rf_asset_pipeline import (
    BspFace, BspFile, BspMatGroup, R3Material, R3MaterialLayer, R3TextureEntry, R3mFile,
    R3tFile, inspect_dds,
)
from rf_asset_pipeline.gltf_writer import unpack_glb


DROP = Path(__file__).resolve().parents[1]
MAPS = c.DEFAULT_CLIENT_ROOT / "Map"


def bc_dds(fmt, block, width=4, height=4):
    data = bytearray(128)
    data[:4] = b"DDS "
    struct.pack_into("<4I", data, 4, 124, 0x81007, height, width)
    struct.pack_into("<II4s", data, 76, 32, 4, fmt)
    return bytes(data) + block


def mat(name, flags=0, mode=0, tint=0xFFFFFFFF):
    return R3Material(name, 1, -1, 0, [R3MaterialLayer(1, mode, tint, flags)])


class MapMaterials(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory(prefix="materials_test_")
        self.addCleanup(self.temp.cleanup)
        self.tmp = Path(self.temp.name)

    def test_bc3_pixels_not_palette_endpoints(self):
        def probe(a, b, code):
            bits = sum(code << (3*i) for i in range(16))
            block = bytes([a, b]) + bits.to_bytes(6, "little") + bytes(8)
            return c._dds_has_non_opaque_alpha(bc_dds(b"DXT5", block))
        self.assertFalse(probe(255, 0, 0))
        self.assertFalse(probe(0, 0, 7))
        self.assertTrue(probe(255, 255, 6))
        self.assertTrue(probe(255, 0, 3))
        self.assertFalse(probe(255, 240, 2))

    def test_bc_padding_and_lower_mips_ignored(self):
        dxt1 = struct.pack("<HHI", 0, 1, 0xFFFFFFFC)
        dxt3 = bytes([15]) + bytes(15)
        for fmt, block in ((b"DXT1", dxt1), (b"DXT3", dxt3)):
            self.assertFalse(c._dds_has_non_opaque_alpha(bc_dds(fmt, block, 1, 1)))
            self.assertTrue(c._dds_has_non_opaque_alpha(bc_dds(fmt, block)))
        self.assertFalse(c._dds_has_non_opaque_alpha(bc_dds(b"DXT3", b"\xff"*16 + dxt3)))

    def test_png_preserves_transparent_rgb_and_fractional_alpha(self):
        data = io.BytesIO()
        source = Image.new("RGBA", (4, 1))
        source.putdata([(23, 34, 45, a) for a in (0, 128, 253, 255)])
        source.save(data, "DDS")
        path, alpha = c.transcode_dds_with_alpha_probe(data.getvalue(), self.tmp / "terrain")
        self.assertTrue(alpha)
        self.assertEqual(path.suffix, ".png")
        self.assertEqual(path.read_bytes()[:8], b"\x89PNG\r\n\x1a\n")
        with Image.open(path) as im:
            self.assertEqual(im.tobytes(), source.tobytes())

    def test_uv_gutter_all_edges_and_neutral_slot(self):
        image = Image.new("RGB", (64, 32))
        image.putdata([(x, y, (x+y) % 256) for y in range(32) for x in range(64)])
        data = io.BytesIO()
        image.save(data, "DDS")
        info, raw = inspect_dds(data.getvalue())
        page = R3TextureEntry("a", info, raw)
        out = self.tmp / "atlas.png"
        grid = c.build_lightmap_atlas(R3tFile(1.2, [page]), out)
        self.assertEqual(grid, (2, 1, 72, 40, 1, 4))
        with Image.open(out) as atlas:
            for y in range(40):
                for x in range(72):
                    edge = (max(0, min(x-4, 63)), max(0, min(y-4, 31)))
                    self.assertEqual(atlas.getpixel((x, y)), image.getpixel(edge))
                    self.assertEqual(atlas.getpixel((72+x, y)), (128, 128, 128))

    def test_flag_not_layer_count(self):
        m = mat("fake")
        m.layers.extend([m.layers[0]]*2)
        records = c._terrain_records(R3mFile(1.1, [m]), [], {1:"foo"}, 0)
        self.assertFalse(records["terrain_splat_materials"])
        self.assertEqual(records["terrain_lighting_modes"]["fake"], 2)

    @unittest.skipUnless(MAPS.is_dir(), "Shipped client unavailable")
    def test_shipped_atlas_raw_565_and_page_edges(self):
        for name, index in (("Exile_Land", 0), ("Mountain_Beast", 1)):
            path = MAPS / name / (name + "Lgt.r3t")
            pages = c.parse_r3t(path.read_bytes(), is_lightmap=True)
            out = self.tmp / (name + ".png")
            cols, rows, w, h, count, g = c.build_lightmap_atlas(pages, out)
            self.assertEqual((w, h), (1032, 1032))
            ox, oy = (index % cols)*w, (index // cols)*h
            raw = pages.textures[index].unlocked_dds
            with Image.open(out) as atlas:
                for x,y in ((0,0),(1031,1031),(4,4),(84,6),(308,33),(500,1029),(1031,500)):
                    pixel = min(1023,max(0,x-g)) + 1024*min(1023,max(0,y-g))
                    value, = struct.unpack_from("<H", raw, 128 + pixel*2)
                    rgb = ((value>>11)*255//31, ((value>>5)&63)*255//63, (value&31)*255//31)
                    self.assertEqual(atlas.getpixel((ox+x,oy+y)),rgb)
                self.assertEqual(atlas.getpixel((count%cols*w,count//cols*h)),(128,128,128))

    @unittest.skipUnless(MAPS.is_dir(), "Shipped client unavailable")
    def test_shipped_splat_tables_and_masks(self):
        for name, expected, slots in (
            ("Exile_Land", {"field_main_0": [35,80,110,95]}, [3,5,7]),
            ("Mountain_Beast", {"field01_6": [40,100,60,60], "field01_7": [40,100,100,30]},
             [12,14,16,17,19,21]),
        ):
            path = MAPS / name / name
            table = c.parse_r3m(path.with_suffix(".r3m").read_bytes())
            tex = c.parse_r3t(path.with_suffix(".r3t").read_bytes())
            uris = {i:str(i) for i in range(1,len(tex.textures)+1)}
            splats = c._terrain_records(table, [], uris, 0)["terrain_splat_materials"]
            self.assertEqual({k:v["uv_scales"] for k,v in splats.items()}, expected)
            self.assertEqual([int(r[f"l{i}_mask"]) for r in splats.values() for i in (1,2,3)], slots)
            for slot in slots:
                raw = tex.textures[slot-1].unlocked_dds
                png, real = c.transcode_dds_with_alpha_probe(raw, self.tmp / str(slot))
                self.assertTrue(real)
                with Image.open(png) as im, Image.open(io.BytesIO(raw)) as dds:
                    self.assertEqual(im.getchannel("A").tobytes(), dds.getchannel("A").tobytes())

    def test_glb_sampler_blend_modes_and_atlas_uv(self):
        materials = [mat("tile"), mat("clamp", 65536), mat("cut", mode=0x2001),
                     mat("add", mode=3, tint=0x80FFFFFF), mat("opaque", mode=0x2000)]
        groups = [BspMatGroup(8192, 1, i, i, 0, (0,0,0), (10,1,10), (0.,0.,0.), 1., 0)
                  for i in range(len(materials))]
        uv = [(0.,0.),(1.,0.),(1.,1.)]
        bsp = BspFile(39, [], 0, [(0.,0.,0.), (10.,0.,0.), (10.,0.,10.)], [(1.,)*4]*3,
                      uv, uv, [BspFace(3,0)], [0]*len(groups), [0,1,2], groups)
        out = self.tmp / "tiny.glb"
        stats = c.export_bsp_to_glb(bsp, out, r3m=R3mFile(1.1, materials), texture_uris={1:"a.png"},
                                    texture_has_alpha={1:True}, lightmap_atlas_grid=(2,1,72,40,1,4))
        model, blob = unpack_glb(out.read_bytes())
        by = {m["name"]:m for m in model["materials"]}
        self.assertEqual(stats["opaque_materials"], 3)
        self.assertEqual(stats["alpha_blend_materials"], 1)
        self.assertEqual(by["cut"]["alphaCutoff"], 8/255)
        self.assertEqual(by["add"]["alphaMode"], "BLEND")
        self.assertEqual(by["add"]["pbrMetallicRoughness"]["baseColorFactor"][3], 128/255)
        self.assertEqual(len(model["images"]), 1)
        for name, wrap in (("clamp",33071),("tile",10497)):
            i = by[name]["pbrMetallicRoughness"]["baseColorTexture"]["index"]
            sampler = model["samplers"][model["textures"][i]["sampler"]]
            self.assertEqual((sampler["wrapS"],sampler["wrapT"]), (wrap,wrap))
        ids = model["meshes"][0]["primitives"][0]["attributes"]
        for channel, dimensions in (("TEXCOORD_0",(1,1)), ("TEXCOORD_1",(144,40))):
            acc = model["accessors"][ids[channel]]
            offset = model["bufferViews"][acc["bufferView"]]["byteOffset"]
            values = struct.unpack_from("<6f", blob, offset)
            scaled = [round(v * dimensions[i%2],4) for i,v in enumerate(values)]
            self.assertEqual(scaled, [0,0,1,0,1,1] if channel.endswith("0") else [4.5,4.5,67.5,4.5,67.5,35.5])


if __name__ == "__main__":
    unittest.main()
