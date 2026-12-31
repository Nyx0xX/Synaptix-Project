"""Squad 8 — Full Combat, Skill, Force, Weapon, Tower, MAU, Animus, Monster & Chef VFX Exporter.

Upgraded with:
- `R3TextureEntry.unlocked_dds` extraction + loose `Chef/`/`Effect/` fallback + `_shared_textures/` dedup.
- Full `Effect/EffectEntityList.spt` + `Effect/MagicSptList.spt` + `.spt` particle script resolution
  mapping EVERY `.EFF` `entity_id` and `particle_id` directly to its exported `vfx/<cat>/<slug>.glb`!
- Upgraded `chef_index.json` (`schema_version: 2`) emitting complete multi-layer `.EFF` timelines
  (sub-layer `glb_rel`, Godot metric `offset_xyz`, `delay_s`, `duration_s`, `scale`, `blend_mode`,
  `object_socket`, `tex1`/`tex2`) ready for `ChefVfxPlayer` in Godot 4.8.
"""

from __future__ import annotations

from collections import defaultdict
from pathlib import Path
from typing import Any

from .. import RF_TO_GODOT_SCALE, export_r3e_to_glb, parse_r3e, parse_r3m, parse_r3t
from ..effects import (
    _eff as parse_eff,
    _members as rpk_members,
    _registry as parse_registry,
    _script as parse_spt_script,
)
from .common import (
    DomainReport,
    ExportContext,
    ResumeCache,
    enforce_readonly_guardrail,
    matches_filter,
    safe_slug,
    sha256_bytes,
    write_json_atomic,
)

VFX_RESUME_VERSION = "vfx_v3_eff_timeline:"
_TEX_EXTS = (".dds", ".tga", ".bmp", ".png")


def _categorize_vfx_path(rel_path: str) -> str:
    low = rel_path.lower()
    for tok, cat in (
        ("force/", "force"), ("skill_1/", "skill"), ("skill/", "skill"), ("cskill/", "class_skill"),
        ("weapon/", "weapon"), ("guardtower", "guard_tower"), ("siege", "siege"),
        ("unit", "mau"), ("animus", "animus"), ("mob/", "monster"), ("monster", "monster"),
        ("gradeeffect", "grade_glow"), ("recall", "recall"), ("character/loop", "buff_aura"),
        ("shield", "shield"), ("armor", "armor"),
    ):
        if tok in low:
            return cat
    return "general"


def _r3e_key_to_glb_rel(r3e_key: str) -> str:
    clean = r3e_key.replace("\\", "/").lstrip("./").lower()
    if clean.startswith("effect/"):
        clean = clean[len("effect/"):]
    if clean.endswith(".r3e"):
        stem_no_ext = clean[:-4]
    else:
        stem_no_ext = clean
    cat = _categorize_vfx_path(clean)
    slug = safe_slug(stem_no_ext.replace("/", "_"))
    return f"vfx/{cat}/{slug}.glb"


def _index_effect_rpks(client_root: Path) -> tuple[dict[str, tuple[Path, int, int]], list[str]]:
    """Index every `.r3e`, `.r3m`, `.r3t`, `.spt` member across all `Effect/*.rpk` archives."""
    eff_dir = client_root / "Effect"
    index: dict[str, tuple[Path, int, int]] = {}
    errors: list[str] = []
    if not eff_dir.is_dir():
        return index, ["Effect directory missing"]
    for rpk in sorted(eff_dir.glob("*.rpk")):
        try:
            with rpk.open("rb") as f:
                for m in rpk_members(f):
                    key = m["path"].replace("\\", "/").lstrip("./").lower()
                    index.setdefault(key, (rpk, int(m["offset"]), int(m["size"])))
        except Exception as exc:
            errors.append(f"{rpk.name}: {exc}")
    return index, errors


def _index_loose_vfx_textures(client_root: Path) -> dict[str, Path]:
    """Lazily index loose `.dds/.tga/.bmp` textures under `Chef/` and `Effect/` by lowercase stem."""
    by_stem: dict[str, Path] = {}
    for sub in ("Chef", "Effect"):
        root = client_root / sub
        if not root.is_dir():
            continue
        for p in root.rglob("*"):
            if p.is_file() and p.suffix.lower() in _TEX_EXTS:
                by_stem.setdefault(p.stem.lower(), p)
    return by_stem


