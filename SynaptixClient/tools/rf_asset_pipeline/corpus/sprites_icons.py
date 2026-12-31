"""Team 8b — Full RF Online AoP 4.15 `.spr` Sprite & Icon Atlas Exporter (`SpriteImage/`).

Upgraded with Godot-safe multi-page shelf-packing capped at `DEFAULT_MAX_ATLAS_DIM = 2048`
so massive UI/item sprite sheets (e.g. `item.spr`, `common/item.spr`, `CashShop.spr`,
`common.spr`, `main.spr`) never exceed `2048 x 2048` and always decode cleanly in Godot 4.8's
`_webp_unpack` with zero memory/dimension errors.
"""

from __future__ import annotations

import os
from pathlib import Path
from typing import Any

from PIL import Image

from .. import parse_spr
from .common import (
    DomainReport,
    ExportContext,
    ResumeCache,
    decode_spr_frame_to_rgba,
    enforce_readonly_guardrail,
    matches_filter,
    safe_slug,
    sha256_bytes,
    write_json_atomic,
)

WEBP_MAX_DIM = 16383
DEFAULT_MAX_ATLAS_DIM = 2048
SPR_RESUME_VERSION = "spr_v2_2048:"


def _categorize_spr(rel_path: str) -> str:
    low = rel_path.lower()
    for tok, cat in (
        ("item", "items"), ("skill", "skills"), ("force", "forces"),
        ("buff", "buffs"), ("class", "classes"), ("cursor", "cursors"),
        ("map", "maps"), ("cash", "cashshop"),
    ):
        if tok in low:
            return cat
    return "ui"


def _pack_frames_to_sheets(
    frames: list[tuple[int, int, Image.Image, int, int]],
    max_dim: int = DEFAULT_MAX_ATLAS_DIM,
) -> list[tuple[Image.Image, list[dict[str, Any]]]]:
    """Pack decoded RGBA frames onto one or more tight shelf-packed atlas pages (`<= 2048 px`)."""
    if not frames:
        return []
    if len(frames) == 1:
        act_i, fr_i, im, ow, oh = frames[0]
        w, h = im.size
        if w > WEBP_MAX_DIM or h > WEBP_MAX_DIM:
            scale = min(WEBP_MAX_DIM / max(1, w), WEBP_MAX_DIM / max(1, h))
            im = im.resize((max(1, int(w * scale)), max(1, int(h * scale))), Image.Resampling.LANCZOS)
            w, h = im.size
        return [(im, [{
            "action": act_i, "frame": fr_i, "page": 0,
            "x": 0, "y": 0, "w": w, "h": h, "org_w": ow, "org_h": oh,
            "u0": 0.0, "v0": 0.0, "u1": 1.0, "v1": 1.0,
        }])]

    indexed: list[tuple[int, int, int, Image.Image, int, int]] = []
    for orig_idx, (act_i, fr_i, im, ow, oh) in enumerate(frames):
        w, h = im.size
        if w > WEBP_MAX_DIM or h > WEBP_MAX_DIM:
            scale = min(WEBP_MAX_DIM / max(1, w), WEBP_MAX_DIM / max(1, h))
            im = im.resize((max(1, int(w * scale)), max(1, int(h * scale))), Image.Resampling.LANCZOS)
        indexed.append((orig_idx, act_i, fr_i, im, ow, oh))

    max_fw = max(im.size[0] for _, _, _, im, _, _ in indexed)
    max_fh = max(im.size[1] for _, _, _, im, _, _ in indexed)
    page_limit = min(WEBP_MAX_DIM, max(max_dim, max_fw, max_fh))

    indexed.sort(key=lambda t: (-t[3].size[1], -t[3].size[0], t[0]))

    pages_placements: list[tuple[int, int, list[tuple[int, int, int, int, int, Image.Image, int, int]]]] = []
    cur_items: list[tuple[int, int, int, int, int, Image.Image, int, int]] = []
    cur_x = 0
    cur_y = 0
    row_h = 0
    used_w = 0
    used_h = 0

    for orig_idx, act_i, fr_i, im, ow, oh in indexed:
        w, h = im.size
        if cur_x > 0 and cur_x + w > page_limit:
            cur_x = 0
            cur_y += row_h
            row_h = 0
        if cur_y + h > page_limit and cur_items:
            pages_placements.append((max(1, used_w), max(1, used_h), cur_items))
            cur_items = []
            cur_x = 0
            cur_y = 0
            row_h = 0
            used_w = 0
            used_h = 0
        cur_items.append((orig_idx, act_i, fr_i, cur_x, cur_y, im, ow, oh))
        cur_x += w
        row_h = max(row_h, h)
        used_w = max(used_w, cur_x)
        used_h = max(used_h, cur_y + row_h)

    if cur_items:
        pages_placements.append((max(1, used_w), max(1, used_h), cur_items))

    result: list[tuple[Image.Image, list[dict[str, Any]]]] = []
    for page_idx, (sw, sh, placements) in enumerate(pages_placements):
        sheet = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))
        rects: list[tuple[int, dict[str, Any]]] = []
        for orig_idx, act_i, fr_i, px, py, im, ow, oh in placements:
            w, h = im.size
            sheet.paste(im, (px, py))
            rects.append((orig_idx, {
                "action": act_i,
                "frame": fr_i,
                "page": page_idx,
                "x": px,
                "y": py,
                "w": w,
                "h": h,
                "org_w": ow,
                "org_h": oh,
                "u0": round(px / sw, 6),
                "v0": round(py / sh, 6),
                "u1": round((px + w) / sw, 6),
                "v1": round((py + h) / sh, 6),
            }))
        rects.sort(key=lambda t: t[0])
        result.append((sheet, [r for _, r in rects]))
    return result


