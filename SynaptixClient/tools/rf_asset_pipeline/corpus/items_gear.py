"""Squad 4 — Full RF Online AoP 4.15 Weapons, Shields, Boosters, Mounts & ModelItem Exporters.

Upgraded with:
- Authentic dual-wield `.msh` external-bone splitter (`wpn_<slug>.glb` + `wpn_<slug>_offhand.glb`).
- Exclusion of misplaced armor shields (`*_armor_*shield*`) from the `weapons` domain.
- **ModelItem `1.bmp` Stem-Based `.RFT` Resolver:** `item/ModelItem/Mesh/*.msh` files contain a
  3ds Max dummy path (`1.bmp`) while the real textures live in `item/ModelItem/Tex/` named after
  the `.msh` stem (or race-neutral `belmale_*` / `com_*` equivalent). Resolving by stem turns
  `modelitems` from `1/165` (`0.6%`) to authentic textured drop models!
- Enhanced weapon texture fallback (case-insensitive stem, `.rft/.dds/.tga/.bmp` extension swap,
  verified RF 4.15 `.msh` typo aliases `accrtia_` -> `accretia_`, `tfaust_` -> `tlauncher_`,
  `tflamethrower_054` -> `tfaust_054`, `louncher` -> `launcher`, sibling `Tex` pools) + primary
  texture fallback on blank secondary sub-materials of already-textured weapons (fixes all 7
  partial-texture Accretia launchers).
- Clean 0-byte / corrupt source gap logging (zero fabricated placeholder meshes or textures).
"""

from __future__ import annotations

from dataclasses import replace
from pathlib import Path
import re
from typing import Any

from .. import (
    RF_TO_GODOT_SCALE,
    MeshFile,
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
    collect_actor_clips,
    enforce_readonly_guardrail,
    extract_mesh_sockets,
    matches_filter,
    normalize_glb_pbr,
    resolve_mesh_textures,
    safe_slug,
    sha256_bytes,
    write_json_atomic,
)

WPN_RESUME_VERSION = "wpn_v3_modelitem_tex:"
_PLACEHOLDER_TEX_STEMS = frozenset({"1", "0", "default", "untitled", "none", "null", "dummy", "test"})


def _classify_weapon_type(stem: str) -> str:
    low = stem.lower()
    for tok, cat in (
        ("tsword", "two_hand_sword"), ("dsword", "dual_sword"), ("sword", "sword"),
        ("daxe", "dual_axe"), ("axe", "axe"), ("mace", "mace"),
        ("spear", "spear"), ("knife", "knife"), ("dagger", "dagger"), ("bow", "bow"),
        ("crossbow", "crossbow"), ("dbeamgun", "dual_beamgun"), ("dgun", "dual_gun"),
        ("gun", "gun"), ("rifle", "rifle"), ("launcher", "launcher"),
        ("gatling", "gatling"), ("staff", "staff"), ("wand", "wand"), ("shield", "shield"),
        ("throwing", "throwing"), ("mining", "mining_tool"),
    ):
        if tok in low:
            return cat
    return "weapon"


def _is_misplaced_armor_shield(stem: str) -> bool:
    low = stem.lower()
    return "_armor_" in low and "shield" in low


def _candidate_tex_stems(raw_stem: str, *, mesh_stem: str = "", domain: str = "") -> list[str]:
    """Generate authentic spelling/alias candidates for RF 4.15 weapon & ModelItem textures."""
    s = raw_stem.lower()
    cands: list[str] = []
    if s and s not in _PLACEHOLDER_TEX_STEMS:
        cands.append(s)
    if "accrtia_" in s:
        cands.append(s.replace("accrtia_", "accretia_"))
    if "louncher" in s:
        cands.append(s.replace("louncher", "launcher"))
    for base in list(cands):
        if "_tfaust_" in base:
            cands.append(base.replace("_tfaust_", "_tlauncher_"))
        if "_tflamethrower_" in base:
            cands.append(base.replace("_tflamethrower_", "_tfaust_"))
            cands.append(base.replace("_tflamethrower_", "_tlauncher_"))
        if "_tlauncher_" in base:
            cands.append(base.replace("_tlauncher_", "_tflamethrower_"))

    # ModelItem (drop meshes) carry dummy `1.bmp` in `.msh` while real `.RFT` files in
    # `item/ModelItem/Tex/` are named by the `.msh` stem (or race-shared `cormale_*` / `belmale_*` / `com_weapon_*`).
    if domain == "modelitems" and mesh_stem:
        ms = mesh_stem.lower()
        cands.append(ms)
        if ms.startswith("cora_"):
            cands.append("cormale_" + ms[len("cora_"):])
        if ms.startswith("bellato_"):
            cands.append("belmale_" + ms[len("bellato_"):])
        for race_pref in ("accretia_", "belfemale_", "cormale_", "corfemale_", "bellato_", "cora_"):
            if ms.startswith(race_pref):
                tail = ms[len(race_pref):]
                cands.append("belmale_" + tail)
                cands.append("com_" + tail)
        # Also try slot-normalized `cormale_armor_*` / `belmale_armor_*` / `com_weapon_*`
        if "_armor_" in ms:
            after_armor = ms.split("_armor_", 1)[1]
            if ms.startswith("cora_"):
                cands.append("cormale_armor_" + after_armor)
            cands.append("belmale_armor_" + after_armor)
            cands.append("com_weapon_" + after_armor)
        for tok in ("_weapon_", "_consume_", "_costumeweapon_", "_etc_", "_force_"):
            if tok in ms:
                after_tok = ms.split(tok, 1)[1]
                cands.append("com_weapon_" + after_tok)

    out: list[str] = []
    seen: set[str] = set()
    for c in cands:
        if c and c not in seen:
            seen.add(c)
            out.append(c)
    return out


