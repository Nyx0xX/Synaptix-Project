"""Squad 1 — Full RF Online AoP 4.15 Monster & Pit-Boss Corpus Exporter.

Upgraded with:
- Expanded sibling texture fallback pools (`Character/Npc/Tex`, `Character/Player/Tex`,
  `Character/Unit/Tex`, `item/Weapon/Tex`) for monsters referencing shared textures.
- Organic vs metallic PBR normalization (`normalize_glb_pbr`) + primary-texture fallback on
  blank-diffuse secondary sub-materials (eliminating all 15 untextured monster sub-materials).
"""

from __future__ import annotations

from pathlib import Path
import re
from typing import Any

from .. import RF_TO_GODOT_SCALE, export_character_to_glb, parse_bn, parse_msh
from ..actors import Directory as RfsDir
from .common import (
    DomainReport,
    ExportContext,
    ResumeCache,
    collect_actor_clips,
    enforce_readonly_guardrail,
    extract_mesh_sockets,
    matches_filter,
    normalize_glb_pbr,
    resolve_mesh_textures,
    safe_slug,
    scan_chef_folder_index,
    sha256_bytes,
    write_bbx_json,
    write_json_atomic,
)

MON_RESUME_VERSION = "mon_v2_pbr_tex:"

# Meshes that ship without a skeleton (.bn) or bounds (.bbx) of their own, mapped to their family.
# Checked by bone names, vertex count and clip fit.
BN_FALLBACK = {
    "bloodkingtweezer": "kingtweezer",
    "bloodvaferrex": "vaferrex",
}

BOSS_TOKENS = (
    "boss", "belphegor", "dagan", "dagon", "dagnu", "holystone", "keeper",
    "princess", "queen", "king", "lord", "dragon", "infernal", "icemonster",
    "rockjaw", "blink", "soulcinder", "strayer", "taraven", "caliana_queen",
    "draco", "iill", "thor", "baal", "herodian", "kwele",
)

METALLIC_MONSTER_TOKENS = (
    "droid", "robot", "mech", "golem", "automaton", "guardian", "keeper",
    "caliana", "calian", "turret", "cannon", "acc", "iron", "steel", "metal",
    "armor", "knight", "defender", "cyborg",
)


def _is_boss_stem(stem: str, chef_folders: dict[str, list[str]]) -> bool:
    low = stem.lower()
    if any(tok in low for tok in BOSS_TOKENS):
        return True
    for key in ("pet_boss", "infernal_dragon_monster", "ice_monster", "taiwan_black_monster_2023"):
        for rel in chef_folders.get(key, []):
            if low in rel.lower():
                return True
    return False


def _monster_pbr_profile(stem: str) -> tuple[float, float]:
    low = stem.lower()
    if any(tok in low for tok in METALLIC_MONSTER_TOKENS):
        return 0.44, 0.48
    return 0.10, 0.78


def _match_chef_vfx(stem: str, chef_folders: dict[str, list[str]]) -> list[str]:
    low = stem.lower()
    hits: list[str] = []
    for folder in (
        "monster", "monster_1", "monster_2", "monster_3", "mob", "mob01",
        "ghost_mob", "ice_monster", "infernal_dragon_monster", "pet_boss",
        "space_monster", "taiwan_monster", "taiwan_black_monster_2023", "elf_new",
    ):
        for rel in chef_folders.get(folder, []):
            if low in rel.lower():
                hits.append(rel)
                if len(hits) >= 8:
                    return hits
    return hits