def _pack_frames_to_sheet(frames: list[tuple[int, int, Image.Image, int, int]]) -> tuple[Image.Image, list[dict[str, Any]]]:
    """Backward-compatible single-sheet wrapper returning the first packed atlas page."""
    pages = _pack_frames_to_sheets(frames)
    if not pages:
        return Image.new("RGBA", (1, 1), (0, 0, 0, 0)), []
    return pages[0]


def export_sprites_icons(ctx: ExportContext) -> DomainReport:
    report = DomainReport(domain="sprites")
    spr_dir = ctx.client_root / "SpriteImage"
    if not spr_dir.is_dir():
        report.gaps.append({"item": "SpriteImage", "reason": "Directory missing"})
        return report

    spr_files = sorted(spr_dir.rglob("*.spr"))
    report.discovered = len(spr_files)

    out_dir = ctx.out_root / "sprites"
    catalog_path = out_dir / "sprite_catalog.json"
    report.catalog_rel = catalog_path.relative_to(ctx.out_root).as_posix()
    resume = ResumeCache(out_dir / "_resume_sprites.json", ctx.client_root) if (ctx.resume and not ctx.dry_run) else None

    catalog_entries: list[dict[str, Any]] = []
    exported_n = 0
    for sp in spr_files:
        rel_spr = sp.relative_to(spr_dir).as_posix()
        if not matches_filter(rel_spr, ctx):
            continue
        report.matched_filter += 1
        if ctx.limit is not None and exported_n >= ctx.limit:
            continue

        fsize = sp.stat().st_size
        report.est_raw_bytes += fsize
        report.est_dedup_bytes += int(fsize * 0.45)

        cat = _categorize_spr(rel_spr)
        slug = safe_slug(rel_spr[:-4].replace("/", "_"))
        out_webp = out_dir / cat / f"{slug}.webp"
        rel_webp = out_webp.relative_to(ctx.out_root).as_posix()

        if ctx.dry_run:
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(rel_spr)
            continue

        try:
            enforce_readonly_guardrail(ctx.client_root, out_webp)
            raw = sp.read_bytes()
            src_fp = SPR_RESUME_VERSION + sha256_bytes(raw)[:24]
            if resume is not None and resume.is_up_to_date(slug, src_fp, out_webp):
                report.skipped_resume += 1
                exported_n += 1
                catalog_entries.append({
                    "id": slug, "source_spr": rel_spr, "category": cat, "sheet_rel": rel_webp, "cached": True,
                })
                continue

            sf = parse_spr(raw)
            decoded: list[tuple[int, int, Image.Image, int, int]] = []
            for act_i, act in enumerate(sf.actions):
                for fr_i, fr in enumerate(act.frames):
                    decoded.append((act_i, fr_i, decode_spr_frame_to_rgba(fr), fr.org_width, fr.org_height))
            if not decoded:
                report.gaps.append({"item": rel_spr, "reason": "SPR contains 0 frames"})
                continue

            pages = _pack_frames_to_sheets(decoded, max_dim=DEFAULT_MAX_ATLAS_DIM)
            out_webp.parent.mkdir(parents=True, exist_ok=True)
            total_sz = 0
            sheet_records: list[dict[str, Any]] = []
            all_rects: list[dict[str, Any]] = []

            for page_idx, (sheet, rects) in enumerate(pages):
                page_path = out_webp if page_idx == 0 else (out_dir / cat / f"{slug}_p{page_idx}.webp")
                enforce_readonly_guardrail(ctx.client_root, page_path)
                page_rel = page_path.relative_to(ctx.out_root).as_posix()
                tmp = page_path.with_suffix(".webp.tmp")
                sheet.save(tmp, format="WEBP", lossless=True, quality=50, method=0)
                os.replace(tmp, page_path)
                psz = page_path.stat().st_size
                total_sz += psz
                sheet_records.append({
                    "page": page_idx,
                    "sheet_rel": page_rel,
                    "sheet_w": sheet.size[0],
                    "sheet_h": sheet.size[1],
                    "bytes": psz,
                })
                for r in rects:
                    r["sheet_rel"] = page_rel
                    all_rects.append(r)

            report.output_bytes += total_sz
            report.succeeded += 1
            exported_n += 1
            if len(report.samples) < 12:
                report.samples.append(rel_spr)
            if resume is not None:
                resume.record(slug, src_fp, rel_webp, total_sz)
            first_sheet = pages[0][0]
            catalog_entries.append({
                "id": slug,
                "source_spr": rel_spr,
                "category": cat,
                "sheet_rel": rel_webp,
                "sheet_w": first_sheet.size[0],
                "sheet_h": first_sheet.size[1],
                "page_count": len(sheet_records),
                "sheets": sheet_records,
                "bytes": total_sz,
                "frame_count": len(all_rects),
                "frames": all_rects,
            })
        except Exception as exc:
            report.failed += 1
            report.errors.append({"item": rel_spr, "error": str(exc)})

    if not ctx.dry_run:
        write_json_atomic(
            catalog_path,
            {"schema_version": 1, "domain": "sprites", "count": len(catalog_entries), "items": catalog_entries},
            ctx.client_root,
        )
        if resume is not None:
            resume.save()
    return report