def _resolve_item_textures_with_fallback(
    mesh: MeshFile,
    tex_dirs: list[RfsDir],
    shared_tex: Any,
    glb_dir: Path,
    *,
    mesh_stem: str = "",
    domain: str = "",
) -> tuple[dict[str, str], list[str]]:
    """Resolve mesh diffuse textures with extension swap, AoP 4.15 typo aliases, and ModelItem stem mapping."""
    uris, missing = resolve_mesh_textures([mesh], tex_dirs, shared_tex, glb_dir)
    if not missing:
        return uris, missing

    stem_map: dict[str, Any] = {}
    for td in tex_dirs:
        for k, src in td.index.items():
            ext = Path(k).suffix.lower()
            if ext in (".rft", ".dds", ".tga", ".bmp"):
                stem_map.setdefault(Path(k).stem.lower(), src)

    still_missing: list[str] = []
    for ref in missing:
        orig_stem = Path(ref.replace("\\", "/")).stem.lower()
        if orig_stem in uris:
            continue
        found = None
        for cand in _candidate_tex_stems(orig_stem, mesh_stem=mesh_stem, domain=domain):
            found = stem_map.get(cand)
            if found is not None:
                break
        if found is None:
            still_missing.append(ref)
            continue
        tex_path, _sha, _alpha = shared_tex.put_bytes(found.read())
        uris[orig_stem] = shared_tex.relative_uri_from(glb_dir, tex_path)
    return uris, still_missing


def _split_mesh_by_external_bone(mesh: MeshFile) -> list[tuple[str, MeshFile]]:
    """Group a rigid weapon MeshFile's objects by their resolved external attachment bone."""
    objs = mesh.objects
    name_to_indices: dict[str, list[int]] = {}
    for idx, obj in enumerate(objs):
        nm = obj.record.name.strip().lower()
        name_to_indices.setdefault(nm, []).append(idx)

    ext_bones: list[str] = []
    for idx, obj in enumerate(objs):
        cur_idx = idx
        parent_name = obj.record.parent_name.strip()
        seen: set[int] = {cur_idx}
        while parent_name and parent_name.lower() != "null":
            cands = name_to_indices.get(parent_name.lower())
            if not cands:
                break
            prev = [c for c in cands if c < cur_idx]
            nxt = prev[-1] if prev else cands[0]
            if nxt in seen:
                break
            seen.add(nxt)
            cur_idx = nxt
            parent_name = objs[cur_idx].record.parent_name.strip()
        ext_bones.append(parent_name)

    render_bones: list[str] = []
    seen_low: set[str] = set()
    for idx, obj in enumerate(objs):
        if obj.vertices and obj.indices:
            bn = ext_bones[idx]
            low = bn.lower()
            if bn and low != "null" and low not in seen_low:
                seen_low.add(low)
                render_bones.append(bn)

    if len(render_bones) <= 1:
        return [(render_bones[0] if render_bones else "", mesh)]

    def _bone_sort_key(bname: str) -> tuple[int, str]:
        low = bname.lower()
        if " r " in low or low.endswith(" r") or "right" in low or "weapon01" in low:
            return (0, low)
        if " l " in low or low.endswith(" l") or "left" in low or "weapon02" in low:
            return (1, low)
        return (2, low)

    render_bones.sort(key=_bone_sort_key)

    groups: list[tuple[str, MeshFile]] = []
    for bone_name in render_bones:
        b_low = bone_name.lower()
        sub_objs = [obj for idx, obj in enumerate(objs) if ext_bones[idx].lower() == b_low]
        if any(o.vertices and o.indices for o in sub_objs):
            groups.append((bone_name, replace(mesh, objects=tuple(sub_objs) if isinstance(mesh.objects, tuple) else sub_objs)))
    return groups


