"""Squad 2 — Full RF Online AoP 4.15 Bellato MAU (`Character/Unit`) Corpus Exporter.

Upgraded with heavy brushed-metal PBR tuning (`metallicFactor = 0.52`, `roughnessFactor = 0.42`)
while preserving translucent `BLEND` beam/energy materials (`goliath_beam`, etc.).
"""

from __future__ import annotations

from collections import defaultdict
from pathlib import Path
import re
from typing import Any

from .. import RF_TO_GODOT_SCALE, export_character_to_glb, parse_bn, parse_msh
from ..actors import Directory as RfsDir, Source as RfsSource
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

MAU_RESUME_VERSION = "mau_v2_pbr:"
MAU_METALLIC = 0.52
MAU_ROUGHNESS = 0.42

PART_RE = re.compile(
    r"^(?P<chassis>[a-z0-9]+)_(?P<part>helmet|upper|lower|arms|arm|shoulder|back|weapon|body|head|leg|foot|hand)_(?P<tier>[a-z0-9]+)$"
)


def _group_unit_meshes(mesh_dir: RfsDir) -> list[dict[str, Any]]:
    """Group modular MAU parts by `(chassis, tier)` into full assemblable mech bundles."""
    grouped: dict[tuple[str, str], list[RfsSource]] = defaultdict(list)
    singles: list[tuple[str, RfsSource]] = []
    for key in sorted(mesh_dir.index.keys()):
        if not key.endswith(".msh"):
            continue
        stem = key[:-4]
        m = PART_RE.match(stem)
        if m:
            grouped[(m.group("chassis"), m.group("tier"))].append(mesh_dir.index[key])
        else:
            singles.append((stem, mesh_dir.index[key]))

    bundles: list[dict[str, Any]] = []
    for (chassis, tier), srcs in sorted(grouped.items()):
        bundles.append({
            "id": safe_slug(f"{chassis}_{tier}"),
            "chassis": chassis,
            "tier": tier,
            "parts": srcs,
        })
    for stem, src in singles:
        chassis = stem.split("_", 1)[0]
        bundles.append({
            "id": safe_slug(stem),
            "chassis": chassis,
            "tier": "standalone",
            "parts": [src],
        })
    return bundles


def export_units_mau(ctx: ExportContext) -> DomainReport:
    report = DomainReport(domain="mau")
    base = ctx.client_root / "Character" / "Unit"
    if not base.is_dir():
        report.gaps.append({"item": "Character/Unit", "reason": "Directory missing"})
        return report

    dirs = {s: RfsDir(base / s) for s in ("Bone", "Mesh", "Ani", "Tex")}
    chef_idx = scan_chef_folder_index(ctx.client_root)
    unit_chef: list[str] = []
    for k in ("unit", "70lv_unit", "75lv_unit", "fight_units"):
        unit_chef.extend(chef_idx.get(k, []))

    bundles = _group_unit_meshes(dirs["Mesh"])
    report.discovered = len(bundles)

    out_dir = ctx.out_root / "mau"
    catalog_path = out_dir / "mau_catalog.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_mau.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for bundle in bundles:
        bid = bundle["id"]
        chassis = bundle["chassis"]
        tier = bundle["tier"]
        parts: list[RfsSource] = bundle["parts"]
        if not matches_filter(bid, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        bn_src = dirs["Bone"].index.get(chassis + ".bn")
        if bn_src is None:
            for bk, bsrc in sorted(dirs["Bone"].index.items()):
                if bk.endswith(".bn") and chassis in bk:
                    bn_src = bsrc
                    break
        if bn_src is None:
            report.gaps.append({"item": bid, "reason": f"No matching .bn for chassis '{chassis}'"})
            continue

        total_part_sz = sum(p.size for p in parts)
        report.est_raw_bytes += total_part_sz * 3 + 250_000
        report.est_dedup_bytes += int(total_part_sz * 1.9) + 50_000

        out_glb = out_dir / f"mau_{bid}.glb"
        rel_glb = out_glb.relative_to(ctx.out_root).as_posix()
        vfx_hits = [r for r in unit_chef if chassis in r.lower() or tier.lower() in r.lower()][:10]

        if ctx.dry_run:
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(bid)
            continue

        try:
            enforce_readonly_guardrail(ctx.client_root, out_glb)
            bn_bytes = bn_src.read()
            part_bytes = [p.read() for p in parts]
            src_fp = MAU_RESUME_VERSION + sha256_bytes(bn_bytes + b"".join(part_bytes))[:24]
            if resume is not None and resume.is_up_to_date(bid, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": bid, "chassis": chassis, "tier": tier, "glb_rel": rel_glb,
                    "parts": [p.name for p in parts], "chef_vfx": vfx_hits, "cached": True,
                })
                continue

            skeleton = parse_bn(bn_bytes)
            meshes = [parse_msh(pb) for pb in part_bytes]
            meshes = [m for m in meshes if any(o.vertices and o.indices for o in m.objects)]
            if not meshes:
                report.gaps.append({"item": bid, "reason": "Bundle has 0 triangles"})
                continue
            bone_names = {b.record.name.lower() for b in skeleton.bones}
            animations, clip_map = collect_actor_clips(
                chassis, dirs["Ani"], bone_names,
                extra_prefixes=(Path(bn_src.name).stem.lower(), bid),
            )
            tex_uris, missing_tex = resolve_mesh_textures(meshes, [dirs["Tex"]], ctx.shared_tex, out_dir)
            out_dir.mkdir(parents=True, exist_ok=True)
            stats = export_character_to_glb(
                skeleton, meshes, animations, out_glb,
                texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
            )
            normalize_glb_pbr(
                out_glb,
                metallic=MAU_METALLIC,
                roughness=MAU_ROUGHNESS,
                bind_primary_on_untextured=True,
                preserve_blend_materials=True,
            )
            bbx_rec = write_bbx_json(dirs["Bone"].index.get(chassis + ".bbx"), out_glb, ctx.client_root)
            sockets: dict[str, list[float]] = {}
            for m in meshes:
                sockets.update(extract_mesh_sockets(m))
            sz = out_glb.stat().st_size
            report.output_bytes += sz
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(bid)
            if resume is not None:
                resume.record(bid, src_fp, rel_glb, sz)
            catalog_entries.append({
                "id": bid,
                "chassis": chassis,
                "tier": tier,
                "source_bn": bn_src.name,
                "parts": [p.name for p in parts],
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
            report.errors.append({"item": bid, "error": str(exc)})

    if not ctx.dry_run:
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": "mau", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