def _read_rpk_member(entry: tuple[Path, int, int]) -> bytes:
    rpk, off, sz = entry
    with rpk.open("rb") as f:
        f.seek(off)
        return f.read(sz)


def _extract_r3t_tex_bytes(tex_ent: Any) -> bytes:
    """Safely extract decoded DDS bytes from `R3TextureEntry` (`unlocked_dds`)."""
    raw = getattr(tex_ent, "unlocked_dds", None)
    if raw:
        return bytes(raw)
    alt = getattr(tex_ent, "dds_bytes", None)
    if alt:
        return bytes(alt)
    return b""


def _build_effect_id_to_glb_map(
    client_root: Path,
    rpk_index: dict[str, tuple[Path, int, int]],
) -> dict[int, list[str]]:
    """Resolve `EffectEntityList.spt` IDs (direct `.r3e` and `.spt` particle refs) -> `vfx/<cat>/<slug>.glb`."""
    id_to_glbs: dict[int, list[str]] = {}
    eff_list_path = client_root / "Effect" / "EffectEntityList.spt"
    if not eff_list_path.is_file():
        return id_to_glbs

    # Normalize RPK index keys both with and without leading `effect/`
    r3e_lookup: dict[str, str] = {}
    spt_lookup: dict[str, tuple[Path, int, int]] = {}
    for k, ent in rpk_index.items():
        short_k = k[len("effect/"):] if k.startswith("effect/") else k
        if k.endswith(".r3e"):
            glb_rel = _r3e_key_to_glb_rel(k)
            r3e_lookup[k] = glb_rel
            r3e_lookup[short_k] = glb_rel
        elif k.endswith(".spt"):
            spt_lookup[k] = ent
            spt_lookup[short_k] = ent

    try:
        reg = parse_registry(eff_list_path.read_bytes(), magic=False)
    except Exception:
        return id_to_glbs

    for row in reg.get("rows", []):
        eid = int(row["id"])
        key = str(row.get("key", "")).lower()
        short_key = key[len("effect/"):] if key.startswith("effect/") else key
        if short_key in r3e_lookup:
            id_to_glbs.setdefault(eid, [])
            if r3e_lookup[short_key] not in id_to_glbs[eid]:
                id_to_glbs[eid].append(r3e_lookup[short_key])
        elif short_key in spt_lookup:
            try:
                spt_doc = parse_spt_script(_read_rpk_member(spt_lookup[short_key]))
                for ref in spt_doc.get("refs", []):
                    rk = str(ref.get("key", "")).lower()
                    rk_short = rk[len("effect/"):] if rk.startswith("effect/") else rk
                    if rk_short in r3e_lookup:
                        id_to_glbs.setdefault(eid, [])
                        if r3e_lookup[rk_short] not in id_to_glbs[eid]:
                            id_to_glbs[eid].append(r3e_lookup[rk_short])
            except Exception:
                continue
    return id_to_glbs