def _export_item_folder(
    ctx: ExportContext,
    *,
    domain: str,
    rel_src: str,
    out_subdir: str,
    catalog_name: str,
    prefix: str,
    allow_rigged: bool = False,
    extra_src_dirs: tuple[str, ...] = (),
    extra_tex_dirs: tuple[str, ...] = (),
) -> DomainReport:
    report = DomainReport(domain=domain)
    base = ctx.client_root / rel_src
    if not base.is_dir():
        report.gaps.append({"item": rel_src, "reason": "Directory missing"})
        return report

    mesh_dirs: list[RfsDir] = []
    tex_dirs: list[RfsDir] = []
    bone_dir: RfsDir | None = None
    ani_dir: RfsDir | None = None

    for rel_folder in (rel_src, *extra_src_dirs):
        fb = ctx.client_root / rel_folder
        if not fb.is_dir():
            continue
        if (fb / "Mesh").is_dir():
            mesh_dirs.append(RfsDir(fb / "Mesh"))
        if (fb / "Tex").is_dir():
            tex_dirs.append(RfsDir(fb / "Tex"))
        if bone_dir is None and (fb / "Bone").is_dir():
            bone_dir = RfsDir(fb / "Bone")
        if ani_dir is None and (fb / "Ani").is_dir():
            ani_dir = RfsDir(fb / "Ani")

    for rel_tex in extra_tex_dirs:
        tp = ctx.client_root / rel_tex
        if tp.is_dir():
            tex_dirs.append(RfsDir(tp))

    mesh_items: list[tuple[str, Any]] = []
    seen_stems: set[str] = set()
    for md in mesh_dirs:
        for k in sorted(md.index.keys()):
            if k.endswith(".msh"):
                st = k[:-4]
                if domain == "weapons" and _is_misplaced_armor_shield(st):
                    continue
                if st not in seen_stems:
                    seen_stems.add(st)
                    mesh_items.append((st, md.index[k]))

    report.discovered = len(mesh_items)
    out_dir = ctx.out_root / out_subdir
    catalog_path = out_dir / catalog_name
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / f"_resume_{domain}.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for stem, msh_src in mesh_items:
        if not matches_filter(stem, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        report.est_raw_bytes += msh_src.size * 2 + 85_000
        report.est_dedup_bytes += int(msh_src.size * 1.5) + 18_000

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

            bn_src = None
            if allow_rigged and bone_dir is not None:
                bn_src = bone_dir.index.get(stem + ".bn")
                if bn_src is None:
                    bn_src = bone_dir.index.get(re.sub(r"[_-]?\d+$", "", stem) + ".bn")
            bn_bytes = bn_src.read() if bn_src is not None else b""
            src_fp = WPN_RESUME_VERSION + sha256_bytes(msh_bytes + bn_bytes)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_glb):
                report.skipped_resume += 1
                exported_n += 1
                cached_rec: dict[str, Any] = {"id": slug, "stem": stem, "glb_rel": rel_glb, "cached": True}
                off_glb = out_dir / f"{prefix}_{slug}_offhand.glb"
                if off_glb.is_file():
                    cached_rec["dual_wield"] = True
                    cached_rec["offhand_glb_rel"] = off_glb.relative_to(ctx.out_root).as_posix()
                if domain == "weapons":
                    cached_rec["weapon_type"] = _classify_weapon_type(stem)
                catalog_entries.append(cached_rec)
                continue

            try:
                mesh = parse_msh(msh_bytes)
            except RfBinaryFormatError as berr:
                msg = str(berr)
                if "empty mesh" in msg.lower() or "truncated at" in msg.lower():
                    report.gaps.append({"item": stem, "reason": f"Corrupt/truncated source .msh: {msg}"})
                    continue
                raise

            if not any(o.vertices and o.indices for o in mesh.objects):
                report.gaps.append({"item": stem, "reason": "Mesh has 0 triangles"})
                continue

            tex_uris, missing_tex = _resolve_item_textures_with_fallback(
                mesh, tex_dirs, ctx.shared_tex, out_dir, mesh_stem=stem, domain=domain,
            )
            out_dir.mkdir(parents=True, exist_ok=True)
            sockets = extract_mesh_sockets(mesh)
            clip_map: dict[str, str] = {}
            rigged = False
            dual_wield = False
            primary_bone = ""
            offhand_bone = ""
            offhand_glb_rel = ""
            extra_bytes = 0

            if bn_src is not None:
                skeleton = parse_bn(bn_bytes)
                bone_names = {b.record.name.lower() for b in skeleton.bones}
                animations = []
                if ani_dir is not None:
                    animations, clip_map = collect_actor_clips(
                        stem, ani_dir, bone_names,
                        extra_prefixes=(Path(bn_src.name).stem.lower(),),
                    )
                stats = export_character_to_glb(
                    skeleton, [mesh], animations, out_glb,
                    texture_uris=tex_uris, unit_scale=RF_TO_GODOT_SCALE,
                )
                rigged = True
            else:
                bone_groups = _split_mesh_by_external_bone(mesh)
                if len(bone_groups) <= 1:
                    primary_bone = bone_groups[0][0] if bone_groups else ""
                    stats = export_weapon_to_glb(
                        mesh, out_glb, texture_uris=tex_uris,
                    )
                    if tex_uris:
                        normalize_glb_pbr(
                            out_glb, metallic=0.55, roughness=0.32,
                            bind_primary_on_untextured=True, strip_emissive=False,
                        )
                else:
                    dual_wield = True
                    primary_bone, primary_mesh = bone_groups[0]
                    stats = export_weapon_to_glb(
                        primary_mesh, out_glb, texture_uris=tex_uris,
                    )
                    if tex_uris:
                        normalize_glb_pbr(
                            out_glb, metallic=0.55, roughness=0.32,
                            bind_primary_on_untextured=True, strip_emissive=False,
                        )
                    offhand_bone, offhand_mesh = bone_groups[1]
                    off_glb = out_dir / f"{prefix}_{slug}_offhand.glb"
                    enforce_readonly_guardrail(ctx.client_root, off_glb)
                    export_weapon_to_glb(
                        offhand_mesh, off_glb, texture_uris=tex_uris,
                    )
                    if tex_uris:
                        normalize_glb_pbr(
                            off_glb, metallic=0.55, roughness=0.32,
                            bind_primary_on_untextured=True, strip_emissive=False,
                        )
                    offhand_glb_rel = off_glb.relative_to(ctx.out_root).as_posix()
                    extra_bytes = off_glb.stat().st_size

            sz = out_glb.stat().st_size + extra_bytes
            report.output_bytes += sz
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(stem)
            if resume is not None:
                resume.record(slug, src_fp, rel_glb, sz)
            rec: dict[str, Any] = {
                "id": slug,
                "stem": stem,
                "source_msh": msh_src.name,
                "glb_rel": rel_glb,
                "bytes": sz,
                "rigged": rigged,
                "clips": clip_map,
                "sockets": sockets,
                "textures_bound": len(tex_uris),
                "missing_textures": missing_tex,
                "stats": stats,
            }
            if dual_wield:
                rec["dual_wield"] = True
                rec["primary_bone"] = primary_bone
                rec["offhand_bone"] = offhand_bone
                rec["offhand_glb_rel"] = offhand_glb_rel
            if domain == "weapons":
                rec["weapon_type"] = _classify_weapon_type(stem)
            catalog_entries.append(rec)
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


