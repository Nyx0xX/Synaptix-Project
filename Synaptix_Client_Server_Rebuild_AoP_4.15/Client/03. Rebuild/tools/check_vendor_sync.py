from __future__ import annotations

import hashlib
from pathlib import Path
import re
import sys


def sha256_of(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def parse_sync_md(sync_path: Path) -> list[tuple[Path, list[tuple[str, int, str]]]]:
    text = sync_path.read_text(encoding="utf-8")
    sections: list[tuple[Path, list[tuple[str, int, str]]]] = []
    current_root: Path | None = None
    current_rows: list[tuple[str, int, str]] = []

    row_pattern = re.compile(r"^\|\s*([A-Za-z0-9_.\-]+)\s*\|\s*(\d+)\s*\|\s*([0-9a-f]{64})\s*\|$")
    for raw in text.splitlines():
        line = raw.strip()
        m_root = re.match(r"^Source root:\s*(.+)$", line)
        if m_root:
            if current_root is not None:
                sections.append((current_root, current_rows))
            current_root = Path(m_root.group(1).strip())
            current_rows = []
            continue
        m_row = row_pattern.match(line)
        if m_row and current_root is not None:
            current_rows.append((m_row.group(1), int(m_row.group(2)), m_row.group(3)))

    if current_root is not None:
        sections.append((current_root, current_rows))
    if not sections:
        raise RuntimeError(f"no 'Source root:' sections found in {sync_path}")
    return sections


def main() -> int:
    rebuild_root = Path(__file__).resolve().parent.parent
    vendor_dir = rebuild_root / "vendor" / "SynaptixGuard"
    sync_md = vendor_dir / "SYNC.md"
    if not sync_md.exists():
        print(f"MISSING_SYNC_MANIFEST {sync_md}", file=sys.stderr)
        return 1

    sections = parse_sync_md(sync_md)
    problems = 0
    total_rows = 0
    for source_root, rows in sections:
        subdir = source_root.name  # e.g. 'renderer' or 'protocol'
        vendored_dir = vendor_dir / "shared" / subdir
        if not rows:
            print(f"EMPTY_SECTION {subdir}", file=sys.stderr)
            problems += 1
            continue
        for name, size, recorded in rows:
            total_rows += 1
            vendored = vendored_dir / name
            source = source_root / name
            if not vendored.exists():
                print(f"MISSING_VENDORED {subdir}/{name}")
                problems += 1
                continue
            actual = sha256_of(vendored)
            actual_size = vendored.stat().st_size
            if actual != recorded or actual_size != size:
                print(
                    f"MODIFIED_VENDORED {subdir}/{name}: recorded={recorded} ({size}) actual={actual} ({actual_size})"
                )
                problems += 1
                continue
            if not source.exists():
                print(f"UPSTREAM_ABSENT  {subdir}/{name} (vendored copy matches recorded digest)")
                continue
            upstream = sha256_of(source)
            if upstream != recorded:
                print(f"OUT_OF_SYNC      {subdir}/{name}: vendored={recorded} upstream={upstream}")
                problems += 1
            else:
                print(f"IN_SYNC          {subdir}/{name}")

    if problems > 0:
        print(f"check_vendor_sync: {problems} problem(s) across {total_rows} files", file=sys.stderr)
        return 1
    print(f"check_vendor_sync: {total_rows}/{total_rows} files IN_SYNC")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