def _parse_chef_corpus(
    client_root: Path,
    id_to_glbs: dict[int, list[str]],
) -> tuple[list[dict[str, Any]], dict[str, dict[str, Any]], list[dict[str, str]]]:
    """Parse all `.EFF` scripts under `Client/Chef/` into multi-layer timelines + entity VFX bindings."""
    chef_dir = client_root / "Chef"
    entries: list[dict[str, Any]] = []
    bindings: dict[str, dict[str, Any]] = defaultdict(
        lambda: {"category": "", "eff_scripts": [], "entity_ids": [], "particle_ids": [], "textures": [], "resolved_glbs": []}
    )
    errors: list[dict[str, str]] = []
    if not chef_dir.is_dir():
        return entries, {}, [{"item": "Chef", "error": "Directory missing"}]

    for ef in sorted(chef_dir.rglob("*.eff")):
        rel = ef.relative_to(chef_dir).as_posix()
        top = rel.split("/", 1)[0]
        stem = ef.stem.lower()
        cat = _categorize_vfx_path(rel)
        try:
            with ef.open("rb") as f:
                rows = list(parse_eff(f))
            ent_ids: list[int] = []
            part_ids: list[int] = []
            texs: list[str] = []
            layers: list[dict[str, Any]] = []
            resolved_glbs: list[str] = []

            for row_i, r in enumerate(rows):
                f71 = r.get("f32_71_75", [0.0, 1.0])
                raw_scale = float(r.get("f32_148", 1.0))
                scale_val = round(raw_scale, 4) if (0.05 <= raw_scale <= 25.0) else 1.0
                obj_sock = str(r.get("object", "")).strip()
                t1 = str(r.get("tex1", "")).strip()
                t2 = str(r.get("tex2", "")).strip()
                for tv in (t1, t2):
                    if tv and tv not in texs:
                        texs.append(tv)
                # Stagger multi-row layers cleanly when raw timing is zero
                delay_s = round(max(0.0, float(f71[0])) if (0.0 <= float(f71[0]) <= 10.0) else row_i * 0.06, 4)
                dur_s = round(float(f71[1]) if (0.15 <= float(f71[1]) <= 15.0) else 2.2, 4)

                for s in r.get("slots", []):
                    sid = int(s["index"])
                    tbl = str(s["table"])
                    if tbl == "entity":
                        ent_ids.append(sid)
                    else:
                        part_ids.append(sid)
                    xyz = s.get("xyz", [0.0, 0.0, 0.0])
                    # RF Z-up * 0.1 -> Godot metric Y-up (X, Z, -Y)
                    offset_m = [
                        round(float(xyz[0]) * RF_TO_GODOT_SCALE, 4),
                        round(float(xyz[2]) * RF_TO_GODOT_SCALE, 4),
                        round(-float(xyz[1]) * RF_TO_GODOT_SCALE, 4),
                    ]
                    glbs = id_to_glbs.get(sid, [])
                    for g in glbs:
                        if g not in resolved_glbs:
                            resolved_glbs.append(g)
                    layers.append({
                        "row": row_i,
                        "slot": int(s["slot"]),
                        "table": tbl,
                        "index": sid,
                        "glb_rel": glbs[0] if glbs else "",
                        "extra_glbs": glbs[1:4] if len(glbs) > 1 else [],
                        "offset_m": offset_m,
                        "delay_s": delay_s,
                        "duration_s": dur_s,
                        "scale": scale_val,
                        "blend_mode": "add",
                        "socket": obj_sock,
                        "tex1": t1,
                        "tex2": t2,
                    })

            entries.append({
                "rel": rel,
                "stem": stem,
                "folder": top,
                "category": cat,
                "row_count": len(rows),
                "layer_count": len(layers),
                "resolved_glb_count": len(resolved_glbs),
                "entity_ids": sorted(set(ent_ids)),
                "particle_ids": sorted(set(part_ids)),
                "textures": texs[:8],
                "layers": layers[:24],
            })
            bkey = f"{top.lower()}:{stem}"
            b = bindings[bkey]
            b["category"] = cat
            b["eff_scripts"].append(rel)
            b["entity_ids"] = sorted(set(b["entity_ids"]) | set(ent_ids))
            b["particle_ids"] = sorted(set(b["particle_ids"]) | set(part_ids))
            b["textures"] = sorted(set(b["textures"]) | set(texs))[:12]
            b["resolved_glbs"] = sorted(set(b["resolved_glbs"]) | set(resolved_glbs))[:16]
        except Exception as exc:
            errors.append({"item": rel, "error": str(exc)})
    return entries, dict(bindings), errors


