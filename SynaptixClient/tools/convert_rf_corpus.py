#!/usr/bin/env python3
"""Unified Master CLI for the RF Online AoP 4.15 Full-Corpus Asset Converter Suite.

Strictly read-only on `RFO_AoP_415/Client/`. Writes converted GLBs, deduplicated
`_shared_textures/*.webp`, and domain `*_catalog.json` manifests under `--out-root`.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
from pathlib import Path
import re
import shutil
import sys
import time
from typing import Any, Callable

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
if REPO_ROOT.name.startswith("_gemini_"):
    LIVE_TOOLS = REPO_ROOT.parent / "tools"
    WORKSPACE_ROOT = REPO_ROOT.parent.parent
else:
    LIVE_TOOLS = SCRIPT_DIR
    WORKSPACE_ROOT = REPO_ROOT.parent

# Allow running directly from `_gemini_full_corpus_drop/tools/` while importing base `rf_asset_pipeline`
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))
if LIVE_TOOLS.is_dir() and str(LIVE_TOOLS) not in sys.path:
    sys.path.append(str(LIVE_TOOLS))

# When staged inside `_gemini_full_corpus_drop/tools/`, extend `rf_asset_pipeline.__path__`
# so `rf_asset_pipeline.corpus` resolves from the drop while base modules resolve from live `tools/`.
import rf_asset_pipeline  # noqa: E402

_drop_pkg = SCRIPT_DIR / "rf_asset_pipeline"
if _drop_pkg.is_dir() and str(_drop_pkg) not in rf_asset_pipeline.__path__:
    rf_asset_pipeline.__path__.insert(0, str(_drop_pkg))

from rf_asset_pipeline.corpus.animus import export_animus  # noqa: E402
from rf_asset_pipeline.corpus.armor_player import export_armor, export_player_parts  # noqa: E402
from rf_asset_pipeline.corpus.common import (  # noqa: E402
    DomainReport,
    ExportContext,
    SharedTextureStore,
    enforce_readonly_guardrail,
    utc_now_iso,
    write_json_atomic,
)
from rf_asset_pipeline.corpus.guard_towers import export_guard_towers  # noqa: E402
from rf_asset_pipeline.corpus.items_gear import (  # noqa: E402
    export_boosters,
    export_modelitems,
    export_mounts,
    export_shields,
    export_weapons,
)
from rf_asset_pipeline.corpus.monsters import export_monsters  # noqa: E402
from rf_asset_pipeline.corpus.npcs_recovery import export_npcs_recovered  # noqa: E402
from rf_asset_pipeline.corpus.sprites_icons import export_sprites_icons  # noqa: E402
from rf_asset_pipeline.corpus.units_mau import export_units_mau  # noqa: E402
from rf_asset_pipeline.corpus.vfx_attacks import export_vfx_attacks  # noqa: E402

DOMAIN_HANDLERS: dict[str, Callable[[ExportContext], DomainReport]] = {
    "monsters": export_monsters,
    "animus": export_animus,
    "mau": export_units_mau,
    "weapons": export_weapons,
    "shields": export_shields,
    "boosters": export_boosters,
    "mounts": export_mounts,
    "modelitems": export_modelitems,
    "armor": export_armor,
    "player_parts": export_player_parts,
    "towers": export_guard_towers,
    "vfx": export_vfx_attacks,
    "npcs": export_npcs_recovered,
    "sprites": export_sprites_icons,
}

ALL_DOMAINS: tuple[str, ...] = tuple(DOMAIN_HANDLERS.keys())


def parse_domains(raw: str) -> list[str]:
    tokens = [t.strip().lower() for t in raw.split(",") if t.strip()]
    if not tokens or "all" in tokens:
        return list(ALL_DOMAINS)
    out: list[str] = []
    for tok in tokens:
        if tok not in DOMAIN_HANDLERS:
            raise ValueError(f"Unknown domain '{tok}'. Valid: all, {', '.join(ALL_DOMAINS)}")
        if tok not in out:
            out.append(tok)
    return out


def run_corpus_export(
    *,
    client_root: Path,
    out_root: Path,
    shared_tex_dir: Path,
    domains: list[str],
    dry_run: bool = False,
    resume: bool = False,
    limit: int | None = None,
    filter_pattern: str | None = None,
    workers: int = 1,
    report_json: Path | None = None,
) -> dict[str, Any]:
    t0 = time.perf_counter()
    if not dry_run:
        enforce_readonly_guardrail(client_root, out_root)
        enforce_readonly_guardrail(client_root, shared_tex_dir)

    filter_re = re.compile(filter_pattern, re.IGNORECASE) if filter_pattern else None
    shared_tex = SharedTextureStore(shared_tex_dir, client_root)
    ctx = ExportContext(
        client_root=client_root,
        out_root=out_root,
        shared_tex=shared_tex,
        dry_run=dry_run,
        resume=resume,
        limit=limit,
        filter_re=filter_re,
        workers=max(1, workers),
    )

    reports: dict[str, DomainReport] = {}
    if workers > 1 and len(domains) > 1 and dry_run:
        with ThreadPoolExecutor(max_workers=min(workers, len(domains))) as pool:
            futs = {pool.submit(DOMAIN_HANDLERS[d], ctx): d for d in domains}
            for fut in as_completed(futs):
                d = futs[fut]
                reports[d] = fut.result()
    else:
        for d in domains:
            reports[d] = DOMAIN_HANDLERS[d](ctx)

    ordered_reports = [reports[d].to_dict() for d in domains]
    total_discovered = sum(r["discovered"] for r in ordered_reports)
    total_succeeded = sum(r["succeeded"] for r in ordered_reports)
    total_skipped = sum(r["skipped_resume"] for r in ordered_reports)
    total_failed = sum(r["failed"] for r in ordered_reports)
    total_output_bytes = sum(r["output_bytes"] for r in ordered_reports)
    total_est_raw_mb = round(sum(r["est_raw_mb"] for r in ordered_reports), 2)
    total_est_dedup_mb = round(sum(r["est_dedup_mb"] for r in ordered_reports), 2)

    disk_free_gb = 0.0
    try:
        probe = out_root if out_root.exists() else client_root
        disk_free_gb = round(shutil.disk_usage(probe).free / (1024 ** 3), 2)
    except Exception:
        pass

    summary: dict[str, Any] = {
        "schema_version": 1,
        "generated_utc": utc_now_iso(),
        "dry_run": dry_run,
        "resume": resume,
        "client_root": str(client_root),
        "out_root": str(out_root),
        "shared_tex_dir": str(shared_tex_dir),
        "domains_requested": domains,
        "duration_sec": round(time.perf_counter() - t0, 3),
        "totals": {
            "discovered": total_discovered,
            "succeeded": total_succeeded,
            "skipped_resume": total_skipped,
            "failed": total_failed,
            "output_mb": round(total_output_bytes / (1024 * 1024), 2),
            "est_raw_gb": round(total_est_raw_mb / 1024.0, 3),
            "est_dedup_gb": round(total_est_dedup_mb / 1024.0, 3),
            "disk_free_gb": disk_free_gb,
        },
        "shared_textures": shared_tex.stats(),
        "domains": ordered_reports,
    }

    if report_json is not None:
        write_json_atomic(report_json, summary, client_root)
    elif dry_run and out_root.exists():
        # Write corpus_plan.json if out_root already exists and isn't inside RFO_AoP_415
        try:
            enforce_readonly_guardrail(client_root, out_root / "corpus_plan.json")
            write_json_atomic(out_root / "corpus_plan.json", summary, client_root)
        except Exception:
            pass
    return summary


def main(argv: list[str] | None = None) -> int:
    default_client = WORKSPACE_ROOT / "RFO_AoP_415" / "Client"
    default_out = (REPO_ROOT.parent if REPO_ROOT.name.startswith("_gemini_") else REPO_ROOT) / "godot" / "assets" / "generated"

    parser = argparse.ArgumentParser(description="RF Online AoP 4.15 Full-Corpus Asset Converter Suite")
    parser.add_argument("--domain", default="all", help="Comma-separated domains or 'all'")
    parser.add_argument("--dry-run", action="store_true", help="Scan & plan corpus without writing GLBs")
    parser.add_argument("--resume", action="store_true", help="Skip already-exported unchanged entries")
    parser.add_argument("--limit", type=int, default=None, help="Max items per domain (smoke export)")
    parser.add_argument("--filter", dest="filter_pattern", default=None, help="Regex filter on item stem/path")
    parser.add_argument("--client-root", type=Path, default=default_client, help="Read-only RFO_AoP_415/Client path")
    parser.add_argument("--out-root", type=Path, default=default_out, help="Output root directory")
    parser.add_argument("--shared-tex-dir", type=Path, default=None, help="Shared deduplicated texture directory")
    parser.add_argument("--report-json", type=Path, default=None, help="Write summary report JSON to this path")
    parser.add_argument("--workers", type=int, default=1, help="Parallel worker count")
    args = parser.parse_args(argv)

    domains = parse_domains(args.domain)
    shared_tex_dir = args.shared_tex_dir or (args.out_root / "_shared_textures")

    summary = run_corpus_export(
        client_root=args.client_root,
        out_root=args.out_root,
        shared_tex_dir=shared_tex_dir,
        domains=domains,
        dry_run=args.dry_run,
        resume=args.resume,
        limit=args.limit,
        filter_pattern=args.filter_pattern,
        workers=args.workers,
        report_json=args.report_json,
    )
    t = summary["totals"]
    mode = "DRY-RUN" if args.dry_run else "EXPORT"
    print(
        f"[{mode}] domains={len(domains)} discovered={t['discovered']} "
        f"succeeded={t['succeeded']} skipped={t['skipped_resume']} failed={t['failed']} "
        f"est_raw={t['est_raw_gb']}GB est_dedup={t['est_dedup_gb']}GB "
        f"disk_free={t['disk_free_gb']}GB elapsed={summary['duration_sec']}s"
    )
    return 0 if t["failed"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
