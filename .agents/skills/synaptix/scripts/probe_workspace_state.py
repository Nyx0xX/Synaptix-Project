#!/usr/bin/env python3
"""Read-only workspace state probe for Synaptix Master.

Prints live Git metadata, submodule status, deployed RFO_AoP_415 binary
hashes/timestamps, Client Rebuild vendor-sync (plus untracked upstream shared
files), and optional rebuild_gap_probe / verify_skill_refs summaries.
Never writes to the workspace.

Usage:
  python -B .agents/skills/synaptix/scripts/probe_workspace_state.py
  python -B .agents/skills/synaptix/scripts/probe_workspace_state.py --with-rebuild-probe
  python -B .agents/skills/synaptix/scripts/probe_workspace_state.py --with-skill-refs
  python -B .agents/skills/synaptix/scripts/probe_workspace_state.py --fast --json
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True

SKILL_DIR = Path(__file__).resolve().parent.parent
WORKSPACE = SKILL_DIR.parent.parent.parent

DEPLOYED_FILES = [
    "RFO_AoP_415/Client/Synaptix/Synaptix.dll",
    "RFO_AoP_415/Client/SynaptixLauncher.exe",
    "RFO_AoP_415/Client/Reforged Faith Online.bin",
    "RFO_AoP_415/Client/Synaptix/EngineReference.d3d11",
    "RFO_AoP_415/Client/Synaptix/PostProcess.on",
    "RFO_AoP_415/Server/Zoneserver/RF_Bin/Synaptix-core.dll",
    "RFO_AoP_415/Server/Zoneserver/RF_Bin/SynaptixBoot.dll",
]

VENDOR_SYNC_SCRIPT = (
    WORKSPACE
    / "Synaptix_Client_Server_Rebuild_AoP_4.15"
    / "Client"
    / "03. Rebuild"
    / "tools"
    / "check_vendor_sync.py"
)
VENDOR_SYNC_MD = (
    WORKSPACE
    / "Synaptix_Client_Server_Rebuild_AoP_4.15"
    / "Client"
    / "03. Rebuild"
    / "vendor"
    / "SynaptixGuard"
    / "SYNC.md"
)
UPSTREAM_SHARED = WORKSPACE / "SynaptixGuard" / "src" / "shared"
REBUILD_PROBE_SCRIPT = (
    WORKSPACE / ".agents" / "skills" / "synaptix-client-rebuild" / "scripts" / "rebuild_gap_probe.py"
)
REBUILD_SKILL_REFS_SCRIPT = (
    WORKSPACE / ".agents" / "skills" / "synaptix-client-rebuild" / "scripts" / "verify_skill_refs.py"
)


def run_cmd(cmd: list[str], cwd: Path = WORKSPACE) -> tuple[int, str, str]:
    proc = subprocess.run(
        cmd,
        cwd=str(cwd),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode, proc.stdout.strip(), proc.stderr.strip()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def probe_git() -> dict[str, object]:
    _, head_line, _ = run_cmd(["git", "log", "-1", "--format=%h|%H|%ci|%s"])
    parts = head_line.split("|", 3) if head_line else ["", "", "", ""]
    _, branch, _ = run_cmd(["git", "rev-parse", "--abbrev-ref", "HEAD"])
    _, status_out, _ = run_cmd(["git", "status", "--porcelain"])
    _, origin, _ = run_cmd(["git", "remote", "get-url", "origin"])
    _, user_name, _ = run_cmd(["git", "config", "user.name"])
    _, user_email, _ = run_cmd(["git", "config", "user.email"])
    _, sub_out, _ = run_cmd(["git", "submodule", "status"])
    dirty_lines = [ln for ln in status_out.splitlines() if ln.strip()]
    return {
        "branch": branch,
        "head_short": parts[0],
        "head_full": parts[1],
        "head_date": parts[2],
        "head_subject": parts[3],
        "dirty_count": len(dirty_lines),
        "origin": origin,
        "author": f"{user_name} <{user_email}>",
        "submodules": [ln.strip() for ln in sub_out.splitlines() if ln.strip()],
    }


def probe_deployed() -> list[dict[str, object]]:
    rows: list[dict[str, object]] = []
    for rel_path in DEPLOYED_FILES:
        full = WORKSPACE / rel_path
        if full.is_file():
            st = full.stat()
            mtime = dt.datetime.fromtimestamp(st.st_mtime).strftime("%Y-%m-%d %H:%M:%S")
            rows.append(
                {
                    "path": rel_path,
                    "exists": True,
                    "bytes": st.st_size,
                    "mtime": mtime,
                    "sha256": sha256_file(full),
                }
            )
        else:
            rows.append({"path": rel_path, "exists": False})
    return rows


def find_untracked_upstream_shared() -> list[str]:
    if not UPSTREAM_SHARED.is_dir() or not VENDOR_SYNC_MD.is_file():
        return []
    tracked_names: set[str] = set()
    for line in VENDOR_SYNC_MD.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("|") and not line.startswith(("| file", "|---")):
            cols = [c.strip() for c in line.strip("|").split("|")]
            if cols and cols[0]:
                tracked_names.add(cols[0])
    untracked: list[str] = []
    for sub in ("renderer", "protocol"):
        sub_dir = UPSTREAM_SHARED / sub
        if not sub_dir.is_dir():
            continue
        for f in sorted(sub_dir.iterdir()):
            if f.is_file() and f.name not in tracked_names:
                untracked.append(f"{sub}/{f.name}")
    return untracked


def probe_vendor_sync() -> dict[str, object]:
    if not VENDOR_SYNC_SCRIPT.is_file():
        return {"available": False}
    rc, out, err = run_cmd([sys.executable, "-B", str(VENDOR_SYNC_SCRIPT)], cwd=VENDOR_SYNC_SCRIPT.parent.parent)
    out_lines = out.splitlines()
    err_lines = err.splitlines()
    header = next((ln for ln in out_lines + err_lines if ln.startswith("check_vendor_sync:")), "")
    problems = [
        ln
        for ln in out_lines + err_lines
        if ln and not ln.startswith("IN_SYNC") and not ln.startswith("check_vendor_sync:")
    ]
    return {
        "available": True,
        "exit_code": rc,
        "summary": header,
        "problems": problems,
        "untracked_upstream": find_untracked_upstream_shared(),
    }


def probe_rebuild_gaps() -> dict[str, object]:
    if not REBUILD_PROBE_SCRIPT.is_file():
        return {"available": False}
    rc, out, _ = run_cmd(
        [sys.executable, "-B", str(REBUILD_PROBE_SCRIPT), "--json", "--fail-on-regression"],
        cwd=REBUILD_PROBE_SCRIPT.parent.parent,
    )
    try:
        parsed = json.loads(out)
        summary = parsed.get("summary") if isinstance(parsed, dict) else None
        if isinstance(summary, dict):
            return {"available": True, "exit_code": rc, "summary": summary}
    except json.JSONDecodeError:
        pass
    rc2, out2, _ = run_cmd([sys.executable, "-B", str(REBUILD_PROBE_SCRIPT)], cwd=REBUILD_PROBE_SCRIPT.parent.parent)
    summary_line = next((ln for ln in out2.splitlines() if ln.startswith("summary:")), "")
    return {"available": True, "exit_code": rc2, "summary": summary_line}


def probe_rebuild_skill_refs() -> dict[str, object]:
    if not REBUILD_SKILL_REFS_SCRIPT.is_file():
        return {"available": False}
    rc, out, err = run_cmd(
        [sys.executable, "-B", str(REBUILD_SKILL_REFS_SCRIPT), "--quiet"],
        cwd=REBUILD_SKILL_REFS_SCRIPT.parent.parent,
    )
    lines = [ln for ln in (out + "\n" + err).splitlines() if ln.strip()]
    return {"available": True, "exit_code": rc, "summary": lines[-1] if lines else ""}


def main() -> int:
    parser = argparse.ArgumentParser(description="Probe live Synaptix workspace state (read-only).")
    parser.add_argument("--fast", action="store_true", help="Skip check_vendor_sync.py.")
    parser.add_argument("--with-rebuild-probe", action="store_true", help="Run rebuild_gap_probe.py.")
    parser.add_argument("--with-skill-refs", action="store_true", help="Run Client Rebuild verify_skill_refs.py --quiet.")
    parser.add_argument("--json", action="store_true", help="Emit JSON output.")
    args = parser.parse_args()

    payload: dict[str, object] = {
        "captured_local": dt.datetime.now().astimezone().isoformat(timespec="seconds"),
        "workspace": str(WORKSPACE),
        "git": probe_git(),
        "deployed_client": probe_deployed(),
    }
    if not args.fast:
        payload["vendor_sync"] = probe_vendor_sync()
    if args.with_rebuild_probe:
        payload["rebuild_gap_probe"] = probe_rebuild_gaps()
    if args.with_skill_refs:
        payload["rebuild_skill_refs"] = probe_rebuild_skill_refs()

    if args.json:
        print(json.dumps(payload, indent=2))
        return 0

    g = payload["git"]
    assert isinstance(g, dict)
    print(f"captured   : {payload['captured_local']}")
    print(f"git        : {g['branch']} @ {g['head_short']} ({g['head_date']}) dirty={g['dirty_count']}")
    print(f"subject    : {g['head_subject']}")
    print(f"author     : {g['author']} | origin={g['origin']}")
    for sm in g["submodules"]:  # type: ignore[union-attr]
        print(f"submodule  : {sm}")
    print("deployed   :")
    for row in payload["deployed_client"]:  # type: ignore[union-attr]
        if row["exists"]:
            print(f"  OK       {row['path']} | {row['bytes']} B | {row['mtime']} | SHA256={row['sha256']}")
        else:
            print(f"  MISSING  {row['path']}")
    if "vendor_sync" in payload:
        vs = payload["vendor_sync"]
        assert isinstance(vs, dict)
        if vs.get("available"):
            print(f"vendor_sync: {vs['summary']} (exit={vs['exit_code']})")
            for p in vs.get("problems", []):  # type: ignore[union-attr]
                print(f"  {p}")
            untracked = vs.get("untracked_upstream", [])
            if untracked:
                print(f"  INFO     untracked_upstream ({len(untracked)}): {', '.join(untracked)}")  # type: ignore[arg-type]
    if "rebuild_gap_probe" in payload:
        rp = payload["rebuild_gap_probe"]
        assert isinstance(rp, dict)
        if rp.get("available"):
            print(f"rebuild    : {rp['summary']} (exit={rp['exit_code']})")
    if "rebuild_skill_refs" in payload:
        rsr = payload["rebuild_skill_refs"]
        assert isinstance(rsr, dict)
        if rsr.get("available"):
            print(f"skill_refs : {rsr['summary']} (exit={rsr['exit_code']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