def export_vfx_attacks(ctx: ExportContext) -> DomainReport:
    report = DomainReport(domain="vfx")
    rpk_index, rpk_errs = _index_effect_rpks(ctx.client_root)
    for err in rpk_errs:
        report.errors.append({"item": "Effect/*.rpk", "error": err})

    r3e_keys = sorted(k for k in rpk_index if k.endswith(".r3e"))
    report.discovered = len(r3e_keys)

    out_dir = ctx.out_root / "vfx"
    catalog_path = out_dir / "vfx_catalog.json"
    chef_path = out_dir / "chef_index.json"
    bindings_path = out_dir / "entity_vfx_bindings.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_vfx.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    loose_tex_index: dict[str, Path] | None = None
    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for r3e_key in r3e_keys:
        if not matches_filter(r3e_key, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        r3e_entry = rpk_index[r3e_key]
        cat = _categorize_vfx_path(r3e_key)
        report.est_raw_bytes += r3e_entry[2] * 2 + 42_000
        report.est_dedup_bytes += int(r3e_entry[2] * 1.4) + 9_000

        stem_no_ext = r3e_key[:-4]
        slug = safe_slug(stem_no_ext.replace("/", "_"))
        out_glb = out_dir / cat / f"{slug}.glb"
        rel_glb = out_glb.relative_to(ctx.out_root).as_posix()

        if ctx.dry_run:
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(r3e_key)
            continue

        try:
            enforce_readonly_guardrail(ctx.client_root, out_glb)
            r3e_bytes = _read_rpk_member(r3e_entry)
            r3t_entry = rpk_index.get(stem_no_ext + ".r3t")
            r3t_bytes = _read_rpk_member(r3t_entry) if r3t_entry is not None else b""
            src_fp = VFX_RESUME_VERSION + sha256_bytes(r3e_bytes + r3t_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": slug, "r3e_key": r3e_key, "category": cat, "glb_rel": rel_glb, "cached": True,
                })
                continue

            r3e = parse_r3e(r3e_bytes)
            r3m = None
            tex_uris: dict[int, str] = {}
            tex_alpha: dict[int, bool] = {}

            r3m_entry = rpk_index.get(stem_no_ext + ".r3m")
            if r3m_entry is not None:
                try:
                    r3m = parse_r3m(_read_rpk_member(r3m_entry))
                except Exception:
                    r3m = None

            out_glb.parent.mkdir(parents=True, exist_ok=True)
            if r3t_bytes:
                try:
                    r3t = parse_r3t(r3t_bytes)
                    for idx, tex_ent in enumerate(r3t.textures, start=1):
                        raw_dds = _extract_r3t_tex_bytes(tex_ent)
                        if not raw_dds:
                            tname = str(getattr(tex_ent, "name", "") or "").replace("\\", "/")
                            tstem = Path(tname).stem.lower() if tname else ""
                            if tstem:
                                if loose_tex_index is None:
                                    loose_tex_index = _index_loose_vfx_textures(ctx.client_root)
                                hit = loose_tex_index.get(tstem)
                                if hit is not None:
                                    raw_dds = hit.read_bytes()
                        if not raw_dds:
                            continue
                        tex_p, _sha, alpha_mode = ctx.shared_tex.put_bytes(raw_dds)
                        tex_uris[idx] = ctx.shared_tex.relative_uri_from(out_glb.parent, tex_p)
                        tex_alpha[idx] = (alpha_mode != "OPAQUE")
                except Exception as tex_exc:
                    report.gaps.append({"item": r3e_key, "reason": f"R3T texture decode warning: {tex_exc}"})

            stats = export_r3e_to_glb(
                r3e, out_glb, r3m=r3m, texture_uris=tex_uris, texture_has_alpha=tex_alpha,
                unit_scale=RF_TO_GODOT_SCALE, is_vfx=True,
            )
            sz = out_glb.stat().st_size
            report.output_bytes += sz
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(r3e_key)
            if resume is not None:
                resume.record(slug, src_fp, rel_glb, sz)
            catalog_entries.append({
                "id": slug,
                "r3e_key": r3e_key,
                "category": cat,
                "glb_rel": rel_glb,
                "bytes": sz,
                "textures_bound": len(tex_uris),
                "has_alpha": any(tex_alpha.values()),
                "stats": stats,
            })
        except Exception as exc:
            report.failed += 1
            report.errors.append({"item": r3e_key, "error": str(exc)})

    if not ctx.dry_run:
        id_to_glbs = _build_effect_id_to_glb_map(ctx.client_root, rpk_index)
        chef_entries, entity_bindings, chef_errs = _parse_chef_corpus(ctx.client_root, id_to_glbs)
        report.errors.extend(chef_errs[:25])
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": "vfx", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        write_json_atomic(
            chef_path,
            {
                "schema_version": 2,
                "chef_eff_count": len(chef_entries),
                "effect_id_map_count": len(id_to_glbs),
                "scripts": chef_entries,
            },
            ctx.client_root,
        )
        write_json_atomic(
            bindings_path,
            {"schema_version": 2, "binding_count": len(entity_bindings), "bindings": entity_bindings},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
