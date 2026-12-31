"""Squad 5 — Full RF Online AoP 4.15 Armor (`item/Armor`) & 5-Race Character Parts (`Character/Player`) Exporters.

Upgraded with:
- Expanded sibling texture fallback pools (`item/Shield/Tex`, `item/Weapon/Tex`, `item/New_Booster/Tex`).
- Race & slot-aware PBR normalization (`AA` Accretia metallic `0.48/0.44`, organic `face`/`hair`/`cape`
  matte `0.05/0.84`, standard `BM/BF/CM/CF` armor `0.20/0.64`) preserving `MASK`/`BLEND` cutouts.
- Clean gap logging for genuinely corrupt/truncated source `.msh` files (`belmale_armor_cloak_005_test.msh`).
"""

from __future__ import annotations

from typing import Any

from .. import (
    RF_TO_GODOT_SCALE,
    RfBinaryFormatError,
    export_character_to_glb,
    export_weapon_to_glb,
    parse_bn,
    parse_msh,
)
from ..actors import Directory as RfsDir
from .common import (
    DomainReport,
    ExportContext,
    ResumeCache,
    enforce_readonly_guardrail,
    matches_filter,
    normalize_glb_pbr,
    resolve_mesh_textures,
    safe_slug,
    sha256_bytes,
    write_json_atomic,
)

ARMOR_RESUME_VERSION = "arm_v2_pbr_tex:"

RACE_SKELETONS: dict[str, str] = {
    "BM": "belmale.bn",
    "BF": "belfemale.bn",
    "CM": "cormale.bn",
    "CF": "corfemale.bn",
    "AA": "accretia.bn",
}


def _detect_race_code(stem: str) -> str:
    up = stem.upper()
    if any(tok in up for tok in ("_BM_", "BM_", "BELMALE", "_BM")):
        return "BM"
    if any(tok in up for tok in ("_BF_", "BF_", "BELFEMALE", "_BF")):
        return "BF"
    if any(tok in up for tok in ("_CM_", "CM_", "CORMALE", "_CM")):
        return "CM"
    if any(tok in up for tok in ("_CF_", "CF_", "CORFEMALE", "_CF")):
        return "CF"
    if any(tok in up for tok in ("_AA_", "AA_", "ACCRETIA", "_AA")):
        return "AA"
    return "COMMON"


def _detect_slot(stem: str) -> str:
    low = stem.lower()
    for tok, slot in (
        ("helmet", "helmet"), ("head", "helmet"), ("mask", "mask"),
        ("upper", "upper"), ("lower", "lower"), ("glove", "gauntlet"),
        ("gauntlet", "gauntlet"), ("hand", "gauntlet"), ("shoe", "shoe"),
        ("boot", "shoe"), ("foot", "shoe"), ("face", "face"), ("hair", "hair"),
        ("cape", "cape"), ("cloak", "cape"), ("mangteau", "cape"), ("mantle", "cape"),
    ):
        if tok in low:
            return slot
    return "part"


def _equipment_pbr_profile(race_code: str, slot: str) -> tuple[float, float]:
    if slot in ("face", "hair", "cape"):
        return 0.05, 0.84
    if race_code == "AA":
        return 0.48, 0.44
    return 0.20, 0.64


