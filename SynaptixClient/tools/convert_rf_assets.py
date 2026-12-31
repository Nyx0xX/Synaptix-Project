#!/usr/bin/env python3
"""Offline RF Online AoP 4.15 Batch Asset Converter (`SynaptixClient/tools/`).

Reads immutable legacy assets from `RFO_AoP_415/Client/` (strictly READ-ONLY)
and writes Godot 4.8-ready spatially chunked `.glb` maps (`<= 64` surfaces/mesh,
1-based R3M->R3T slot parity, packed `lgt_atlas.png` on `UV2`, sky domes,
`.r3x` daytime atmosphere JSON, and `.ebp`/`.rpk` `MultiMesh`-ready `.r3e` entities),
rigged multi-part `.glb` characters (`Idle`/`Walk`/`Run`/`Attack`/`Jump` clips with
`sub_919AC0` / `sub_75EE60` `tick=160` loop continuity), lossless PNG
textures for `StreamedTexture2D`, and a deterministic SHA-256 `manifest.json` into
gitignored `SynaptixClient/godot/assets/generated/` (or custom `--out-dir`).
"""

from __future__ import annotations

from collections import defaultdict
import argparse
import hashlib
import io
import json
import os
import math
from pathlib import Path
import re
import struct
import sys
from typing import Any

from PIL import Image

from rf_asset_pipeline import (
    MAX_SURFACES_PER_MESH,
    RF_TO_GODOT_SCALE,
    MeshFile,
    R3mFile,
    R3tFile,
    RfsDirectoryResolver,
    RpkArchiveIndex,
    export_bsp_to_glb,
    export_character_to_glb,
    export_r3e_to_glb,
    export_weapon_to_glb,
    normalize_rpk_key,
    parse_ani,
    parse_bbx,
    parse_bn,
    parse_bsp,
    parse_ebp,
    parse_msh,
    parse_r3e,
    parse_r3m,
    parse_r3t,
    parse_r3x,
    rf_ebp_placement_to_godot_trs,
)
from rf_asset_pipeline.actors import export_npcs
from rf_asset_pipeline.audio import export_audio
from rf_asset_pipeline.collision import map_collision, surface_policies
from rf_asset_pipeline.native_portals import build_map_native_portal_payload, export_native_portals_all
from rf_asset_pipeline.protected import ProtectedFileError, is_protected_map
from rf_asset_pipeline.effects import export_effects
from rf_asset_pipeline.rain import export_rain

SCRIPT_DIR = Path(__file__).resolve().parent
SYNAPTIX_CLIENT_ROOT = SCRIPT_DIR.parent
WORKSPACE = SYNAPTIX_CLIENT_ROOT.parent
if SYNAPTIX_CLIENT_ROOT.name == "_astra_perfect_pipeline_drop":
    WORKSPACE = WORKSPACE.parent
DEFAULT_CLIENT_ROOT = WORKSPACE / "RFO_AoP_415" / "Client"
DEFAULT_OUT_DIR = SYNAPTIX_CLIENT_ROOT / "godot" / "assets" / "generated"

PLAYER_PRESETS: dict[str, tuple[str, str, str, str]] = {
    "BM": ("belmale_default", "belmale.bn", "DEFAULTBM.RFS", "BELMALE"),
    "BF": ("belfemale_default", "belfemale.bn", "DEFAULTBF.RFS", "BELFEMALE"),
    "CM": ("cormale_default", "cormale.bn", "DEFAULTCM.RFS", "CORMALE"),
    "CF": ("corfemale_default", "corfemale.bn", "DEFAULTCF.RFS", "CORFEMALE"),
    "AA": ("accretia_default", "accretia.bn", "DEFAULTAA.RFS", "ACCRETIA"),
}

WEAPON_PRESETS: dict[str, tuple[str, str]] = {
    "HORA_VULCAN": ("hora_vulcan_blade", "COM_WEAPON_TSWORD_156.msh"),
    "PATRON_RELIC": ("patron_relic_greatsword", "COM_WEAPON_TSWORD_176.msh"),
    "PVP_SOVEREIGN": ("pvp_sovereign_blade", "COM_WEAPON_TSWORD_117.msh"),
}

VFX_PRESETS: dict[str, tuple[str, str]] = {
    "SLASH_ARC": ("slash_arc", "skill_1/01_blow/cast/src/blow_3d02/blow_3d02.r3e"),
    "SLASH_CUT": ("slash_cut", "skill_1/01_s_cut/cast/src/a_3d02/a_3d02.r3e"),
    "BASIC_TRACE_CUT": ("basic_trace_cut", "weapon/d_act/atk_trace/cutting/trace.r3e"),
    "HIT_BURST": ("hit_burst", "skill_1/01_blow/dam/src/glow/cc.r3e"),
    "HIT_WAVE": ("hit_wave", "weapon/d_act/dam/src/cc_1/cc.r3e"),
    "CRIT_BURST": ("crit_burst", "weapon/critical/src/atk/atk.r3e"),
    "CRIT_WAVE": ("crit_wave", "weapon/critical/src/wave/wave.r3e"),
    "PIERCE_IMPALE": ("pierce_impale", "skill_1/01_prick/dam/src/needle_dam/needle_dam.r3e"),
    "FORCE_HOLY": ("force_mcircle", "force/mcircle/holy3/holy3.r3e"),
    "FORCE_FIRE": ("force_fire_circle", "force/mcircle/fire3/fire3.r3e"),
    "SKILL_AURA": ("skill_aura", "skill/01_fastshot/c/src/scast/scast.r3e"),
    "BUFF_SPEED": ("buff_speed", "character/loop/src/speed/sped.r3e"),
    "BUFF_SHIELD": ("buff_shield", "cskill/2f_shield/d/src/1_7/52692.r3e"),
    "HEAL_RECOVERY": ("heal_recovery", "cskill/2g_recovery/d/pr/skill.r3e"),
    "OVERDRIVE_AURA": ("overdrive_aura", "character/loop/src/theone/bela/aura.r3e"),
    "BOSS_BORN": ("monsters/boss_born", "mob/attck/boss/src/born/born.r3e"),
    "BOSS_ATK": ("monsters/boss_atk", "mob/attck/boss/src/atk1/atk1.r3e"),
    "BOSS_AURA_RING": ("monsters/boss_aura_ring", "character/loop/src/theone/cy/cy.r3e"),
}

# Authentic stock RF 4.15 monster VFX mapping (`spawn` plays once; `ambient` loops authentic aura/circle).
MONSTER_VFX_MAP: dict[str, dict[str, str]] = {
    "caliana_archer": {"spawn": "", "ambient": "", "attack": "", "hit": "hit_wave.glb", "death": ""},
    "eisen_assaulter": {"spawn": "", "ambient": "", "attack": "", "hit": "hit_wave.glb", "death": ""},
    "flem": {"spawn": "", "ambient": "", "attack": "", "hit": "hit_wave.glb", "death": ""},
    "bellato_guard": {"spawn": "", "ambient": "", "attack": "", "hit": "hit_wave.glb", "death": ""},
    "belphegor": {"spawn": "monsters/boss_born.glb", "ambient": "force_fire_circle.glb", "attack": "monsters/boss_atk.glb", "hit": "crit_burst.glb", "death": ""},
    "calliana_princess": {"spawn": "monsters/boss_born.glb", "ambient": "force_mcircle.glb", "attack": "monsters/boss_atk.glb", "hit": "crit_burst.glb", "death": ""},
    "dagan": {"spawn": "monsters/boss_born.glb", "ambient": "force_fire_circle.glb", "attack": "monsters/boss_atk.glb", "hit": "crit_burst.glb", "death": ""},
    "holystone_keeper": {"spawn": "monsters/boss_born.glb", "ambient": "force_mcircle.glb", "attack": "monsters/boss_atk.glb", "hit": "crit_burst.glb", "death": ""},
}

MONSTER_PRESETS: dict[str, tuple[str, str, str, str]] = {
    "CALIANA": ("caliana_archer", "CALLIANAARCHER.bn", "CALLIANAARCHER.msh", "CALLIANAARCHER"),
    "ASSAULTER": ("eisen_assaulter", "EISENASSAULTER.BN", "EISENASSAULTER.msh", "EISENASSAULTER"),
    "FLEM": ("flem", "FLEM.bn", "FLEM.msh", "FLEM"),
    "BELGUARD": ("bellato_guard", "BELGUARD.bn", "BELGUARD.msh", "BELGUARD"),
    "BELPHEGOR": ("belphegor", "BELPHEGOR.bn", "BELPHEGOR.msh", "BELPHEGOR"),
    "CALLIANAPRINCESS": ("calliana_princess", "CALLIANAPRINCESS.bn", "CALLIANAPRINCESS.msh", "CALLIANAPRINCESS"),
    "DAGAN": ("dagan", "DAGAN.bn", "DAGAN.msh", "DAGAN"),
    "HOLYSTONEKEEPER": ("holystone_keeper", "HOLYSTONEKEEPER.bn", "HOLYSTONEKEEPER.msh", "HOLYSTONEKEEPER"),
}

# Authentic RF Online AoP 4.15 Cora Animus Presets (`Character/Animus/{Bone,Mesh,Ani,Tex}`)
ANIMUS_PRESETS: dict[str, tuple[str, str, str, str]] = {
    "PAIMON": ("paimon", "PAIMON_MASTER.bn", "PAIMON_MASTER.msh", "PAIMON_MASTER"),
    "HECATE": ("hecate", "HECATE_MASTER.bn", "HECATE_MASTER.msh", "HECATE_MASTER"),
    "INANNA": ("inanna", "INANNA_MASTER.bn", "INANNA_MASTER.msh", "INANNA_MASTER"),
    "ISIS": ("isis", "ISIS_MASTER.bn", "ISIS_MASTER.msh", "ISIS_MASTER"),
}

# Authentic RF Online AoP 4.15 Bellato MAU Presets (`Character/Unit/{Bone,Mesh,Ani,Tex}`)
# Milestone 8: Upgraded to Lv 75 Endgame Armed Tier `048` (`75UnitMesh.RFS`) with Energy Beam Blade
# (`75lv_go_BEAM01_D`) on Goliath (`37,269` verts) and full twin artillery cannons on Catapult (`32,157` verts).
UNIT_PRESETS: dict[str, tuple[str, str, tuple[str, ...], str, str]] = {
    "GOLIATH": (
        "goliath",
        "GOLIATH.bn",
        (
            "GOLIATH_HELMET_048.msh",
            "GOLIATH_UPPER_048.msh",
            "GOLIATH_LOWER_048.msh",
            "GOLIATH_ARMS_048.msh",
            "GOLIATH_SHOULDER_048.msh",
            "GOLIATH_BACK_048.msh",
        ),
        "GOLIATH",
        "12",
    ),
    "CATAPULT": (
        "catapult",
        "CATAPULT.bn",
        (
            "CATAPULT_HELMET_048.msh",
            "CATAPULT_UPPER_048.msh",
            "CATAPULT_LOWER_048.msh",
            "CATAPULT_ARMS_048.msh",
            "CATAPULT_SHOULDER_048.msh",
            "CATAPULT_BACK_048.msh",
        ),
        "CATAPULT",
        "32",
    ),
}

# Authentic RF Online AoP 4.15 Guard Tower Presets (`Character/GuardTower/{Bone,Mesh,Ani,Tex}`)
GUARDTOWER_PRESETS: dict[str, tuple[str, str, str, str]] = {
    "BELLATO": ("bellato_tower", "BELLATO_GUARDTOWER_000.bn", "BELLATO_GUARDTOWER_000.msh", "BELLATO_GUARDTOWER_000"),
    "CORA": ("cora_tower", "CORA_GUARDTOWER_020.bn", "CORA_GUARDTOWER_020.msh", "CORA_GUARDTOWER_020"),
    "ACCRETIA": ("accretia_tower", "ACCRETIA_GUARDTOWER_040.bn", "ACCRETIA_GUARDTOWER_040.msh", "ACCRETIA_GUARDTOWER_040"),
}

RACE_ARMOR_CONFIGS: dict[str, tuple[str, str, dict[str, tuple[str, str]]]] = {
    "BM": (
        "bm",
        "belmale.bn",
        {
            "t0_recruit": ("000", "BMW00.RFS"),
            "t1_warrior": ("012", "BMW10.RFS"),
            "t2_ranger": ("084", "BMR00.RFS"),
            "t3_mystic": ("168", "BMF00.RFS"),
        },
    ),
    "BF": (
        "bf",
        "belfemale.bn",
        {
            "t0_recruit": ("000", "BFW00.RFS"),
            "t1_warrior": ("012", "BFW10.RFS"),
            "t2_ranger": ("084", "BFR00.RFS"),
            "t3_mystic": ("168", "BFF00.RFS"),
        },
    ),
    "CM": (
        "cm",
        "cormale.bn",
        {
            "t0_recruit": ("000", "CMW00.RFS"),
            "t1_warrior": ("012", "CMW10.RFS"),
            "t2_ranger": ("084", "CMR00.RFS"),
            "t3_mystic": ("168", "CMF00.RFS"),
        },
    ),
    "CF": (
        "cf",
        "corfemale.bn",
        {
            "t0_recruit": ("000", "CFW00.RFS"),
            "t1_warrior": ("012", "CFW10.RFS"),
            "t2_ranger": ("084", "CFR00.RFS"),
            "t3_mystic": ("168", "CFF00.RFS"),
        },
    ),
    "AA": (
        "aa",
        "accretia.bn",
        {
            "t0_recruit": ("000", "AAW00.RFS"),
            "t1_warrior": ("012", "AAW10.RFS"),
            "t2_ranger": ("084", "AAR00.RFS"),
            "t3_mystic": ("168", "AAF00.RFS"),
        },
    ),
}

BM_ARMOR_TIERS: dict[str, tuple[str, str]] = RACE_ARMOR_CONFIGS["BM"][2]

ARMOR_SLOT_TOKENS: tuple[tuple[str, str], ...] = (
    ("helmet", "HELMET"),
    ("upper", "UPPER"),
    ("lower", "LOWER"),
    ("gauntlet", "GLOVES"),
    ("shoe", "SHOES"),
)

CORE_MAPS: tuple[str, ...] = ("NeutralBS1", "NeutralCS1", "NeutralAS1", "Sette")
WAR_MAPS: tuple[str, ...] = ("Platform01", "Elan", "Cauldron01")
M7_MAPS: tuple[str, ...] = ("resources", "neutralBS2", "neutralCS2", "neutralAS2", "Mountain_Beast", "Exile_Land")
WAR_MAP_BGM_TRACKS: dict[str, str] = {
    "Platform01": "BGM/Platform01.mp3",
    "Etherfall": "BGM/Etherfall_00.mp3",
    "Cauldron01": "BGM/Cauldron_Field_00.mp3",
}
M7_MAP_BGM_TRACKS: dict[str, str] = {
    "resources": "BGM/Battle_00.mp3",
    "neutralBS2": "BGM/NeutralBS2_00.mp3",
    "neutralCS2": "BGM/NeutralCS2_00.mp3",
    "neutralAS2": "BGM/NeutralAS2_00.mp3",
    "Mountain_Beast": "BGM/Quest_Field_00.mp3",
    "Exile_Land": "BGM/Battle_Dungeon_Field_00.mp3",
}


