"""Focused stock Effect probe. Run via python -B .../tools/test_vfx.py."""
import contextlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

from PIL import Image, ImageChops

DROP = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(DROP / "tools"))
import convert_rf_assets as cra

CLIENT = cra.DEFAULT_CLIENT_ROOT


def border_count(img):
    w, h = img.size
    pixels = img.load()
    edges = [(x, y) for x in range(w) for y in (0, h - 1)]
    edges += [(x, y) for x in (0, w - 1) for y in range(1, h - 1)]
    return sum(max(pixels[p][:3]) * pixels[p][3] > 0 for p in edges)


class StockEffects(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.index = cra.RpkArchiveIndex.from_directory(CLIENT / "Effect")
        tmp = tempfile.TemporaryDirectory(prefix="vfx_test_")
        cls.addClassCleanup(tmp.cleanup)
        cls.output = Path(tmp.name)
        with contextlib.redirect_stdout(io.StringIO()):
            cls.records = cra.convert_vfx_presets(CLIENT, cls.output)

    def test_stock_pixels_and_borders(self):
        self.assertEqual(len(self.records), 18)
        before = changed = extracted = old_edges = new_edges = source_edges = 0
        for rec in self.records:
            t = self.index.read(rec["source_r3e"][:-1] + "t")
            count = struct.unpack_from("<I", t, 4)[0]
            self.assertEqual(rec["textures_extracted"], count)
            pos = 8 + 128 * count
            for slot in range(1, count + 1):
                size = struct.unpack_from("<I", t, pos)[0]
                pos += 4
                # Slice directly from the package, not the GLB or converter's slot table.
                from rf_asset_pipeline.binary_readers import inspect_dds
                _, dds = inspect_dds(t[pos:pos + size])
                pos += size
                src = Image.open(io.BytesIO(dds)).convert("RGBA")
                rel = Path("vfx/textures") / f"{rec['name'].replace('/', '_')}_t{slot:02d}.png"
                new = Image.open(self.output / rel).convert("RGBA")
                self.assertEqual(new.size, src.size)
                self.assertTrue(new.tobytes() == src.tobytes(), rec["name"])
                extracted += 1
                old = DROP.parent / "godot/assets/generated" / rel.with_suffix(".webp")
                if old.exists():
                    prev = Image.open(old).convert("RGBA")
                    before += 1
                    changed += bool(ImageChops.difference(prev, src).getbbox(alpha_only=False))
                    old_edges += border_count(prev)
                    new_edges += border_count(new)
                    source_edges += border_count(src)
                if rec["preset"] in {"FORCE_HOLY", "FORCE_FIRE"}:
                    self.assertEqual(border_count(src), 0)
                    self.assertEqual(src.getchannel("A").getextrema(), (255, 255))
            self.assertEqual(pos, len(t))
        self.assertEqual(extracted, 19)
        print(f"exact RGBA: {extracted}/{extracted}; old mismatches: {changed}/{before}; "
              f"nonblack*alpha perimeter texels source/old/new: {source_edges}/{old_edges}/{new_edges}")

    def test_raw_clocks_and_glb(self):
        for name, expected in {
            "hit_burst": [[0, 0], [0.5 / 6, 30 / 255], [1 / 6, 0]],
            "hit_wave": [[0, 1], [0.1, 100 / 255], [0.2, 50 / 255], [0.4, 0]],
        }.items():
            doc = json.loads((self.output / "vfx" / (name + ".vfx.json")).read_text())
            self.assertEqual(doc["alpha_keys_sec"], expected)
            scales = [[1, 1], [4, 7], [10, 10]]
            if name == "hit_wave":
                scales.append([13, 13])
            self.assertEqual(doc["scale_ranges"], scales)
            self.assertEqual(doc["billboard"], name == "hit_burst")
        for name, last in (("force_mcircle", 50), ("force_fire_circle", 50),
                           ("monsters/boss_born", 30), ("buff_shield", 20)):
            raw = (self.output / "vfx" / (name + ".glb")).read_bytes()
            length = struct.unpack_from("<I", raw, 12)[0]
            glb = json.loads(raw[20:20 + length])
            anim, = glb["animations"]
            self.assertEqual(anim["name"], "DefaultLoop")
            end = max(glb["accessors"][s["input"]]["max"][0] for s in anim["samplers"])
            self.assertAlmostEqual(end, last / 30)

    def test_entity_ids_from_shipped_table(self):
        table = (CLIENT / "Effect/EffectEntityList.spt").read_bytes()
        entries = {}
        for line in table.splitlines():
            fields = line.partition(b";")[0].split()
            if len(fields) < 2:
                continue
            try:
                ident = int(fields[0], 0)
            except ValueError:
                continue
            path = fields[1].lower().replace(b"\\", b"/").removeprefix(b"./effect/")
            entries.setdefault(ident, []).append(path)
        for ident, name in ((90, "force_fire_circle"), (175, "force_mcircle"),
                            (40072, "hit_burst"), (80031, "hit_wave"), (59067, "buff_shield")):
            rec, = [r for r in self.records if r["name"] == name]
            source = rec["effect"].get("particle", rec["source_r3e"])
            self.assertEqual(entries[ident], [source.encode("ascii")])
        self.assertFalse((self.output / "vfx/monster_vfx_map.json").exists())

    def test_reject_bad_material_and_script(self):
        key = cra.VFX_PRESETS["HIT_BURST"][1]
        read = self.index.read
        mat = bytearray(read(key[:-1] + "m"))
        struct.pack_into("<i", mat, 154, 0)
        spt = "skill_1/01_blow/dam/src/glow.spt"
        for path, replacement in (
            (key[:-1] + "m", bytes(mat)), (key[:-1] + "t", b""),
            (key, read(key) + b"x"), (spt, read(spt).replace(b"time_speed 6", b"time_speed 0")),
            (spt, read(spt).replace(b"cc.R3E", b"other.R3E")),
        ):
            with self.subTest(path=path), patch.object(cra.RpkArchiveIndex, "from_directory", return_value=self.index), \
                    patch.object(self.index, "read", side_effect=lambda p: replacement if p == path else read(p)):
                with self.assertRaises(ValueError):
                    cra.convert_vfx_presets(CLIENT, self.output / "bad", "HIT_BURST")
        self.assertFalse((self.output / "bad").exists())

    def test_runtime_contract_static_only(self):
        pool = (DROP / "godot/scripts/vfx/combat_vfx_pool.gd").read_text(encoding="utf-8")
        shader = (DROP / "godot/shaders/rf_vfx_circle_feather.gdshader").read_text(encoding="utf-8")
        self.assertIn("out_mats.append(smat)", pool)
        self.assertIn('set_shader_parameter("opacity", a)', pool)
        self.assertIn("opacity * edge_fade", shader)
        self.assertNotIn("luma_floor", shader)
        self.assertNotIn("StandardMaterial3D.new()", pool)
        self.assertNotIn("anim.loop_mode =", pool)
        self.assertIn('get_setting("synaptix/vfx/legacy_preview", false)', pool)


if __name__ == "__main__":
    unittest.main(verbosity=2)
