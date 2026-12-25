#!/usr/bin/env python3
"""Read-only validator and token-efficiency auditor for .agents/skills/synaptix/.

Checks:
  FRONTMATTER  SKILL.md has name/description; every leaf has valid owner, status,
               last_verified_commit, last_verified_date, and existing source_paths.
  TBD_GUARD    No leaf marked status: verified contains an unresolved [TBD ...].
  BUDGET       SKILL.md <= 120, INDEX.md <= 80, leaf <= 150 lines.
  LINK         Every relative Markdown link resolves to a real path in workspace.
  INDEX        Every multi-leaf or parent directory has an INDEX.md linking all
               direct children (and sole leaves of single-leaf subdirectories).
  ORPHAN       Every .md file under the skill root is reachable from SKILL.md.
  HEADING      No duplicate (level, text) headings within the same file.
  SCRIPT       Every .py compiles via ast.parse; .ps1 has no && (if present).
  STALE        (--check-staleness) Flags leaves whose tracked source_paths changed
               since last_verified_commit (or have uncommitted edits), or leaves
               explicitly tagged status: stale.

Usage:
  python -B .agents/skills/synaptix/scripts/verify_skill.py
  python -B .agents/skills/synaptix/scripts/verify_skill.py --check-staleness
  python -B .agents/skills/synaptix/scripts/verify_skill.py --strict --max-age-days 30
"""

from __future__ import annotations

import argparse
import ast
import datetime as dt
import re
import subprocess
import sys
from collections import deque
from pathlib import Path
from urllib.parse import unquote

sys.dont_write_bytecode = True

SKILL_DIR = Path(__file__).resolve().parent.parent
WORKSPACE = SKILL_DIR.parent.parent.parent

