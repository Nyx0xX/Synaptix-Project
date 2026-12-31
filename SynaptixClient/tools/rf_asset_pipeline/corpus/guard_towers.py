"""Squad 3 — Full RF Online AoP 4.15 Guard Tower Corpus Exporter.

Upgraded with race-aware PBR normalization (Accretia metallic `0.50/0.42`, Bellato mechanical
`0.38/0.48`, Cora mystic stone/gold `0.22/0.60`) while preserving `BLEND` energy cores.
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

TOWER_RESUME_VERSION = "tower_v2_pbr:"


def _detect_tower_race(stem: str) -> str:
    low = stem.lower()
    if low.startswith(("b", "bel")):
        return "bellato"
    if low.startswith(("c", "cor")):
        return "cora"
    if low.startswith(("a", "acc")):
        return "accretia"
    return "neutral"


def _tower_pbr_profile(race: str) -> tuple[float, float]:
    if race == "accretia":
        return 0.50, 0.42
    if race == "bellato":
        return 0.38, 0.48
    if race == "cora":
        return 0.22, 0.60
    return 0.30, 0.55


def export_guard_towers(ctx: ExportContext) -> DomainReport:
    report = DomainReport(domain="towers")
    base = ctx.client_root / "Character" / "GuardTower"
    if not base.is_dir():
        report.gaps.append({"item": "Character/GuardTower", "reason": "Directory missing"})
        return report

    dirs = {s: RfsDir(base / s) for s in ("Bone", "Mesh", "Ani", "Tex")}
    chef_idx = scan_chef_folder_index(ctx.client_root)
    tower_chef: list[str] = []
    for k in ("guardtower", "taiwan_guardtower", "siege", "70lv_siege", "70lv_siege_01"):
        tower_chef.extend(chef_idx.get(k, []))

    msh_keys = sorted(k for k in dirs["Mesh"].index if k.endswith(".msh"))
    report.discovered = len(msh_keys)

    out_dir = ctx.out_root / "towers"
    catalog_path = out_dir / "tower_catalog.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_towers.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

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
            bn_src = dirs["Bone"].index.get(re.sub(r"[_-]?\d+$", "", stem) + ".bn")
        if bn_src is None:
            report.gaps.append({"item": stem, "reason": "No matching .bn skeleton"})
            continue

        report.est_raw_bytes += msh_src.size * 3 + 120_000
        report.est_dedup_bytes += int(msh_src.size * 1.9) + 35_000

        race = _detect_tower_race(stem)
        slug = safe_slug(stem)
        out_glb = out_dir / f"tower_{slug}.glb"
        rel_glb = out_glb.relative_to(ctx.out_root).as_posix()
        vfx_hits = [r for r in tower_chef if stem.lower() in r.lower() or race[:3] in r.lower()][:10]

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
            src_fp = TOWER_RESUME_VERSION + sha256_bytes(msh_bytes + bn_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": slug, "stem": stem, "race": race, "glb_rel": rel_glb,
                    "chef_vfx": vfx_hits, "cached": True,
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
            tex_uris, missing_tex = resolve_mesh_textures([mesh], [dirs["Tex"]], ctx.shared_tex, out_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            stats = export_character_to_glb(
                skeleton, [mesh], animations, out_glb,
                texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
            )
            met, rgh = _tower_pbr_profile(race)
            normalize_glb_pbr(out_glb, metallic=met, roughness=rgh, bind_primary_on_untextured=True, preserve_blend_materials=True)
            bbx_rec = write_bbx_json(dirs["Bone"].index.get(stem + ".bbx"), out_glb, ctx.client_root)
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
                "race": race,
                "source_msh": msh_src.name,
                "source_bn": bn_src.name,
                "glb_rel": rel_glb,
                "bytes": sz,
                "clips": clip_map,
                "sockets": sockets,
                "bounds": bbx_rec,
                "textures_bound": len(tex_uris),
                "missing_textures": missing_tex,
                "chef_vfx": vfx_hits,
                "stats": stats,
            })
        except Exception as exc:
            report.failed += 1
            report.errors.append({"item": stem, "error": str(exc)})

    if not ctx.dry_run:
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": "towers", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