def export_monsters(ctx: ExportContext) -> DomainReport:
    report = DomainReport(domain="monsters")
    base = ctx.client_root / "Character" / "Monster"
    if not base.is_dir():
        report.gaps.append({"item": "Character/Monster", "reason": "Directory missing"})
        return report

    dirs = {s: RfsDir(base / s) for s in ("Bone", "Mesh", "Ani", "Tex")}
    tex_dirs = [dirs["Tex"]]
    for extra in ("Character/Npc/Tex", "Character/Player/Tex", "Character/Unit/Tex", "item/Weapon/Tex"):
        ep = ctx.client_root / extra
        if ep.is_dir():
            tex_dirs.append(RfsDir(ep))

    chef_idx = scan_chef_folder_index(ctx.client_root)
    msh_keys = sorted(k for k in dirs["Mesh"].index if k.endswith(".msh"))
    report.discovered = len(msh_keys)

    out_dir = ctx.out_root / "monsters"
    catalog_path = out_dir / "monster_catalog.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_monsters.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for mkey in msh_keys:
        stem = mkey[:-4]
        if not matches_filter(stem, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        msh_src = dirs["Mesh"].index[mkey]
        bn_src = dirs["Bone"].index.get(stem + ".bn")
        if bn_src is None:
            base_prefix = re.sub(r"[_-]?\d+$", "", stem)
            bn_src = dirs["Bone"].index.get(base_prefix + ".bn")
        if bn_src is None and stem in BN_FALLBACK:
            bn_src = dirs["Bone"].index.get(BN_FALLBACK[stem] + ".bn")
        if bn_src is None:
            report.gaps.append({"item": stem, "reason": "No matching .bn skeleton"})
            continue

        est_mesh = msh_src.size
        report.est_raw_bytes += est_mesh * 3 + 220_000
        report.est_dedup_bytes += int(est_mesh * 1.9) + 65_000

        is_boss = _is_boss_stem(stem, chef_idx)
        chef_vfx = _match_chef_vfx(stem, chef_idx)
        slug = safe_slug(stem)
        out_glb = out_dir / f"mon_{slug}.glb"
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
            bn_bytes = bn_src.read()
            src_fp = MON_RESUME_VERSION + sha256_bytes(msh_bytes + bn_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": slug,
                    "stem": stem,
                    "glb_rel": rel_glb,
                    "is_boss": is_boss,
                    "chef_vfx": chef_vfx,
                    "cached": True,
                })
                continue

            skeleton = parse_bn(bn_bytes)
            mesh = parse_msh(msh_bytes)
            if not any(o.vertices and o.indices for o in mesh.objects):
                report.gaps.append({"item": stem, "reason": "Mesh has 0 triangles"})
                continue
            bone_names = {b.record.name.lower() for b in skeleton.bones}
            animations, clip_map = collect_actor_clips(
                stem, dirs["Ani"], bone_names,
                extra_prefixes=(Path(bn_src.name).stem.lower(),),
            )
            tex_uris, missing_tex = resolve_mesh_textures([mesh], tex_dirs, ctx.shared_tex, out_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            stats = export_character_to_glb(
                skeleton, [mesh], animations, out_glb,
                texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
            )
            met, rgh = _monster_pbr_profile(stem)
            normalize_glb_pbr(out_glb, metallic=met, roughness=rgh, bind_primary_on_untextured=True)
            bbx_src = dirs["Bone"].index.get(stem + ".bbx")
            if bbx_src is None and stem in BN_FALLBACK:
                bbx_src = dirs["Bone"].index.get(BN_FALLBACK[stem] + ".bbx")
            bbx_rec = write_bbx_json(bbx_src, out_glb, ctx.client_root)
            sockets = extract_mesh_sockets(mesh)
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
                "source_msh": msh_src.name,
                "source_bn": bn_src.name,
                "glb_rel": rel_glb,
                "bytes": sz,
                "is_boss": is_boss,
                "clips": clip_map,
                "sockets": sockets,
                "bounds": bbx_rec,
                "textures_bound": len(tex_uris),
                "missing_textures": missing_tex,
                "chef_vfx": chef_vfx,
                "stats": stats,
            })
        except Exception as exc:
            report.failed += 1
            report.errors.append({"item": stem, "error": str(exc)})

    if not ctx.dry_run:
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": "monsters", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