VALID_OWNERS = {
    "synaptix-master",
    "synaptix-guard",
    "auth-launcher",
    "website",
    "studio",
    "client-rebuild",
    "licensing",
    "godot-client",
    "zoneserver-rebuild",
}
VALID_STATUSES = {"verified", "draft-needs-dev-review", "stale"}
COMMIT_RE = re.compile(r"^[0-9a-fA-F]{7,40}$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
LINK_RE = re.compile(r"!?\[[^\]\n]*\]\(([^)\s]+)\)")
HEADING_RE = re.compile(r"^(#{1,6})\s+(.+?)\s*#*\s*$")
TBD_RE = re.compile(r"\[TBD\b")
INLINE_CODE_RE = re.compile(r"`[^`\n]*`")
APPROX_ROW_RE = re.compile(r"\(([^)\s]+)\).*?\|\s*~(\d+)\s+lines\s*\|")

SKILL_MAX_LINES = 120
INDEX_MAX_LINES = 80
LEAF_MAX_LINES = 150
SKILL_WARN_LINES = 100
INDEX_WARN_LINES = 60
APPROX_WARN_DRIFT = 10


class Report:
    def __init__(self) -> None:
        self.errors: list[str] = []
        self.warnings: list[str] = []

    def error(self, kind: str, where: str, msg: str) -> None:
        self.errors.append(f"ERROR {kind:<11} {where}: {msg}")

    def warn(self, kind: str, where: str, msg: str) -> None:
        self.warnings.append(f"WARN  {kind:<11} {where}: {msg}")


def rel(path: Path) -> str:
    try:
        return path.resolve().relative_to(SKILL_DIR.resolve()).as_posix()
    except ValueError:
        return path.as_posix()


def strip_fenced_and_inline_code(lines: list[str]) -> list[tuple[int, str]]:
    """Return (1-based line_no, text) outside fenced blocks with inline code blanked."""
    out: list[tuple[int, str]] = []
    fence: str | None = None
    for idx, line in enumerate(lines, start=1):
        stripped = line.lstrip()
        if fence is None:
            if stripped.startswith("```") or stripped.startswith("~~~"):
                fence = stripped[:3]
                continue
            cleaned = INLINE_CODE_RE.sub("", line)
            out.append((idx, cleaned))
        else:
            if stripped.startswith(fence):
                fence = None
    return out


def strip_yaml_comment(val: str) -> str:
    in_single = False
    in_double = False
    for i, ch in enumerate(val):
        if ch == "'" and not in_double:
            in_single = not in_single
        elif ch == '"' and not in_single:
            in_double = not in_double
        elif ch == "#" and not in_single and not in_double and (i == 0 or val[i - 1].isspace()):
            return val[:i].strip()
    return val.strip()


def unquote_yaml(val: str) -> str:
    if len(val) >= 2 and ((val[0] == val[-1] == '"') or (val[0] == val[-1] == "'")):
        return val[1:-1]
    return val


def parse_frontmatter(lines: list[str]) -> tuple[dict[str, object] | None, int, str | None]:
    """Parse minimal YAML frontmatter. Returns (data, body_start_idx, error_msg)."""
    if not lines or lines[0].strip() != "---":
        return None, 0, "missing opening '---' frontmatter delimiter"
    end_idx = None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            end_idx = i
            break
    if end_idx is None:
        return None, 0, "missing closing '---' frontmatter delimiter"

    data: dict[str, object] = {}
    i = 1
    while i < end_idx:
        raw = lines[i]
        stripped = raw.strip()
        if not stripped or stripped.startswith("#"):
            i += 1
            continue
        if ":" not in raw:
            return None, end_idx + 1, f"line {i + 1}: invalid frontmatter entry '{stripped}'"
        key, rest = raw.split(":", 1)
        key = key.strip()
        rest_clean = strip_yaml_comment(rest.strip())
        if rest_clean in (">", ">-", "|", "|-"):
            block: list[str] = []
            i += 1
            while i < end_idx and (lines[i].startswith((" ", "\t")) or not lines[i].strip()):
                block.append(lines[i].strip())
                i += 1
            data[key] = " ".join(p for p in block if p).strip()
            continue
        if rest_clean == "[]":
            data[key] = []
            i += 1
            continue
        if rest_clean == "":
            items: list[tuple[str, bool]] = []
            i += 1
            while i < end_idx and lines[i].startswith((" ", "\t")):
                sub = lines[i].strip()
                if not sub or sub.startswith("#"):
                    i += 1
                    continue
                if not sub.startswith("-"):
                    return None, end_idx + 1, f"line {i + 1}: expected list item under '{key}'"
                absent_ok = "<!-- absent-ok -->" in sub
                item_raw = sub[1:].replace("<!-- absent-ok -->", "").strip()
                item_val = unquote_yaml(strip_yaml_comment(item_raw))
                items.append((item_val, absent_ok))
                i += 1
            data[key] = items
            continue
        data[key] = unquote_yaml(rest_clean)
        i += 1
    return data, end_idx + 1, None


def extract_relative_links(md_path: Path, body_lines: list[str], line_offset: int, report: Report) -> list[Path]:
    resolved: list[Path] = []
    ws_resolved = WORKSPACE.resolve()
    for rel_ln, text in strip_fenced_and_inline_code(body_lines):
        ln = rel_ln + line_offset
        for match in LINK_RE.finditer(text):
            raw_target = match.group(1).strip()
            lower = raw_target.lower()
            if lower.startswith(("http://", "https://", "mailto:", "file://", "#")):
                continue
            path_part = unquote(raw_target.split("#", 1)[0])
            if not path_part:
                continue
            target = (md_path.parent / path_part).resolve()
            try:
                target.relative_to(ws_resolved)
            except ValueError:
                report.error("LINK", f"{rel(md_path)}:{ln}", f"link escapes workspace: '{raw_target}'")
                continue
            if not target.exists():
                report.error("LINK", f"{rel(md_path)}:{ln}", f"broken link: '{raw_target}'")
                continue
            resolved.append(target)
    return resolved


def run_git(args: list[str]) -> tuple[int, str]:
    proc = subprocess.run(
        ["git", *args],
        cwd=str(WORKSPACE),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode, proc.stdout


def path_touched(source_path: str, changed: set[str]) -> bool:
    norm = source_path.replace("\\", "/").strip("/")
    if norm in changed:
        return True
    prefix = norm + "/"
    return any(c.startswith(prefix) for c in changed)


def has_md_recursive(directory: Path) -> bool:
    for item in directory.rglob("*.md"):
        if item.is_file():
            return True
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate .agents/skills/synaptix/ skill suite.")
    parser.add_argument("--check-staleness", action="store_true", help="Check git diff since last_verified_commit.")
    parser.add_argument("--max-age-days", type=int, default=0, help="Warn if last_verified_date is older than N days.")
    parser.add_argument("--fail-on-stale", action="store_true", help="Treat stale leaves as errors.")
    parser.add_argument("--strict", action="store_true", help="Exit non-zero on warnings.")
    parser.add_argument("--quiet", action="store_true", help="Print only errors/warnings and summary line.")
    args = parser.parse_args()

    report = Report()
    skill_resolved = SKILL_DIR.resolve()
    skill_md = skill_resolved / "SKILL.md"
    if not skill_md.exists():
        print("ERROR missing SKILL.md")
        return 1

    all_md = sorted(p.resolve() for p in skill_resolved.rglob("*.md") if "__pycache__" not in p.parts)
    links_by_file: dict[Path, list[Path]] = {}
    leaf_meta: dict[Path, dict[str, object]] = {}
    line_counts_by_file: dict[Path, int] = {}
    approx_refs: list[tuple[Path, int, Path, int]] = []

    skill_lines = 0
    index_counts: list[int] = []
    leaf_counts: list[int] = []
    status_counts = {"verified": 0, "draft-needs-dev-review": 0, "stale": 0}
    total_tbds = 0
    max_dir_depth = 0

    for md in all_md:
        rpath = rel(md)
        depth = len(md.relative_to(skill_resolved).parts) - 1
        if depth > max_dir_depth:
            max_dir_depth = depth

        lines = md.read_text(encoding="utf-8", errors="replace").splitlines()
        n_lines = len(lines)
        line_counts_by_file[md] = n_lines
        body_start = 0

        if md == skill_md:
            skill_lines = n_lines
            if n_lines > SKILL_MAX_LINES:
                report.error("BUDGET", rpath, f"{n_lines} lines exceeds cap {SKILL_MAX_LINES}")
            elif n_lines > SKILL_WARN_LINES:
                report.warn("BUDGET", rpath, f"{n_lines} lines exceeds soft target {SKILL_WARN_LINES}")
            fm, body_start, err = parse_frontmatter(lines)
            if err or fm is None:
                report.error("FRONTMATTER", rpath, err or "invalid frontmatter")
            else:
                if fm.get("name") != "synaptix":
                    report.error("FRONTMATTER", rpath, f"expected name 'synaptix', got {fm.get('name')!r}")
                if not isinstance(fm.get("description"), str) or not str(fm.get("description")).strip():
                    report.error("FRONTMATTER", rpath, "missing non-empty 'description'")
        elif md.name == "INDEX.md":
            index_counts.append(n_lines)
            if n_lines > INDEX_MAX_LINES:
                report.error("BUDGET", rpath, f"{n_lines} lines exceeds cap {INDEX_MAX_LINES}")
            elif n_lines > INDEX_WARN_LINES:
                report.warn("BUDGET", rpath, f"{n_lines} lines exceeds soft target {INDEX_WARN_LINES}")
        else:
            leaf_counts.append(n_lines)
            if n_lines > LEAF_MAX_LINES:
                report.error("BUDGET", rpath, f"{n_lines} lines exceeds cap {LEAF_MAX_LINES}")
            fm, body_start, err = parse_frontmatter(lines)
            if err or fm is None:
                report.error("FRONTMATTER", rpath, err or "invalid frontmatter")
            else:
                owner = fm.get("owner")
                status = fm.get("status")
                commit = fm.get("last_verified_commit")
                vdate = fm.get("last_verified_date")
                spaths = fm.get("source_paths")

                if owner not in VALID_OWNERS:
                    report.error("FRONTMATTER", rpath, f"invalid owner {owner!r}")
                if status not in VALID_STATUSES:
                    report.error("FRONTMATTER", rpath, f"invalid status {status!r}")
                else:
                    status_counts[str(status)] += 1
                if not isinstance(commit, str) or (commit != "uncommitted" and not COMMIT_RE.match(commit)):
                    report.error("FRONTMATTER", rpath, f"invalid last_verified_commit {commit!r}")
                if not isinstance(vdate, str) or not DATE_RE.match(vdate):
                    report.error("FRONTMATTER", rpath, f"invalid last_verified_date {vdate!r}")
                else:
                    try:
                        parsed_date = dt.date.fromisoformat(vdate)
                        if args.max_age_days > 0:
                            age = (dt.date.today() - parsed_date).days
                            if age > args.max_age_days:
                                fn = report.error if args.fail_on_stale else report.warn
                                fn("STALE", rpath, f"last_verified_date {vdate} is {age} days old (> {args.max_age_days})")
                    except ValueError:
                        report.error("FRONTMATTER", rpath, f"invalid calendar date {vdate!r}")
                if not isinstance(spaths, list):
                    report.error("FRONTMATTER", rpath, "source_paths must be a YAML list (use [] if none)")
                else:
                    for entry in spaths:
                        if not isinstance(entry, tuple) or len(entry) != 2:
                            report.error("FRONTMATTER", rpath, f"invalid source_paths entry {entry!r}")
                            continue
                        p_str, absent_ok = entry
                        if not p_str:
                            report.error("FRONTMATTER", rpath, "empty source_paths entry")
                            continue
                        if absent_ok or any(ch in p_str for ch in "*?"):
                            continue
                        full = (WORKSPACE / p_str).resolve()
                        if not full.exists():
                            report.error("FRONTMATTER", rpath, f"source_path not found: '{p_str}'")
                leaf_meta[md] = fm

                body_clean = strip_fenced_and_inline_code(lines[body_start:])
                file_tbds = sum(len(TBD_RE.findall(t)) for _, t in body_clean)
                total_tbds += file_tbds
                if status == "verified" and file_tbds > 0:
                    report.error("TBD_GUARD", rpath, f"status is 'verified' but contains {file_tbds} unresolved [TBD]")

        body_lines = lines[body_start:]
        links_by_file[md] = extract_relative_links(md, body_lines, body_start, report)

        if md == skill_md or md.name == "INDEX.md":
            for rel_ln, text in strip_fenced_and_inline_code(body_lines):
                m_approx = APPROX_ROW_RE.search(text)
                if m_approx:
                    raw_t = unquote(m_approx.group(1).split("#", 1)[0])
                    approx_refs.append((md, rel_ln + body_start, (md.parent / raw_t).resolve(), int(m_approx.group(2))))

        seen_headings: set[tuple[int, str]] = set()
        fence: str | None = None
        for rel_ln, raw_text in enumerate(body_lines, start=1):
            stripped = raw_text.lstrip()
            if fence is None:
                if stripped.startswith("```") or stripped.startswith("~~~"):
                    fence = stripped[:3]
                    continue
            else:
                if stripped.startswith(fence):
                    fence = None
                continue
            m = HEADING_RE.match(raw_text)
            if not m:
                continue
            key = (len(m.group(1)), re.sub(r"\s+", " ", m.group(2)).strip().lower())
            if key in seen_headings:
                report.error("HEADING", f"{rpath}:{rel_ln + body_start}", f"duplicate heading '{m.group(2).strip()}'")
            seen_headings.add(key)

    # INDEX coverage checks
    dirs = [skill_resolved] + sorted(
        d.resolve()
        for d in skill_resolved.rglob("*")
        if d.is_dir() and d.name not in ("scripts", "__pycache__") and "__pycache__" not in d.parts
    )
    for d in dirs:
        direct_leaves = sorted(
            f.resolve() for f in d.iterdir() if f.is_file() and f.suffix == ".md" and f.name not in ("INDEX.md", "SKILL.md")
        )
        child_md_dirs = sorted(
            c.resolve()
            for c in d.iterdir()
            if c.is_dir() and c.name not in ("scripts", "__pycache__") and has_md_recursive(c)
        )
        router = skill_md if d == skill_resolved else (d / "INDEX.md")
        parent_router = skill_md if d.parent == skill_resolved else (d.parent / "INDEX.md")
        parent_linked = set(links_by_file.get(parent_router, [])) if parent_router.exists() else set()
        if d != skill_resolved and (len(direct_leaves) >= 2 or len(child_md_dirs) >= 1):
            # Allow omitting a thin wrapper INDEX.md if there are no child subdirs and parent links every leaf directly.
            all_covered_by_parent = (
                len(child_md_dirs) == 0 and len(direct_leaves) > 0 and all(lf in parent_linked for lf in direct_leaves)
            )
            if not router.exists() and not all_covered_by_parent:
                report.error("INDEX", rel(d), "missing required INDEX.md")
                continue
        if not router.exists():
            continue
        linked = set(links_by_file.get(router, []))
        for leaf in direct_leaves:
            if leaf not in linked:
                report.error("INDEX", rel(router), f"missing link to direct leaf '{leaf.name}'")
        for child in child_md_dirs:
            child_idx = (child / "INDEX.md").resolve()
            if child_idx.exists():
                if child_idx not in linked:
                    report.error("INDEX", rel(router), f"missing link to '{child.name}/INDEX.md'")
            else:
                child_mds = sorted(f.resolve() for f in child.iterdir() if f.is_file() and f.suffix == ".md")
                for cm in child_mds:
                    if cm not in linked:
                        report.error("INDEX", rel(router), f"missing link to '{child.name}/{cm.name}'")

    # ORPHAN BFS reachability from SKILL.md
    visited: set[Path] = {skill_md}
    q: deque[Path] = deque([skill_md])
    while q:
        cur = q.popleft()
        for nxt in links_by_file.get(cur, []):
            if nxt in visited or nxt.suffix != ".md":
                continue
            try:
                nxt.relative_to(skill_resolved)
            except ValueError:
                continue
            visited.add(nxt)
            q.append(nxt)
    for md in all_md:
        if md not in visited:
            report.error("ORPHAN", rel(md), "not reachable from SKILL.md")

    for router_md, ln, target_md, declared in approx_refs:
        actual = line_counts_by_file.get(target_md)
        if actual is not None and abs(declared - actual) > APPROX_WARN_DRIFT:
            report.warn(
                "APPROX",
                f"{rel(router_md)}:{ln}",
                f"declared ~{declared} lines for '{rel(target_md)}' (actual {actual}, drift > {APPROX_WARN_DRIFT})",
            )

    # SCRIPT syntax check
    scripts_dir = skill_resolved / "scripts"
    script_files: list[Path] = []
    if scripts_dir.is_dir():
        for sf in sorted(scripts_dir.iterdir()):
            if not sf.is_file() or sf.name.startswith("__"):
                continue
            script_files.append(sf)
            if sf.suffix == ".py":
                try:
                    ast.parse(sf.read_text(encoding="utf-8", errors="replace"), filename=str(sf))
                except SyntaxError as exc:
                    report.error("SCRIPT", rel(sf), f"Python syntax error: {exc}")
            elif sf.suffix == ".ps1":
                content = sf.read_text(encoding="utf-8", errors="replace")
                if "&&" in content:
                    report.error("SCRIPT", rel(sf), "contains '&&' (unsupported in PowerShell 5.1)")

    # Optional git staleness check
    stale_flagged = 0
    if args.check_staleness:
        rc_st, st_out = run_git(["status", "--porcelain"])
        dirty_paths: set[str] = set()
        if rc_st == 0:
            for line in st_out.splitlines():
                if len(line) > 3:
                    dirty_paths.add(line[3:].split(" -> ")[-1].strip().strip('"').replace("\\", "/"))
        diff_cache: dict[str, set[str] | None] = {}
        for md, fm in leaf_meta.items():
            rpath = rel(md)
            status = str(fm.get("status", ""))
            commit = str(fm.get("last_verified_commit", ""))
            spaths = [p for p, _ in fm.get("source_paths", []) if isinstance(p, str) and p]  # type: ignore[misc]
            if status == "stale":
                stale_flagged += 1
                fn = report.error if args.fail_on_stale else report.warn
                fn("STALE", rpath, "tagged status: stale")
            if not spaths:
                continue
            changed_hits = [p for p in spaths if path_touched(p, dirty_paths)]
            if commit and commit != "uncommitted":
                if commit not in diff_cache:
                    rc_d, d_out = run_git(["diff", "--name-only", f"{commit}..HEAD"])
                    diff_cache[commit] = (
                        {ln.strip().replace("\\", "/") for ln in d_out.splitlines() if ln.strip()}
                        if rc_d == 0
                        else None
                    )
                diff_set = diff_cache[commit]
                if diff_set is None:
                    report.warn("STALE", rpath, f"unable to diff commit '{commit}..HEAD'")
                else:
                    for p in spaths:
                        if path_touched(p, diff_set) and p not in changed_hits:
                            changed_hits.append(p)
            if changed_hits:
                stale_flagged += 1
                fn = report.error if args.fail_on_stale else report.warn
                fn("STALE", rpath, f"backing source_paths changed since {commit}: {', '.join(changed_hits)}")

    for msg in report.errors:
        print(msg)
    for msg in report.warnings:
        print(msg)

    avg_idx = (sum(index_counts) / len(index_counts)) if index_counts else 0.0
    max_idx = max(index_counts) if index_counts else 0
    avg_leaf = (sum(leaf_counts) / len(leaf_counts)) if leaf_counts else 0.0
    max_leaf = max(leaf_counts) if leaf_counts else 0
    total_leaf_lines = sum(leaf_counts)
    total_files = len(all_md) + len(script_files)

    if not args.quiet:
        print(f"SKILL.md   : {skill_lines} lines (cap {SKILL_MAX_LINES})")
        print(f"INDEX.md   : count={len(index_counts)}, avg={avg_idx:.1f}, max={max_idx} lines (cap {INDEX_MAX_LINES})")
        print(f"Leaves     : count={len(leaf_counts)}, avg={avg_leaf:.1f}, max={max_leaf}, total={total_leaf_lines} lines (cap {LEAF_MAX_LINES})")
        print(f"Files      : total={total_files} (md={len(all_md)}, scripts={len(script_files)}), max_dir_depth={max_dir_depth}")
        print(
            f"Statuses   : verified={status_counts['verified']}, "
            f"draft-needs-dev-review={status_counts['draft-needs-dev-review']}, "
            f"stale={status_counts['stale']}, unresolved_TBD={total_tbds}"
        )
        if args.check_staleness:
            print(f"Staleness  : flagged={stale_flagged}")
    print(f"verify_skill: {len(report.errors)} error(s), {len(report.warnings)} warning(s)")

    if report.errors or (args.strict and report.warnings):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
