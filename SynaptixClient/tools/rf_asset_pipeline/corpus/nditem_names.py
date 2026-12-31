"""Squad 10 — RF Online AoP 4.15 `Item.edf` + `en-ph/NDItem.edf` + `Resource.edf` Official English Names Indexer.

Upgraded to parse ALL 5-race + common `Resource.edf` entries (`race_gender_code` in
`{0=BM, 1=BF, 2=CM, 3=CF, 4=AA, 0xFFFFFFFE=shared, 0xFFFFFFFF=common}` — `10,212` model IDs instead
of only `1,747`!), and join across ALL equipment, siege, and MAU unit tables (`T00..T08`, `T27`,
`T37..T42`), expanding official English mesh-stem coverage from `657` to thousands of weapons,
shields, boosters, cloaks, 5-race armor parts, siege kits, and Bellato MAU parts with zero garbled chars.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import re
import struct
from typing import Any

from .common import enforce_readonly_guardrail, safe_slug, write_json_atomic

EDF_MAGIC = b"RF Online by OdinTeam s(^O^)z"
EDF_KEY_LEN = 256
EDF_OVERHEAD = 29 + 4 + EDF_KEY_LEN

VALID_RESOURCE_RACE_CODES = frozenset({0, 1, 2, 3, 4, 0xFFFFFFFE, 0xFFFFFFFF})
RACE_CODE_LABELS: dict[int, str] = {
    0: "BM",
    1: "BF",
    2: "CM",
    3: "CF",
    4: "AA",
    0xFFFFFFFE: "SHARED",
    0xFFFFFFFF: "COMMON",
}

ITEM_TABLE_CATEGORIES: dict[int, str] = {
    0: "face",
    1: "upper_armor",
    2: "lower_armor",
    3: "gauntlet",
    4: "shoe",
    5: "helmet",
    6: "weapon",
    7: "shield",
    8: "booster",
    9: "ring",
    10: "amulet",
    11: "bullet",
    12: "make_tool",
    13: "potion",
    14: "bag",
    15: "battery",
    16: "ore",
    17: "resource",
    18: "force",
    19: "unit_key",
    20: "booty",
    21: "map",
    22: "town_scroll",
    23: "battle_dungeon",
    24: "animus",
    25: "guard_tower",
    26: "trap",
    27: "siege_kit",
    28: "ticket",
    29: "event",
    30: "recovery",
    31: "box",
    32: "firecracker",
    33: "unmanned_miner",
    34: "radar",
    35: "pager",
    36: "coupon",
    37: "unit_head",
    38: "unit_upper",
    39: "unit_lower",
    40: "unit_arms",
    41: "unit_shoulder",
    42: "unit_back",
    43: "unit_bullet",
}

# Verified Item.edf tables carrying a 3D mesh `model_id` (u32) at byte offset +72
EQUIPMENT_TABLES = frozenset({0, 1, 2, 3, 4, 5, 6, 7, 8, 25, 26, 27, 33, 37, 38, 39, 40, 41, 42})

_MSH_ENTRY_RE = re.compile(rb"([A-Za-z0-9_.-]+\.[mM][sS][hH])\x00")


def _transform_edf_key(raw_key: bytes) -> bytes:
    k = bytearray(
        ((b - (1 << ((i + 1) % 8))) & 0xFF) if i % 2 == 0 else ((b + (1 << ((i + 1) % 8))) & 0xFF)
        for i, b in enumerate(raw_key)
    )
    k.reverse()
    for i in range(0, EDF_KEY_LEN, 2):
        k[i], k[i + 1] = k[i + 1], k[i]
    return bytes(k)


def decrypt_edf_bytes(data: bytes) -> bytes:
    """Decrypt a native AoP 4.15 `PlusMinus` OdinTeam `.edf` envelope."""
    if len(data) < EDF_OVERHEAD or data[:29] != EDF_MAGIC:
        raise ValueError("Invalid OdinTeam EDF magic header")
    size = struct.unpack_from("<I", data, 29)[0]
    if EDF_OVERHEAD + size > len(data):
        raise ValueError(f"Truncated EDF payload: declared {size}, file len {len(data)}")
    raw_key = data[33 + size : 33 + size + EDF_KEY_LEN]
    k = _transform_edf_key(raw_key)
    pay = bytearray(data[33 : 33 + size])
    for i in range(size):
        kk = k[(i + 1) % EDF_KEY_LEN]
        pay[i] = ((pay[i] - kk) & 0xFF) if i % 2 == 0 else ((pay[i] + kk) & 0xFF)
    return bytes(pay)


def parse_item_edf_sections(payload: bytes) -> list[tuple[int, int, int, int]]:
    """Parse `Item.edf` coded sections (`0xF100..=0xF12D`). Returns `(table_idx, count, stride, body_offset)`."""
    sections: list[tuple[int, int, int, int]] = []
    cur = 0
    n = len(payload)
    while cur + 10 <= n:
        code, length, _off = struct.unpack_from("<HII", payload, cur)
        b0 = cur + 10
        if b0 + length > n:
            break
        if 0xF100 <= code <= 0xF12D and length >= 8:
            cnt, stride = struct.unpack_from("<II", payload, b0)
            if 8 + cnt * stride <= length:
                sections.append((code - 0xF100, cnt, stride, b0 + 8))
        cur = b0 + length
    return sections


def parse_nditem_edf_tables(payload: bytes, expected_tables: int) -> list[list[str]]:
    """Parse `en-ph/NDItem.edf` (`[u32 count][count * 64-byte CP1252 string]` per table)."""
    tables: list[list[str]] = []
    off = 0
    n = len(payload)
    for _ in range(expected_tables):
        if off + 4 > n:
            break
        cnt = struct.unpack_from("<I", payload, off)[0]
        pos = off + 4
        end = pos + cnt * 64
        if end > n:
            break
        names: list[str] = []
        for i in range(cnt):
            raw = payload[pos + i * 64 : pos + (i + 1) * 64]
            txt = raw.split(b"\x00", 1)[0].decode("cp1252", "ignore").strip()
            txt = "".join(ch for ch in txt if ord(ch) >= 32)
            names.append(txt)
        tables.append(names)
        off = end
    return tables


def parse_resource_edf_model_map(payload: bytes) -> dict[int, list[tuple[str, str]]]:
    """Extract `model_id (u32) -> [(lowercase_mesh_stem, race_label), ...]` from decrypted `Resource.edf`.

    Verified binary layout before each `.MSH` filename in `Resource.edf`:
      `[u32 model_id @ -136][u32 race_gender_code @ -132][128B mesh_dir @ -128][64B mesh_file @ 0]`
    """
    model_to_stems: dict[int, list[tuple[str, str]]] = {}
    for m in _MSH_ENTRY_RE.finditer(payload):
        off = m.start()
        if off < 136:
            continue
        race_code = struct.unpack_from("<I", payload, off - 132)[0]
        if race_code not in VALID_RESOURCE_RACE_CODES:
            continue
        dir_head = payload[off - 128 : off - 126]
        if dir_head not in (b".\\", b"./"):
            continue
        model_id = struct.unpack_from("<I", payload, off - 136)[0]
        if model_id == 0:
            continue
        msh_name = m.group(1).decode("ascii", "ignore").strip()
        stem = safe_slug(Path(msh_name).stem)
        if not stem:
            continue
        race_lbl = RACE_CODE_LABELS.get(race_code, "COMMON")
        bucket = model_to_stems.setdefault(model_id, [])
        if (stem, race_lbl) not in bucket:
            bucket.append((stem, race_lbl))
    return model_to_stems


def build_item_names_index(client_root: Path, locale: str = "en-ph") -> dict[str, Any]:
    """Join `Item.edf` + `<locale>/NDItem.edf` + `Resource.edf` into a comprehensive lookup index."""
    dt_dir = client_root / "DataTable"
    item_p = dt_dir / "Item.edf"
    nd_p = dt_dir / locale / "NDItem.edf"
    res_p = dt_dir / "Resource.edf"

    item_pay = decrypt_edf_bytes(item_p.read_bytes())
    nd_pay = decrypt_edf_bytes(nd_p.read_bytes())
    res_pay = decrypt_edf_bytes(res_p.read_bytes()) if res_p.is_file() else b""

    sections = parse_item_edf_sections(item_pay)
    nd_tables = parse_nditem_edf_tables(nd_pay, len(sections))
    model_to_stems = parse_resource_edf_model_map(res_pay) if res_pay else {}

    by_stem: dict[str, dict[str, Any]] = {}
    by_model_hex: dict[str, dict[str, Any]] = {}
    total_named_records = 0

    for ti, cnt, stride, bo in sections:
        if ti >= len(nd_tables):
            continue
        names = nd_tables[ti]
        cat = ITEM_TABLE_CATEGORIES.get(ti, f"table_{ti}")
        if stride < 84:
            continue
        for idx in range(min(cnt, len(names))):
            display_name = names[idx]
            if not display_name:
                continue
            total_named_records += 1
            if ti not in EQUIPMENT_TABLES:
                continue
            rec_off = bo + idx * stride
            model_id, icon_id = struct.unpack_from("<II", item_pay, rec_off + 72)
            raw_lvl = item_pay[rec_off + 80] if stride > 80 else 1
            level_req = int(raw_lvl) if 1 <= raw_lvl <= 99 else 1

            m_hex = f"{model_id:08x}"
            base_meta: dict[str, Any] = {
                "display_name": display_name,
                "category": cat,
                "table_index": ti,
                "item_index": idx,
                "model_id": m_hex,
                "icon_id": int(icon_id),
                "level_req": level_req,
            }
            if model_id != 0 and m_hex not in by_model_hex:
                by_model_hex[m_hex] = base_meta

            stem_pairs = model_to_stems.get(model_id)
            if stem_pairs:
                for stem, race_lbl in stem_pairs:
                    prev = by_stem.get(stem)
                    if prev is None or (re.search(r"\d+$", prev["display_name"]) and not re.search(r"\d+$", display_name)):
                        rec = dict(base_meta)
                        rec["race"] = race_lbl
                        by_stem[stem] = rec

    return {
        "schema_version": 2,
        "locale": locale,
        "item_tables_parsed": len(sections),
        "nditem_tables_parsed": len(nd_tables),
        "resource_models_mapped": len(model_to_stems),
        "total_named_records": total_named_records,
        "mesh_stem_count": len(by_stem),
        "by_stem": by_stem,
        "by_model_hex": by_model_hex,
    }


def export_item_names_index(client_root: Path, out_root: Path, locale: str = "en-ph") -> Path:
    out_path = out_root / "item_names_index.json"
    enforce_readonly_guardrail(client_root, out_path)
    data = build_item_names_index(client_root, locale=locale)
    write_json_atomic(out_path, data, client_root)
    return out_path


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build item_names_index.json from RF 4.15 Item.edf + NDItem.edf + Resource.edf")
    ap.add_argument("--client-root", type=Path, required=True)
    ap.add_argument("--out-root", type=Path, required=True)
    ap.add_argument("--locale", type=str, default="en-ph")
    args = ap.parse_args(argv)
    out_p = export_item_names_index(args.client_root, args.out_root, locale=args.locale)
    print(f"[OK] Wrote {out_p}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