def enforce_write_guardrail(client_root: Path, out_dir: Path) -> None:
    resolved_out = out_dir.resolve()
    resolved_client = client_root.resolve()
    out_parts_upper = {p.upper() for p in resolved_out.parts}
    if ({"RFO_AOP_415", "CUSTOM_4K"} & out_parts_upper or resolved_out == resolved_client
            or resolved_client in resolved_out.parents or resolved_out in resolved_client.parents):
        raise PermissionError(
            f"SINGLE-DOOR DEPLOY LAW VIOLATION: Refusing to write inside read-only '{resolved_out}'."
        )


def _unprotected_maps(names):
    for name in names:
        if is_protected_map(name):
            print(f"[SKIP] Protected remastered map: {name}")
        else:
            yield name


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(65_536):
            h.update(chunk)
    return h.hexdigest()


def _dds_has_non_opaque_alpha(unlocked_dds: bytes) -> bool:
    """Zero-dependency block-level DDS alpha detector (BC1/DXT1 1-bit cutout, BC2/DXT3, BC3/DXT5, RGBA8).
    Returns `True` ONLY if the top mipmap level contains genuinely non-opaque pixels (`alpha < 250`).
    """
    if len(unlocked_dds) <= 128 or unlocked_dds[:4] != b"DDS ":
        return False
    height, width = struct.unpack_from("<II", unlocked_dds, 12)
    pf_flags = struct.unpack_from("<I", unlocked_dds, 80)[0]
    fourcc = unlocked_dds[84:88]
    if not width or not height:
        return False
    blocks_x = (width + 3) // 4
    blocks_y = (height + 3) // 4
    num_blocks = blocks_x * blocks_y
    pos = 128

    if pf_flags & 0x4:  # DDPF_FOURCC
        if fourcc not in (b"DXT1", b"DXT3", b"DXT5"):
            return False
        stride = 8 if fourcc == b"DXT1" else 16
        if len(unlocked_dds) < pos + stride * num_blocks:
            return False
        for block in range(num_blocks):
            off = pos + block * stride
            if fourcc == b"DXT1":
                c0, c1, bits = struct.unpack_from("<HHI", unlocked_dds, off)
                if c0 > c1 or not (bits & (bits >> 1) & 0x55555555):
                    continue
                shift, opaque_codes = 2, {0, 1, 2}
            elif fourcc == b"DXT3":
                bits = struct.unpack_from("<Q", unlocked_dds, off)[0]
                if bits == 0xFFFFFFFFFFFFFFFF:
                    continue
                shift, opaque_codes = 4, {15}
            else:
                # BC3 endpoints are palette entries, not necessarily sampled pixels.
                a0, a1 = unlocked_dds[off : off + 2]
                if a0 > a1 >= 250:
                    continue
                den = 7 if a0 > a1 else 5
                palette = [a0, a1] + [
                    ((den - i) * a0 + i * a1) // den for i in range(1, den)
                ]
                if den == 5:
                    palette.extend((0, 255))
                shift, opaque_codes = 3, {i for i, a in enumerate(palette) if a >= 250}
                bits = int.from_bytes(unlocked_dds[off + 2 : off + 8], "little")
            # Blocks at the bottom/right may contain padding outside the top mip.
            nx = min(4, width - (block % blocks_x) * 4)
            ny = min(4, height - (block // blocks_x) * 4)
            mask = (1 << shift) - 1
            for y in range(ny):
                for x in range(nx):
                    if ((bits >> (shift * (4 * y + x))) & mask) not in opaque_codes:
                        return True
        return False

    if pf_flags & 0x1:  # DDPF_ALPHAPIXELS (uncompressed RGBA/BGRA)
        rgb_bits, _rm, _gm, _bm, a_mask = struct.unpack_from("<5I", unlocked_dds, 88)
        if rgb_bits in (16, 32) and a_mask != 0:
            step = rgb_bits // 8
            pitch = width * step
            if struct.unpack_from("<I", unlocked_dds, 8)[0] & 8:
                pitch = max(pitch, struct.unpack_from("<I", unlocked_dds, 20)[0])
            if len(unlocked_dds) < pos + pitch * height:
                return False
            for y in range(height):
                for x in range(width):
                    px = struct.unpack_from("<H" if step == 2 else "<I", unlocked_dds, pos + y * pitch + x * step)[0]
                    if (px & a_mask) * 255 < 250 * a_mask:
                        return True
    return False


def transcode_dds_with_alpha_probe(
    unlocked_dds: bytes, out_stem: Path, *, lossless: bool = True
) -> tuple[Path, bool]:
    """Write core glTF PNG; lossless=False explicitly requests legacy lossy WebP."""
    out_stem.parent.mkdir(parents=True, exist_ok=True)
    try:
        from PIL import Image  # type: ignore

        with Image.open(io.BytesIO(unlocked_dds)) as img:
            rgba = img.convert("RGBA")
            min_alpha, _ = rgba.getchannel("A").getextrema()
            has_real_alpha = min_alpha < 250
            image = rgba if min_alpha < 255 else rgba.convert("RGB")
    except (ImportError, OSError, ValueError, NotImplementedError, KeyError, SyntaxError):
        has_real_alpha = _dds_has_non_opaque_alpha(unlocked_dds)
        dds_path = out_stem.with_suffix(".dds")
        dds_path.write_bytes(unlocked_dds)
        return dds_path, has_real_alpha
    # Do not turn write failures into successful DDS exports. PNG also retains hidden RGB.
    path = out_stem.with_suffix(".png" if lossless else ".webp")
    if lossless:
        image.save(path, format="PNG", compress_level=4)
    else:
        image.save(path, format="WEBP", quality=92, method=4)
    return path, has_real_alpha


def maybe_transcode_dds_to_webp(unlocked_dds: bytes, out_stem: Path) -> Path:
    """Legacy public name. Like the other GLB paths this now defaults to PNG."""
    saved_path, _has_alpha = transcode_dds_with_alpha_probe(unlocked_dds, out_stem)
    return saved_path


def _decode_lightmap_dds_to_pil_rgb(unlocked_dds: bytes) -> Any:
    """Decodes an uncompressed `16-bit R5G6B5` or `32-bit` `*Lgt.r3t` DDS blob to a PIL `RGB` Image."""
    from PIL import Image  # type: ignore

    try:
        with Image.open(io.BytesIO(unlocked_dds)) as im:
            return im.convert("RGB")
    except (OSError, NotImplementedError, ValueError):
        if len(unlocked_dds) < 128 or unlocked_dds[:4] != b"DDS ":
            raise
        height, width = struct.unpack_from("<II", unlocked_dds, 12)
        if struct.unpack_from("<4I", unlocked_dds, 88) != (16, 0xF800, 0x07E0, 31):
            raise
        # Old Pillow builds may lack DDS RGB565 support. Never pad truncated pixels.
        return Image.frombytes("RGB", (width, height), unlocked_dds[128:], "raw", "BGR;16")


def _atlas_layout(num_pages: int, max_w: int, max_h: int, g: int) -> tuple[int, int, int, int]:
    """Near-square in pixels, not cells; do not silently downsample any page."""
    slots = num_pages + 1
    if not (1 <= max_w <= 2048 and 1 <= max_h <= 2048):
        raise ValueError(f"Invalid RF lightmap dimensions {max_w} x {max_h}")
    cell_w, cell_h = max_w + 2 * g, max_h + 2 * g
    cols = min(slots, math.ceil(math.sqrt(slots * cell_h / cell_w)))
    rows = math.ceil(slots / cols)
    if max(cols * cell_w, rows * cell_h) > 8192:
        raise ValueError("Lightmap atlas exceeds 8192 px per axis")
    return cols, rows, max_w, max_h


def _terrain_records(r3m: R3mFile | None, groups: Any, uris: dict[int, str], pages: int) -> dict[str, Any]:
    """One record per exported material name. D3D layer slots are 1-based."""
    splats: dict[str, dict[str, Any]] = {}
    clamp: dict[str, bool] = {}
    lighting: dict[str, int] = {}
    lit = {g.mtl_id for g in groups if g.face_num and 0 <= g.lgt_id < pages}
    for idx, mat in enumerate(r3m.materials if r3m else []):
        if not mat.name or not mat.layers:
            continue
        clamp[mat.name] = bool(mat.layers[0].flags & 0x10000)
        lighting[mat.name] = (1 if idx in lit else 2) if mat.flags & 1 else 0
        if not mat.flags & 0x40:
            continue
        if len(mat.layers) not in (3, 5, 7) or any(not uris.get(l.tex_id) for l in mat.layers):
            raise ValueError(f"Incomplete terrain layer pair or unresolved texture: {mat.name}")
        scales = [1.0] * 4
        rec: dict[str, Any] = {"base": uris[mat.layers[0].tex_id], "uv_scales": scales}
        for slot, layer in enumerate([mat.layers[0], *mat.layers[1::2]]):
            if layer.flags & 0x80:
                if layer.scale_start != layer.scale_end:
                    raise ValueError(f"Animated terrain UV scale not supported: {mat.name}")
                scales[slot] = layer.scale_start / 256.0
            if slot:
                rec[f"l{slot}_tex"] = uris[layer.tex_id]
                rec[f"l{slot}_mask"] = uris[mat.layers[2 * slot].tex_id]
        splats[mat.name] = rec
    return {"terrain_splat_materials": splats, "terrain_clamp_materials": clamp,
            "terrain_lighting_modes": lighting}


def build_lightmap_atlas(
    lgt_r3t: R3tFile,
    atlas_out_path: Path,
    gutter_px: int = 4,
) -> tuple[int, int, int, int, int, int] | None:
    """Packs all `N` `*Lgt.r3t` pages plus 1 neutral `RGB(128,128,128)` `MODULATE2X` slot into a single
    `lgt_atlas.png` with a `gutter_px`-wide edge-clamped border around every tile so bilinear & block
    filtering never bleed across adjacent lightmap pages (`0` extra draw calls!).
    Returns `(atlas_cols, atlas_rows, cell_w, cell_h, num_lgt_pages, gutter_px)`.
    """
    if not lgt_r3t.textures:
        return None
    try:
        from PIL import Image  # type: ignore
    except Exception:
        return None

    g = max(0, int(gutter_px))
    num_pages = len(lgt_r3t.textures)
    max_w = max(t.dds_info.width for t in lgt_r3t.textures)
    max_h = max(t.dds_info.height for t in lgt_r3t.textures)
    cols, rows, inner_w, inner_h = _atlas_layout(num_pages, max_w, max_h, g)
    cell_w = inner_w + 2 * g
    cell_h = inner_h + 2 * g

    atlas = Image.new("RGB", (cols * cell_w, rows * cell_h), (128, 128, 128))

    resampling_ns = getattr(Image, "Resampling", Image)
    resample_bi = resampling_ns.BILINEAR
    resample_near = resampling_ns.NEAREST
    for idx, entry in enumerate(lgt_r3t.textures):
        tile_img = _decode_lightmap_dds_to_pil_rgb(entry.unlocked_dds)
        if tile_img.size != (inner_w, inner_h):
            tile_img = tile_img.resize((inner_w, inner_h), resample_bi)
        ox = (idx % cols) * cell_w
        oy = (idx // cols) * cell_h
        atlas.paste(tile_img, (ox + g, oy + g))
        if g > 0:
            top_strip = tile_img.crop((0, 0, inner_w, 1)).resize((inner_w, g), resample_near)
            bot_strip = tile_img.crop((0, inner_h - 1, inner_w, inner_h)).resize((inner_w, g), resample_near)
            left_strip = tile_img.crop((0, 0, 1, inner_h)).resize((g, inner_h), resample_near)
            right_strip = tile_img.crop((inner_w - 1, 0, inner_w, inner_h)).resize((g, inner_h), resample_near)
            atlas.paste(top_strip, (ox + g, oy))
            atlas.paste(bot_strip, (ox + g, oy + g + inner_h))
            atlas.paste(left_strip, (ox, oy + g))
            atlas.paste(right_strip, (ox + g + inner_w, oy + g))
            atlas.paste(Image.new("RGB", (g, g), tile_img.getpixel((0, 0))), (ox, oy))
            atlas.paste(Image.new("RGB", (g, g), tile_img.getpixel((inner_w - 1, 0))), (ox + g + inner_w, oy))
            atlas.paste(Image.new("RGB", (g, g), tile_img.getpixel((0, inner_h - 1))), (ox, oy + g + inner_h))
            atlas.paste(
                Image.new("RGB", (g, g), tile_img.getpixel((inner_w - 1, inner_h - 1))),
                (ox + g + inner_w, oy + g + inner_h),
            )

    atlas_out_path.parent.mkdir(parents=True, exist_ok=True)
    if atlas_out_path.suffix.lower() == ".png":
        atlas.save(atlas_out_path, format="PNG", compress_level=4)
    else:
        atlas.save(atlas_out_path, format="WEBP", lossless=True, method=4)
    return (cols, rows, cell_w, cell_h, num_pages, g)


def build_detail_grain_texture(detail_out_path: Path, size: int = 256) -> bool:
    """Generates a deterministic, tileable multi-octave organic turf/stone micro-detail texture centered
    around `RGB(128, 128, 128)` (`MODULATE2X` neutral = `0.5`) so stretched `256x256` RF field tiles
    (`bmd_f001..bmd_f041`) stay sharp close to the camera without altering macro terrain color.
    """
    try:
        from PIL import Image  # type: ignore
    except Exception:
        return False

    def _hash2d(ix: int, iy: int, period: int, seed: int) -> float:
        wx = ix % period
        wy = iy % period
        n = (wx * 374761393 + wy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
        n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
        return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0

    def _value_noise_periodic(u: float, v: float, freq: int, seed: int) -> float:
        x = u * freq
        y = v * freq
        x0 = int(math.floor(x))
        y0 = int(math.floor(y))
        fx = x - x0
        fy = y - y0
        sx = fx * fx * (3.0 - 2.0 * fx)
        sy = fy * fy * (3.0 - 2.0 * fy)
        v00 = _hash2d(x0, y0, freq, seed)
        v10 = _hash2d(x0 + 1, y0, freq, seed)
        v01 = _hash2d(x0, y0 + 1, freq, seed)
        v11 = _hash2d(x0 + 1, y0 + 1, freq, seed)
        nx0 = v00 + (v10 - v00) * sx
        nx1 = v01 + (v11 - v01) * sx
        return nx0 + (nx1 - nx0) * sy

    buf = bytearray(size * size * 3)
    for py in range(size):
        v = py / float(size)
        for px in range(size):
            u = px / float(size)
            n1 = _value_noise_periodic(u, v, 16, 11)
            n2 = _value_noise_periodic(u, v, 48, 37)
            n3 = _value_noise_periodic(u, v, 112, 73)
            # Anisotropic blade/pore micro-fiber along diagonal
            blade = _value_noise_periodic((u + v) % 1.0, (v * 2.0) % 1.0, 96, 109)
            val = (n1 * 0.20 + n2 * 0.30 + n3 * 0.28 + blade * 0.22) - 0.5
            lum = int(max(76, min(180, round(128.0 + val * 96.0))))
            g_lum = int(max(76, min(182, round(128.0 + val * 102.0))))
            off = (py * size + px) * 3
            buf[off] = lum
            buf[off + 1] = g_lum
            buf[off + 2] = int(max(74, min(178, round(128.0 + val * 90.0))))

    detail_out_path.parent.mkdir(parents=True, exist_ok=True)
    Image.frombytes("RGB", (size, size), bytes(buf)).save(
        detail_out_path, format="WEBP", lossless=True, method=4
    )
    return True


def _argb_to_hex_rgb(argb: int) -> str:
    r = (argb >> 16) & 0xFF
    g = (argb >> 8) & 0xFF
    b = argb & 0xFF
    return f"#{r:02x}{g:02x}{b:02x}"


def _sanitize_slug(raw: str) -> str:
    s = re.sub(r"[^a-zA-Z0-9_]+", "_", raw.strip().lower()).strip("_")
    return s or "entity"


def _export_map_sky_domes(map_dir: Path, out_map_dir: Path, map_name: str) -> list[dict[str, Any]]:
    sky_records: list[dict[str, Any]] = []
    sky_out_dir = out_map_dir / f"{map_name}_sky"
    sky_tex_dir = sky_out_dir / "textures"

    def weather_emitter(slot: int, path: str, mode: int) -> dict[str, Any]:
        # These are camera-relative R3X particles, NOT stationary EBP placements.
        rec: dict[str, Any] = {"slot": slot, "path": path, "id": mode, "status": "missing_spt"}
        index = _get_cached_rpk_index(map_dir.parent / "Entity")
        data = index.read(path)
        if not data:
            return rec
        fields: dict[str, str] = {}
        keys: list[dict[str, Any]] = []
        for line in data.decode("cp949", "replace").splitlines():
            line = line.split(";", 1)[0].split("//", 1)[0].strip()
            if not line:
                continue
            parts = line.split(None, 1)
            name = parts[0].lower()
            value = parts[1] if len(parts) == 2 else ""
            if name == "time":
                # cora_cir_light has a literal "8power" token.
                stamp = re.match(r"[\d.]+", value)
                if stamp:
                    keys.append({"time": float(stamp[0])})
            elif keys and name in ("alpha", "color", "scale"):
                keys[-1][name] = [float(v) for v in value.split()]
            elif not keys:
                fields[name] = value

        def ranges(field: str) -> list[list[float]]:
            bounds = []
            for token in re.findall(r"rand\([^)]*\)|-?[\d.]+", field):
                nums = [float(v) for v in re.findall(r"-?[\d.]+", token)]
                bounds.append([min(nums), max(nums)])
            return bounds

        source = normalize_rpk_key(fields.get("entity_file", ""))
        rec.update(entity=source, status="missing_particle_asset", night="night" in fields)
        mesh, mat, tex = (index.read(source[:-4] + ext) for ext in (".r3e", ".r3m", ".r3t"))
        if not mesh or not mat or not tex:
            return rec
        verts = parse_r3e(mesh).vertices
        layer = parse_r3m(mat).materials[0].layers[0]
        textures = parse_r3t(tex).textures
        if not verts or not 1 <= layer.tex_id <= len(textures):
            return rec
        box = ranges(fields.get("pos", ""))
        power = ranges(fields.get("start_power", "0 0 0"))
        if len(box) != 3 or len(power) != 3 or "live_time" not in fields or "num" not in fields:
            rec["status"] = "unsupported_spt"
            return rec
        texture = textures[layer.tex_id - 1]
        dds = texture.unlocked_dds
        # e_cora/cir_light: complete BC3 mip chain but missing DDS_PIXELFORMAT
        # size and DDPF_FOURCC. Repair the decode copy only after checking sizes.
        if dds[76:88] == bytes(8) + b"DXT5":
            height, width = struct.unpack_from("<II", dds, 12)
            levels = struct.unpack_from("<I", dds, 28)[0]
            if width == height == 256 and levels == 9 and len(dds) == 128 + sum(
                16 * max(1, 64 >> i) ** 2 for i in range(9)
            ):
                dds = dds[:76] + struct.pack("<II", 32, 4) + dds[84:]
                rec["dds_pixel_format_repaired"] = True
        saved, _ = transcode_dds_with_alpha_probe(dds, sky_tex_dir / f"weather_{slot}")
        rec.update(
            status="ready", texture_rel=saved.relative_to(out_map_dir).as_posix(),
            size_m=[(max(v[i] for v in verts) - min(v[i] for v in verts)) * RF_TO_GODOT_SCALE for i in (0, 1)],
            amount=int(fields["num"]), lifetime=float(fields["live_time"]),
            speed=float(fields.get("time_speed", "1")), box=box, power=power,
            gravity=[float(v) for v in fields.get("gravity", "0 0 0").split()],
            scale=ranges(fields.get("start_scale", "1"))[0],
            color=[int(v) for v in fields.get("start_color", "255 255 255").split()],
            alpha=int(fields.get("start_alpha", "255")), blend=int(fields.get("alpha_type", "1")),
            keys=keys,
        )
        return rec

    # `CLevel` prefers `Sky2` (`dword_BD4228 = 1` procedural daytime + cloud layers) over `Sky`
    for sub_name, is_sky2 in (("Sky2", True), ("Sky", False)):
        sub_dir = next(
            (p for p in map_dir.iterdir() if p.is_dir() and p.name.lower() == sub_name.lower()),
            None,
        )
        if sub_dir is None:
            continue
        r3e_files = _unique_case_insensitive_files(sub_dir, "*.r3e")
        if not r3e_files:
            continue
        # Medicallab2 has a second loose set inside Sky, not a Sky2 folder.
        expected = (map_dir.name + sub_name).casefold()
        r3e_path = next((p for p in r3e_files if p.stem.casefold() == expected), r3e_files[0])
        r3e_obj = parse_r3e(r3e_path.read_bytes())

        companions = {p.name.casefold(): p for p in sub_dir.iterdir() if p.is_file()}
        quarantined = [
            {"file": p.name, "reason": "empty_r3t"}
            for p in companions.values() if p.suffix.lower() == ".r3t" and not p.stat().st_size
        ]
        for item in quarantined:
            print(f"[WARN] {map_name}/{sub_name}/{item['file']}: quarantined empty R3T")
        r3m_path = companions.get(r3e_path.stem.casefold() + ".r3m")
        r3m_data = r3m_path.read_bytes() if r3m_path else b""
        r3m_obj = parse_r3m(r3m_data) if r3m_data else None
        # R3M's generic reader stops at rotation. Read sky scale and atlas
        # values from the same validated 46-byte layer spans (sub_8E8880).
        tracks: dict[str, Any] = {}
        cursor = 8
        for mid, material in enumerate(r3m_obj.materials if r3m_obj else []):
            cursor += 144
            for li, layer in enumerate(material.layers):
                track: dict[str, Any] = {}
                if layer.flags & 0x80:
                    start, end, rate = struct.unpack_from("<3h", r3m_data, cursor + 28)
                    track.update(scale=start / 256, scale_end=end / 256, scale_rate=rate / 256)
                if layer.flags & 0x800:
                    frames, speed = struct.unpack_from("<2h", r3m_data, cursor + 40)
                    track.update(frames=frames // 256, fps=speed / 256)
                if track:
                    tracks[f"{mid}_{li}"] = track
                cursor += 46

        tex_uris: dict[int, str] = {}
        tex_alpha: dict[int, bool] = {}
        r3t_path = companions.get(r3e_path.stem.casefold() + ".r3t")
        if r3t_path and r3t_path.stat().st_size:
            r3t_obj = parse_r3t(r3t_path.read_bytes(), is_lightmap=False)
            for idx, entry in enumerate(r3t_obj.textures):
                slot_1based = idx + 1
                stem = f"{sub_name.lower()}_{slot_1based:02d}_{_sanitize_slug(Path(entry.name).stem)}"
                saved, has_a = transcode_dds_with_alpha_probe(entry.unlocked_dds, sky_tex_dir / stem)
                tex_uris[slot_1based] = f"textures/{saved.name}"
                tex_alpha[slot_1based] = has_a

        glb_name = f"{r3e_path.stem.lower()}.glb"
        glb_path = sky_out_dir / glb_name
        stats = export_r3e_to_glb(
            r3e_obj,
            glb_path,
            r3m=r3m_obj,
            texture_uris=tex_uris,
            texture_has_alpha=tex_alpha,
            is_sky=True,
            daytime_only=False,  # keep night groups; SkyController defaults to noon
            sky_radius_m=480.0,
        )
        sky_records.append(
            {
                "kind": "sky2" if is_sky2 else "sky",
                "name": r3e_path.stem,
                "glb_rel": f"{map_name}_sky/{glb_name}",
                "procedural_daytime": is_sky2,
                "uv_tracks": tracks,
                "quarantined_files": quarantined,
                "unused_meshes": [p.name for p in r3e_files if p != r3e_path],
                "stats": stats,
            }
        )
    r3x_files = _unique_case_insensitive_files(map_dir, "*.r3x")
    if sky_records and r3x_files:
        env = parse_r3x(r3x_files[0].read_bytes())
        # Attach once per map, not per variant. All shipped R3X emitter maps have a dome.
        sky_records[0]["weather_emitters"] = [
            weather_emitter(slot, path, mode)
            for slot, path, mode in ((1, env.env1_path, env.env1_id), (2, env.env2_path, env.env2_id))
            if path and mode in (1, 2)
        ]
    return sky_records


def _export_map_ebp_entities(
    client_root: Path,
    out_map_dir: Path,
    map_name: str,
    ebp_path: Path,
) -> dict[str, Any]:
    raw = ebp_path.read_bytes()
    ebp = parse_ebp(raw)
    # Pair 4 byte +1 is not a reliable "exists" predicate (e.g. 0xCD).
    # Preserve it for audit without changing the shared binary reader.
    def_offset = 388 + sum(struct.unpack_from("<I", raw, 8 + i * 8)[0] for i in range(4))
    exists_bytes = raw[def_offset + 1:def_offset + 84 * len(ebp.entity_defs):84]
    del raw
    entity_dir = client_root / "Map" / "Entity"
    rpk_index = _get_cached_rpk_index(entity_dir)
    # Some zones ship an entire loose subtree (e_battledungeon2). Match
    # complete keys only; never substitute a different zone's same-named prop.
    loose: dict[str, Path] = {}
    entity_root = entity_dir.resolve()
    for path in sorted(entity_dir.rglob("*")):
        if (path.suffix.lower() in {".r3e", ".r3m", ".r3t", ".spt"} and path.is_file()
                and path.resolve().is_relative_to(entity_root)):
            loose.setdefault(normalize_rpk_key(path.relative_to(entity_dir).as_posix()), path)

    def locate(key: str) -> dict[str, Any]:
        entry = rpk_index.entries.get(key)
        if entry is not None:
            pack, offset, size = entry
            return {"storage": "rpk", "path": pack.name, "offset": offset, "size": size}
        if key in loose:
            path = loose[key]
            return {"storage": "loose", "path": path.relative_to(entity_dir).as_posix(),
                    "offset": 0, "size": path.stat().st_size}
        return {"storage": "missing"}

    def read(key: str) -> bytes | None:
        data = rpk_index.read(key)
        return loose[key].read_bytes() if data is None and key in loose else data

    placements_by_eid: dict[int, list[int]] = defaultdict(list)
    for index, pl in enumerate(ebp.entity_placements):
        placements_by_eid[pl.entity_id].append(index)

    def instance(index: int) -> list[float]:
        pl = ebp.entity_placements[index]
        pos, angles, scale = rf_ebp_placement_to_godot_trs(
            pl.pos, pl.rot_x, pl.rot_y, pl.scale, unit_scale=RF_TO_GODOT_SCALE
        )
        return [*pos, *angles, scale]

    ent_out_dir = out_map_dir / f"{map_name}_entities"
    ent_tex_dir = ent_out_dir / "textures"
    exported_defs: list[dict[str, Any]] = []
    exported_instances = 0
    skipped_particles = 0
    rain = export_rain(client_root, out_map_dir, map_name, ebp)
    unresolved_entities: list[str] = []
    references: list[dict[str, Any]] = []

    for edef in ebp.entity_defs:
        pls = placements_by_eid.pop(edef.entity_id, [])
        rpk_key = normalize_rpk_key(edef.name)
        src = locate(rpk_key)
        ref: dict[str, Any] = {
            "entity_id": edef.entity_id, "raw_name": edef.name, "source_key": rpk_key,
            "exists_byte": exists_bytes[edef.entity_id], "is_particle": edef.is_particle,
            "source": src, "flag": edef.flag, "shader_id": edef.shader_id,
            "factors": edef.factors, "fade_rf": [edef.fade_start, edef.fade_end],
            "placement_indices": pls, "instances": [instance(i) for i in pls],
            "bounds_rf": [[*ebp.entity_placements[i].bb_min, *ebp.entity_placements[i].bb_max] for i in pls],
            "status": "unplaced",
        }
        references.append(ref)
        stem_key = rpk_key.rsplit(".", 1)[0]
        if not edef.is_particle:
            ref["companions"] = {ext: locate(f"{stem_key}.{ext}") for ext in ("r3m", "r3t")}
        if not pls:
            continue
        if edef.is_particle:
            skipped_particles += len(pls)
            ref["status"] = "particle_reference" if src["storage"] != "missing" else "missing"
            if ref["status"] == "missing":
                unresolved_entities.append(edef.name)
            continue

        r3e_bytes = read(rpk_key)
        if r3e_bytes is None:
            ref["status"] = "missing"
            unresolved_entities.append(edef.name)
            continue

        try:
            r3e_obj = parse_r3e(r3e_bytes)
            r3m_bytes = read(f"{stem_key}.r3m")
            r3t_bytes = read(f"{stem_key}.r3t")
            r3m_obj = parse_r3m(r3m_bytes) if r3m_bytes is not None else None
            r3t_obj = parse_r3t(r3t_bytes, is_lightmap=False) if r3t_bytes is not None else None
        except (ValueError, struct.error) as exc:
            ref.update(status="invalid", error=str(exc))
            unresolved_entities.append(edef.name)
            continue

        slug = f"e{edef.entity_id:02d}_{_sanitize_slug(Path(rpk_key).stem)}"
        tex_uris: dict[int, str] = {}
        tex_alpha: dict[int, bool] = {}
        if r3t_obj is not None:
            for idx, entry in enumerate(r3t_obj.textures):
                slot_1based = idx + 1
                t_stem = f"{slug}_t{slot_1based:02d}"
                saved, has_a = transcode_dds_with_alpha_probe(entry.unlocked_dds, ent_tex_dir / t_stem)
                tex_uris[slot_1based] = f"textures/{saved.name}"
                tex_alpha[slot_1based] = has_a

        glb_name = f"{slug}.glb"
        glb_path = ent_out_dir / glb_name
        stats = export_r3e_to_glb(
            r3e_obj,
            glb_path,
            r3m=r3m_obj,
            texture_uris=tex_uris,
            texture_has_alpha=tex_alpha,
            unit_scale=RF_TO_GODOT_SCALE,
            is_sky=False,
        )
        if stats["triangles"] == 0:
            ref["status"] = "no_triangles"
            unresolved_entities.append(edef.name)
            continue

        # Keep the render list backward compatible; point into it rather
        # than duplicating large transform arrays in the audit records.
        ref.update(status="exported", model_index=len(exported_defs))
        inst_trs = ref.pop("instances")
        exported_instances += len(inst_trs)
        exported_defs.append(
            {
                "entity_id": edef.entity_id,
                "name": Path(rpk_key).stem,
                "source_key": rpk_key,
                "glb_rel": f"{map_name}_entities/{glb_name}",
                "has_animation": bool(stats.get("animations", 0) > 0),
                "fade_start_m": round(edef.fade_start * RF_TO_GODOT_SCALE, 2),
                "fade_end_m": round(edef.fade_end * RF_TO_GODOT_SCALE, 2),
                "flag": edef.flag,
                "shader_id": edef.shader_id,
                "triangles_per_instance": stats["triangles"],
                "instance_count": len(inst_trs),
                "instances": inst_trs,
            }
        )

    for eid, indices in placements_by_eid.items():
        references.append({"entity_id": eid, "status": "orphan", "placement_indices": indices,
                           "instances": [instance(i) for i in indices],
                           "bounds_rf": [[*ebp.entity_placements[i].bb_min, *ebp.entity_placements[i].bb_max]
                                         for i in indices]})
    missing_count = sum(len(r["placement_indices"]) for r in references if r["status"] == "missing")
    manifest_rel = f"{map_name}_entities.json"
    manifest_out = out_map_dir / manifest_rel
    manifest_out.parent.mkdir(parents=True, exist_ok=True)
    manifest_out.write_text(
        json.dumps(
            {
                "schema": 2,
                "map_name": map_name,
                "source_entity_defs": len(ebp.entity_defs),
                "source_placements": len(ebp.entity_placements),
                "missing_placements": missing_count,
                "references": references,
                "total_entity_models": len(exported_defs),
                "total_placed_instances": exported_instances,
                "skipped_particle_placements": skipped_particles - rain["rain_emitter_count"],
                **rain,
                "unresolved_entities": unresolved_entities,
                "entities": exported_defs,
            },
            separators=(",", ":"),
            allow_nan=False,
        ),
        encoding="utf-8",
    )

    spawn_hint_godot: list[float] | None = None
    if ebp.entity_placements:
        px, py, pz = ebp.entity_placements[0].pos
        spawn_hint_godot = [
            round(px * RF_TO_GODOT_SCALE, 3),
            round(py * RF_TO_GODOT_SCALE, 3),
            round(-pz * RF_TO_GODOT_SCALE, 3),
        ]

    return {
        "collision_vertices": len(ebp.collision_vertices),
        "wall_lines": max(0, len(ebp.wall_lines) - 1),
        "entity_defs": len(ebp.entity_defs),
        "entity_placements": len(ebp.entity_placements),
        "exported_entity_models": len(exported_defs),
        "exported_entity_instances": exported_instances,
        "particle_placements": skipped_particles,
        "missing_placements": missing_count,
        "entities_manifest": f"maps/{manifest_rel}",
        "spawn_hint_godot": spawn_hint_godot,
    }


def audit_all_maps(client_root: Path) -> int:
    map_root = client_root / "Map"
    if not map_root.is_dir():
        print(f"[WARN] Client Map directory not found at: {map_root}")
        return 1

    bsp_files = sorted(map_root.rglob("*.bsp")) + sorted(map_root.rglob("*.BSP"))
    seen: set[Path] = set()
    unique_bsps: list[Path] = []
    for p in bsp_files:
        rp = p.resolve()
        if rp not in seen:
            seen.add(rp)
            unique_bsps.append(p)

    passed = 0
    failed = 0
    mismatch_maps: list[tuple[str, int]] = []
    for bsp_path in unique_bsps:
        rel = bsp_path.relative_to(map_root)
        try:
            parsed = parse_bsp(bsp_path.read_bytes())
            passed += 1
            if parsed.offset_mismatch_count > 0:
                mismatch_maps.append((str(rel), parsed.offset_mismatch_count))
        except Exception as exc:
            failed += 1
            print(f"[FAIL] {rel}: {exc}")

    print(f"[AUDIT] Maps verified: {passed}/{len(unique_bsps)} PASS, {failed} FAIL.")
    for name, mm in mismatch_maps:
        print(f"  [SEQUENTIAL-CURSOR-OK] {name}: {mm} non-canonical stored_offset entries handled cleanly.")
    return 0 if failed == 0 else 1


_FLUID_SOLID_EXCLUSION_TOKENS: tuple[str, ...] = (
    "wall", "gate", "hall", "path", "cliff", "rock", "stone",
    "bridge", "pillar", "floor", "ground", "tree", "door", "statue", "etherfall",
)
_FLUID_TOKEN = re.compile(r"(?:^|[_-])(?:water|lava|magma|river|sea|lake|pond|puddle|waterfall)\d*(?:[_-]|$)")


def _is_fluid_material_name(name: str) -> bool:
    """Returns True only for genuine fluid surfaces, rejecting solid volcanic/rock compounds
    such as Cauldron01 `v_lavawall_01`, `v_lavahall_01_2`, `gate_lava03`, or `v_cave_fall`."""
    low_n = name.lower()
    if any(solid_tok in low_n for solid_tok in _FLUID_SOLID_EXCLUSION_TOKENS):
        return False
    return _FLUID_TOKEN.search(low_n) is not None


def _unique_case_insensitive_files(folder: Path, pattern: str) -> list[Path]:
    seen: set[Path] = set()
    result: list[Path] = []
    for p in sorted(folder.glob(pattern)) + sorted(folder.glob(pattern.upper())):
        rp = p.resolve()
        if rp not in seen:
            seen.add(rp)
            result.append(p)
    return result


def convert_single_map(client_root: Path, out_dir: Path, map_name: str) -> dict[str, Any]:
    enforce_write_guardrail(client_root, out_dir)
    if not map_name or map_name in (".", "..") or re.search(r'[/\\:]', map_name):
        raise ValueError("Expected a single map directory name")
    if is_protected_map(map_name):
        raise ProtectedFileError(f"Map '{map_name}' is remastered by hand; converting it would overwrite protected files.")
    map_dir = client_root / "Map" / map_name
    if not map_dir.is_dir():
        raise FileNotFoundError(f"Map folder not found: {map_dir}")

    bsp_candidates = _unique_case_insensitive_files(map_dir, "*.bsp")
    if not bsp_candidates:
        raise FileNotFoundError(f"No .bsp found in {map_dir}")
    bsp_path = next((p for p in bsp_candidates if p.stem.lower() == map_name.lower()), bsp_candidates[0])
    bsp = parse_bsp(bsp_path.read_bytes())

    r3m_obj: R3mFile | None = None
    mat_names: list[str] | None = None
    r3m_candidates = _unique_case_insensitive_files(map_dir, "*.r3m")
    if r3m_candidates:
        # Platform03/04 ship a second, underscore-prefixed table.
        table = next((p for p in r3m_candidates if p.stem.lower() == bsp_path.stem.lower()), r3m_candidates[0])
        r3m_obj = parse_r3m(table.read_bytes())
        mat_names = [m.name for m in r3m_obj.materials]

    out_map_dir = out_dir / "maps"
    tex_folder_name = f"{map_name}_textures"
    tex_out_dir = out_map_dir / tex_folder_name
    texture_uris: dict[int, str] = {}
    texture_has_alpha: dict[int, bool] = {}
    tex_count = 0
    lgt_atlas_grid: tuple[int, ...] | None = None
    lgt_atlas_rel: str | None = None

    for r3t_path in _unique_case_insensitive_files(map_dir, "*.r3t"):
        is_lgt = r3t_path.stem.lower().endswith("lgt")
        r3t = parse_r3t(r3t_path.read_bytes(), is_lightmap=is_lgt)
        if is_lgt:
            atlas_path = tex_out_dir / "lgt_atlas.png"
            lgt_atlas_grid = build_lightmap_atlas(r3t, atlas_path)
            if lgt_atlas_grid is not None:
                lgt_atlas_rel = f"{tex_folder_name}/{atlas_path.name}"
                tex_count += len(r3t.textures)
            continue

        for idx, entry in enumerate(r3t.textures):
            # Verified in `sub_8F3620:774513` (`geometry_terrain_and_environment.md` §1.2):
            # `.r3m` `layer.tex_id` is 1-based (`1..len(r3t.textures)`), NOT 0-based!
            slot_1based = idx + 1
            safe_stem = f"tex_{slot_1based:04d}_{_sanitize_slug(Path(entry.name.replace('\\', '/')).stem)}"
            saved_path, has_alpha = transcode_dds_with_alpha_probe(entry.unlocked_dds, tex_out_dir / safe_stem)
            if slot_1based not in texture_uris:
                texture_uris[slot_1based] = f"{tex_folder_name}/{saved_path.name}"
                texture_has_alpha[slot_1based] = has_alpha
            tex_count += 1

    detail_path = tex_out_dir / "detail_grain.webp"
    has_detail_tex = build_detail_grain_texture(detail_path)
    detail_tex_rel = f"{tex_folder_name}/{detail_path.name}" if has_detail_tex else None

    glb_out = out_map_dir / f"{map_name}.glb"
    stats = export_bsp_to_glb(
        bsp,
        glb_out,
        material_names=mat_names,
        r3m=r3m_obj,
        texture_uris=texture_uris,
        texture_has_alpha=texture_has_alpha,
        lightmap_atlas_grid=lgt_atlas_grid,
        unit_scale=RF_TO_GODOT_SCALE,
        max_surfaces_per_mesh=MAX_SURFACES_PER_MESH,
    )

    sky_records = _export_map_sky_domes(map_dir, out_map_dir, map_name)
    native_portal_data = build_map_native_portal_payload(client_root, map_name)
    portal_records = native_portal_data["portals"] if native_portal_data["portals"] else _parse_map_portals(map_dir, map_name)

    env_payload: dict[str, Any] = {
        "map_name": map_name,
        "has_sky2": any(s["kind"] == "sky2" for s in sky_records),
        "sky_domes": sky_records,
        "portals": portal_records,
        "arrivals": native_portal_data["arrivals"],
        "portal_source": native_portal_data["portal_source"],
        "default_spawn_godot": native_portal_data["default_spawn_godot"],
        "default_spawn_code": native_portal_data["default_spawn_code"],
        "lightmap_atlas_rel": lgt_atlas_rel,
        "lightmap_atlas_grid": list(lgt_atlas_grid) if lgt_atlas_grid is not None else None,
        "detail_grain_rel": detail_tex_rel,
        **_terrain_records(r3m_obj, bsp.mat_groups, texture_uris, lgt_atlas_grid[4] if lgt_atlas_grid else 0),
        "surface_policies": surface_policies(r3m_obj),
        "fog_enabled": False,
        "fog_start_m": 700.0,
        "fog_end_m": 1000.0,
        "fog_color_hex": "#9cb2c7",
        "sun_pos_godot": [140.0, 80.0, 180.0],
    }
    r3x_candidates = _unique_case_insensitive_files(map_dir, "*.r3x")
    if r3x_candidates:
        r3x = parse_r3x(r3x_candidates[0].read_bytes())
        env_payload["r3x_flags"] = r3x.flags
        env_payload["r3x_ex_flags"] = r3x.ex_flags
        if r3x.fog2_enabled:
            env_payload["night_fog"] = {
                "start_m": r3x.fog2_start * RF_TO_GODOT_SCALE,
                "end_m": r3x.fog2_end * RF_TO_GODOT_SCALE,
                "color_hex": _argb_to_hex_rgb(r3x.fog2_argb),
            }
        if r3x.fog1_enabled:
            env_payload["fog_enabled"] = True
            env_payload["fog_start_m"] = round(r3x.fog1_start * RF_TO_GODOT_SCALE, 2)
            env_payload["fog_end_m"] = round(r3x.fog1_end * RF_TO_GODOT_SCALE, 2)
            env_payload["fog_color_hex"] = _argb_to_hex_rgb(r3x.fog1_argb)
        if r3x.lens_flare_enabled:
            lx, ly, lz = r3x.lens_flare_pos
            env_payload["sun_pos_godot"] = [
                round(lx * RF_TO_GODOT_SCALE, 2),
                round(ly * RF_TO_GODOT_SCALE, 2),
                round(-lz * RF_TO_GODOT_SCALE, 2),
            ]

    env_json_out = out_map_dir / f"{map_name}_environment.json"
    ebp_path = None
    ebp_info: dict[str, Any] = {}
    ebp_candidates = _unique_case_insensitive_files(map_dir, "*.ebp")
    if ebp_candidates:
        ebp_path = next(
            (p for p in ebp_candidates if p.stem.lower() == map_name.lower()),
            ebp_candidates[0],
        )
        ebp_info = _export_map_ebp_entities(client_root, out_map_dir, map_name, ebp_path)

    ebp = parse_ebp(ebp_path.read_bytes()) if ebp_path else None
    collision = map_collision(bsp, ebp, r3m_obj, bsp_path=bsp_path, ebp_path=ebp_path)
    env_payload["collision"] = collision
    env_json_out.write_text(json.dumps(env_payload, allow_nan=False, separators=(",", ":")), encoding="utf-8")
    record = {
        "kind": "map",
        "map_name": map_name,
        "source_bsp": str(bsp_path.relative_to(client_root)),
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "offset_mismatches": bsp.offset_mismatch_count,
        "unit_scale": RF_TO_GODOT_SCALE,
        "stats": stats,
        "textures_extracted": tex_count,
        "environment_file": f"maps/{env_json_out.name}",
        "sky_domes": len(sky_records),
        "lightmap_atlas": lgt_atlas_rel,
        "detail_grain": detail_tex_rel,
        "ebp": ebp_info,
        "godot_4_8_import_hint": {
            "texture_importer": "StreamedTexture2D",
            "max_surfaces_per_mesh": MAX_SURFACES_PER_MESH,
            "project_setting": "rendering/textures/streaming/enabled=true",
        },
    }
    # Index only this export's sources. A previous unreferenced file in the
    # output directory is not evidence that the current export produced it.
    children = []
    entities = []
    if ebp_info.get("entities_manifest"):
        entities = json.loads((out_dir / ebp_info["entities_manifest"]).read_bytes())["entities"]
    for category, items in (("sky", sky_records), ("entities", entities)):
        for item in items:
            child = out_map_dir / item["glb_rel"]
            children.append({"kind": "map_" + category, "map_name": map_name,
                             "glb_file": str(child.relative_to(out_dir)), "glb_sha256": sha256_file(child)})
    _append_manifest(out_dir, record, children)
    print(
        f"[OK] Exported {glb_out} ({stats['meshes']} sector meshes, "
        f"{stats['primitives']} primitives, {stats['materials']} materials "
        f"[{stats['opaque_materials']} OPAQUE / {stats['alpha_mask_materials']} MASK / "
        f"{stats['alpha_blend_materials']} BLEND], "
        f"max {stats['max_surfaces_in_any_mesh']} surfaces/mesh, "
        f"{stats['triangles']} triangles, {tex_count} textures, "
        f"{len(sky_records)} sky domes, "
        f"{ebp_info.get('exported_entity_models', 0)} entity models / "
        f"{ebp_info.get('exported_entity_instances', 0)} placed instances)"
    )
    return record


def _actor_bounds(bones: RfsDirectoryResolver, name: str, glb: Path) -> dict:
    """Static bind-space selection bounds. CharacterRoot maps RF (x,y,z) to (-x,z,y)."""
    filename = Path(name).with_suffix(".bbx").name
    data = bones.resolve_bytes(filename, rfs_first=True)
    if data is None:
        raise FileNotFoundError(f"Missing companion bounds for {name}")
    box = parse_bbx(data)
    lo, hi = box.bb_min, box.bb_max
    if not all(math.isfinite(v) for v in (*lo, *hi)) or any(a >= b for a, b in zip(lo, hi)):
        raise ValueError(f"Invalid companion bounds: {filename}")
    scale = RF_TO_GODOT_SCALE
    record = {"file": filename, "sha256": hashlib.sha256(data).hexdigest(), "name": box.name,
              "minimum_rf": lo, "maximum_rf": hi, "height_m": (hi[2] - lo[2]) * scale,
              "minimum_m": [-hi[0] * scale, lo[2] * scale, lo[1] * scale],
              "maximum_m": [-lo[0] * scale, hi[2] * scale, hi[1] * scale]}
    glb.with_suffix(".bbx.json").write_text(json.dumps(record, allow_nan=False, indent=2), encoding="utf-8")
    return record


def convert_player_preset(client_root: Path, out_dir: Path, preset_code: str) -> dict[str, Any]:
    """Exports a full rigged, multi-part default player character (`BM`, `BF`, `CM`, `CF`, `AA`)
    with `Idle`, `Walk`, `Run`, `Attack`, `Jump` and `Death` `.ANI` clips (`tick=160` loop-clean).
    The originals have no hit animation for player bodies, so there is no `Hit` clip."""
    enforce_write_guardrail(client_root, out_dir)
    code = preset_code.strip().upper()
    if code not in PLAYER_PRESETS:
        raise ValueError(f"Unknown player preset '{preset_code}' (expected one of {sorted(PLAYER_PRESETS)})")

    preset_name, bone_filename, default_rfs_name, prefix = PLAYER_PRESETS[code]
    player_root = client_root / "Character" / "Player"

    bone_res = RfsDirectoryResolver(player_root / "Bone")
    mesh_res = RfsDirectoryResolver(player_root / "Mesh")
    ani_res = RfsDirectoryResolver(player_root / "Ani")
    tex_res = RfsDirectoryResolver(player_root / "Tex")

    bn_bytes = bone_res.resolve_bytes(bone_filename, rfs_first=True)
    if bn_bytes is None:
        raise FileNotFoundError(f"Skeleton '{bone_filename}' not found under {player_root / 'Bone'}")
    skel = parse_bn(bn_bytes)

    default_arc = next(
        (arc for name, arc in mesh_res.archives if name.upper() == default_rfs_name.upper()),
        None,
    )
    if default_arc is None:
        raise FileNotFoundError(f"Default mesh archive '{default_rfs_name}' not found under {player_root / 'Mesh'}")

    part_tokens = ("FACE_000", "HELMET_000", "UPPER_000", "LOWER_000", "GLOVES_000", "SHOES_000")
    mesh_parts: list[MeshFile] = []
    part_names: list[str] = []
    for tok in part_tokens:
        entry = next((e for e in default_arc.entries if tok in e.name.upper()), None)
        if entry is not None:
            mesh_parts.append(parse_msh(default_arc.read_entry(entry.name)))
            part_names.append(entry.name)

    if not mesh_parts:
        raise RuntimeError(f"No '_000.msh' equipment parts found in {default_rfs_name}")

    out_char_dir = out_dir / "characters"
    tex_folder_name = f"{preset_name}_textures"
    tex_out_dir = out_char_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for mf in mesh_parts:
        for obj in mf.objects:
            if not obj.record.diffuse_tex:
                continue
            resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
            if resolved is None:
                continue
            stem, unlocked_dds = resolved
            stem_key = stem.lower()
            if stem_key not in texture_uris:
                saved = maybe_transcode_dds_to_webp(unlocked_dds, tex_out_dir / stem)
                texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    clip_candidates: list[tuple[str, tuple[str, ...]]] = [
        (
            "Idle",
            (
                f"{prefix}_COMMON_GESTURE_LOBBYSTAND_NONE_01_00.ANI",
                f"{prefix}_COMMON_GESTURE_STOP_NONE_01_00.ANI",
                f"{prefix}_COMBAT_STAND_DSWORD_NONE_01_00.ANI",
            ),
        ),
        (
            "Walk",
            (
                f"{prefix}_PEACE_WALK_NONE_NONE_01_00.ANI",
                f"{prefix}_COMBAT_WALK_NONE_NONE_01_00.ANI",
            ),
        ),
        (
            "Run",
            (
                f"{prefix}_PEACE_RUN_NONE_NONE_01_00.ANI",
                f"{prefix}_COMBAT_RUN_NONE_NONE_01_00.ANI",
            ),
        ),
        (
            "Attack",
            (
                f"{prefix}_COMBAT_ATTACK_DSWORD_MIDDLE_02_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DAXE_MIDDLE_02_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DGUN_MIDDLE_02_00.ANI",
            ),
        ),
        (
            "AttackTop",
            (
                f"{prefix}_COMBAT_ATTACK_DSWORD_TOP_01_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DAXE_TOP_01_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DGUN_TOP_01_00.ANI",
            ),
        ),
        (
            "AttackBottom",
            (
                f"{prefix}_COMBAT_ATTACK_DSWORD_BOTTOM_01_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DAXE_BOTTOM_01_00.ANI",
                f"{prefix}_COMBAT_ATTACK_DGUN_BOTTOM_01_00.ANI",
            ),
        ),
        (
            "Jump",
            (
                f"{prefix}_COMMON_GESTURE_JUMP_NONE_02_00.ANI",
                f"{prefix}_COMMON_GESTURE_JUMP_NONE_02_01.ANI",
                f"{prefix}_PEACE_FLY_NONE_NONE_01_00.ANI",
            ),
        ),
        ("Death", (f"{prefix}_COMMON_DEAD1_NONE_NONE_01_00.ANI",)),
    ]
    anims = []
    resolved_clips: dict[str, str] = {}
    for clip_label, candidates in clip_candidates:
        for cand in candidates:
            raw_ani = ani_res.resolve_bytes(cand, rfs_first=True)
            if raw_ani is not None:
                anims.append((clip_label, parse_ani(raw_ani)))
                resolved_clips[clip_label] = cand
                break

    if "Death" not in resolved_clips:
        raise FileNotFoundError(f"Player preset {code} has no death animation under {player_root / 'Ani'}")

    glb_out = out_char_dir / f"{preset_name}.glb"
    stats = export_character_to_glb(
        skel,
        mesh_parts,
        anims,
        glb_out,
        texture_uris=texture_uris,
        unit_scale=RF_TO_GODOT_SCALE,
    )
    record = {
        "kind": "character_preset",
        "bbx": _actor_bounds(bone_res, bone_filename, glb_out),
        "preset": code,
        "name": preset_name,
        "skeleton": bone_filename,
        "parts": part_names,
        "clips": resolved_clips,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "unit_scale": RF_TO_GODOT_SCALE,
        "stats": stats,
        "textures_extracted": len(texture_uris),
        "godot_4_8_animation_hint": "TICK160_FRAME1_LOOP + ROTATION_LINEAR_SLERP + POSITION_MAKIMA + HEMISPHERE_CONTINUOUS",
    }
    _append_manifest(out_dir, record)
    print(
        f"[OK] Exported player preset {glb_out} ({len(skel.bones)} bones, "
        f"{len(part_names)} parts, {stats['vertices']} vertices, "
        f"{stats['animations']} clips, {len(texture_uris)} textures)"
    )
    return record


def convert_weapon_preset(client_root: Path, out_dir: Path, weapon_code: str) -> dict[str, Any]:
    """Exports an authentic RF Online AoP 4.15 rigid `.msh` weapon + diffuse PNG texture
    from `RFO_AoP_415/Client/item/Weapon/{Mesh,Tex}` into `weapons/<name>.glb`."""
    enforce_write_guardrail(client_root, out_dir)
    code = weapon_code.strip().upper()
    if code not in WEAPON_PRESETS:
        raise ValueError(f"Unknown weapon preset '{weapon_code}' (expected one of {sorted(WEAPON_PRESETS)})")

    out_name, msh_filename = WEAPON_PRESETS[code]
    wpn_root = client_root / "item" / "Weapon"
    if not wpn_root.is_dir():
        wpn_root = client_root / "Item" / "Weapon"

    mesh_res = RfsDirectoryResolver(wpn_root / "Mesh")
    tex_res = RfsDirectoryResolver(wpn_root / "Tex")

    raw_msh = mesh_res.resolve_bytes(msh_filename, rfs_first=True)
    if raw_msh is None:
        raise FileNotFoundError(f"Weapon mesh '{msh_filename}' not found under {wpn_root / 'Mesh'}")
    mf = parse_msh(raw_msh)

    out_wpn_dir = out_dir / "weapons"
    tex_folder_name = f"{out_name}_textures"
    tex_out_dir = out_wpn_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for obj in mf.objects:
        if not obj.vertices or not obj.record.diffuse_tex:
            continue
        resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
        if resolved is None:
            continue
        stem, unlocked_dds = resolved
        stem_key = stem.lower()
        if stem_key not in texture_uris:
            saved, _has_alpha = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
            texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    glb_out = out_wpn_dir / f"{out_name}.glb"
    stats = export_weapon_to_glb(mf, glb_out, texture_uris=texture_uris)
    record = {
        "kind": "weapon_preset",
        "preset": code,
        "name": out_name,
        "source_msh": msh_filename,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "stats": stats,
        "textures_extracted": len(texture_uris),
    }
    _append_manifest(out_dir, record)
    print(
        f"[OK] Exported weapon preset {glb_out} ({msh_filename}: {stats['vertices']} vertices, "
        f"{stats['triangles']} triangles, parent='{stats['parent_bone']}', {len(texture_uris)} textures)"
    )
    return record


def convert_vfx_presets(
    client_root: Path,
    out_dir: Path,
    vfx_code: str = "ALL",
) -> list[dict[str, Any]]:
    """Exports authentic RF Online AoP 4.15 3D combat VFX `.r3e` + `.r3m` + `.r3t` assets
    from `RFO_AoP_415/Client/Effect/EffectEntity*.rpk` into `vfx/<name>.glb`."""
    enforce_write_guardrail(client_root, out_dir)
    code_arg = vfx_code.strip().upper()
    codes = list(VFX_PRESETS.keys()) if code_arg == "ALL" else [code_arg]
    for c in codes:
        if c not in VFX_PRESETS:
            raise ValueError(f"Unknown VFX preset '{c}' (expected one of {sorted(VFX_PRESETS)})")

    eff_dir = client_root / "Effect"
    if not eff_dir.is_dir():
        print(f"[WARN] Effect directory not found at {eff_dir}; skipping VFX export.")
        return []

    rpk_index = RpkArchiveIndex.from_directory(eff_dir)
    out_vfx_dir = out_dir / "vfx"
    tex_out_dir = out_vfx_dir / "textures"
    results: list[dict[str, Any]] = []

    # These are direct single-particle -> mesh references, NOT skill/monster
    # bindings. Never pick a similarly named emitter or infer a grouped lifetime.
    single_hits = {
        "HIT_BURST": "skill_1/01_blow/dam/src/glow.spt",
        "HIT_WAVE": "weapon/d_act/dam/src/stndad_cc.spt",
    }

    def hit_envelope(script: bytes, mesh: str) -> dict[str, Any]:
        lines = [s.partition(b";")[0].lower().split() for s in script.splitlines()]
        rows = [row for row in lines if row]
        if not rows or rows[0] != [b"[particle]"] or rows[-1] != [b"end"]:
            raise ValueError(f"{mesh}: expected a particle script")

        def scalar(key: bytes) -> bytes:
            values = [row[1:] for row in rows if row[0] == key]
            if len(values) != 1 or len(values[0]) != 1:
                raise ValueError(f"{mesh}: invalid {key!r}")
            return values[0][0]

        source = normalize_rpk_key(scalar(b"entity_file").decode("ascii"))
        if (source != "effect/" + mesh or scalar(b"num") != b"1" or scalar(b"alpha_type") != b"3"
                or any(row[0] in (b"start_time_range", b"always_live") for row in rows)):
            raise ValueError(f"{mesh}: unsupported or mismatched hit envelope")
        # RF_Online_415.bin.c:741557-567,743340-352,743656: scaled particle age.
        speed = float(scalar(b"time_speed"))
        life = float(scalar(b"live_time"))
        if not (0 < speed < math.inf and 0 < life < math.inf):
            raise ValueError(f"{mesh}: invalid particle clock")
        keys = [[0.0, int(scalar(b"start_alpha")) / 255.0]]
        start_scale = float(scalar(b"start_scale"))
        scales = [[start_scale, start_scale]]
        frame = 0.0
        for row in rows:
            if row[0] == b"time":
                if len(row) != 2 or frame / speed != keys[-1][0]:
                    raise ValueError(f"{mesh}: missing alpha key")
                frame = float(row[1])
            elif row[0] == b"scale":
                if len(row) != 2 or len(scales) != len(keys):
                    raise ValueError(f"{mesh}: invalid scale key")
                bounds = re.fullmatch(rb"rand\(([\d.]+),([\d.]+)\)", row[1])
                scales.append([float(bounds[1]), float(bounds[2])] if bounds else [float(row[1])] * 2)
            elif row[0] == b"alpha":
                if len(row) != 2 or len(scales) != len(keys) + 1 or not keys[-1][0] < frame / speed < math.inf:
                    raise ValueError(f"{mesh}: non-increasing hit keys")
                keys.append([frame / speed, int(row[1]) / 255.0])
        if frame != life or keys[-1][0] != life / speed or any(not 0 <= k[1] <= 1 for k in keys):
            raise ValueError(f"{mesh}: incomplete alpha envelope")
        if len(keys) != len(scales) or any(not 0 < lo <= hi < math.inf for lo, hi in scales):
            raise ValueError(f"{mesh}: incomplete scale envelope")
        return {"alpha_keys_sec": keys, "scale_ranges": scales,
                "billboard": [b"no_billboard"] not in rows}

    def save_vfx_texture(dds: bytes, stem: Path) -> tuple[Path, bool]:
        # Lossy WebP creates non-black texels on black additive borders. Keep
        # straight alpha, including low-contrast alpha and hidden RGB.
        stem.parent.mkdir(parents=True, exist_ok=True)
        path = stem.with_suffix(".png")
        with Image.open(io.BytesIO(dds)) as img:
            pixels = img.convert("RGBA")
            has_alpha = pixels.getchannel("A").getextrema()[0] < 255
            pixels.save(path, "PNG")
        return path, has_alpha

    for c in codes:
        out_name, rpk_key_raw = VFX_PRESETS[c]
        rpk_key = normalize_rpk_key(rpk_key_raw)
        r3e_bytes = rpk_index.read(rpk_key)
        if not r3e_bytes:
            print(f"[WARN] VFX key '{rpk_key}' missing or empty in EffectEntity*.rpk")
            continue
        stem_key = rpk_key.rsplit(".", 1)[0]
        r3m_bytes = rpk_index.read(f"{stem_key}.r3m")
        r3t_bytes = rpk_index.read(f"{stem_key}.r3t")
        if not r3m_bytes or not r3t_bytes:
            raise ValueError(f"{rpk_key}: missing or empty R3M/R3T; refusing an untextured effect")
        if len(r3e_bytes) < 88 or struct.unpack_from("<II", r3e_bytes) != (113, 0):
            raise ValueError(f"{rpk_key}: invalid R3E header")
        cursor = 88
        for offset, size in struct.iter_unpack("<II", r3e_bytes[8:88]):
            if size and offset != cursor:
                raise ValueError(f"{rpk_key}: nonsequential R3E section")
            cursor += size
        if cursor != len(r3e_bytes):
            raise ValueError(f"{rpk_key}: R3E length mismatch")
        r3e_obj = parse_r3e(r3e_bytes)
        r3m_obj = parse_r3m(r3m_bytes)
        r3t_obj = parse_r3t(r3t_bytes, is_lightmap=False)
        count = struct.unpack_from("<I", r3t_bytes, 4)[0]
        if len(r3t_obj.textures) != count or not r3e_obj.mat_groups:
            raise ValueError(f"{rpk_key}: incomplete R3T slots or no material groups")
        if (8 + sum(144 + 46 * len(m.layers) for m in r3m_obj.materials) != len(r3m_bytes)
                or 8 + count * 132 + sum(len(t.unlocked_dds) for t in r3t_obj.textures) != len(r3t_bytes)):
            raise ValueError(f"{rpk_key}: R3M/R3T length mismatch")
        for group in r3e_obj.mat_groups:
            if not 0 <= group.mtl_id < len(r3m_obj.materials):
                raise ValueError(f"{rpk_key}: invalid material index")
            layers = r3m_obj.materials[group.mtl_id].layers
            if len(layers) != 1 or not 1 <= layers[0].tex_id <= count:
                raise ValueError(f"{rpk_key}: unsupported layer count or missing 1-based texture")

        evidence: dict[str, Any] = {"mesh": rpk_key, "name": out_name}
        if c in single_hits:
            script = rpk_index.read(single_hits[c])
            if not script:
                raise ValueError(f"{rpk_key}: missing single-hit script")
            evidence["particle"] = single_hits[c]
            evidence.update(hit_envelope(script, rpk_key))

        tex_stem = out_name.replace("/", "_")
        tex_rel_prefix = "../textures/" if "/" in out_name else "textures/"
        tex_uris: dict[int, str] = {}
        tex_alpha: dict[int, bool] = {}
        for slot, entry in enumerate(r3t_obj.textures, 1):
            saved, has_a = save_vfx_texture(entry.unlocked_dds, tex_out_dir / f"{tex_stem}_t{slot:02d}")
            tex_uris[slot] = f"{tex_rel_prefix}{saved.name}"
            tex_alpha[slot] = has_a

        glb_out = out_vfx_dir / f"{out_name}.glb"
        glb_out.parent.mkdir(parents=True, exist_ok=True)
        stats = export_r3e_to_glb(
            r3e_obj,
            glb_out,
            r3m=r3m_obj,
            texture_uris=tex_uris,
            texture_has_alpha=tex_alpha,
            unit_scale=RF_TO_GODOT_SCALE,
            is_sky=False,
            is_vfx=True,
        )
        if c in single_hits:
            glb_out.with_suffix(".vfx.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
        rec = {
            "kind": "vfx_preset",
            "preset": c,
            "name": out_name,
            "source_r3e": rpk_key,
            "effect": evidence,
            "glb_file": str(glb_out.relative_to(out_dir)),
            "glb_sha256": sha256_file(glb_out),
            "stats": stats,
            "textures_extracted": len(tex_uris),
        }
        _append_manifest(out_dir, rec)
        results.append(rec)
        print(
            f"[OK] Exported VFX preset {glb_out} ({rpk_key}: {stats['triangles']} tris, "
            f"{stats.get('animations', 0)} anims, {len(tex_uris)} textures)"
        )
    # A mesh export does not establish a monster -> track link. Do not
    # overwrite independently resolved bindings with the legacy demo map.
    return results


def write_monster_vfx_map(out_dir: Path) -> Path:
    """Writes `vfx/monster_vfx_map.json` tying monster slugs to their authentic RF 4.15 `.glb` effects."""
    out_path = out_dir / "vfx" / "monster_vfx_map.json"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "schema": 1,
        "policy": "AUTHENTIC_RF_415_ASSETS_ONLY",
        "monsters": MONSTER_VFX_MAP,
    }
    out_path.write_text(json.dumps(payload, indent=2), encoding="utf-8")
    return out_path


def _parse_map_portals(map_dir: Path, map_name: str) -> list[dict[str, Any]]:
    """Parses `_dummy.spt` / `_dummy.txt` (`type == 2` portal/warp dummy coordinates) and optional
    `-[PORTAL].txt` link tables into Godot RHS metric portal entries for `_environment.json`."""
    portals: list[dict[str, Any]] = []
    link_targets: list[tuple[str, str]] = []

    for ptxt in _unique_case_insensitive_files(map_dir, "*PORTAL*.txt"):
        try:
            for ln in ptxt.read_text(encoding="latin-1", errors="ignore").splitlines():
                cols = [c.strip() for c in ln.split("\t")]
                if len(cols) >= 3 and cols[0].lower().startswith("dpgoto_") and cols[1] not in ("", "0"):
                    link_targets.append((cols[0], cols[1]))
        except Exception:
            pass

    dummy_files = _unique_case_insensitive_files(map_dir, "*_dummy.spt") + _unique_case_insensitive_files(
        map_dir, "*_dummy.txt"
    )
    seen_codes: set[str] = set()
    for dpath in dummy_files:
        try:
            for ln in dpath.read_text(encoding="latin-1", errors="ignore").splitlines():
                parts = ln.strip().split()
                if len(parts) < 5 or parts[0] != "2":
                    continue
                d_code = parts[1]
                if d_code in seen_codes:
                    continue
                try:
                    rx, ry, rz = float(parts[2]), float(parts[3]), float(parts[4])
                except ValueError:
                    continue
                seen_codes.add(d_code)
                idx = len(portals)
                target_map = link_targets[idx][1] if idx < len(link_targets) else ""
                portals.append(
                    {
                        "index": idx,
                        "code": d_code,
                        "pos_rf": [round(rx, 2), round(ry, 2), round(rz, 2)],
                        "pos_godot": [
                            round(rx * RF_TO_GODOT_SCALE, 3),
                            round(ry * RF_TO_GODOT_SCALE, 3),
                            round(-rz * RF_TO_GODOT_SCALE, 3),
                        ],
                        "target_map": target_map,
                    }
                )
        except Exception:
            pass

    if not portals and link_targets:
        for idx, (dm_code, target_map) in enumerate(link_targets):
            portals.append(
                {
                    "index": idx,
                    "code": dm_code,
                    "pos_rf": [0.0, 0.0, 0.0],
                    "pos_godot": [0.0, 0.0, 0.0],
                    "target_map": target_map,
                }
            )
    return portals


def resolve_monster_clip_candidates(prefix: str) -> list[tuple[str, tuple[str, ...]]]:
    """Returns deterministic `(clip_label, candidate_filenames)` tuples for RF 4.15 monsters."""
    p = prefix.strip().upper()
    return [
        ("Idle", (f"{p}_PEACESTAND_01_00.ANI", f"{p}_PEACEIDLE_01_00.ANI", f"{p}_PEACEIDLE_02_00.ANI")),
        ("Walk", (f"{p}_PEACEWALK_01_00.ANI", f"{p}_WARWALK_01_00.ANI")),
        (
            "Attack",
            (
                f"{p}_WARATTACK_01_00.ANI",
                f"{p}_WARATTACK_02_00.ANI",
                f"{p}_WARATTACK_03_00.ANI",
                f"{p}_WARATTACK_04_00.ANI",
                f"{p}_WARATTACK_05_00.ANI",
            ),
        ),
        (
            "Hit",
            (
                f"{p}_WARCRITICAL_01_00.ANI",
                f"{p}_WARDAMAGE_01_00.ANI",
                f"{p}_PEACECRITICAL_01_00.ANI",
                f"{p}_PEACEDAMAGE_01_00.ANI",
            ),
        ),
        ("Death", (f"{p}_WARDIE_01_00.ANI", f"{p}_WARCORPSE_01_00.ANI")),
    ]


def resolve_animus_clip_candidates(prefix: str) -> list[tuple[str, tuple[str, ...]]]:
    """Returns deterministic `(clip_label, candidate_filenames)` tuples for RF 4.15 Cora Animus."""
    p = prefix.strip().upper()
    return [
        ("Idle", (f"{p}_STAND_01_00.ANI", f"{p}_IDLE_01_00.ANI")),
        ("Walk", (f"{p}_WALK_01_00.ANI",)),
        (
            "Attack",
            (
                f"{p}_ATTACK_03_00.ANI",
                f"{p}_ATTACK_02_00.ANI",
                f"{p}_ATTACK_05_00.ANI",
                f"{p}_SKILL_01_00.ANI",
            ),
        ),
        ("Hit", (f"{p}_CRITICAL_01_00.ANI",)),
        ("Death", (f"{p}_DIE_01_00.ANI", f"{p}_RECALL_01_00.ANI")),
    ]


def convert_animus_preset(client_root: Path, out_dir: Path, animus_code: str) -> dict[str, Any]:
    """Exports an authentic rigged RF Online AoP 4.15 Cora Animus from `Character/Animus/{Bone,Mesh,Ani,Tex}`
    into `animus/<slug>.glb` with `Idle`/`Walk`/`Attack`/`Hit`/`Death` `.ANI` clips."""
    enforce_write_guardrail(client_root, out_dir)
    code = animus_code.strip().upper()
    if code not in ANIMUS_PRESETS:
        raise ValueError(f"Unknown animus preset '{animus_code}' (expected one of {sorted(ANIMUS_PRESETS)})")

    slug, bn_name, msh_name, prefix = ANIMUS_PRESETS[code]
    an_root = client_root / "Character" / "Animus"
    bone_res = RfsDirectoryResolver(an_root / "Bone")
    mesh_res = RfsDirectoryResolver(an_root / "Mesh")
    ani_res = RfsDirectoryResolver(an_root / "Ani")
    tex_res = RfsDirectoryResolver(an_root / "Tex")

    bn_bytes = bone_res.resolve_bytes(bn_name, rfs_first=True)
    if bn_bytes is None:
        raise FileNotFoundError(f"Animus skeleton '{bn_name}' not found under {an_root / 'Bone'}")
    skel = parse_bn(bn_bytes)

    msh_bytes = mesh_res.resolve_bytes(msh_name, rfs_first=True)
    if msh_bytes is None:
        raise FileNotFoundError(f"Animus mesh '{msh_name}' not found under {an_root / 'Mesh'}")
    mf = parse_msh(msh_bytes)

    out_an_dir = out_dir / "animus"
    tex_folder_name = f"{slug}_textures"
    tex_out_dir = out_an_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for obj in mf.objects:
        if not obj.record.diffuse_tex:
            continue
        resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
        if resolved is None:
            continue
        stem, unlocked_dds = resolved
        stem_key = stem.lower()
        if stem_key not in texture_uris:
            saved, _has_a = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
            texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    anims = []
    resolved_clips: dict[str, str] = {}
    for clip_label, candidates in resolve_animus_clip_candidates(prefix):
        for cand in candidates:
            ani_bytes = ani_res.resolve_bytes(cand, rfs_first=True)
            if ani_bytes is not None:
                try:
                    anims.append((clip_label, parse_ani(ani_bytes)))
                    resolved_clips[clip_label] = cand
                    break
                except Exception:
                    continue

    glb_out = out_an_dir / f"{slug}.glb"
    stats = export_character_to_glb(
        skel,
        [mf],
        anims,
        glb_out,
        texture_uris=texture_uris,
        unit_scale=RF_TO_GODOT_SCALE,
    )
    rec = {
        "kind": "animus",
        "bbx": _actor_bounds(bone_res, bn_name, glb_out),
        "code": code,
        "slug": slug,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "clips": resolved_clips,
        "textures_extracted": len(texture_uris),
        "stats": stats,
    }
    _append_manifest(out_dir, rec)
    print(
        f"[OK] Exported Animus preset {code} -> {glb_out} "
        f"({stats['vertices']} verts, {stats['animations']} clips, {len(texture_uris)} textures)"
    )
    return rec


def resolve_unit_clip_candidates(prefix: str, tier_code: str) -> list[tuple[str, tuple[str, ...]]]:
    """Canonical RF 4.15 Bellato MAU `.ANI` clip names in `Character/Unit/Ani/{GOUNA,CAUNA}.RFS`."""
    p = prefix.upper()
    t = tier_code.zfill(2)
    return [
        (
            "Idle",
            (
                f"{p}_PEACE_STAND_ARMS_{t}_01_00.ANI",
                f"{p}_COMBAT_STAND_ARMS_{t}_01_00.ANI",
                f"{p}_PEACE_STAND_ARMS_00_01_00.ANI",
                f"{p}_COMBAT_STAND_ARMS_00_01_00.ANI",
            ),
        ),
        (
            "Walk",
            (
                f"{p}_PEACE_WALK_ARMS_{t}_01_00.ANI",
                f"{p}_COMBAT_WALK_ARMS_{t}_01_00.ANI",
                f"{p}_PEACE_WALK_ARMS_00_01_00.ANI",
            ),
        ),
        (
            "Run",
            (
                f"{p}_PEACE_RUN_ARMS_{t}_01_00.ANI",
                f"{p}_COMBAT_RUN_ARMS_{t}_01_00.ANI",
                f"{p}_PEACE_RUN_ARMS_00_01_00.ANI",
            ),
        ),
        (
            "Attack",
            (
                f"{p}_COMBAT_ATTACK_ARMS_{t}_03_00.ANI",
                f"{p}_COMBAT_ATTACK_ARMS_{t}_03_01.ANI",
                f"{p}_COMBAT_ATTACK_SHOULDER_{t}_01_00.ANI",
            ),
        ),
        (
            "Hit",
            (
                f"{p}_COMBAT_CRITICAL_ARMS_{t}_01_00.ANI",
                f"{p}_PEACE_CRITICAL_ARMS_{t}_01_00.ANI",
            ),
        ),
        (
            "Death",
            (
                f"{p}_COMBAT_DEAD1_ARMS_{t}_01_00.ANI",
                f"{p}_COMBAT_CORPSE_ARMS_{t}_01_00.ANI",
            ),
        ),
    ]


def convert_unit_preset(client_root: Path, out_dir: Path, unit_code: str) -> dict[str, Any]:
    """Exports an authentic rigged RF Online AoP 4.15 Bellato MAU (`GOLIATH` / `CATAPULT`)
    from `Character/Unit/{Bone,Mesh,Ani,Tex}` into `units/<slug>.glb` at native `0.1` scale."""
    enforce_write_guardrail(client_root, out_dir)
    code = unit_code.strip().upper()
    if code not in UNIT_PRESETS:
        raise ValueError(f"Unknown unit preset '{unit_code}' (expected one of {sorted(UNIT_PRESETS)})")

    slug, bn_name, msh_names, prefix, tier_code = UNIT_PRESETS[code]
    u_root = client_root / "Character" / "Unit"
    bone_res = RfsDirectoryResolver(u_root / "Bone")
    mesh_res = RfsDirectoryResolver(u_root / "Mesh")
    ani_res = RfsDirectoryResolver(u_root / "Ani")
    tex_res = RfsDirectoryResolver(u_root / "Tex")

    bn_bytes = bone_res.resolve_bytes(bn_name, rfs_first=True)
    if bn_bytes is None:
        raise FileNotFoundError(f"Unit skeleton '{bn_name}' not found under {u_root / 'Bone'}")
    skel = parse_bn(bn_bytes)

    mesh_files: list[MeshFile] = []
    for mname in msh_names:
        mbytes = mesh_res.resolve_bytes(mname, rfs_first=True)
        if mbytes is None:
            raise FileNotFoundError(f"Unit mesh '{mname}' not found under {u_root / 'Mesh'}")
        mesh_files.append(parse_msh(mbytes))

    out_u_dir = out_dir / "units"
    tex_folder_name = f"{slug}_textures"
    tex_out_dir = out_u_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for mf in mesh_files:
        for obj in mf.objects:
            if not obj.record.diffuse_tex:
                continue
            resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
            if resolved is None:
                continue
            stem, unlocked_dds = resolved
            stem_key = stem.lower()
            if stem_key not in texture_uris:
                saved, _has_a = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
                texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    anims = []
    resolved_clips: dict[str, str] = {}
    for clip_label, candidates in resolve_unit_clip_candidates(prefix, tier_code):
        for cand in candidates:
            ani_bytes = ani_res.resolve_bytes(cand, rfs_first=True)
            if ani_bytes is not None:
                try:
                    anims.append((clip_label, parse_ani(ani_bytes)))
                    resolved_clips[clip_label] = cand
                    break
                except Exception:
                    continue

    glb_out = out_u_dir / f"{slug}.glb"
    stats = export_character_to_glb(
        skel,
        mesh_files,
        anims,
        glb_out,
        texture_uris=texture_uris,
        unit_scale=RF_TO_GODOT_SCALE,
    )
    rec = {
        "kind": "unit",
        "bbx": _actor_bounds(bone_res, bn_name, glb_out),
        "code": code,
        "slug": slug,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "clips": resolved_clips,
        "textures_extracted": len(texture_uris),
        "stats": stats,
    }
    _append_manifest(out_dir, rec)
    print(
        f"[OK] Exported MAU unit preset {code} -> {glb_out} "
        f"({stats['vertices']} verts, {stats['animations']} clips, {len(texture_uris)} textures)"
    )
    return rec


def resolve_tower_clip_candidates(prefix: str) -> list[tuple[str, tuple[str, ...]]]:
    """Canonical RF 4.15 Guard Tower `.ANI` clip names in `Character/GuardTower/Ani/GTA.RFS`."""
    p = prefix.upper()
    return [
        ("Idle", (f"{p}_IDLE_01_00.ANI", f"{p}_STAND_01_00.ANI")),
        ("Attack", (f"{p}_ATTACK_01_00.ANI",)),
        ("Create", (f"{p}_CREATE_01_00.ANI", f"{p}_CREATE.ANI")),
        ("Hit", (f"{p}_CRITICAL_01_00.ANI",)),
        ("Death", (f"{p}_DIE_01_00.ANI", f"{p}_RECALL_01_00.ANI", f"{p}_RECALL.ANI")),
    ]


def convert_tower_preset(client_root: Path, out_dir: Path, tower_code: str) -> dict[str, Any]:
    """Exports an authentic rigged RF Online AoP 4.15 Faction Guard Tower (`BELLATO` / `CORA` / `ACCRETIA`)
    from `Character/GuardTower/{Bone,Mesh,Ani,Tex}` into `towers/<slug>.glb` at native `0.1` scale."""
    enforce_write_guardrail(client_root, out_dir)
    code = tower_code.strip().upper()
    if code not in GUARDTOWER_PRESETS:
        raise ValueError(f"Unknown tower preset '{tower_code}' (expected one of {sorted(GUARDTOWER_PRESETS)})")

    slug, bn_name, msh_name, prefix = GUARDTOWER_PRESETS[code]
    gt_root = client_root / "Character" / "GuardTower"
    bone_res = RfsDirectoryResolver(gt_root / "Bone")
    mesh_res = RfsDirectoryResolver(gt_root / "Mesh")
    ani_res = RfsDirectoryResolver(gt_root / "Ani")
    tex_res = RfsDirectoryResolver(gt_root / "Tex")

    bn_bytes = bone_res.resolve_bytes(bn_name, rfs_first=True)
    if bn_bytes is None:
        raise FileNotFoundError(f"GuardTower skeleton '{bn_name}' not found under {gt_root / 'Bone'}")
    skel = parse_bn(bn_bytes)

    msh_bytes = mesh_res.resolve_bytes(msh_name, rfs_first=True)
    if msh_bytes is None:
        raise FileNotFoundError(f"GuardTower mesh '{msh_name}' not found under {gt_root / 'Mesh'}")
    mf = parse_msh(msh_bytes)

    out_gt_dir = out_dir / "towers"
    tex_folder_name = f"{slug}_textures"
    tex_out_dir = out_gt_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for obj in mf.objects:
        if not obj.record.diffuse_tex:
            continue
        resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
        if resolved is None:
            continue
        stem, unlocked_dds = resolved
        stem_key = stem.lower()
        if stem_key not in texture_uris:
            saved, _has_a = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
            texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    anims = []
    resolved_clips: dict[str, str] = {}
    for clip_label, candidates in resolve_tower_clip_candidates(prefix):
        for cand in candidates:
            ani_bytes = ani_res.resolve_bytes(cand, rfs_first=True)
            if ani_bytes is not None:
                try:
                    anims.append((clip_label, parse_ani(ani_bytes)))
                    resolved_clips[clip_label] = cand
                    break
                except Exception:
                    continue

    glb_out = out_gt_dir / f"{slug}.glb"
    stats = export_character_to_glb(
        skel,
        [mf],
        anims,
        glb_out,
        texture_uris=texture_uris,
        unit_scale=RF_TO_GODOT_SCALE,
    )
    rec = {
        "kind": "tower",
        "bbx": _actor_bounds(bone_res, bn_name, glb_out),
        "code": code,
        "slug": slug,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "clips": resolved_clips,
        "textures_extracted": len(texture_uris),
        "stats": stats,
    }
    _append_manifest(out_dir, rec)
    print(
        f"[OK] Exported GuardTower preset {code} -> {glb_out} "
        f"({stats['vertices']} verts, {stats['animations']} clips, {len(texture_uris)} textures)"
    )
    return rec


def convert_monster_preset(client_root: Path, out_dir: Path, monster_code: str) -> dict[str, Any]:
    """Exports an authentic rigged RF Online AoP 4.15 monster from `Character/Monster/{Bone,Mesh,Ani,Tex}`
    into `monsters/<slug>.glb` with `Idle`/`Walk`/`Attack`/`Hit`/`Death` `.ANI` clips."""
    enforce_write_guardrail(client_root, out_dir)
    code = monster_code.strip().upper()
    if code not in MONSTER_PRESETS:
        raise ValueError(f"Unknown monster preset '{monster_code}' (expected one of {sorted(MONSTER_PRESETS)})")

    slug, bn_name, msh_name, prefix = MONSTER_PRESETS[code]
    mon_root = client_root / "Character" / "Monster"
    bone_res = RfsDirectoryResolver(mon_root / "Bone")
    mesh_res = RfsDirectoryResolver(mon_root / "Mesh")
    ani_res = RfsDirectoryResolver(mon_root / "Ani")
    tex_res = RfsDirectoryResolver(mon_root / "Tex")

    bn_bytes = bone_res.resolve_bytes(bn_name, rfs_first=True)
    if bn_bytes is None:
        raise FileNotFoundError(f"Monster skeleton '{bn_name}' not found under {mon_root / 'Bone'}")
    skel = parse_bn(bn_bytes)

    msh_bytes = mesh_res.resolve_bytes(msh_name, rfs_first=True)
    if msh_bytes is None:
        raise FileNotFoundError(f"Monster mesh '{msh_name}' not found under {mon_root / 'Mesh'}")
    mf = parse_msh(msh_bytes)

    out_mon_dir = out_dir / "monsters"
    tex_folder_name = f"{slug}_textures"
    tex_out_dir = out_mon_dir / tex_folder_name
    texture_uris: dict[str, str] = {}
    for obj in mf.objects:
        if not obj.record.diffuse_tex:
            continue
        resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
        if resolved is None:
            continue
        stem, unlocked_dds = resolved
        stem_key = stem.lower()
        if stem_key not in texture_uris:
            saved, _has_a = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
            texture_uris[stem_key] = f"{tex_folder_name}/{saved.name}"

    anims = []
    resolved_clips: dict[str, str] = {}
    for clip_label, candidates in resolve_monster_clip_candidates(prefix):
        for cand in candidates:
            raw_ani = ani_res.resolve_bytes(cand, rfs_first=True)
            if raw_ani is not None:
                anims.append((clip_label, parse_ani(raw_ani)))
                resolved_clips[clip_label] = cand
                break

    glb_out = out_mon_dir / f"{slug}.glb"
    stats = export_character_to_glb(
        skel,
        [mf],
        anims,
        glb_out,
        texture_uris=texture_uris,
        unit_scale=RF_TO_GODOT_SCALE,
    )
    record = {
        "kind": "monster_preset",
        "bbx": _actor_bounds(bone_res, bn_name, glb_out),
        "preset": code,
        "name": slug,
        "skeleton": bn_name,
        "source_msh": msh_name,
        "clips": resolved_clips,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "unit_scale": RF_TO_GODOT_SCALE,
        "stats": stats,
        "textures_extracted": len(texture_uris),
    }
    _append_manifest(out_dir, record)
    print(
        f"[OK] Exported monster preset {glb_out} ({len(skel.bones)} bones, "
        f"{stats['vertices']} vertices, {stats['animations']} clips, {len(texture_uris)} textures)"
    )
    return record


def convert_armor_presets(client_root: Path, out_dir: Path, race_code: str = "ALL") -> list[dict[str, Any]]:
    """Exports modular multi-race (`BM`, `BF`, `CM`, `CF`, `AA`, or `ALL`) armor slot `.glb` pieces
    (`helmet`, `upper`, `lower`, `gauntlet`, `shoe`) across 4 tiers (`t0_recruit` .. `t3_mystic`) into
    `armor/<prefix>_<tier>_<slot>.glb` with per-race `<prefix>_armor_textures/`."""
    enforce_write_guardrail(client_root, out_dir)
    req = race_code.strip().upper()
    if req == "ALL":
        target_races = list(RACE_ARMOR_CONFIGS.keys())
    elif req in RACE_ARMOR_CONFIGS:
        target_races = [req]
    else:
        raise ValueError(
            f"Unknown armor race '{race_code}' (expected one of {sorted(RACE_ARMOR_CONFIGS)} or ALL)"
        )

    player_root = client_root / "Character" / "Player"
    bone_res = RfsDirectoryResolver(player_root / "Bone")
    mesh_res = RfsDirectoryResolver(player_root / "Mesh")
    tex_res = RfsDirectoryResolver(player_root / "Tex")
    out_armor_dir = out_dir / "armor"
    all_results: list[dict[str, Any]] = []
    excluded: dict[str, str] = {}

    for rcode in target_races:
        prefix, bn_name, tier_map = RACE_ARMOR_CONFIGS[rcode]
        bn_bytes = bone_res.resolve_bytes(bn_name, rfs_first=True)
        if bn_bytes is None:
            raise FileNotFoundError(f"Skeleton '{bn_name}' not found under {player_root / 'Bone'}")
        skel = parse_bn(bn_bytes)

        tex_folder_name = f"{prefix}_armor_textures"
        tex_out_dir = out_armor_dir / tex_folder_name
        shared_tex_uris: dict[str, str] = {}
        race_count = 0

        for tier_id, (suffix, rfs_name) in tier_map.items():
            arc = next((a for name, a in mesh_res.archives if name.upper() == rfs_name.upper()), None)
            if arc is None:
                for slot_name, _ in ARMOR_SLOT_TOKENS:
                    excluded[f"{prefix}_{tier_id}_{slot_name}.glb"] = f"Missing archive: {rfs_name}"
                print(
                    f"[WARN] Armor archive '{rfs_name}' not found under {player_root / 'Mesh'}; "
                    f"skipping {rcode}/{tier_id}"
                )
                continue
            for slot_name, slot_tok in ARMOR_SLOT_TOKENS:
                glb_name = f"{prefix}_{tier_id}_{slot_name}.glb"
                want_substr = f"_{slot_tok}_{suffix}"
                entry = next((e for e in arc.entries if Path(e.name).stem.upper().endswith(want_substr)), None)
                if entry is None:
                    excluded[glb_name] = f"No exact {want_substr} mesh in {rfs_name}"
                    continue
                mf = parse_msh(arc.read_entry(entry.name))
                local_tex_uris: dict[str, str] = {}
                for obj in mf.objects:
                    if not obj.vertices or not obj.record.diffuse_tex:
                        continue
                    resolved = tex_res.resolve_texture_dds(obj.record.diffuse_tex)
                    if resolved is None:
                        excluded[glb_name] = f"Unresolved diffuse: {obj.record.diffuse_tex}"
                        break
                    stem, unlocked_dds = resolved
                    stem_key = stem.lower()
                    if stem_key not in shared_tex_uris:
                        saved, _has_a = transcode_dds_with_alpha_probe(unlocked_dds, tex_out_dir / stem)
                        shared_tex_uris[stem_key] = f"{tex_folder_name}/{saved.name}"
                    local_tex_uris[stem_key] = shared_tex_uris[stem_key]

                if glb_name in excluded:
                    continue
                glb_out = out_armor_dir / glb_name
                stats = export_character_to_glb(
                    skel,
                    [mf],
                    [],
                    glb_out,
                    texture_uris=local_tex_uris,
                    unit_scale=RF_TO_GODOT_SCALE,
                )
                rec = {
                    "kind": "armor_slot",
                    "race": rcode,
                    "tier": tier_id,
                    "slot": slot_name,
                    "source_msh": entry.name,
                    "source_rfs": rfs_name,
                    "glb_file": str(glb_out.relative_to(out_dir)),
                    "glb_sha256": sha256_file(glb_out),
                    "stats": stats,
                    "textures_extracted": len(local_tex_uris),
                }
                _append_manifest(out_dir, rec)
                all_results.append(rec)
                race_count += 1
        print(
            f"[OK] Exported {race_count} modular {rcode} armor slot .glb pieces "
            f"({len(shared_tex_uris)} shared textures)"
        )
    out_armor_dir.mkdir(parents=True, exist_ok=True)
    for rcode in target_races:
        prefix = RACE_ARMOR_CONFIGS[rcode][0] + "_"
        report = {k: v for k, v in excluded.items() if k.startswith(prefix)}
        (out_armor_dir / f"{prefix}excluded.json").write_text(
            json.dumps(report, sort_keys=True, indent=2), encoding="utf-8")
    return all_results


def convert_character_bundle(
    client_root: Path,
    out_dir: Path,
    mesh_path: Path,
    bone_path: Path | None,
    ani_paths: list[Path],
) -> dict[str, Any]:
    enforce_write_guardrail(client_root, out_dir)
    mesh = parse_msh(mesh_path.read_bytes())
    skel = parse_bn(bone_path.read_bytes()) if bone_path is not None else None
    anims = [(p.stem, parse_ani(p.read_bytes())) for p in ani_paths]

    glb_out = out_dir / "characters" / f"{mesh_path.stem}.glb"
    stats = export_character_to_glb(skel, mesh, anims, glb_out, unit_scale=RF_TO_GODOT_SCALE)
    record = {
        "kind": "character",
        "name": mesh_path.stem,
        "is_mesh08": mesh.is_mesh08,
        "glb_file": str(glb_out.relative_to(out_dir)),
        "glb_sha256": sha256_file(glb_out),
        "unit_scale": RF_TO_GODOT_SCALE,
        "stats": stats,
        "godot_4_8_animation_hint": "TICK160_FRAME1_LOOP + ROTATION_LINEAR_SLERP",
    }
    _append_manifest(out_dir, record)
    print(f"[OK] Exported character {glb_out} ({stats['vertices']} vertices, {stats['animations']} clips)")
    return record


_RPK_INDEX_CACHE: dict[str, RpkArchiveIndex] = {}


def _get_cached_rpk_index(directory: Path) -> RpkArchiveIndex:
    key = str(directory.resolve()).lower()
    cached = _RPK_INDEX_CACHE.get(key)
    if cached is None:
        cached = RpkArchiveIndex.from_directory(directory)
        _RPK_INDEX_CACHE[key] = cached
    return cached


def _append_manifest(out_dir: Path, record: dict[str, Any], children: list[dict] | None = None) -> None:
    manifest_path = out_dir / "manifest.json"
    entries: list[dict[str, Any]] = []
    if manifest_path.is_file():
        loaded = json.loads(manifest_path.read_text(encoding="utf-8"))
        if not isinstance(loaded, dict) or not isinstance(loaded.get("assets"), list):
            raise ValueError(f"Refusing to replace invalid manifest: {manifest_path}")
        entries = loaded["assets"]
    updates = [record, *(children or ())]
    names = {Path(e["glb_file"]) for e in updates}
    entries = [e for e in entries if Path(e["glb_file"]) not in names]
    if children is not None:
        entries = [e for e in entries if e.get("kind") not in ("map_sky", "map_entities")
                   or str(e.get("map_name", "")).casefold() != record["map_name"].casefold()]
    entries.extend(updates)
    entries.sort(key=lambda e: str(e.get("glb_file", "")))
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = manifest_path.with_suffix(".json.tmp")
    tmp_path.write_text(
        json.dumps({"schema": 1, "generator": "SynaptixClient Track 7", "assets": entries}, indent=2),
        encoding="utf-8",
    )
    os.replace(tmp_path, manifest_path)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="SynaptixClient Track 7 Offline RF 4.15 Asset Converter")
    parser.add_argument("--client-root", type=Path, default=DEFAULT_CLIENT_ROOT)
    parser.add_argument(
        "--out-dir",
        "--out",
        dest="out_dir",
        type=Path,
        default=DEFAULT_OUT_DIR,
        help="Generated assets root directory (writes maps/, characters/, weapons/, and manifest.json underneath)",
    )
    parser.add_argument("--audit-maps", action="store_true", help="Read-only audit of all .bsp v39 files")
    parser.add_argument("--convert-all-maps", action="store_true", help="Convert every physical BSP directory")
    parser.add_argument("--convert-npcs", action="store_true", help="Export eligible NPC rigs and record exclusions")
    parser.add_argument("--export-audio", action="store_true", help="Validate Snd and write audio_manifest.json")
    parser.add_argument("--export-effects", action="store_true", help="Index Chef/Effect scripts, records and joins")
    parser.add_argument("--export-portals-only", action="store_true", help="Patch all generated *_environment.json with native RF 4.15 portals/arrivals and emit portal_graph.json without re-exporting BSP meshes")
    parser.add_argument(
        "--convert-map",
        "--map",
        dest="convert_map",
        type=str,
        help="Convert a named map folder (e.g. NeutralBS1, AccGSP) including sky, lightmap atlas & EBP entities",
    )
    parser.add_argument(
        "--convert-player-preset",
        type=str,
        help="Convert a rigged default player character preset (BM, BF, CM, CF, AA, or ALL)",
    )
    parser.add_argument(
        "--convert-weapon-preset",
        type=str,
        help="Convert an authentic RF 4.15 weapon preset (HORA_VULCAN, PATRON_RELIC, PVP_SOVEREIGN, or ALL)",
    )
    parser.add_argument(
        "--convert-vfx-preset",
        type=str,
        help="Convert authentic RF 4.15 combat VFX presets (SLASH_ARC, HIT_BURST, HIT_WAVE, FORCE_HOLY, FORCE_FIRE, SKILL_AURA, or ALL)",
    )
    parser.add_argument(
        "--convert-monster-preset",
        type=str,
        help="Convert authentic RF 4.15 rigged monster preset (CALIANA, ASSAULTER, FLEM, BELGUARD, BELPHEGOR, CALLIANAPRINCESS, DAGAN, HOLYSTONEKEEPER, or ALL)",
    )
    parser.add_argument(
        "--convert-animus-preset",
        type=str,
        help="Convert authentic RF 4.15 Cora Animus preset (PAIMON, HECATE, INANNA, ISIS, or ALL)",
    )
    parser.add_argument(
        "--convert-armor-presets",
        action="store_true",
        help="Export modular multi-race armor slots (t0_recruit..t3_mystic x helmet/upper/lower/gauntlet/shoe)",
    )
    parser.add_argument(
        "--race",
        type=str,
        default="ALL",
        help="Target race code for --convert-armor-presets (BM, BF, CM, CF, AA, or ALL)",
    )
    parser.add_argument(
        "--convert-core-maps",
        action="store_true",
        help="Batch-convert core RF 4.15 maps (NeutralBS1, NeutralCS1, NeutralAS1, Sette) with portals & sky",
    )
    parser.add_argument(
        "--convert-war-maps",
        action="store_true",
        help="Batch-convert RF 4.15 war/plateau maps (Platform01 / Ether, Elan, Cauldron01) with portals & sky",
    )
    parser.add_argument(
        "--convert-m7-maps",
        action="store_true",
        help="Batch-convert M7 core maps (resources / Crag Mine, neutralBS2, neutralCS2, neutralAS2, Mountain_Beast, Exile_Land)",
    )
    parser.add_argument(
        "--convert-unit-preset",
        type=str,
        help="Convert authentic RF 4.15 Bellato MAU preset(s): GOLIATH, CATAPULT, or ALL",
    )
    parser.add_argument(
        "--convert-tower-preset",
        type=str,
        help="Convert authentic RF 4.15 Faction Guard Tower preset(s): BELLATO, CORA, ACCRETIA, or ALL",
    )
    parser.add_argument("--convert-mesh", type=Path, help="Convert a .msh character/monster file")
    parser.add_argument("--bone", type=Path, help="Optional .bn skeleton for --convert-mesh")
    parser.add_argument("--ani", type=Path, action="append", default=[], help="Optional .ani clip(s)")

    args = parser.parse_args(argv)
    enforce_write_guardrail(args.client_root, args.out_dir)

    ran_any = False
    if args.convert_all_maps:
        folders = sorted({path.parent for path in (args.client_root / "Map").rglob("*.bsp")})
        if not folders:
            parser.error("No BSP maps found")
        for name in _unprotected_maps([folder.name for folder in folders]):
            convert_single_map(args.client_root, args.out_dir, name)
        ran_any = True
    if args.convert_npcs:
        print(f"[OK] NPC rigs: {len(export_npcs(args.client_root, args.out_dir))}")
        ran_any = True
    if args.export_audio:
        export_audio(args.client_root, args.out_dir)
        ran_any = True
    if args.export_effects:
        export_effects(args.client_root, args.out_dir)
        ran_any = True
    if args.export_portals_only:
        graph = export_native_portals_all(args.client_root, args.out_dir)
        print(f"[OK] Native portals exported: {graph['map_count']} maps, {graph['total_portals']} portals, {graph['total_arrivals']} arrivals")
        ran_any = True
    if args.audit_maps:
        rc = audit_all_maps(args.client_root)
        if rc != 0:
            return rc
        ran_any = True
    if args.convert_map:
        convert_single_map(args.client_root, args.out_dir, args.convert_map)
        ran_any = True
    if args.convert_player_preset:
        preset_arg = args.convert_player_preset.strip().upper()
        codes = list(PLAYER_PRESETS.keys()) if preset_arg == "ALL" else [preset_arg]
        for code in codes:
            convert_player_preset(args.client_root, args.out_dir, code)
        ran_any = True
    if args.convert_weapon_preset:
        wpn_arg = args.convert_weapon_preset.strip().upper()
        wcodes = list(WEAPON_PRESETS.keys()) if wpn_arg == "ALL" else [wpn_arg]
        for wcode in wcodes:
            convert_weapon_preset(args.client_root, args.out_dir, wcode)
        ran_any = True
    if args.convert_vfx_preset:
        convert_vfx_presets(args.client_root, args.out_dir, args.convert_vfx_preset)
        ran_any = True
    if args.convert_monster_preset:
        mon_arg = args.convert_monster_preset.strip().upper()
        mcodes = list(MONSTER_PRESETS.keys()) if mon_arg == "ALL" else [mon_arg]
        for mcode in mcodes:
            convert_monster_preset(args.client_root, args.out_dir, mcode)
        ran_any = True
    if args.convert_animus_preset:
        an_arg = args.convert_animus_preset.strip().upper()
        acodes = list(ANIMUS_PRESETS.keys()) if an_arg == "ALL" else [an_arg]
        for acode in acodes:
            convert_animus_preset(args.client_root, args.out_dir, acode)
        ran_any = True
    if args.convert_armor_presets:
        convert_armor_presets(args.client_root, args.out_dir, race_code=args.race)
        ran_any = True
    if args.convert_core_maps:
        for mname in _unprotected_maps(CORE_MAPS):
            convert_single_map(args.client_root, args.out_dir, mname)
        ran_any = True
    if args.convert_war_maps:
        for mname in _unprotected_maps(WAR_MAPS):
            convert_single_map(args.client_root, args.out_dir, mname)
        ran_any = True
    if args.convert_m7_maps:
        for mname in _unprotected_maps(M7_MAPS):
            convert_single_map(args.client_root, args.out_dir, mname)
        ran_any = True
    if args.convert_unit_preset:
        u_arg = args.convert_unit_preset.strip().upper()
        ucodes = list(UNIT_PRESETS.keys()) if u_arg == "ALL" else [u_arg]
        for ucode in ucodes:
            convert_unit_preset(args.client_root, args.out_dir, ucode)
        ran_any = True
    if args.convert_tower_preset:
        t_arg = args.convert_tower_preset.strip().upper()
        tcodes = list(GUARDTOWER_PRESETS.keys()) if t_arg == "ALL" else [t_arg]
        for tcode in tcodes:
            convert_tower_preset(args.client_root, args.out_dir, tcode)
        ran_any = True
    if args.convert_mesh:
        convert_character_bundle(args.client_root, args.out_dir, args.convert_mesh, args.bone, args.ani)
        ran_any = True

    if not ran_any:
        parser.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