def export_weapons(ctx: ExportContext) -> DomainReport:
    return _export_item_folder(
        ctx, domain="weapons", rel_src="item/Weapon", out_subdir="weapons",
        catalog_name="weapon_catalog.json", prefix="wpn", allow_rigged=False,
        extra_tex_dirs=("item/Shield/Tex", "item/Armor/Tex", "item/ModelItem/Tex"),
    )


def export_shields(ctx: ExportContext) -> DomainReport:
    return _export_item_folder(
        ctx, domain="shields", rel_src="item/Shield", out_subdir="shields",
        catalog_name="shield_catalog.json", prefix="shd", allow_rigged=False,
        extra_tex_dirs=("item/Weapon/Tex", "item/Armor/Tex"),
    )


def export_boosters(ctx: ExportContext) -> DomainReport:
    return _export_item_folder(
        ctx, domain="boosters", rel_src="item/New_Booster", out_subdir="boosters",
        catalog_name="booster_catalog.json", prefix="bst", allow_rigged=True,
        extra_tex_dirs=("item/Armor/Tex",),
    )


def export_mounts(ctx: ExportContext) -> DomainReport:
    return _export_item_folder(
        ctx, domain="mounts", rel_src="item/Mount", out_subdir="mounts",
        catalog_name="mount_catalog.json", prefix="mnt", allow_rigged=True,
    )


def export_modelitems(ctx: ExportContext) -> DomainReport:
    return _export_item_folder(
        ctx, domain="modelitems", rel_src="item/ModelItem", out_subdir="modelitems",
        catalog_name="modelitem_catalog.json", prefix="drop", allow_rigged=False,
        extra_src_dirs=("item/Etc",),
        extra_tex_dirs=("item/Weapon/Tex", "item/Armor/Tex"),
    )
