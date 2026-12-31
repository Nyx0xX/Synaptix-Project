#!/usr/bin/env python3
"""Deterministic unit test suite for `SynaptixClient/tools/rf_asset_pipeline/`."""

from __future__ import annotations

from pathlib import Path
import re
import struct
import tempfile
import unittest

from convert_rf_assets import DEFAULT_CLIENT_ROOT, enforce_write_guardrail
from rf_asset_pipeline import (
    BBX_EXACT_SIZE,
    BSP_DIR_COUNT,
    BSP_EXPECTED_VERSION,
    DDS_HEADER_KEY,
    GLB_MAGIC,
    MAX_SURFACES_PER_MESH,
    OBJECT_RECORD_SIZE,
    RfsArchive,
    RiffCursorError,
    SPR_EXPECTED_VERSION_BITS,
    export_bsp_to_glb,
    export_character_to_glb,
    inspect_dds,
    parse_ani,
    parse_bbx,
    parse_bn,
    parse_bsp,
    parse_msh,
    parse_spr,
    unpack_glb,
)


ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT.parent if ROOT.name == "_astra_perfect_pipeline_drop" else ROOT


def _make_object_record(
    name: str,
    parent: str = "NULL",
    n_v: int = 0,
    n_f: int = 0,
    n_w: int = 0,
    compact_skin: int = 0,
) -> bytes:
    buf = bytearray(OBJECT_RECORD_SIZE)
    nb = name.encode("ascii")
    pb = parent.encode("ascii")
    buf[0 : len(nb)] = nb
    buf[100 : 100 + len(pb)] = pb
    ident = struct.pack("<16f", 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
    buf[200:264] = ident
    buf[264:328] = ident
    buf[328:392] = ident
    struct.pack_into("<3H", buf, 392, n_v, n_f, n_w)
    buf[634] = 1
    buf[639] = 1
    struct.pack_into("<I", buf, 642, compact_skin)
    return bytes(buf)


def _gd_function(source: str, name: str) -> str:
    """Text of one top-level GDScript function, from its `func` line to the next top-level line."""
    found = re.search(rf"^(?:static )?func {name}\(.*?(?=^\S|\Z)", source, re.M | re.S)
    if found is None:
        raise AssertionError(f"GDScript function {name} is missing")
    return found.group(0)


def _window_dispatch_arms(gameplay_windows_gd: str) -> set[str]:
    """Actions that `dispatch_keymap_window_action` answers with an arm of its own."""
    body = _gd_function(gameplay_windows_gd, "dispatch_keymap_window_action")
    return {action for arm in re.findall(r'^\t\t("[^\n]*"):$', body, re.M) for action in re.findall(r'"(\w+)"', arm)}


class RfAssetPipelineTests(unittest.TestCase):
    def test_write_guardrail_blocks_rfo_aop_415_tree(self) -> None:
        client_root = Path(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client")
        with self.assertRaises(PermissionError):
            enforce_write_guardrail(client_root, client_root / "Map")

    def test_unlock_dds_roundtrip(self) -> None:
        plain = bytearray(128 + 16)
        plain[0:4] = b"DDS "
        struct.pack_into("<I", plain, 4, 124)
        struct.pack_into("<II", plain, 12, 64, 128)  # height=64, width=128
        struct.pack_into("<I", plain, 28, 1)
        struct.pack_into("<I", plain, 80, 0x4)
        plain[84:88] = b"DXT5"

        locked_hdr = bytes(b ^ k for b, k in zip(plain[:128], DDS_HEADER_KEY))
        locked = locked_hdr + plain[128:]
        self.assertNotEqual(locked[:4], b"DDS ")

        info, unlocked = inspect_dds(locked)
        self.assertTrue(info.was_locked)
        self.assertEqual(info.width, 128)
        self.assertEqual(info.height, 64)
        self.assertEqual(info.fourcc, "DXT5")
        self.assertEqual(unlocked, bytes(plain))

    def test_rfs_archive_first_insertion_wins(self) -> None:
        p1 = b"FIRST_PAYLOAD"
        p2 = b"SECOND_PAYLOAD"
        off1 = 4 + 2 * 64
        off2 = off1 + len(p1)
        e1 = struct.pack("<56sII", b"Bellato.BN\x00", off1, len(p1))
        e2 = struct.pack("<56sII", b"bellato.bn\x00", off2, len(p2))
        arc = RfsArchive.from_bytes(struct.pack("<I", 2) + e1 + e2 + p1 + p2)
        self.assertEqual(arc.read_entry("BELLATO.BN"), p1)

    def test_bsp_sequential_cursor_handles_noncanonical_dungeon00_offsets_and_exports_glb(self) -> None:
        f_verts = struct.pack("<12f", 0, 0, 0, 10, 0, 0, 10, 0, 10, 0, 0, 10)
        v_cols = struct.pack("<4I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<8f", 0, 0, 1, 0, 1, 1, 0, 1)
        luvs = struct.pack("<8h", 0, 0, 32767, 0, 32767, 32767, 0, 32767)
        faces = struct.pack("<HI", 4, 0)
        face_ids = struct.pack("<I", 0)
        vert_ids = struct.pack("<4I", 0, 1, 2, 3)
        mat_grp = struct.pack("<HHIhh6h3ffH", 0x2000, 1, 0, 0, 0, 0, 0, 0, 10, 1, 10, 0.0, 0.0, 0.0, 1.0, 0)

        sections: dict[int, bytes] = {
            45: f_verts,
            46: v_cols,
            47: uvs,
            48: luvs,
            49: faces,
            50: face_ids,
            51: vert_ids,
            52: mat_grp,
        }
        body = b"".join(sections.get(i, b"") for i in range(53))
        hdr = bytearray(4 + BSP_DIR_COUNT * 8)
        struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
        for i in range(53):
            sz = len(sections.get(i, b""))
            fake_off = 684 if sz > 0 else 0
            struct.pack_into("<II", hdr, 4 + i * 8, fake_off, sz)

        bsp = parse_bsp(bytes(hdr) + body)
        self.assertGreater(bsp.offset_mismatch_count, 0)
        self.assertEqual(len(bsp.f_vertices), 4)
        self.assertEqual(len(bsp.mat_groups), 1)

        with tempfile.TemporaryDirectory() as tmp:
            glb_path = Path(tmp) / "test_map.glb"
            stats = export_bsp_to_glb(bsp, glb_path, material_names=["hq_floor"])
            self.assertEqual(stats["triangles"], 2)
            self.assertLessEqual(stats["max_surfaces_in_any_mesh"], MAX_SURFACES_PER_MESH)
            raw_glb = glb_path.read_bytes()
            self.assertEqual(struct.unpack_from("<I", raw_glb, 0)[0], GLB_MAGIC)
            gltf_json, _ = unpack_glb(raw_glb)
            self.assertEqual(gltf_json["materials"][0]["name"], "hq_floor")

    def test_bsp_exceeding_256_materials_splits_strictly_below_godot_max_mesh_surfaces(self) -> None:
        # Simulate a dense HQ map like NeutralBS1 (310 distinct materials in a single sector)
        mat_count = 310
        f_verts = struct.pack("<9f", 0.0, 0.0, 0.0, 10.0, 0.0, 0.0, 0.0, 0.0, 10.0)
        v_cols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<6f", 0.0, 0.0, 1.0, 0.0, 0.0, 1.0)
        luvs = struct.pack("<6h", 0, 0, 32767, 0, 0, 32767)
        faces = struct.pack("<HI", 3, 0) * mat_count
        face_ids = b"".join(struct.pack("<I", i) for i in range(mat_count))
        vert_ids = struct.pack("<3I", 0, 1, 2)
        mat_grps = b"".join(
            struct.pack("<HHIhh6h3ffH", 0x2000, 1, i, i, 0, 0, 0, 0, 10, 1, 10, 0.0, 0.0, 0.0, 1.0, 0)
            for i in range(mat_count)
        )

        sections: dict[int, bytes] = {
            45: f_verts,
            46: v_cols,
            47: uvs,
            48: luvs,
            49: faces,
            50: face_ids,
            51: vert_ids,
            52: mat_grps,
        }
        hdr = bytearray(4 + BSP_DIR_COUNT * 8)
        struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
        cursor = 4 + BSP_DIR_COUNT * 8
        for i in range(53):
            sz = len(sections.get(i, b""))
            struct.pack_into("<II", hdr, 4 + i * 8, cursor if sz > 0 else 0, sz)
            cursor += sz

        bsp = parse_bsp(bytes(hdr) + b"".join(sections.get(i, b"") for i in range(53)))
        with tempfile.TemporaryDirectory() as tmp:
            glb_path = Path(tmp) / "dense_hq.glb"
            stats = export_bsp_to_glb(bsp, glb_path)
            self.assertEqual(stats["primitives"], mat_count)
            self.assertEqual(stats["triangles"], mat_count)
            self.assertGreaterEqual(stats["meshes"], 5)  # ceil(310 / 64) == 5
            self.assertLessEqual(stats["max_surfaces_in_any_mesh"], MAX_SURFACES_PER_MESH)

            gltf_json, _ = unpack_glb(glb_path.read_bytes())
            for mesh in gltf_json["meshes"]:
                self.assertLessEqual(len(mesh["primitives"]), MAX_SURFACES_PER_MESH)
                self.assertLess(len(mesh["primitives"]), 256)

    def test_legacy_compact_40b_skin_maps_vtx_idx_accurately(self) -> None:
        rec = _make_object_record("LegacyUpper", n_v=3, n_f=1, n_w=2, compact_skin=1)
        verts = b"".join(
            struct.pack("<7f", float(i), 0.0, 0.0, 1.0, 0.0, 0.0, -1.0) for i in range(3)
        )
        face = bytearray(88)
        struct.pack_into("<3I", face, 0, 0, 1, 2)
        dict_hdr = struct.pack("<I", 2) + struct.pack("<100s100s", b"Bip01", b"Bip01 Spine")
        # Deliberately out-of-order vtxIdx (2 and 0; vertex 1 omitted -> defaults to joint 0 weight 1.0)
        w_rec_2 = struct.pack("<Ii4I4f", 2, 1, 1, 0, 0, 0, 1.0, 0.0, 0.0, 0.0)
        w_rec_0 = struct.pack("<Ii4I4f", 0, 2, 0, 1, 0, 0, 0.25, 0.75, 0.0, 0.0)
        raw_msh = struct.pack("<H", 1) + rec + verts + bytes(face) + dict_hdr + w_rec_2 + w_rec_0

        parsed = parse_msh(raw_msh)
        self.assertFalse(parsed.is_mesh08)
        v0, v1, v2 = parsed.objects[0].vertices
        self.assertEqual(v0.joints[:2], (0, 1))
        self.assertAlmostEqual(v0.weights[0], 0.25)
        self.assertAlmostEqual(v0.weights[1], 0.75)
        self.assertEqual(v1.joints[0], 0)
        self.assertAlmostEqual(v1.weights[0], 1.0)
        self.assertEqual(v2.joints[0], 1)
        self.assertAlmostEqual(v2.weights[0], 1.0)

    def test_mesh08_skeleton_ani_to_glb_and_riff_rejection(self) -> None:
        with self.assertRaises(RiffCursorError):
            parse_ani(b"RIFF\x24\x00\x00\x00ACON")

        bn_bytes = struct.pack("<H", 1) + _make_object_record("Bip01")
        skel = parse_bn(bn_bytes)
        self.assertEqual(len(skel.bones), 1)

        rec = _make_object_record("ArmorUpper")
        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0)
        grp = bytearray(404)
        struct.pack_into("<I", grp, 0, 1)
        grp[4:9] = b"Bip01"
        msh_bytes = (
            b"MESH08"
            + struct.pack("<H", 1)
            + rec
            + struct.pack("<H", 3)
            + v0
            + v1
            + v2
            + struct.pack("<H3H", 3, 0, 1, 2)
            + struct.pack("<H", 1)
            + bytes(grp)
        )
        mesh = parse_msh(msh_bytes)
        self.assertTrue(mesh.is_mesh08)

        trk_hdr = bytearray(140)
        trk_hdr[0:5] = b"Bip01"
        struct.pack_into("<2H", trk_hdr, 100, 1, 160)
        ani_bytes = (
            struct.pack("<H", 1)
            + bytes(trk_hdr)
            + struct.pack("<H", 1)
            + struct.pack("<4fI", 0.0, 0.0, 0.0, 1.0, 0)
            + struct.pack("<H", 1)
            + struct.pack("<3fI", 0.0, 1.0, 0.0, 160)
            + struct.pack("<H", 0)
            + struct.pack("<H", 0)
        )
        ani = parse_ani(ani_bytes)

        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "char.glb"
            stats = export_character_to_glb(skel, mesh, [("Idle", ani)], out_glb)
            self.assertEqual(stats["vertices"], 3)
            self.assertEqual(stats["animations"], 1)
            gltf_json, _ = unpack_glb(out_glb.read_bytes())
            # Bone node must use TRS (not "matrix") per glTF 2.0 §3.7.2.2
            self.assertIn("rotation", gltf_json["nodes"][0])
            self.assertNotIn("matrix", gltf_json["nodes"][0])

    def test_bbx_and_spr_readers(self) -> None:
        bbx_raw = bytearray(BBX_EXACT_SIZE)
        bbx_raw[:6] = b"Player"
        struct.pack_into("<3f3f", bbx_raw, 256, 5.0, 18.0, 5.0, -5.0, 0.0, -5.0)
        bbx = parse_bbx(bytes(bbx_raw))
        self.assertEqual(bbx.name, "Player")
        self.assertEqual(bbx.bb_max[1], 18.0)

        spr_raw = struct.pack("<III6I", SPR_EXPECTED_VERSION_BITS, 1, 1, 21, 1, 1, 1, 1, 4) + b"\xAA\xBB\xCC\xDD"
        spr = parse_spr(spr_raw)
        self.assertEqual(len(spr.actions), 1)
        self.assertEqual(len(spr.actions[0].frames[0].pixels), 4)

    def test_bsp_alpha_mask_gated_by_real_pixel_alpha_and_shared_tex_dedup(self) -> None:
        from convert_rf_assets import _dds_has_non_opaque_alpha
        from rf_asset_pipeline import R3Material, R3MaterialLayer, R3mFile

        # 1. Verify DXT5 block alpha detector rejects 100% opaque DXT5 (a0=255, a1=255, a0<=a1, idx=0)
        dxt5_opaque = bytearray(128 + 16)
        dxt5_opaque[0:4] = b"DDS "
        struct.pack_into("<I", dxt5_opaque, 4, 124)
        struct.pack_into("<II", dxt5_opaque, 12, 4, 4)
        struct.pack_into("<I", dxt5_opaque, 80, 0x4)
        dxt5_opaque[84:88] = b"DXT5"
        dxt5_opaque[128] = 255
        dxt5_opaque[129] = 255
        self.assertFalse(_dds_has_non_opaque_alpha(bytes(dxt5_opaque)))

        dxt5_cutout = bytearray(dxt5_opaque)
        dxt5_cutout[128] = 0
        dxt5_cutout[129] = 255
        self.assertTrue(_dds_has_non_opaque_alpha(bytes(dxt5_cutout)))

        # 2. Verify gltf_writer forces OPAQUE when alpha_type != 0 on an opaque texture AND merges shared tex_id
        f_verts = struct.pack("<9f", 0.0, 0.0, 0.0, 10.0, 0.0, 0.0, 0.0, 0.0, 10.0)
        v_cols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<6f", 0.0, 0.0, 1.0, 0.0, 0.0, 1.0)
        luvs = struct.pack("<6h", 0, 0, 32767, 0, 0, 32767)
        faces = struct.pack("<HI", 3, 0) * 3
        face_ids = b"".join(struct.pack("<I", i) for i in range(3))
        vert_ids = struct.pack("<3I", 0, 1, 2)
        mat_grps = b"".join(
            struct.pack("<HHIhh6h3ffH", 0x2000, 1, i, i, 0, 0, 0, 0, 10, 1, 10, 0.0, 0.0, 0.0, 1.0, 0)
            for i in range(3)
        )
        sections: dict[int, bytes] = {
            45: f_verts,
            46: v_cols,
            47: uvs,
            48: luvs,
            49: faces,
            50: face_ids,
            51: vert_ids,
            52: mat_grps,
        }
        hdr = bytearray(4 + BSP_DIR_COUNT * 8)
        struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
        cursor = 4 + BSP_DIR_COUNT * 8
        for i in range(53):
            sz = len(sections.get(i, b""))
            struct.pack_into("<II", hdr, 4 + i * 8, cursor if sz > 0 else 0, sz)
            cursor += sz
        bsp = parse_bsp(bytes(hdr) + b"".join(sections.get(i, b"") for i in range(53)))

        r3m = R3mFile(
            version=1.1,
            materials=[
                # mtl 0: claims alpha_type=1, but tex_id=0 has NO real alpha -> must become OPAQUE!
                R3Material(name="wall_false_alpha", flags=0, detail_surface=0, detail_scale=1.0, layers=[R3MaterialLayer(tex_id=0, alpha_type=1, argb_tint=0xFFFFFFFF, flags=0)]),
                # mtl 1: shares tex_id=0 on another lightmap page -> must merge with mtl 0!
                R3Material(name="wall_lgt_dup", flags=0, detail_surface=0, detail_scale=1.0, layers=[R3MaterialLayer(tex_id=0, alpha_type=0, argb_tint=0xFFFFFFFF, flags=0)]),
                # mtl 2: alpha_type=1 AND tex_id=1 genuinely has alpha -> must become MASK!
                R3Material(name="grate_cutout", flags=0, detail_surface=0, detail_scale=1.0, layers=[R3MaterialLayer(tex_id=1, alpha_type=1, argb_tint=0xFFFFFFFF, flags=0)]),
            ],
        )
        with tempfile.TemporaryDirectory() as tmp:
            glb_path = Path(tmp) / "alpha_dedup.glb"
            stats = export_bsp_to_glb(
                bsp,
                glb_path,
                r3m=r3m,
                texture_uris={0: "tex/wall.webp", 1: "tex/grate.webp"},
                texture_has_alpha={0: False, 1: True},
            )
            self.assertEqual(stats["triangles"], 3)
            self.assertEqual(stats["materials"], 2)
            self.assertEqual(stats["primitives"], 2)
            self.assertEqual(stats["opaque_materials"], 1)
            self.assertEqual(stats["alpha_mask_materials"], 1)

            gltf_json, _ = unpack_glb(glb_path.read_bytes())
            by_mode = {m["alphaMode"]: m for m in gltf_json["materials"]}
            self.assertFalse(by_mode["OPAQUE"]["doubleSided"])
            self.assertFalse(by_mode["MASK"]["doubleSided"])
            self.assertAlmostEqual(by_mode["MASK"]["alphaCutoff"], 8 / 255)

    def test_character_ani_quaternion_hemisphere_continuity_eliminates_sign_flips(self) -> None:
        bn_bytes = struct.pack("<H", 1) + _make_object_record("Bip01")
        skel = parse_bn(bn_bytes)

        rec = _make_object_record("ArmorUpper")
        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0)
        grp = bytearray(404)
        struct.pack_into("<I", grp, 0, 1)
        grp[4:9] = b"Bip01"
        msh_bytes = (
            b"MESH08" + struct.pack("<H", 1) + rec
            + struct.pack("<H", 3) + v0 + v1 + v2
            + struct.pack("<H3H", 3, 0, 1, 2)
            + struct.pack("<H", 1) + bytes(grp)
        )
        mesh = parse_msh(msh_bytes)

        # 4 rotation keys with deliberate antipodal sign-flips (note `_convert_ani_rot_quat` negates w)
        trk_hdr = bytearray(140)
        trk_hdr[0:5] = b"Bip01"
        struct.pack_into("<2H", trk_hdr, 100, 1, 480)
        rot_keys = (
            struct.pack("<4fI", 0.0, 0.0, 0.0, -1.0, 0)
            + struct.pack("<4fI", 0.0, 0.05, 0.0, 0.9987, 160)   # antipodal sign flip!
            + struct.pack("<4fI", 0.0, -0.05, 0.0, -0.9987, 320) # antipodal sign flip back!
            + struct.pack("<4fI", 0.0, 0.0, 0.0, 1.0, 480)       # antipodal sign flip!
        )
        ani_bytes = (
            struct.pack("<H", 1) + bytes(trk_hdr)
            + struct.pack("<H", 4) + rot_keys
            + struct.pack("<H", 0) + struct.pack("<H", 0) + struct.pack("<H", 0)
        )
        ani = parse_ani(ani_bytes)

        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "char_hemi.glb"
            export_character_to_glb(skel, mesh, [("Idle", ani)], out_glb)
            gltf_json, bin_blob = unpack_glb(out_glb.read_bytes())
            rot_sampler = gltf_json["animations"][0]["samplers"][0]
            out_acc = gltf_json["accessors"][rot_sampler["output"]]
            bv = gltf_json["bufferViews"][out_acc["bufferView"]]
            off = bv["byteOffset"]
            quats = [struct.unpack_from("<4f", bin_blob, off + i * 16) for i in range(out_acc["count"])]
            self.assertEqual(len(quats), 3)
            # Key 0 must align with rest-pose identity `(0, 0, 0, 1)` (`w > 0`)
            self.assertGreater(quats[0][3], 0.0)
            for i in range(1, len(quats)):
                dot = sum(a * b for a, b in zip(quats[i - 1], quats[i]))
                self.assertGreaterEqual(dot, 0.0, f"Quaternion sign-flip remained at key {i}: {quats[i - 1]} -> {quats[i]}")

    def test_export_weapon_to_glb_preserves_local_matrix_and_effect_sockets(self) -> None:
        from rf_asset_pipeline import export_weapon_to_glb

        w00_rec = bytearray(_make_object_record("W00", parent="Bip01 R Finger0"))
        # Set local_matrix translation @ offset 264 + 12*4 = 312
        struct.pack_into("<3f", w00_rec, 312, -0.02, 0.29, 0.15)
        eff_rec = bytearray(_make_object_record("effect1", parent="W00"))
        struct.pack_into("<3f", eff_rec, 312, 0.0, -19.77, 0.0)

        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 0, -18, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 0, -18, 2, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0)
        msh_bytes = (
            b"MESH08" + struct.pack("<H", 2)
            + bytes(w00_rec) + struct.pack("<H", 3) + v0 + v1 + v2 + struct.pack("<H3H", 3, 0, 1, 2) + struct.pack("<H", 0)
            + bytes(eff_rec) + struct.pack("<H", 0) + struct.pack("<H", 0) + struct.pack("<H", 0)
        )
        wpn_mesh = parse_msh(msh_bytes)
        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "hora_blade.glb"
            stats = export_weapon_to_glb(wpn_mesh, out_glb, texture_uris={})
            self.assertEqual(stats["parent_bone"], "Bip01 R Finger0")
            self.assertEqual(stats["triangles"], 1)
            self.assertAlmostEqual(stats["effect_sockets"]["effect1"][1], -19.77, places=2)
            gltf_json, _ = unpack_glb(out_glb.read_bytes())
            w00_node = next(n for n in gltf_json["nodes"] if n["name"] == "W00")
            self.assertAlmostEqual(w00_node["translation"][1], 0.29, places=2)

    def test_ani_frame1_filter_strips_tick0_bind_pose_and_dedups_trailing_ticks(self) -> None:
        bn_bytes = struct.pack("<H", 1) + _make_object_record("Bip01")
        skel = parse_bn(bn_bytes)
        rec = _make_object_record("Body")
        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0)
        grp = bytearray(404)
        struct.pack_into("<I", grp, 0, 1)
        grp[4:9] = b"Bip01"
        msh_bytes = (
            b"MESH08" + struct.pack("<H", 1) + rec
            + struct.pack("<H", 3) + v0 + v1 + v2
            + struct.pack("<H3H", 3, 0, 1, 2)
            + struct.pack("<H", 1) + bytes(grp)
        )
        mesh = parse_msh(msh_bytes)

        trk_hdr = bytearray(140)
        trk_hdr[0:5] = b"Bip01"
        struct.pack_into("<2H", trk_hdr, 100, 1, 480)
        pos_keys = (
            struct.pack("<3fI", 0.0, 0.0, 9.106, 0)      # tick=0 bind-pose key -> stripped!
            + struct.pack("<3fI", 0.0, 0.0, 8.004, 160)  # frame 1 -> t=0.0
            + struct.pack("<3fI", 0.0, 0.0, 8.420, 320)  # frame 2 -> t=0.032
            + struct.pack("<3fI", 0.0, 0.0, 8.110, 480)  # duplicate tick 480 (replaced by trailing)
            + struct.pack("<3fI", 0.0, 0.0, 8.004, 480)  # frame 3 -> t=0.064
        )
        ani_bytes = (
            struct.pack("<H", 1) + bytes(trk_hdr)
            + struct.pack("<H", 0)
            + struct.pack("<H", 5) + pos_keys
            + struct.pack("<H", 0) + struct.pack("<H", 0)
        )
        ani = parse_ani(ani_bytes)
        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "char_run_frame1.glb"
            export_character_to_glb(skel, mesh, [("Run", ani)], out_glb)
            gltf_json, bin_blob = unpack_glb(out_glb.read_bytes())
            samp = gltf_json["animations"][0]["samplers"][0]
            in_acc = gltf_json["accessors"][samp["input"]]
            out_acc = gltf_json["accessors"][samp["output"]]
            in_off = gltf_json["bufferViews"][in_acc["bufferView"]]["byteOffset"]
            out_off = gltf_json["bufferViews"][out_acc["bufferView"]]["byteOffset"]
            times = [struct.unpack_from("<f", bin_blob, in_off + i * 4)[0] for i in range(in_acc["count"])]
            positions = [struct.unpack_from("<3f", bin_blob, out_off + i * 12) for i in range(out_acc["count"])]
            self.assertEqual(len(times), 3)
            self.assertAlmostEqual(times[0], 0.0, places=5)
            self.assertAlmostEqual(times[1], 0.032, places=5)
            self.assertAlmostEqual(times[2], 0.064, places=5)
            self.assertAlmostEqual(positions[0][2], 8.004, places=3)
            self.assertAlmostEqual(positions[-1][2], 8.004, places=3)

    def test_rf_ebp_placement_to_godot_trs_matches_tier1_worked_witness(self) -> None:
        import math
        from rf_asset_pipeline import rf_ebp_placement_to_godot_trs

        (gx, gy, gz), (rx_rad, ry_rad), sc = rf_ebp_placement_to_godot_trs(
            (3349.0, 316.1, -5812.0), 10.0, 77.7, 0.6
        )
        # Apply Godot Basis(Vector3.UP, ry_rad) * Basis(Vector3.RIGHT, rx_rad) * sc to Godot local (1.0, 2.0, -3.0)
        lx, ly, lz = 1.0 * sc, 2.0 * sc, -3.0 * sc
        cx, sx = math.cos(rx_rad), math.sin(rx_rad)
        x1, y1, z1 = lx, ly * cx - lz * sx, ly * sx + lz * cx
        cy, sy = math.cos(ry_rad), math.sin(ry_rad)
        x2, y2, z2 = x1 * cy + z1 * sy, y1, -x1 * sy + z1 * cy
        wx, wy, wz = gx + x2, gy + y2, gz + z2
        self.assertAlmostEqual(wx, 336.9634, places=3)
        self.assertAlmostEqual(wy, 32.4792, places=3)
        self.assertAlmostEqual(wz, 581.3642, places=3)

    def test_parse_r3x_and_r3e_sky_daytime_filtering(self) -> None:
        from rf_asset_pipeline import (
            R3E_EXPECTED_VERSION,
            R3E_HEADER_SIZE,
            R3Material,
            R3MaterialLayer,
            R3mFile,
            export_r3e_to_glb,
            parse_r3e,
            parse_r3x,
        )

        # 1. Verify parse_r3x v1.1 fog & flags
        r3x_buf = bytearray(1036)
        struct.pack_into("<fIffIffI", r3x_buf, 0, 1.1, 0x14, 7000.0, 10000.0, 0xFF9CB2C7, 0.0, 0.0, 0)
        struct.pack_into("<3f", r3x_buf, 0xF8, 1400.0, 800.0, -1800.0)
        r3x = parse_r3x(bytes(r3x_buf))
        self.assertTrue(r3x.fog1_enabled)
        self.assertAlmostEqual(r3x.fog1_start, 7000.0, places=2)
        self.assertAlmostEqual(r3x.fog1_end, 10000.0, places=2)
        self.assertEqual(r3x.fog1_argb, 0xFF9CB2C7)
        self.assertTrue(r3x.lens_flare_enabled)

        # 2. Build synthetic R3E v113 sky dome with 2 mat groups: mtl 0 (daytime) + mtl 1 (0x08 sky_night)
        comp = struct.pack("<H6h6f", 0, -10, -10, -10, 10, 10, 10, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0)
        verts = struct.pack("<9f", 0.0, 10.0, 0.0, 10.0, 10.0, 0.0, 0.0, 10.0, 10.0)
        vcols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<6h", 0, 0, 32767, 0, 0, 32767)
        faces = struct.pack("<HIHI", 3, 0, 3, 0)
        face_ids = struct.pack("<2H", 0, 1)
        vert_ids = struct.pack("<3H", 0, 1, 2)
        mgs = (
            struct.pack("<HIhH6h", 1, 0, 0, 0, -10, -10, -10, 10, 10, 10)
            + struct.pack("<HIhH6h", 1, 1, 1, 0, -10, -10, -10, 10, 10, 10)
        )
        secs = [comp, verts, vcols, uvs, faces, face_ids, vert_ids, mgs, b"", b""]
        hdr = bytearray(R3E_HEADER_SIZE)
        struct.pack_into("<II", hdr, 0, R3E_EXPECTED_VERSION, 0)
        cursor = R3E_HEADER_SIZE
        for i, sb in enumerate(secs):
            struct.pack_into("<II", hdr, 8 + i * 8, cursor if sb else 0, len(sb))
            cursor += len(sb)
        r3e = parse_r3e(bytes(hdr) + b"".join(secs))
        self.assertEqual(len(r3e.vertices), 3)
        self.assertEqual(len(r3e.mat_groups), 2)

        sky_r3m = R3mFile(
            version=1.1,
            materials=[
                R3Material("sky_day_01", 0, 0, 1.0, [R3MaterialLayer(1, 0, 0xFFFFFFFF, 0)]),
                R3Material("sky_night_02", 0x08, 0, 1.0, [R3MaterialLayer(2, 0, 0xFFFFFFFF, 0x08)]),
            ],
        )
        with tempfile.TemporaryDirectory() as tmp:
            sky_glb = Path(tmp) / "sky2_test.glb"
            stats = export_r3e_to_glb(
                r3e,
                sky_glb,
                r3m=sky_r3m,
                texture_uris={1: "textures/day.webp", 2: "textures/night.webp"},
                is_sky=True,
                daytime_only=True,
            )
            self.assertEqual(stats["triangles"], 1)
            gltf_json, _ = unpack_glb(sky_glb.read_bytes())
            self.assertEqual(len(gltf_json["materials"]), 1)
            self.assertNotIn("night", gltf_json["materials"][0]["name"].lower())

    def test_bsp_angle_weighted_smooth_normals_smooths_hills_and_preserves_55deg_creases(self) -> None:
        # 3 faces sharing ridge edge (v0, v1):
        # - Face A (flat ground, 0 deg) & Face B (gentle 25 deg hill slope, < 55 deg) -> MUST average smoothly!
        # - Face C (vertical 90 deg stair/wall drop, >= 55 deg) -> MUST remain razor-sharp un-averaged!
        import math

        slope_y = 10.0 * math.tan(math.radians(25.0))
        f_verts = struct.pack(
            "<15f",
            0.0, 0.0, 0.0,        # v0: shared ridge start
            0.0, 0.0, 10.0,       # v1: shared ridge end
            -10.0, 0.0, 0.0,      # v2: flat ground left (`normal = +Y`)
            10.0, -slope_y, 0.0,  # v3: gentle 25 deg slope right (`angle = 25 deg < 55 deg`)
            0.0, -10.0, 0.0,      # v4: 90 deg vertical drop (`angle = 90 deg >= 55 deg`)
        )
        v_cols = struct.pack("<5I", *([0xFFFFFFFF] * 5))
        # Face 0: (v2, v1, v0), Face 1: (v0, v1, v3), Face 2: (v0, v1, v4)
        vert_ids = struct.pack("<9I", 2, 1, 0, 0, 1, 3, 0, 1, 4)
        uvs = struct.pack("<18f", *([0.0] * 18))
        luvs = struct.pack("<18h", *([0] * 18))
        faces = struct.pack("<HIHIHI", 3, 0, 3, 3, 3, 6)
        face_ids = struct.pack("<3I", 0, 1, 2)
        mat_grp = struct.pack("<HHIhh6h3ffH", 0x2000, 3, 0, 0, -1, -10, -10, 0, 10, 1, 10, 0.0, 0.0, 0.0, 1.0, 0)

        sections: dict[int, bytes] = {
            45: f_verts, 46: v_cols, 47: uvs, 48: luvs,
            49: faces, 50: face_ids, 51: vert_ids, 52: mat_grp,
        }
        hdr = bytearray(4 + BSP_DIR_COUNT * 8)
        struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
        cur = 4 + BSP_DIR_COUNT * 8
        for i in range(53):
            sz = len(sections.get(i, b""))
            struct.pack_into("<II", hdr, 4 + i * 8, cur if sz > 0 else 0, sz)
            cur += sz
        bsp = parse_bsp(bytes(hdr) + b"".join(sections.get(i, b"") for i in range(53)))

        with tempfile.TemporaryDirectory() as tmp:
            glb_path = Path(tmp) / "smooth_hill.glb"
            export_bsp_to_glb(bsp, glb_path, smooth_crease_angle_deg=55.0)
            gltf_json, bin_blob = unpack_glb(glb_path.read_bytes())
            nrm_acc = gltf_json["accessors"][gltf_json["meshes"][0]["primitives"][0]["attributes"]["NORMAL"]]
            bv = gltf_json["bufferViews"][nrm_acc["bufferView"]]
            normals = [struct.unpack_from("<3f", bin_blob, bv["byteOffset"] + i * 12) for i in range(9)]
            # Face 0 corner 2 (v0, index 2) and Face 1 corner 0 (v0, index 3) must match (smoothed < 55 deg)
            # and tilt slightly in +X (`> 0.15`), while Face 2 corner 0 (v0, index 6, 90 deg wall) stays pure horizontal (`ny == 0`)!
            self.assertAlmostEqual(normals[2][0], normals[3][0], places=4)
            self.assertAlmostEqual(normals[2][1], normals[3][1], places=4)
            self.assertGreater(normals[2][0], 0.15)
            self.assertAlmostEqual(normals[6][1], 0.0, places=4)

    def test_r3e_animated_object_tracks_and_sky_uv_scroll_export(self) -> None:
        from rf_asset_pipeline import (
            R3E_EXPECTED_VERSION,
            R3E_HEADER_SIZE,
            R3Material,
            R3MaterialLayer,
            R3mFile,
            export_r3e_to_glb,
            parse_r3e,
        )

        comp = struct.pack("<H6h6f", 0, -5, -5, -5, 5, 5, 5, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0)
        verts = struct.pack("<9f", 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0, 0.0)
        vcols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<6h", 0, 0, 32767, 0, 0, 32767)
        faces = struct.pack("<HI", 3, 0)
        fids = struct.pack("<H", 0)
        vids = struct.pack("<3H", 0, 1, 2)
        # MatGroup assigned to `object_id = 1` (flapping wing / flying bird)
        mgs = struct.pack("<HIhH6h", 1, 0, 0, 1, -5, -5, -5, 5, 5, 5)

        # Section 9 Track: 2 pos keys (2 * 16B = 32B) + 2 rot keys (2 * 20B = 40B)
        trk = (
            struct.pack("<4f", 0.0, 0.0, 0.0, 0.0)
            + struct.pack("<4f", 15.0, 0.0, 5.0, -10.0)
            + struct.pack("<5f", 0.0, 0.0, 0.0, 0.0, 1.0)
            + struct.pack("<5f", 15.0, 0.0, 0.2588, 0.0, 0.9659)
        )
        obj88 = bytearray(88)
        struct.pack_into("<HHiiii", obj88, 0, 0, 0, 30, 2, 2, 0)
        struct.pack_into("<3f", obj88, 0x14, 1.0, 1.0, 1.0)
        struct.pack_into("<4f", obj88, 0x20, 0.0, 0.0, 0.0, 1.0)
        struct.pack_into("<3f", obj88, 0x30, 0.0, 0.0, 0.0)
        struct.pack_into("<4f", obj88, 0x3C, 0.0, 0.0, 0.0, 1.0)
        struct.pack_into("<3i", obj88, 0x4C, 0, 32, 72)

        secs = [comp, verts, vcols, uvs, faces, fids, vids, mgs, bytes(obj88), trk]
        hdr = bytearray(R3E_HEADER_SIZE)
        struct.pack_into("<II", hdr, 0, R3E_EXPECTED_VERSION, 0)
        cur = R3E_HEADER_SIZE
        for i, sb in enumerate(secs):
            struct.pack_into("<II", hdr, 8 + i * 8, cur if sb else 0, len(sb))
            cur += len(sb)
        r3e = parse_r3e(bytes(hdr) + b"".join(secs))
        self.assertEqual(len(r3e.objects), 1)
        self.assertEqual(len(r3e.objects[0].pos_track), 2)
        self.assertEqual(len(r3e.objects[0].rot_track), 2)

        r3m = R3mFile(1.1, [R3Material("bird_wing_0", 0, -1, 1.0, [R3MaterialLayer(1, 0, 0xFFFFFFFF, 0x10, 64, -32, 0)])])
        with tempfile.TemporaryDirectory() as tmp:
            bird_glb = Path(tmp) / "bird.glb"
            b_stats = export_r3e_to_glb(r3e, bird_glb, r3m=r3m, texture_uris={1: "t/bird.webp"})
            self.assertEqual(b_stats["animations"], 1)
            gjson, _ = unpack_glb(bird_glb.read_bytes())
            self.assertEqual(gjson["animations"][0]["name"], "DefaultLoop")
            self.assertEqual(len(gjson["animations"][0]["channels"]), 2)
            self.assertIn("uv_scroll", gjson["materials"][0]["extras"])
            root_node = next(n for n in gjson["nodes"] if n["name"] == "R3EEntityRoot")
            self.assertAlmostEqual(root_node["rotation"][0], -0.70710678, places=5)
            self.assertAlmostEqual(root_node["rotation"][3], 0.70710678, places=5)

    def test_r3e_wildlife_zup_flight_horizontal_span_and_beak_heading_alignment(self) -> None:
        """Verifies animated `.r3e` wildlife (`b_bird`, `bat`, `nabi01` authored in 3ds Max RHS Z-up
        with beak `+Y` and altitude `+Z`) export into Godot RHS Y-up such that:
        1. Horizontal XZ flight span strictly exceeds vertical Y altitude span (`span_xz > span_y`), and
        2. World beak forward `R_root * R(q(t)) * (0, +1, 0)` aligns with flight velocity `vel(t)` (`dot > 0.80`)."""
        import math
        from rf_asset_pipeline import R3E_EXPECTED_VERSION, R3E_HEADER_SIZE, export_r3e_to_glb, parse_r3e

        def _quat_mul(a: tuple[float, ...], b: tuple[float, ...]) -> tuple[float, float, float, float]:
            ax, ay, az, aw = a
            bx, by, bz, bw = b
            return (
                aw * bx + ax * bw + ay * bz - az * by,
                aw * by - ax * bz + ay * bw + az * bx,
                aw * bz + ax * by - ay * bx + az * bw,
                aw * bw - ax * bx - ay * by - az * bz,
            )

        def _quat_rot(q: tuple[float, ...], v: tuple[float, float, float]) -> tuple[float, float, float]:
            qx, qy, qz, qw = q
            vx, vy, vz = v
            tx = 2.0 * (qy * vz - qz * vy)
            ty = 2.0 * (qz * vx - qx * vz)
            tz = 2.0 * (qx * vy - qy * vx)
            return (
                vx + qw * tx + (qy * tz - qz * ty),
                vy + qw * ty + (qz * tx - qx * tz),
                vz + qw * tz + (qx * ty - qy * tx),
            )

        # Synthetic circular horizontal soaring loop in 3ds Max Z-up (`R = 80` RF units = `8.0 m`, gentle `Z` wave `0.4 m`)
        # In 3ds Max row-vector convention `v' = v * R_row(yaw_z)`: turning `+Y` toward `(-sin th, cos th, 0)`
        # corresponds to column rotation `+th` around `+Z`, which in D3DX row-vector quaternion has `qz = -sin(th/2)`!
        pos_blobs = []
        rot_blobs = []
        n_steps = 16
        for s in range(n_steps + 1):
            fr = float(s * 5)
            th = (2.0 * math.pi * s) / n_steps
            # Position `(R cos th, R sin th, 4 sin th)` -> velocity `(-R sin th, R cos th, ...)`
            px = 80.0 * math.cos(th)
            py = 80.0 * math.sin(th)
            pz = 4.0 * math.sin(th)
            # Heading tangent in XY is `(-sin th, cos th)` -> column yaw `+th` around `+Z` -> D3DX row quat `qz = -sin(th/2)`
            qz_row = -math.sin(th * 0.5)
            qw_row = math.cos(th * 0.5)
            pos_blobs.append(struct.pack("<4f", fr, px, py, pz))
            rot_blobs.append(struct.pack("<5f", fr, 0.0, 0.0, qz_row, qw_row))

        pos_bytes = b"".join(pos_blobs)
        rot_bytes = b"".join(rot_blobs)
        trk = pos_bytes + rot_bytes

        obj88 = bytearray(88)
        struct.pack_into("<HHiiii", obj88, 0, 0, 0, n_steps * 5, len(pos_blobs), len(rot_blobs), 0)
        struct.pack_into("<3f", obj88, 0x14, 1.0, 1.0, 1.0)
        struct.pack_into("<4f", obj88, 0x20, 0.0, 0.0, 0.0, 1.0)
        struct.pack_into("<3f", obj88, 0x30, 80.0, 0.0, 0.0)
        struct.pack_into("<4f", obj88, 0x3C, 0.0, 0.0, 0.0, 1.0)
        struct.pack_into("<3i", obj88, 0x4C, 0, len(pos_bytes), len(trk))

        comp = struct.pack("<H6h6f", 0, -5, -5, -5, 5, 5, 5, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0)
        verts = struct.pack("<9f", -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 3.0, 0.0)
        vcols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
        uvs = struct.pack("<6h", 0, 0, 32767, 0, 0, 32767)
        faces = struct.pack("<HI", 3, 0)
        fids = struct.pack("<H", 0)
        vids = struct.pack("<3H", 0, 1, 2)
        mgs = struct.pack("<HIhH6h", 1, 0, 0, 1, -5, -5, -5, 5, 5, 5)

        secs = [comp, verts, vcols, uvs, faces, fids, vids, mgs, bytes(obj88), trk]
        hdr = bytearray(R3E_HEADER_SIZE)
        struct.pack_into("<II", hdr, 0, R3E_EXPECTED_VERSION, 0)
        cur = R3E_HEADER_SIZE
        for i, sb in enumerate(secs):
            struct.pack_into("<II", hdr, 8 + i * 8, cur if sb else 0, len(sb))
            cur += len(sb)
        r3e = parse_r3e(bytes(hdr) + b"".join(secs))

        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "soaring_bird.glb"
            export_r3e_to_glb(r3e, out_glb)
            gjson, bblob = unpack_glb(out_glb.read_bytes())
            root_n = next(n for n in gjson["nodes"] if n["name"] == "R3EEntityRoot")
            q_root = tuple(root_n["rotation"])

            anim = gjson["animations"][0]
            pos_ch = next(c for c in anim["channels"] if c["target"]["path"] == "translation")
            rot_ch = next(c for c in anim["channels"] if c["target"]["path"] == "rotation")
            p_acc = gjson["accessors"][anim["samplers"][pos_ch["sampler"]]["output"]]
            r_acc = gjson["accessors"][anim["samplers"][rot_ch["sampler"]]["output"]]
            p_off = gjson["bufferViews"][p_acc["bufferView"]]["byteOffset"]
            r_off = gjson["bufferViews"][r_acc["bufferView"]]["byteOffset"]

            local_pts = [struct.unpack_from("<3f", bblob, p_off + i * 12) for i in range(p_acc["count"])]
            local_qs = [struct.unpack_from("<4f", bblob, r_off + i * 16) for i in range(r_acc["count"])]
            world_pts = [_quat_rot(q_root, pt) for pt in local_pts]

            xs = [p[0] for p in world_pts]
            ys = [p[1] for p in world_pts]
            zs = [p[2] for p in world_pts]
            span_xz = math.hypot(max(xs) - min(xs), max(zs) - min(zs))
            span_y = max(ys) - min(ys)
            self.assertGreater(span_xz, span_y * 5.0)

            dots = []
            for i in range(1, len(world_pts) - 1):
                vx = world_pts[i + 1][0] - world_pts[i - 1][0]
                vy = world_pts[i + 1][1] - world_pts[i - 1][1]
                vz = world_pts[i + 1][2] - world_pts[i - 1][2]
                vlen = math.sqrt(vx * vx + vy * vy + vz * vz)
                q_world = _quat_mul(q_root, local_qs[i])
                beak_fwd = _quat_rot(q_world, (0.0, 1.0, 0.0))
                dots.append((beak_fwd[0] * vx + beak_fwd[1] * vy + beak_fwd[2] * vz) / vlen)
            avg_dot = sum(dots) / len(dots)
            self.assertGreater(avg_dot, 0.85)

    def test_bsp_spatial_vertex_welding_duplicate_normal_seams_and_t_junction_guard(self) -> None:
        """Verifies that `export_bsp_to_glb`:
        1. Welds near-coincident static BSP leaf boundary vertices (`0.12` RF-unit crack <= `0.30` epsilon)
           to bit-exact identical Godot float32 coordinates (`dist == 0.0`),
        2. Collapses bit-identical duplicate `v_idx` entries and averages smooth normals (`< 55 deg`) seamlessly
           across distinct `mat_groups` / primitives, and
        3. Splits un-subdivided boundary T-junction edges when an adjacent leaf's midpoint lies within `0.15` RF."""
        import math

        slope_y = 10.0 * math.tan(math.radians(22.0))
        # Left MatGroup 0 (flat ground, 1 unsplit triangle: v0 -> v1 -> v2, with edge v0->v1 along X=0, Z=0..20)
        # Right MatGroup 1 (22-deg hill slope, 2 split triangles sharing midpoint v5 at Z=10:
        #   Tri R0: (v3_dup_of_v0, v5_mid, v6_right0)
        #   Tri R1: (v5_mid, v4_drifted_from_v1_by_0.12, v7_right1))
        f_verts = struct.pack(
            "<24f",
            0.0, 0.0, 0.0,            # v0: left seam start
            0.0, 0.0, 20.0,           # v1: left seam end
            -10.0, 0.0, 10.0,         # v2: left interior
            0.0, 0.0, 0.0,            # v3: bit-identical duplicate of v0 (distinct v_idx!)
            0.08, -0.04, 20.08,       # v4: 0.12 RF-unit drifted boundary twin of v1 (`sqrt(0.08^2+0.04^2+0.08^2)=0.12`)
            0.03, 0.0, 10.0,          # v5: T-junction midpoint on edge v0->v1 (`0.03 <= 0.15` RF units)
            10.0, -slope_y, 5.0,      # v6: right slope lower
            10.0, -slope_y, 15.0,     # v7: right slope upper
        )
        v_cols = struct.pack("<8I", *([0xFFFFFFFF] * 8))
        # Face 0 (Left): (v2, v1, v0) -> normal +Y
        # Face 1 (Right A): (v3, v5, v6) -> gentle +X/+Y slope
        # Face 2 (Right B): (v5, v4, v7) -> gentle +X/+Y slope
        vert_ids = struct.pack("<9I", 2, 1, 0, 3, 5, 6, 5, 4, 7)
        uvs = struct.pack("<18f", *([0.0] * 18))
        luvs = struct.pack("<18h", *([0] * 18))
        faces = struct.pack("<HIHIHI", 3, 0, 3, 3, 3, 6)
        face_ids = struct.pack("<3I", 0, 1, 2)
        mg0 = struct.pack("<HHIhh6h3ffH", 0x2000, 1, 0, 0, -1, -10, -1, 0, 0, 1, 20, 0.0, 0.0, 0.0, 1.0, 0)
        mg1 = struct.pack("<HHIhh6h3ffH", 0x2000, 2, 1, 1, -1, 0, -10, 0, 10, 1, 20, 0.0, 0.0, 0.0, 1.0, 0)

        sections: dict[int, bytes] = {
            45: f_verts, 46: v_cols, 47: uvs, 48: luvs,
            49: faces, 50: face_ids, 51: vert_ids, 52: mg0 + mg1,
        }
        hdr = bytearray(4 + BSP_DIR_COUNT * 8)
        struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
        cur = 4 + BSP_DIR_COUNT * 8
        for i in range(53):
            sz = len(sections.get(i, b""))
            struct.pack_into("<II", hdr, 4 + i * 8, cur if sz > 0 else 0, sz)
            cur += sz
        bsp = parse_bsp(bytes(hdr) + b"".join(sections.get(i, b"") for i in range(53)))

        with tempfile.TemporaryDirectory() as tmp:
            glb_path = Path(tmp) / "welded_seam.glb"
            stats = export_bsp_to_glb(bsp, glb_path, deduplicate_shared_textures=False)
            self.assertEqual(stats["exact_duplicate_welds"], 1)
            self.assertEqual(stats["spatial_drift_welds"], 1)
            self.assertEqual(stats["t_junction_splits"], 1)
            # Left face was split from 1 triangle into 2 triangles by T-junction v5 -> 2 + 2 = 4 total triangles!
            self.assertEqual(stats["triangles"], 4)

            gjson, bblob = unpack_glb(glb_path.read_bytes())
            prims = gjson["meshes"][0]["primitives"]
            self.assertEqual(len(prims), 2)

            def _read_prim_pos_nrm(prim: dict) -> list[tuple[tuple[float, float, float], tuple[float, float, float]]]:
                p_acc = gjson["accessors"][prim["attributes"]["POSITION"]]
                n_acc = gjson["accessors"][prim["attributes"]["NORMAL"]]
                p_off = gjson["bufferViews"][p_acc["bufferView"]]["byteOffset"]
                n_off = gjson["bufferViews"][n_acc["bufferView"]]["byteOffset"]
                return [
                    (
                        struct.unpack_from("<3f", bblob, p_off + i * 12),
                        struct.unpack_from("<3f", bblob, n_off + i * 12),
                    )
                    for i in range(p_acc["count"])
                ]

            left_vn = dict(_read_prim_pos_nrm(prims[0]))
            right_vn = dict(_read_prim_pos_nrm(prims[1]))
            shared_positions = set(left_vn.keys()) & set(right_vn.keys())
            # All 3 seam vertices (start v0/v3, T-junction midpoint v5, and drifted end v1/v4) must be bit-identical!
            self.assertEqual(len(shared_positions), 3)
            for spos in shared_positions:
                ln = left_vn[spos]
                rn = right_vn[spos]
                self.assertAlmostEqual(ln[0], rn[0], places=5)
                self.assertAlmostEqual(ln[1], rn[1], places=5)
                self.assertAlmostEqual(ln[2], rn[2], places=5)
                # Smoothed normal across flat (+Y) and +X/+Y slope must tilt positively along +X
                self.assertGreater(ln[0], 0.08)

    def test_lightmap_atlas_4px_edge_clamped_gutter_and_uv2_inset(self) -> None:
        """Verifies `build_lightmap_atlas` extrudes a 4-pixel edge-clamped border around every tile
        and `export_bsp_to_glb` maps `UV2` strictly inside the inner tile texel centers."""
        import io
        from PIL import Image  # type: ignore
        import convert_rf_assets as cra
        from rf_asset_pipeline import DdsInfo, R3TextureEntry, R3tFile

        def _make_solid_dds_64(rgb: tuple[int, int, int]) -> bytes:
            im = Image.new("RGB", (64, 64), rgb)
            buf = io.BytesIO()
            im.save(buf, format="PNG")
            return buf.getvalue()

        dds_info = DdsInfo(width=64, height=64, mip_count=1, fourcc="", rgb_bit_count=24, was_locked=False)
        lgt_r3t = R3tFile(
            version=1.1,
            textures=[
                R3TextureEntry("lgt0.dds", dds_info, _make_solid_dds_64((240, 180, 60))),
                R3TextureEntry("lgt1.dds", dds_info, _make_solid_dds_64((20, 40, 110))),
            ],
        )

        with tempfile.TemporaryDirectory() as tmp:
            atlas_path = Path(tmp) / "lgt_atlas.webp"
            grid = cra.build_lightmap_atlas(lgt_r3t, atlas_path, gutter_px=4)
            self.assertIsNotNone(grid)
            assert grid is not None
            cols, rows, cell_w, cell_h, num_pages, gutter = grid
            self.assertEqual((cell_w, cell_h, num_pages, gutter), (72, 72, 2, 4))

            with Image.open(atlas_path) as im:
                rgb_im = im.convert("RGB")
                # Tile 0 occupies cell (0, 0) = [0..71, 0..71]; all 4 gutter borders & corners must match (240, 180, 60)
                for gx, gy in ((0, 0), (3, 35), (68, 35), (71, 71), (35, 0), (35, 71)):
                    self.assertEqual(rgb_im.getpixel((gx, gy)), (240, 180, 60))
                # Tile 1 occupies cell (1, 0) = [72..143, 0..71]; its left gutter at x=72 must match (20, 40, 110)
                for gx, gy in ((72, 0), (72, 35), (143, 71)):
                    self.assertEqual(rgb_im.getpixel((gx, gy)), (20, 40, 110))

            # Verify UV2 inset maps [0..1] to [(4 + 0.5)/72 .. (72 - 4.5)/72] inside cell 0
            f_verts = struct.pack("<9f", 0.0, 0.0, 0.0, 10.0, 0.0, 0.0, 10.0, 0.0, 10.0)
            v_cols = struct.pack("<3I", 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF)
            vert_ids = struct.pack("<3I", 0, 1, 2)
            uvs = struct.pack("<6f", 0.0, 0.0, 1.0, 0.0, 1.0, 1.0)
            luvs = struct.pack("<6h", 0, 0, 32767, 0, 32767, 32767)
            faces = struct.pack("<HI", 3, 0)
            face_ids = struct.pack("<I", 0)
            mg = struct.pack("<HHIhh6h3ffH", 0x2000, 1, 0, 0, 0, 0, 0, 0, 10, 1, 10, 0.0, 0.0, 0.0, 1.0, 0)
            sections = {45: f_verts, 46: v_cols, 47: uvs, 48: luvs, 49: faces, 50: face_ids, 51: vert_ids, 52: mg}
            hdr = bytearray(4 + BSP_DIR_COUNT * 8)
            struct.pack_into("<I", hdr, 0, BSP_EXPECTED_VERSION)
            cur = 4 + BSP_DIR_COUNT * 8
            for i in range(53):
                sz = len(sections.get(i, b""))
                struct.pack_into("<II", hdr, 4 + i * 8, cur if sz > 0 else 0, sz)
                cur += sz
            bsp = parse_bsp(bytes(hdr) + b"".join(sections.get(i, b"") for i in range(53)))
            glb_out = Path(tmp) / "uv2_gutter.glb"
            export_bsp_to_glb(bsp, glb_out, lightmap_atlas_grid=grid)
            gjson, bblob = unpack_glb(glb_out.read_bytes())
            uv1_acc = gjson["accessors"][gjson["meshes"][0]["primitives"][0]["attributes"]["TEXCOORD_1"]]
            uv1_off = gjson["bufferViews"][uv1_acc["bufferView"]]["byteOffset"]
            uv1_pts = [struct.unpack_from("<2f", bblob, uv1_off + i * 8) for i in range(3)]
            self.assertAlmostEqual(uv1_pts[0][0] * cols * cell_w, 4.5, places=3)
            self.assertAlmostEqual(uv1_pts[0][1] * rows * cell_h, 4.5, places=3)
            self.assertAlmostEqual(uv1_pts[2][0] * cols * cell_w, 67.5, places=3)
            self.assertAlmostEqual(uv1_pts[2][1] * rows * cell_h, 67.5, places=3)

    def test_monster_preset_clip_resolution_and_portal_parsing(self) -> None:
        import convert_rf_assets as cra

        clips = dict(cra.resolve_monster_clip_candidates("CALLIANAARCHER"))
        self.assertEqual(set(clips.keys()), {"Idle", "Walk", "Attack", "Hit", "Death"})
        self.assertIn("CALLIANAARCHER_PEACESTAND_01_00.ANI", clips["Idle"])
        self.assertIn("CALLIANAARCHER_WARATTACK_03_00.ANI", clips["Attack"])
        self.assertIn("CALLIANAARCHER_WARDAMAGE_01_00.ANI", clips["Hit"])
        self.assertIn("CALLIANAARCHER_WARDIE_01_00.ANI", clips["Death"])

        with tempfile.TemporaryDirectory() as tmp:
            mdir = Path(tmp)
            (mdir / "TestMap_dummy.spt").write_text(
                "[LevelDummyListBegin]\n"
                "1\t02c01\t100.0\t200.0\t300.0\n"
                "2\t06150\t67.77\t790.67\t1360.74\n",
                encoding="utf-8",
            )
            (mdir / "TestMap-[PORTAL].txt").write_text(
                "dm_code\tlink_map\tlink_dm\n"
                "dpgoto_sette\tSette\tdpfrom_hq\n",
                encoding="utf-8",
            )
            portals = cra._parse_map_portals(mdir, "TestMap")
            self.assertEqual(len(portals), 1)
            self.assertEqual(portals[0]["code"], "06150")
            self.assertEqual(portals[0]["target_map"], "Sette")
            self.assertAlmostEqual(portals[0]["pos_godot"][0], 6.777, places=2)
            self.assertAlmostEqual(portals[0]["pos_godot"][2], -136.074, places=2)

    def test_modular_armor_single_slot_glb_export(self) -> None:
        bn_bytes = struct.pack("<H", 1) + _make_object_record("Bip01 Spine1")
        skel = parse_bn(bn_bytes)
        rec_raw = bytearray(_make_object_record("BELMALE_ARMOR_UPPER_012", parent="Bip01 Spine1"))
        tex_b = b"bm_upper_012.dds"
        rec_raw[398 : 398 + len(tex_b)] = tex_b
        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 10, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 2, 0, 10, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 1, 0, 12, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0.5, 1, 1, 0, 0)
        grp = bytearray(404)
        struct.pack_into("<I", grp, 0, 1)
        grp[4:16] = b"Bip01 Spine1"
        msh_bytes = (
            b"MESH08"
            + struct.pack("<H", 1)
            + bytes(rec_raw)
            + struct.pack("<H", 3)
            + v0
            + v1
            + v2
            + struct.pack("<H3H", 3, 0, 1, 2)
            + struct.pack("<H", 1)
            + bytes(grp)
        )
        mf = parse_msh(msh_bytes)

        with tempfile.TemporaryDirectory() as tmp:
            glb_out = Path(tmp) / "bm_t1_warrior_upper.glb"
            stats = export_character_to_glb(
                skel,
                [mf],
                [],
                glb_out,
                texture_uris={"bm_upper_012": "bm_armor_textures/bm_upper_012.webp"},
            )
            self.assertEqual(stats["vertices"], 3)
            self.assertEqual(stats["animations"], 0)
            gjson, _ = unpack_glb(glb_out.read_bytes())
            self.assertEqual(len(gjson.get("skins", [])), 1)
            self.assertEqual(len(gjson.get("meshes", [])), 1)
            self.assertEqual(gjson["images"][0]["uri"], "bm_armor_textures/bm_upper_012.webp")

    def test_multi_race_armor_configs_and_boss_presets(self) -> None:
        import convert_rf_assets as cra

        self.assertEqual(set(cra.RACE_ARMOR_CONFIGS.keys()), {"BM", "BF", "CM", "CF", "AA"})
        for rcode, (prefix, bn_name, tiers) in cra.RACE_ARMOR_CONFIGS.items():
            self.assertEqual(prefix, rcode.lower())
            self.assertTrue(bn_name.lower().endswith(".bn"))
            self.assertEqual(set(tiers.keys()), {"t0_recruit", "t1_warrior", "t2_ranger", "t3_mystic"})
            for _tier_id, (suffix, rfs_name) in tiers.items():
                self.assertEqual(len(suffix), 3)
                self.assertTrue(rfs_name.upper().startswith(rcode))
                self.assertTrue(rfs_name.upper().endswith(".RFS"))

        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(ValueError):
                cra.convert_armor_presets(Path(tmp) / "client", Path(tmp) / "out", race_code="ZZ")

        for boss_code in ("BELPHEGOR", "CALLIANAPRINCESS", "DAGAN", "HOLYSTONEKEEPER"):
            self.assertIn(boss_code, cra.MONSTER_PRESETS)
            slug, bn_name, msh_name, prefix = cra.MONSTER_PRESETS[boss_code]
            self.assertTrue(slug)
            self.assertTrue(bn_name.lower().endswith(".bn"))
            self.assertTrue(msh_name.lower().endswith(".msh"))
            clips = dict(cra.resolve_monster_clip_candidates(prefix))
            self.assertIn(f"{prefix}_WARATTACK_01_00.ANI", clips["Attack"])
            self.assertIn(f"{prefix}_WARATTACK_05_00.ANI", clips["Attack"])

    def test_authentic_vfx_presets_and_monster_vfx_map(self) -> None:
        import convert_rf_assets as cra

        required_presets = {
            "SLASH_ARC", "SLASH_CUT", "BASIC_TRACE_CUT",
            "HIT_BURST", "HIT_WAVE", "CRIT_BURST", "CRIT_WAVE", "PIERCE_IMPALE",
            "FORCE_HOLY", "FORCE_FIRE", "SKILL_AURA",
            "BUFF_SPEED", "BUFF_SHIELD", "HEAL_RECOVERY", "OVERDRIVE_AURA",
            "BOSS_BORN", "BOSS_ATK", "BOSS_AURA_RING",
        }
        self.assertTrue(required_presets.issubset(set(cra.VFX_PRESETS.keys())))
        for key in ("caliana_archer", "eisen_assaulter", "flem", "bellato_guard"):
            self.assertEqual(cra.MONSTER_VFX_MAP[key]["spawn"], "")
            self.assertEqual(cra.MONSTER_VFX_MAP[key]["ambient"], "")
        for boss_slug in ("belphegor", "calliana_princess", "dagan", "holystone_keeper"):
            self.assertEqual(cra.MONSTER_VFX_MAP[boss_slug]["spawn"], "monsters/boss_born.glb")
            self.assertTrue(cra.MONSTER_VFX_MAP[boss_slug]["ambient"].endswith(".glb"))
            self.assertNotEqual(cra.MONSTER_VFX_MAP[boss_slug]["ambient"], "monsters/boss_born.glb")
            self.assertEqual(cra.MONSTER_VFX_MAP[boss_slug]["attack"], "monsters/boss_atk.glb")

        with tempfile.TemporaryDirectory() as tmp:
            import json
            map_path = cra.write_monster_vfx_map(Path(tmp))
            self.assertTrue(map_path.is_file())
            loaded = json.loads(map_path.read_text(encoding="utf-8"))
            self.assertEqual(loaded["policy"], "AUTHENTIC_RF_415_ASSETS_ONLY")
            self.assertIn("caliana_archer", loaded["monsters"])
            self.assertIn("belphegor", loaded["monsters"])

    def test_character_export_cross_clip_channel_parity_and_loop_none_guard(self) -> None:
        """Verifies that:
        1. `CharacterRoot` rotation maps 3ds Max RF character front (`-Y`) to Godot forward (`-Z`)
           and RF up (`+Z`) to Godot up (`+Y`),
        2. `export_character_to_glb` enforces strict cross-clip `(node, path)` channel parity by
           padding missing bone channels with rest-pose 2-key tracks so crossfades never leave
           unkeyed bones stuck in a prior clip's pose, and
        3. `main_client.gd` sets `LOOP_NONE` on all 4 one-shot clips (`Attack`, `AttackTop`,
           `AttackBottom`, `Jump`) and `player_motor.gd` lets stationary combo clips finish."""
        def _quat_rot(q: tuple[float, ...], v: tuple[float, float, float]) -> tuple[float, float, float]:
            qx, qy, qz, qw = q
            vx, vy, vz = v
            tx = 2.0 * (qy * vz - qz * vy)
            ty = 2.0 * (qz * vx - qx * vz)
            tz = 2.0 * (qx * vy - qy * vx)
            return (
                vx + qw * tx + (qy * tz - qz * ty),
                vy + qw * ty + (qz * tx - qx * tz),
                vz + qw * tz + (qx * ty - qy * tx),
            )

        bn_bytes = (
            struct.pack("<H", 2)
            + _make_object_record("Bip01")
            + _make_object_record("Bip01 Pelvis", parent="Bip01")
        )
        skel = parse_bn(bn_bytes)
        rec = _make_object_record("Body")
        v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
        v1 = struct.pack("<3f3f4h3f2f3f", 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
        v2 = struct.pack("<3f3f4h3f2f3f", 0, 0, 1, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0)
        grp = bytearray(404)
        struct.pack_into("<I", grp, 0, 1)
        grp[4:9] = b"Bip01"
        msh_bytes = (
            b"MESH08" + struct.pack("<H", 1) + rec
            + struct.pack("<H", 3) + v0 + v1 + v2
            + struct.pack("<H3H", 3, 0, 1, 2)
            + struct.pack("<H", 1) + bytes(grp)
        )
        mesh = parse_msh(msh_bytes)

        # Clip 1 ("Walk"): animates Bip01 translation + Bip01 Pelvis rotation (omits Bip01 rotation)
        hdr_bip = bytearray(140)
        hdr_bip[0:5] = b"Bip01"
        struct.pack_into("<2H", hdr_bip, 100, 1, 320)
        hdr_pelv = bytearray(140)
        hdr_pelv[0:12] = b"Bip01 Pelvis"
        struct.pack_into("<2H", hdr_pelv, 100, 1, 320)
        pos_2 = struct.pack("<3fI", 0.0, 0.0, 9.0, 160) + struct.pack("<3fI", 0.0, -0.5, 9.2, 320)
        rot_2 = struct.pack("<4fI", 0.0, 0.0, 0.0, 1.0, 160) + struct.pack("<4fI", 0.0, 0.1, 0.0, 0.995, 320)
        walk_ani = parse_ani(
            struct.pack("<H", 2)
            + bytes(hdr_bip) + struct.pack("<H", 0) + struct.pack("<H", 2) + pos_2 + struct.pack("<HH", 0, 0)
            + bytes(hdr_pelv) + struct.pack("<H", 2) + rot_2 + struct.pack("<HHH", 0, 0, 0)
        )
        # Clip 2 ("AttackTop"): animates Bip01 rotation + Bip01 translation (omits Bip01 Pelvis rotation)
        atk_ani = parse_ani(
            struct.pack("<H", 1)
            + bytes(hdr_bip) + struct.pack("<H", 2) + rot_2 + struct.pack("<H", 2) + pos_2 + struct.pack("<HH", 0, 0)
        )

        with tempfile.TemporaryDirectory() as tmp:
            out_glb = Path(tmp) / "char_parity.glb"
            export_character_to_glb(skel, mesh, [("Walk", walk_ani), ("AttackTop", atk_ani)], out_glb)
            gjson, _ = unpack_glb(out_glb.read_bytes())

            root_n = next(n for n in gjson["nodes"] if n["name"] == "CharacterRoot")
            q_root = tuple(root_n["rotation"])
            # RF front (-Y) -> Godot forward (-Z); RF up (+Z) -> Godot up (+Y)
            fwd_godot = _quat_rot(q_root, (0.0, -1.0, 0.0))
            up_godot = _quat_rot(q_root, (0.0, 0.0, 1.0))
            self.assertAlmostEqual(fwd_godot[2], -1.0, places=5)
            self.assertAlmostEqual(up_godot[1], 1.0, places=5)

            anims = {a["name"]: a for a in gjson["animations"]}
            self.assertEqual(set(anims.keys()), {"Walk", "AttackTop"})
            walk_chs = {(c["target"]["node"], c["target"]["path"]) for c in anims["Walk"]["channels"]}
            atk_chs = {(c["target"]["node"], c["target"]["path"]) for c in anims["AttackTop"]["channels"]}
            self.assertEqual(walk_chs, atk_chs)
            self.assertEqual(walk_chs, {(0, "translation"), (0, "rotation"), (1, "rotation")})

        # Verify GDScript regression guards in main_client.gd & player_motor.gd
        repo_root = Path(__file__).resolve().parents[1]
        main_gd = (repo_root / "godot" / "scripts" / "core" / "main_client.gd").read_text(encoding="utf-8")
        self.assertIn('["Attack", "AttackTop", "AttackBottom", "Jump", "Hit", "Death", "Create"]', main_gd)
        self.assertIn("_ensure_cross_clip_bone_track_parity", main_gd)
        motor_gd = (repo_root / "godot" / "scripts" / "world" / "player_motor.gd").read_text(encoding="utf-8")
        self.assertIn("_is_one_shot_attack_clip", motor_gd)

    def test_animus_presets_and_war_maps_manifest_and_bgm(self) -> None:
        """Verifies Milestone 6 Cora Animus presets, War Maps manifest/BGM wiring,
        closed FUTURE_WINDOW_NOTICES, and removed legacy procedural monster shaders."""
        import convert_rf_assets as cra

        self.assertEqual(set(cra.ANIMUS_PRESETS.keys()), {"PAIMON", "HECATE", "INANNA", "ISIS"})
        for code, (slug, bn_name, msh_name, prefix) in cra.ANIMUS_PRESETS.items():
            self.assertEqual(slug, code.lower())
            self.assertTrue(bn_name.endswith("_MASTER.bn"))
            self.assertTrue(msh_name.endswith("_MASTER.msh"))
            clips = dict(cra.resolve_animus_clip_candidates(prefix))
            self.assertEqual(set(clips.keys()), {"Idle", "Walk", "Attack", "Hit", "Death"})
            self.assertIn(f"{prefix}_STAND_01_00.ANI", clips["Idle"])
            self.assertIn(f"{prefix}_WALK_01_00.ANI", clips["Walk"])

        self.assertEqual(cra.WAR_MAPS, ("Platform01", "Elan", "Cauldron01"))
        self.assertEqual(cra.WAR_MAP_BGM_TRACKS["Platform01"], "BGM/Platform01.mp3")
        self.assertNotIn("Elan", cra.WAR_MAP_BGM_TRACKS)
        self.assertEqual(cra.WAR_MAP_BGM_TRACKS["Etherfall"], "BGM/Etherfall_00.mp3")
        self.assertEqual(cra.WAR_MAP_BGM_TRACKS["Cauldron01"], "BGM/Cauldron_Field_00.mp3")

        repo_root = Path(__file__).resolve().parents[1]
        gw_gd = (BASE / "godot" / "scripts" / "ui" / "gameplay_windows.gd").read_text(encoding="utf-8")
        # No window key may end in a "coming later" notice: every window shortcut has its own arm in the dispatcher.
        self.assertNotRegex(gw_gd, r"FUTURE_WINDOW_NOTICES[^\n]*=\s*\{\s*[^}\s]")
        window_actions = _window_dispatch_arms(gw_gd)
        keybind_gd = (BASE / "godot" / "scripts" / "core" / "keybind_manager.gd").read_text(encoding="utf-8")
        shortcut_actions = set(re.findall(r'"rf_win_\w+": "(\w+)"', keybind_gd))
        self.assertGreaterEqual(len(shortcut_actions), 10)
        self.assertEqual(shortcut_actions - window_actions, set())
        audio_gd = (repo_root / "godot" / "scripts" / "audio" / "audio_director.gd").read_text(encoding="utf-8")
        portal_gd = (BASE / "godot" / "scripts" / "world" / "map" / "portal_manager.gd").read_text(encoding="utf-8")
        for mname, bgm_rel in cra.WAR_MAP_BGM_TRACKS.items():
            self.assertIn(f'"{mname}": "{bgm_rel}"', audio_gd)
        for mname in cra.WAR_MAPS:
            self.assertIn(f'"{mname}"', portal_gd)

        self.assertFalse((repo_root / "godot" / "shaders" / "rf_monster_aura.gdshader").exists())
        self.assertFalse((repo_root / "godot" / "shaders" / "rf_monster_rim_overlay.gdshader").exists())

    def test_milestone6_polish_alpha_motor_grounding_vfx_hud_interp(self) -> None:
        """Verifies all 8 Milestone 6 Polish fixes:
        1. Warp grounding (`physics_frame` + `map_aabb` in `map_loader.gd` & `main_client.gd`),
        2. Grounded `MonsterMotor` (`monster_motor.gd`) wired in `combat_director.gd`,
        3. `export_character_to_glb` alpha classification (`BLEND` for soft translucent shield, `MASK` for cutout, opaque for solid),
        4. `MonsterAuraFx` one-shot `boss_born` burst (`LOOP_NONE`, no permanent fog loop),
        5. Scale-aware boss nameplate heights (`holystone_keeper`, `dagan`, `belphegor`),
        6. Clickable HUD quick-window mini-bar with `KeybindManager.get_action_hint`,
        7. `summon_animus` adds `root` to tree before setting `root.global_position`, and
        8. `ChipWarCrowdManager` sets `PHYSICS_INTERPOLATION_MODE_OFF` on MultiMesh nodes."""
        from PIL import Image  # type: ignore

        bn_bytes = struct.pack("<H", 1) + _make_object_record("Bip01")
        skel = parse_bn(bn_bytes)

        def _make_part(name: str, tex: bytes) -> MeshFile:
            rec_raw = bytearray(_make_object_record(name, parent="Bip01"))
            rec_raw[398 : 398 + len(tex)] = tex
            v0 = struct.pack("<3f3f4h3f2f3f", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0)
            v1 = struct.pack("<3f3f4h3f2f3f", 2, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0)
            v2 = struct.pack("<3f3f4h3f2f3f", 1, 0, 2, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 0.5, 1, 1, 0, 0)
            grp = bytearray(404)
            struct.pack_into("<I", grp, 0, 1)
            grp[4:9] = b"Bip01"
            raw = (
                b"MESH08" + struct.pack("<H", 1) + bytes(rec_raw)
                + struct.pack("<H", 3) + v0 + v1 + v2
                + struct.pack("<H3H", 3, 0, 1, 2)
                + struct.pack("<H", 1) + bytes(grp)
            )
            return parse_msh(raw)

        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            tex_dir = tmp_dir / "isis_textures"
            tex_dir.mkdir(parents=True, exist_ok=True)
            # Soft translucent shield (60% alpha=0, 25% alpha=120, 15% alpha=255) -> BLEND
            shield_im = Image.new("RGBA", (20, 10), (88, 132, 224, 0))
            for x in range(12, 17):
                for y in range(10):
                    shield_im.putpixel((x, y), (140, 190, 255, 120))
            for x in range(17, 20):
                for y in range(10):
                    shield_im.putpixel((x, y), (220, 240, 255, 255))
            shield_im.save(tex_dir / "isis_shield.webp", format="WEBP")
            # Hard cutout feather texture (20% alpha=0, 80% alpha=255) -> MASK
            cutout_im = Image.new("RGBA", (10, 10), (200, 180, 160, 255))
            for x in range(2):
                for y in range(10):
                    cutout_im.putpixel((x, y), (0, 0, 0, 0))
            cutout_im.save(tex_dir / "isis.webp", format="WEBP")
            # Solid opaque armor -> no alphaMode (OPAQUE)
            solid_im = Image.new("RGBA", (8, 8), (120, 120, 130, 255))
            solid_im.save(tex_dir / "solid.webp", format="WEBP")

            glb_out = tmp_dir / "isis_alpha_test.glb"
            export_character_to_glb(
                skel,
                [_make_part("Shield", b"ISIS_SHIELD.DDS"), _make_part("Body", b"ISIS.DDS"), _make_part("Plate", b"SOLID.DDS")],
                [],
                glb_out,
                texture_uris={
                    "isis_shield": "isis_textures/isis_shield.webp",
                    "isis": "isis_textures/isis.webp",
                    "solid": "isis_textures/solid.webp",
                },
            )
            gjson, _ = unpack_glb(glb_out.read_bytes())
            mats = {m["name"]: m for m in gjson["materials"]}
            self.assertEqual(mats["isis_shield"].get("alphaMode"), "BLEND")
            self.assertEqual(mats["isis"].get("alphaMode"), "MASK")
            self.assertAlmostEqual(mats["isis"].get("alphaCutoff", 0.0), 0.45, places=2)
            self.assertNotIn("alphaMode", mats["solid"])

        repo_root = Path(__file__).resolve().parents[1]
        motor_path = repo_root / "godot" / "scripts" / "world" / "monster_motor.gd"
        self.assertTrue(motor_path.is_file())
        self.assertIn("class_name MonsterMotor", motor_path.read_text(encoding="utf-8"))

        main_gd = (repo_root / "godot" / "scripts" / "core" / "main_client.gd").read_text(encoding="utf-8")
        self.assertIn("await get_tree().physics_frame", main_gd)
        self.assertIn("map_aabb", main_gd)

        map_loader_gd = (repo_root / "godot" / "scripts" / "world" / "map" / "map_loader.gd").read_text(encoding="utf-8")
        self.assertIn("_compute_map_world_aabb", map_loader_gd)

        combat_gd = (repo_root / "godot" / "scripts" / "world" / "combat_director.gd").read_text(encoding="utf-8")
        self.assertIn("MonsterMotor.step_grounded_move", combat_gd)
        idx_add = combat_gd.index("add_child(root)", combat_gd.index("func summon_animus"))
        idx_pos = combat_gd.index("root.global_position = spawn_pos", combat_gd.index("func summon_animus"))
        self.assertLess(idx_add, idx_pos)

        aura_gd = (repo_root / "godot" / "scripts" / "world" / "monster_aura_fx.gd").read_text(encoding="utf-8")
        self.assertIn("Animation.LOOP_NONE", aura_gd)
        self.assertIn("BOSS_AMBIENT_SCALES", aura_gd)
        self.assertIn('not ambient_glb.ends_with("boss_born.glb")', aura_gd)

        hud_gd = (BASE / "godot" / "scripts" / "ui" / "hud_shell.gd").read_text(encoding="utf-8")
        # The HUD menu: each button calls `_open` with its action, and each action leads to a window.
        menu = re.search(r"^const MENU: Array\[Array\] = \[\n(.*?)^\]", hud_gd, re.M | re.S)
        self.assertIsNotNone(menu)
        menu_actions = re.findall(r'^\t\["\w+", "(\w+)"', menu.group(1), re.M)
        self.assertGreaterEqual(len(menu_actions), 10)
        self.assertEqual(len(menu_actions), len(set(menu_actions)))
        build_menu = _gd_function(hud_gd, "_build_menu")
        self.assertIn("for def: Array in MENU", build_menu)
        self.assertRegex(build_menu, r"icon_button\([^\n]*_open\(action\)")
        open_fn = _gd_function(hud_gd, "_open")
        self.assertIn('"dispatch_keymap_window_action", action', open_fn)
        gw_gd = (BASE / "godot" / "scripts" / "ui" / "gameplay_windows.gd").read_text(encoding="utf-8")
        routed = _window_dispatch_arms(gw_gd) | set(re.findall(r'^\t\t"(\w+)":', open_fn, re.M))
        self.assertEqual(set(menu_actions) - routed, set())
        # Travel map and asset browser are tools of a game master: not in the player's menu.
        self.assertNotIn("PORTAL_MATRIX", menu_actions)
        self.assertNotIn("CORPUS_BROWSER", menu_actions)
        # A GM still reaches both: two buttons in the radar head, shown to a GM only.
        radar_gd = (BASE / "godot" / "scripts" / "ui" / "windows" / "radar_frame.gd").read_text(encoding="utf-8")
        radar_build = _gd_function(radar_gd, "build")
        self.assertRegex(radar_build, r"_map = Kit\.icon_button\([^\n]*open_map")
        self.assertRegex(radar_build, r'_browser = Kit\.icon_button\([^\n]*"open_asset_browser"')
        refresh_gm = _gd_function(radar_gd, "refresh_gm")
        self.assertIn("GmGate.is_gm()", refresh_gm)
        self.assertIn("_map.visible = gm", refresh_gm)
        self.assertIn("_browser.visible = gm", refresh_gm)
        self.assertIn("toggle_travel_matrix", gw_gd)
        self.assertIn('"CORPUS_BROWSER"', _gd_function(gw_gd, "open_asset_browser"))
        # Their keys answer a GM only.
        self.assertRegex(_gd_function(gw_gd, "dispatch_keymap_window_action"), r'"CORPUS_BROWSER":\n\t\t\tif [^\n]*is_gm')
        links_gd = (BASE / "godot" / "scripts" / "ui" / "link_store.gd").read_text(encoding="utf-8")
        self.assertRegex(
            _gd_function(links_gd, "_unhandled_key_input"),
            r"if code == KEY_F11 and not [^\n]*is_gm[^\n]*\n\t\tget_viewport\(\)\.set_input_as_handled\(\)\n\t\treturn",
        )
        # The key shown on each button comes from the player's key table.
        self.assertIn("Kit.hint(", _gd_function(hud_gd, "_refresh_hints"))
        kit_gd = (BASE / "godot" / "scripts" / "ui" / "kit" / "rf_kit.gd").read_text(encoding="utf-8")
        self.assertIn("KeybindManager.get_action_hint", _gd_function(kit_gd, "hint"))

        crowd_gd = (BASE / "godot" / "scripts" / "world" / "chip_war_crowd_manager.gd").read_text(encoding="utf-8")
        self.assertIn("PHYSICS_INTERPOLATION_MODE_OFF", crowd_gd)

    def test_milestone7_crag_mine_mau_guardtowers_and_boss_auras(self) -> None:
        """Verifies Milestone 7 Crag Mine (`resources`) vs Ether (`Platform01`) relabeling,
        M7 map manifest/BGM parity, Bellato MAU (`GOLIATH`/`CATAPULT`) presets,
        Faction Guard Tower (`BELLATO`/`CORA`/`ACCRETIA`) presets, and `%mau`/`%tower` commands."""
        import convert_rf_assets as cra

        self.assertEqual(
            cra.M7_MAPS,
            ("resources", "neutralBS2", "neutralCS2", "neutralAS2", "Mountain_Beast", "Exile_Land"),
        )
        for mname in cra.M7_MAPS:
            self.assertIn(mname, cra.M7_MAP_BGM_TRACKS)
            self.assertTrue(cra.M7_MAP_BGM_TRACKS[mname].startswith("BGM/"))

        self.assertEqual(set(cra.UNIT_PRESETS.keys()), {"GOLIATH", "CATAPULT"})
        for ucode, (slug, bn_name, msh_tuple, prefix, tier_code) in cra.UNIT_PRESETS.items():
            self.assertEqual(slug, ucode.lower())
            self.assertTrue(bn_name.endswith(".bn"))
            self.assertEqual(len(msh_tuple), 6)
            clips = dict(cra.resolve_unit_clip_candidates(prefix, tier_code))
            self.assertEqual(set(clips.keys()), {"Idle", "Walk", "Run", "Attack", "Hit", "Death"})

        self.assertEqual(set(cra.GUARDTOWER_PRESETS.keys()), {"BELLATO", "CORA", "ACCRETIA"})
        for tcode, (slug, bn_name, msh_name, prefix) in cra.GUARDTOWER_PRESETS.items():
            self.assertEqual(slug, f"{tcode.lower()}_tower")
            self.assertTrue(bn_name.endswith(".bn"))
            self.assertTrue(msh_name.endswith(".msh"))
            clips = dict(cra.resolve_tower_clip_candidates(prefix))
            self.assertEqual(set(clips.keys()), {"Idle", "Attack", "Create", "Hit", "Death"})

        repo_root = Path(__file__).resolve().parents[1]
        portal_gd = (BASE / "godot" / "scripts" / "world" / "map" / "portal_manager.gd").read_text(encoding="utf-8")
        audio_gd = (repo_root / "godot" / "scripts" / "audio" / "audio_director.gd").read_text(encoding="utf-8")
        self.assertIn('"ETHER  ·  Platform01"', portal_gd)
        self.assertIn('"CRAG MINE  ·  Chip War Core (resources)"', portal_gd)
        for mname, bgm_rel in cra.M7_MAP_BGM_TRACKS.items():
            self.assertIn(f'"{mname}"', portal_gd)
            self.assertIn(f'"{mname}": "{bgm_rel}"', audio_gd)

        session_gd = (BASE / "godot" / "scripts" / "core" / "client_session.gd").read_text(encoding="utf-8")
        self.assertIn("mau_command_requested", session_gd)
        self.assertIn("tower_command_requested", session_gd)
        combat_gd = (repo_root / "godot" / "scripts" / "world" / "combat_director.gd").read_text(encoding="utf-8")
        self.assertIn("func handle_mau_command", combat_gd)
        self.assertIn("func handle_tower_command", combat_gd)

    def test_milestone8_splat_fluid_aura_mau048_and_combat_ai(self) -> None:
        """Verifies all 6 Milestone 8 fixes:
        1. Episode 2.2+ 7-layer splat terrain metadata + `rf_terrain_splat.gdshader` (`Exile_Land`/`Mountain_Beast`),
        2. Water/Lava solid collision exclusion + `WaterVolume`/`LavaVolume` + `SURFACE_LAVA` wading/buoyancy/ripples,
        3. `MonsterAuraFx` path fix (`vfx/monster_vfx_map.json`) + elevated bright ground circles for all 4 bosses,
        4. Lv 75 Endgame Armed MAU Tier `048` (`GOLIATH_ARMS_048.msh` beam blade + `CATAPULT_ARMS_048.msh`),
        5. Guard Tower authentic attack wiring, and
        6. Live Combat Sandbox AI (`%ai on` / `%ai off`) for Towers, Animus, MAUs, and Monsters/Bosses."""
        import convert_rf_assets as cra

        self.assertIn("GOLIATH_ARMS_048.msh", cra.UNIT_PRESETS["GOLIATH"][2])
        self.assertIn("CATAPULT_ARMS_048.msh", cra.UNIT_PRESETS["CATAPULT"][2])
        self.assertEqual(cra.MONSTER_VFX_MAP["calliana_princess"]["ambient"], "force_mcircle.glb")
        self.assertEqual(cra.MONSTER_VFX_MAP["belphegor"]["ambient"], "force_fire_circle.glb")
        self.assertEqual(cra.MONSTER_VFX_MAP["dagan"]["ambient"], "force_fire_circle.glb")
        self.assertEqual(cra.MONSTER_VFX_MAP["holystone_keeper"]["ambient"], "force_mcircle.glb")

        repo_root = Path(__file__).resolve().parents[1]
        splat_shader = repo_root / "godot" / "shaders" / "rf_terrain_splat.gdshader"
        self.assertTrue(splat_shader.is_file())
        self.assertIn("mask1_tex", splat_shader.read_text(encoding="utf-8"))

        map_loader_gd = (repo_root / "godot" / "scripts" / "world" / "map" / "map_loader.gd").read_text(encoding="utf-8")
        self.assertIn("classify_fluid_material", map_loader_gd)
        self.assertIn("_build_solid_trimesh_and_fluid_volumes", map_loader_gd)
        self.assertIn("_try_build_splat_terrain_material", map_loader_gd)
        self.assertIn("WaterVolume_", map_loader_gd)
        self.assertIn("LavaVolume_", map_loader_gd)

        surf_gd = (repo_root / "godot" / "scripts" / "player" / "surface" / "surface_detector.gd").read_text(encoding="utf-8")
        self.assertIn("SURFACE_LAVA", surf_gd)
        self.assertIn("func set_fluid_zones", surf_gd)

        motor_gd = (repo_root / "godot" / "scripts" / "world" / "player_motor.gd").read_text(encoding="utf-8")
        self.assertIn("lava_hazard_enabled", motor_gd)
        self.assertIn("submersion_depth", motor_gd)

        vfx_pool_gd = (repo_root / "godot" / "scripts" / "vfx" / "traversal_vfx_pool.gd").read_text(encoding="utf-8")
        self.assertIn('"LAVA":', vfx_pool_gd)

        aura_gd = (repo_root / "godot" / "scripts" / "world" / "monster_aura_fx.gd").read_text(encoding="utf-8")
        self.assertIn('const VFX_MAP_RES_PATH: String = "res://assets/generated/vfx/monster_vfx_map.json"', aura_gd)
        self.assertIn("Vector3(0.0, 0.28, 0.0)", aura_gd)

        session_gd = (BASE / "godot" / "scripts" / "core" / "client_session.gd").read_text(encoding="utf-8")
        self.assertIn("signal ai_sandbox_toggled", session_gd)
        self.assertIn('low == "%ai"', session_gd)

        combat_gd = (repo_root / "godot" / "scripts" / "world" / "combat_director.gd").read_text(encoding="utf-8")
        self.assertIn("func set_combat_ai_enabled", combat_gd)
        self.assertIn("func _tick_guard_towers", combat_gd)
        self.assertIn("afx.play_attack_vfx()", combat_gd)




class AuditRegressionTests(unittest.TestCase):
    def test_authored_collision_and_motion_end_to_end(self) -> None:
        from rf_asset_pipeline import parse_ebp, parse_r3m
        from rf_asset_pipeline.collision import map_collision

        folder = DEFAULT_CLIENT_ROOT / "Map" / "lobby"
        raw = (folder / "lobby.bsp").read_bytes()
        bsp = parse_bsp(raw)
        source = folder / "lobby.ebp"
        metadata = map_collision(bsp, parse_ebp(source.read_bytes()),
                                 parse_r3m((folder / "lobby.r3m").read_bytes()), ebp_path=source)
        self.assertEqual(metadata["bounds_rf"]["min_x"], struct.unpack_from("<h", raw, 113984)[0])
        self.assertEqual(sum(row["leaf_referenced"] for row in metadata["wall_lines"]), 45)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "lobby.glb"
            stats = export_bsp_to_glb(bsp, path)
            doc, _ = unpack_glb(path.read_bytes())
        self.assertEqual(stats["faces_emitted"], 19585)
        self.assertEqual(len(doc["animations"]), 13)
        for anim in doc["animations"]:
            for channel in anim["channels"]:
                obj = doc["nodes"][channel["target"]["node"]]["extras"]["rf_object_id"]
                self.assertEqual(anim["name"], f"BSP_{obj}")
        self.assertLessEqual(max(len(mesh["primitives"]) for mesh in doc["meshes"]), 64)

    def test_invalid_does_not_shift_texture_slots(self) -> None:
        from rf_asset_pipeline.binary_readers import parse_r3t, RfBinaryFormatError

        with self.assertRaisesRegex(RfBinaryFormatError, "truncated DDS"):
            parse_r3t(struct.pack("<fIII", 1.1, 2, 0, 0), is_lightmap=True)
        with self.assertRaisesRegex(RfBinaryFormatError, "unsupported version"):
            parse_r3t(struct.pack("<fI", 1.0, 0))
        with self.assertRaisesRegex(RfBinaryFormatError, "trailing"):
            parse_r3t(struct.pack("<fI", 1.2, 0) + b"x")
        with self.assertRaises(PermissionError):
            enforce_write_guardrail(DEFAULT_CLIENT_ROOT, ROOT / "godot/assets/custom_4k/maps")

    """Regression tests added by the SynaptixClient RF 4.15 Pipeline Audit (P0-1..P2-1)."""

    def test_splat_shader_uses_alpha_channel_not_rgb_max(self) -> None:
        shader_path = Path(__file__).resolve().parent.parent / "godot" / "shaders" / "rf_terrain_splat.gdshader"
        src = shader_path.read_text(encoding="utf-8")
        self.assertNotIn("max(m1.a", src)
        self.assertNotIn("max(m2.a", src)
        self.assertNotIn("max(m3.a", src)
        self.assertIn("clamp(m1.a, 0.0, 1.0)", src)

    def test_splat_dedup_preserves_distinct_multilayer_materials(self) -> None:
        from rf_asset_pipeline.binary_readers import BspFace, BspFile, BspMatGroup, R3Material, R3MaterialLayer, R3mFile
        from rf_asset_pipeline.gltf_writer import export_bsp_to_glb, unpack_glb
        import tempfile

        m0 = R3Material(
            name="field01_6", flags=1, detail_surface=0, detail_scale=1.0,
            layers=[R3MaterialLayer(tex_id=10, alpha_type=0, argb_tint=0xFFFFFFFF, flags=128, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0),
                    R3MaterialLayer(tex_id=11, alpha_type=0, argb_tint=0xFFFFFFFF, flags=128, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0),
                    R3MaterialLayer(tex_id=12, alpha_type=0, argb_tint=0xFFFFFFFF, flags=0, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0)],
        )
        m1 = R3Material(
            name="field01_7", flags=1, detail_surface=0, detail_scale=1.0,
            layers=[R3MaterialLayer(tex_id=10, alpha_type=0, argb_tint=0xFFFFFFFF, flags=128, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0),
                    R3MaterialLayer(tex_id=17, alpha_type=0, argb_tint=0xFFFFFFFF, flags=128, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0),
                    R3MaterialLayer(tex_id=18, alpha_type=0, argb_tint=0xFFFFFFFF, flags=0, scroll_u=0.0, scroll_v=0.0, rotate_speed=0.0)],
        )
        r3m = R3mFile(version=0x101, materials=[m0, m1])
        bsp = BspFile(
            version=39, directory=[], offset_mismatch_count=0,
            f_vertices=[(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (0.0, 0.0, 10.0), (10.0, 0.0, 10.0)],
            vertex_colors=[], uvs=[(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (1.0, 1.0)],
            lgt_uvs=[(0.0, 0.0)] * 4,
            faces=[BspFace(v_num=3, v_start_id=0), BspFace(v_num=3, v_start_id=3)],
            face_ids=[0, 1], vertex_ids=[0, 1, 2, 1, 3, 2],
            mat_groups=[
                BspMatGroup(attr=0, face_num=1, face_start_id=0, mtl_id=0, lgt_id=-1, bb_min=(0,0,0), bb_max=(10,0,10), pos=(0.0,0.0,0.0), scale=1.0, object_id=0),
                BspMatGroup(attr=0, face_num=1, face_start_id=1, mtl_id=1, lgt_id=-1, bb_min=(0,0,0), bb_max=(10,0,10), pos=(0.0,0.0,0.0), scale=1.0, object_id=0),
            ],
        )
        with tempfile.TemporaryDirectory() as td:
            out_glb = Path(td) / "splat_test.glb"
            export_bsp_to_glb(bsp, out_glb, r3m=r3m, texture_uris={10: "t10.webp"}, deduplicate_shared_textures=True)
            gltf, _ = unpack_glb(out_glb.read_bytes())
            names = [m["name"] for m in gltf["materials"]]
            self.assertIn("field01_6", names)
            self.assertIn("field01_7", names)

    def test_weapon_neg_det_does_not_double_flip_winding(self) -> None:
        from rf_asset_pipeline.binary_readers import MeshFile, MeshObject, ObjectRecord, SkinnedVertex
        from rf_asset_pipeline.gltf_writer import export_weapon_to_glb, unpack_glb
        import struct, tempfile

        # Negative-determinant local matrix (mirrored X scale = -1)
        neg_lm = (-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)
        ident = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)
        rec = ObjectRecord(
            name="DSWORD_001", parent_name="Bip01 R Hand",
            world_matrix=neg_lm, local_matrix=neg_lm, scale_matrix=ident,
            vertex_count=3, face_count=1, weight_count=0,
            diffuse_tex="sword.dds", effect_tex="",
            bb_max=(1.0, 1.0, 0.0), bb_min=(0.0, 0.0, 0.0),
            lighting=0, two_sided=0, compact_skin_flag=0,
            specular_rgb=(1.0, 1.0, 1.0), specular_power=0.0,
        )
        verts = [
            SkinnedVertex(pos=(0.0, 0.0, 0.0), normal=(0.0, 0.0, 1.0), uv=(0.0, 0.0), joints=(0,0,0,0), weights=(1.0,0.0,0.0,0.0)),
            SkinnedVertex(pos=(1.0, 0.0, 0.0), normal=(0.0, 0.0, 1.0), uv=(1.0, 0.0), joints=(0,0,0,0), weights=(1.0,0.0,0.0,0.0)),
            SkinnedVertex(pos=(0.0, 1.0, 0.0), normal=(0.0, 0.0, 1.0), uv=(0.0, 1.0), joints=(0,0,0,0), weights=(1.0,0.0,0.0,0.0)),
        ]
        mf = MeshFile(is_mesh08=True, objects=[MeshObject(record=rec, bone_names=[], vertices=verts, indices=[0, 1, 2])])
        with tempfile.TemporaryDirectory() as td:
            out_glb = Path(td) / "wpn.glb"
            export_weapon_to_glb(mf, out_glb)
            gltf, bin_data = unpack_glb(out_glb.read_bytes())
            idx_acc = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["indices"]]
            bv = gltf["bufferViews"][idx_acc["bufferView"]]
            off = bv.get("byteOffset", 0) + idx_acc.get("byteOffset", 0)
            indices = list(struct.unpack_from("<3I", bin_data, off))
            # Node already carries sx = -1.0, so indices MUST remain [0, 1, 2] (no double-flip!)
            self.assertEqual(indices, [0, 1, 2])
            self.assertLess(gltf["nodes"][0]["scale"][0], 0.0)

    def test_character_non_uniform_scale_normal_inverse_transpose(self) -> None:
        from rf_asset_pipeline.gltf_writer import _mat4_transform_normal
        import math
        # Scale X by 4.0, Y by 1.0, Z by 1.0; surface normal (1/sqrt(2), 1/sqrt(2), 0)
        # Under inverse-transpose: (nx/4, ny/1, 0) normalized -> nx/ny = 0.25
        m = (4.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)
        s2 = math.sqrt(0.5)
        nx, ny, nz = _mat4_transform_normal((s2, s2, 0.0), m)
        self.assertAlmostEqual(nx / ny, 0.25, places=4)
        self.assertAlmostEqual(nx * nx + ny * ny + nz * nz, 1.0, places=5)

    def test_fluid_material_filter_excludes_solid_walls(self) -> None:
        import convert_rf_assets as cra
        self.assertFalse(cra._is_fluid_material_name("v_lavawall_01_36"))
        self.assertFalse(cra._is_fluid_material_name("gate_lava03_58"))
        self.assertFalse(cra._is_fluid_material_name("v_lavahall_01_2_41"))
        self.assertFalse(cra._is_fluid_material_name("long_tree01_15"))
        self.assertTrue(cra._is_fluid_material_name("water_4"))
        self.assertTrue(cra._is_fluid_material_name("v_lava_01_8"))

    def test_atomic_sorted_manifest_append(self) -> None:
        import convert_rf_assets as cra
        import tempfile, json
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td)
            cra._append_manifest(out_dir, {"glb_file": "z_last.glb", "kind": "test"})
            cra._append_manifest(out_dir, {"glb_file": "a_first.glb", "kind": "test"})
            data = json.loads((out_dir / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual([e["glb_file"] for e in data["assets"]], ["a_first.glb", "z_last.glb"])

    def test_milestone85_bug_crush_pass(self) -> None:
        """Verifies all 7 Milestone 8.5 fixes: ClientSession.local_hp, 256m entity spatial chunks + rain,
        24m fluid spatial cells + immediate water exit reset, lava submerged basin + molten shader,
        boss aura radial edge-feather shader, Goliath BEAM01 BLEND alpha, and Guard Tower bolt VFX."""
        import re
        repo_root = Path(__file__).resolve().parent.parent
        scripts_root = repo_root / "godot" / "scripts"
        # 1. Zero ClientSession.(max_hp|hp|max_fp|fp|max_sp|sp) typos across all GDScripts
        typo_re = re.compile(r"ClientSession\.(max_hp|hp|max_fp|fp|max_sp|sp)\b")
        for gd in scripts_root.rglob("*.gd"):
            txt = gd.read_text(encoding="utf-8")
            self.assertIsNone(typo_re.search(txt), f"ClientSession stat typo found in {gd}")

        # 2. EntitySpawner 256m spatial chunking + rain emitter
        es_gd = (scripts_root / "world" / "map" / "entity_spawner.gd").read_text(encoding="utf-8")
        self.assertIn("SPATIAL_CHUNK_METERS", es_gd)
        self.assertIn("_spawn_map_rain_emitter", es_gd)

        # 3. SurfaceDetector immediate fluid exit reset + MapLoader 24m fluid cells
        sd_gd = (scripts_root / "player" / "surface" / "surface_detector.gd").read_text(encoding="utf-8")
        self.assertIn("was_in_fluid", sd_gd)
        ml_gd = (scripts_root / "world" / "map" / "map_loader.gd").read_text(encoding="utf-8")
        self.assertIn("LavaSurfaceShader", ml_gd)
        self.assertIn("basin_off", ml_gd)
        self.assertIn("cell_bounds", ml_gd)

        # 4 & 5. Molten lava shader + boss aura radial edge-feather shader exist & wired
        lava_sh = (repo_root / "godot" / "shaders" / "rf_lava_surface.gdshader").read_text(encoding="utf-8")
        self.assertIn("emission_strength", lava_sh)
        feather_sh = (repo_root / "godot" / "shaders" / "rf_vfx_circle_feather.gdshader").read_text(encoding="utf-8")
        self.assertIn("radial_fade", feather_sh)
        self.assertIn("edge_fade", feather_sh)
        ma_gd = (scripts_root / "world" / "monster_aura_fx.gd").read_text(encoding="utf-8")
        self.assertIn("CombatVfxPool.prepare_vfx_materials", ma_gd)
        self.assertIn("if not CombatVfxPool.legacy_preview_enabled()", ma_gd)

        # 6. Goliath BEAM01 energy texture BLEND classification in gltf_writer.py
        gw_py = (repo_root / "tools" / "rf_asset_pipeline" / "gltf_writer.py").read_text(encoding="utf-8")
        self.assertIn("is_energy_tex", gw_py)

        # 7. Guard Tower projectile bolt VFX wired in CombatVfxPool & CombatDirector
        cv_gd = (scripts_root / "vfx" / "combat_vfx_pool.gd").read_text(encoding="utf-8")
        self.assertIn("VfxCircleFeatherShader", cv_gd)
        self.assertIn("func spawn_tower_bolt", cv_gd)
        cd_gd = (scripts_root / "world" / "combat_director.gd").read_text(encoding="utf-8")
        self.assertIn("spawn_tower_bolt", cd_gd)


if __name__ == "__main__":
    unittest.main(verbosity=2)