def _export_equipment_domain(
    ctx: ExportContext,
    *,
    domain: str,
    rel_src: str,
    out_subdir: str,
    catalog_name: str,
    prefix: str,
) -> DomainReport:
    report = DomainReport(domain=domain)
    base = ctx.client_root / rel_src
    if not base.is_dir():
        report.gaps.append({"item": rel_src, "reason": "Directory missing"})
        return report

    player_base = ctx.client_root / "Character" / "Player"
    mesh_dir = RfsDir(base / "Mesh") if (base / "Mesh").is_dir() else None
    if mesh_dir is None:
        report.gaps.append({"item": f"{rel_src}/Mesh", "reason": "Mesh directory missing"})
        return report

    tex_dirs: list[RfsDir] = []
    if (base / "Tex").is_dir():
        tex_dirs.append(RfsDir(base / "Tex"))
    if rel_src != "Character/Player" and (player_base / "Tex").is_dir():
        tex_dirs.append(RfsDir(player_base / "Tex"))
    for extra in ("item/New_Booster/Tex", "item/Shield/Tex", "item/Weapon/Tex"):
        ep = ctx.client_root / extra
        if ep.is_dir():
            tex_dirs.append(RfsDir(ep))

    bone_dirs: list[RfsDir] = []
    if (base / "Bone").is_dir():
        bone_dirs.append(RfsDir(base / "Bone"))
    if (player_base / "Bone").is_dir():
        bone_dirs.append(RfsDir(player_base / "Bone"))

    parsed_skeletons: dict[str, Any] = {}

    def _get_skeleton(race_code: str, stem: str):
        for bn_name in (stem + ".bn", RACE_SKELETONS.get(race_code, "")):
            if not bn_name:
                continue
            key = bn_name.lower()
            if key in parsed_skeletons:
                return parsed_skeletons[key], bn_name
            for bd in bone_dirs:
                src = bd.index.get(key)
                if src is not None:
                    skel = parse_bn(src.read())
                    parsed_skeletons[key] = skel
                    return skel, src.name
        return None, ""

    msh_keys = sorted(k for k in mesh_dir.index if k.endswith(".msh"))
    report.discovered = len(msh_keys)

    out_dir = ctx.out_root / out_subdir
    catalog_path = out_dir / catalog_name
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / f"_resume_{domain}.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for mkey in msh_keys:
        stem = mkey[:-4]
        if not matches_filter(stem, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        msh_src = mesh_dir.index[mkey]
        race_code = _detect_race_code(stem)
        slot = _detect_slot(stem)
        report.est_raw_bytes += msh_src.size * 2 + 70_000
        report.est_dedup_bytes += int(msh_src.size * 1.4) + 12_000

        slug = safe_slug(stem)
        out_glb = out_dir / f"{prefix}_{slug}.glb"
        rel_glb = out_glb.relative_to(ctx.out_root).as_posix()

        if ctx.dry_run:
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(stem)
            continue

        try:
            enforce_readonly_guardrail(ctx.client_root, out_glb)
            msh_bytes = msh_src.read()
            if len(msh_bytes) == 0:
                report.gaps.append({"item": stem, "reason": "Empty 0-byte .msh in RFO_AoP_415 source archive"})
                continue

            src_fp = ARMOR_RESUME_VERSION + sha256_bytes(msh_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": slug, "stem": stem, "race": race_code, "slot": slot,
                    "glb_rel": rel_glb, "cached": True,
                })
                continue

            try:
                mesh = parse_msh(msh_bytes)
            except RfBinaryFormatError as berr:
                msg = str(berr)
                if "truncated at" in msg.lower() or "empty mesh" in msg.lower():
                    report.gaps.append({"item": stem, "reason": f"Corrupt/truncated source .msh in RFO_AoP_415 archive: {msg}"})
                    continue
                raise

            if not any(o.vertices and o.indices for o in mesh.objects):
                report.gaps.append({"item": stem, "reason": "Mesh has 0 triangles"})
                continue

            tex_uris, missing_tex = resolve_mesh_textures([mesh], tex_dirs, ctx.shared_tex, out_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            skeleton, bn_used = _get_skeleton(race_code, stem)
            if skeleton is not None:
                stats = export_character_to_glb(
                    skeleton, [mesh], [], out_glb,
                    texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
                )
                rigged = True
            else:
                stats = export_weapon_to_glb(mesh, out_glb, texture_uris=tex_uris)
                rigged = False

            met, rgh = _equipment_pbr_profile(race_code, slot)
            normalize_glb_pbr(
                out_glb,
                metallic=met,
                roughness=rgh,
                bind_primary_on_untextured=bool(tex_uris),
                preserve_blend_materials=True,
            )

            sz = out_glb.stat().st_size
            report.output_bytes += sz
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(stem)
            if resume is not None:
                resume.record(slug, src_fp, rel_glb, sz)
            catalog_entries.append({
                "id": slug,
                "stem": stem,
                "race": race_code,
                "slot": slot,
                "source_msh": msh_src.name,
                "source_bn": bn_used,
                "glb_rel": rel_glb,
                "bytes": sz,
                "rigged": rigged,
                "textures_bound": len(tex_uris),
                "missing_textures": missing_tex,
                "stats": stats,
            })
        except Exception as exc:
            report.failed += 1
            report.errors.append({"item": stem, "error": str(exc)})

    if not ctx.dry_run:
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": domain, "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report


def export_armor(ctx: ExportContext) -> DomainReport:
    return _export_equipment_domain(
        ctx, domain="armor", rel_src="item/Armor", out_subdir="armor",
        catalog_name="armor_catalog.json", prefix="arm",
    )


def export_player_parts(ctx: ExportContext) -> DomainReport:
    return _export_equipment_domain(
        ctx, domain="player_parts", rel_src="Character/Player", out_subdir="player_parts",
        catalog_name="player_parts_catalog.json", prefix="plr",
    )
