"""Squad 7 — Full NPC Corpus Exporter & Race/Material-Aware PBR Module.

Upgraded with:
- Race/material-aware NPC PBR defaults:
  * Accretia / mechanical NPCs (`acc*`, `accretia*`, `neutrala*`, `robot*`, `droid*`, `mech*`,
    `unit*`, `empire*`) keep authentic brushed-metal sheen (`metallicFactor = 0.48`, `roughnessFactor = 0.44`).
  * Bellato, Cora, and Neutral humanoid skin/cloth NPCs stay naturally matte (`metallicFactor = 0.06`,
    `roughnessFactor = 0.84`, zero accidental `emissiveFactor`).
- Primary texture fallback on untextured secondary parts (`NozeBalloon`, `Box03`) so zero NPC
  sub-materials render as blown-out white clay.
- Expanded fallback texture pools (`Character/Player/Tex`, `Character/Monster/Tex`,
  `Character/Unit/Tex`, `item/Weapon/Tex`).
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
    matches_filter,
    normalize_glb_pbr,
    resolve_mesh_textures,
    safe_slug,
    sha256_bytes,
    write_bbx_json,
    write_json_atomic,
)

NPC_RESUME_VERSION = "npc_v3_race_pbr:"
NPC_HUMANOID_METALLIC = 0.06
NPC_HUMANOID_ROUGHNESS = 0.84
NPC_ACCRETIA_METALLIC = 0.48
NPC_ACCRETIA_ROUGHNESS = 0.44

_METALLIC_NPC_TOKENS = (
    "accretia", "acc_", "acc1", "acc2", "acc3", "neutrala",
    "robot", "droid", "mech", "unit", "empire", "cyborg", "paybox",
)


def _npc_pbr_profile(stem: str) -> tuple[float, float, str]:
    low = stem.lower()
    if low.startswith("acc") or any(tok in low for tok in _METALLIC_NPC_TOKENS):
        return NPC_ACCRETIA_METALLIC, NPC_ACCRETIA_ROUGHNESS, "metallic_accretia"
    return NPC_HUMANOID_METALLIC, NPC_HUMANOID_ROUGHNESS, "matte_humanoid"


def export_npcs_recovered(ctx: ExportContext) -> DomainReport:
    """Export NPCs with diagnostic recovery, fallback textures, and race-aware PBR."""
    report = DomainReport(domain="npcs")
    base = ctx.client_root / "Character" / "Npc"
    if not base.is_dir():
        report.gaps.append({"item": "Character/Npc", "reason": "Directory missing"})
        return report

    dirs = {s: RfsDir(base / s) for s in ("Bone", "Mesh", "Ani", "Tex")}
    tex_dirs = [dirs["Tex"]]
    for extra in ("Character/Player/Tex", "Character/Monster/Tex", "Character/Unit/Tex", "item/Weapon/Tex"):
        ep = ctx.client_root / extra
        if ep.is_dir():
            tex_dirs.append(RfsDir(ep))

    msh_keys = sorted(k for k in dirs["Mesh"].index if k.endswith(".msh"))
    report.discovered = len(msh_keys)

    out_dir = ctx.out_root / "npcs"
    catalog_path = out_dir / "npc_catalog.json"
    recovery_path = out_dir / "npc_recovery_report.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_npcs.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    recovery_notes: list[dict[str, Any]] = []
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
        recovery_reason = ""
        if bn_src is None:
            alt = re.sub(r"[_-]?\d+$", "", stem)
            bn_src = dirs["Bone"].index.get(alt + ".bn")
            if bn_src is not None:
                recovery_reason = f"fallback_bn:{bn_src.name}"
        if bn_src is None:
            report.gaps.append({"item": stem, "reason": "No matching .bn skeleton in Character/Npc/Bone"})
            continue

        report.est_raw_bytes += msh_src.size * 3 + 180_000
        report.est_dedup_bytes += int(msh_src.size * 1.8) + 42_000

        slug = safe_slug(stem)
        out_glb = out_dir / f"npc_{slug}.glb"
        rel_glb = out_glb.relative_to(ctx.out_root).as_posix()

        if ctx.dry_run:
            report.succeeded += 1
            exported_n += 1
            if recovery_reason:
                recovery_notes.append({"stem": stem, "recovery": recovery_reason})
            if len(report.samples) < 12:
                report.samples.append(stem)
            continue

        try:
            enforce_readonly_guardrail(ctx.client_root, out_glb)
            msh_bytes = msh_src.read()
            bn_bytes = bn_src.read()
            src_fp = NPC_RESUME_VERSION + sha256_bytes(msh_bytes + bn_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({"id": slug, "stem": stem, "glb_rel": rel_glb, "cached": True})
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
            pose_only = len(animations) == 0
            if pose_only and not recovery_reason:
                recovery_reason = "pose_only_no_ani"

            tex_uris, missing_tex = resolve_mesh_textures([mesh], tex_dirs, ctx.shared_tex, out_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            stats = export_character_to_glb(
                skeleton, [mesh], animations, out_glb,
                texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
            )
            met, rgh, pbr_profile = _npc_pbr_profile(stem)
            normalize_glb_pbr(
                out_glb,
                metallic=met,
                roughness=rgh,
                bind_primary_on_untextured=True,
                strip_emissive=True,
                preserve_blend_materials=True,
            )
            bbx_rec = write_bbx_json(dirs["Bone"].index.get(stem + ".bbx"), out_glb, ctx.client_root)
            sz = out_glb.stat().st_size
            report.output_bytes += sz
            report.succeeded += 1
            exported_n += 1
            if recovery_reason:
                recovery_notes.append({"stem": stem, "recovery": recovery_reason, "missing_textures": missing_tex})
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
                "pbr_profile": pbr_profile,
                "pose_only": pose_only,
                "recovery": recovery_reason,
                "clips": clip_map,
                "bounds": bbx_rec,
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
            {"schema_version": 1, "domain": "npcs", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        write_json_atomic(
            recovery_path,
            {
                "schema_version": 1,
                "discovered": report.discovered,
                "exported": report.succeeded,
                "recovered_edge_cases": len(recovery_notes),
                "genuine_gaps": report.gaps,
                "recovery_notes": recovery_notes,
            },
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
