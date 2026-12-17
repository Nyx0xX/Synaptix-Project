#!/usr/bin/env python3
"""
Deterministic compiler for the Synaptix ItemCollection binary catalog.

Reads:
  - Docs/RF455_ITEM_COLLECTION_CODEX_FULL.csv
  - RFO_AoP_415/Server/Zoneserver/RF_Bin/script/*.dat (read-only)

Writes identical deterministic binaries to:
  - SynaptixGuard/content/server/Synaptix/Data/ItemCollection.bin
  - SynaptixGuard/content/client/Synaptix/Data/ItemCollection.bin

Usage:
  python -B SynaptixGuard\\Tools\\build_item_collection_catalog.py
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import os
import re
import struct
import sys
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

CATALOG_MAGIC = b"SYIC"
CATALOG_VERSION = 1
MISMATCH_0002500_IDX = 2499

ENTRY_FLAG_ACTIVE = 0x01
ENTRY_FLAG_HAS_MISMATCH = 0x02
ENTRY_FLAG_HAS_MISSING = 0x04
ENTRY_FLAG_MISMATCH_0002500 = 0x08

EFF_FLAG_PERCENT_DISPLAY = 0x01
EFF_FLAG_PLUS_PCT_POINTS = 0x02
EFF_FLAG_PARTIAL_MAU_415 = 0x04

SLOT_FLAG_VALID_415 = 0x01
SLOT_FLAG_MISMATCH = 0x02

TALIC_NONE = 0xFF
TALIC_ANY = 0

PERCENT_EFFECT_CODES = {
    1, 6, 7, 16, 17, 18, 28, 30, 32, 47, 51,
    54, 55, 56, 57, 58, 59, 60, 61, 62,
}
PLUS_PCT_POINT_CODES = {28, 32, 51}

# Exact ZoneServer GetItemTableCode (RVA 0x10D40) 2-letter prefix -> tableCode
PREFIX_TO_TABLE: Dict[str, int] = {
    "iu": 0, "il": 1, "ig": 2, "is": 3, "ih": 4, "id": 5, "iw": 6, "ik": 7,
    "ii": 8, "ia": 9, "ib": 10, "im": 11, "ie": 12, "ip": 13, "if": 14, "ic": 15,
    "it": 16, "io": 17, "ir": 18, "in": 19, "iy": 20, "iz": 21, "iq": 22, "ix": 23,
    "ij": 24, "gt": 25, "tr": 26, "sk": 27, "ti": 28, "ev": 29, "re": 30, "bx": 31,
    "fi": 32, "um": 33, "rd": 34, "lk": 35, "cu": 36,
}

# Server .dat filename -> (tableCode, grade_offset_or_None, civil_offset_or_None)
# Offsets include the leading 4-byte m_dwIndex in raw .dat records.
SERVER_DAT_SPECS: List[Tuple[str, int, Optional[int], Optional[int]]] = [
    ("UpperItem.dat",         0,  208, 220),
    ("LowerItem.dat",         1,  208, 220),
    ("GauntletItem.dat",      2,  208, 220),
    ("ShoeItem.dat",          3,  208, 220),
    ("HelmetItem.dat",        4,  208, 220),
    ("ShieldItem.dat",        5,  208, 220),
    ("WeaponItem.dat",        6,  208, 428),
    ("cloaKItem.dat",         7,  208, 220),
    ("rIngItem.dat",          8,  208, 216),
    ("AmuletItem.dat",        9,  208, 216),
    ("BulletItem.dat",        10, None, None),
    ("MakeToolItem.dat",      11, None, None),
    ("bagItem.dat",           12, None, None),
    ("PotionItem.dat",        13, None, None),
    ("FaceItem.dat",          14, None, None),
    ("forCeItem.dat",         15, None, None),
    ("baTteryItem.dat",       16, None, None),
    ("OreItem.dat",           17, None, None),
    ("ResourceItem.dat",      18, None, None),
    ("UnitKeyItem.dat",       19, None, None),
    ("BootyItem.dat",         20, None, 212),
    ("MapItem.dat",           21, None, None),
    ("TOWNItem.dat",          22, None, None),
    ("BattleDungeonItem.dat", 23, None, None),
    ("AnimusItem.dat",        24, None, None),
    ("GuardTowerItem.dat",    25, None, None),
    ("TrapItem.dat",          26, None, None),
    ("SiegeKitItem.dat",      27, None, None),
    ("TicketItem.dat",        28, None, None),
    ("EventItem.dat",         29, None, None),
    ("RecoveryItem.dat",      30, None, None),
    ("BoxItem.dat",           31, None, 212),
    ("RadarItem.dat",         34, None, None),
    ("NPCLinkItem.dat",       35, None, None),
    ("CouponItem.dat",        36, None, None),
]

# Explicit clean ASCII English names for Special & Event rows (zero CJK tofu)
SPECIAL_EXACT_NAMES: Dict[str, str] = {
    "0103171": "Equipment Registration Tutorial",
    "0103172": "Mid-Autumn Event Reward 1",
    "0103173": "Mid-Autumn Event Reward 2",
    "0103174": "Mid-Autumn Event Reward 3",
    "0103175": "Mid-Autumn Premium Reward 1",
    "0103176": "Mid-Autumn Premium Reward 2",
    "0103177": "Mid-Autumn Premium Reward 3",
    "0103178": "Halloween Party Reward 1",
    "0103179": "Halloween Party Reward 2",
    "0103180": "Halloween Party Reward 3",
    "0103181": "Halloween Party Premium Reward 1",
    "0103182": "Halloween Party Premium Reward 2",
    "0103183": "Halloween Party Premium Reward 3",
    "0103184": "Halloween Party Premium Reward 4",
    "0103185": "Ether Battleground Reward 1",
    "0103186": "Ether Battleground Reward 2",
    "0103187": "Ether Battleground Reward 3",
    "0103188": "Ether Battleground Reward 4",
    "0103189": "Ether Battleground Reward 5",
    "0103190": "Ether Battleground Reward 6",
    "0103191": "Ether Battleground Reward 7",
    "0103192": "Ether Battleground Reward 8",
    "0103193": "Ether Battleground Reward 9",
    "0103194": "Ether Battleground Reward 10",
    "0103195": "Ether Battleground Reward 11",
    "0103196": "Ether Battleground Reward 12",
    "0103197": "Lv80 Sovereign Collector",
    "0103198": "Pork Apprentice Chef",
    "0103199": "Pork Line Chef",
    "0103200": "Pork Master Chef",
    "0103201": "Pork Culinary King",
    "0103202": "Ultimate Butcher King",
    "0103203": "Summer Festival 1",
    "0103204": "Summer Festival 2",
    "0103205": "Summer Festival 3",
    "0103206": "Summer Festival 4",
    "0103207": "Summer Festival King",
    "0103208": "Awakening Omen",
    "0103209": "Awakening Complete",
    "0103210": "Autumn Collection 1",
    "0103211": "Autumn Collection 2",
    "0103212": "Autumn Collection 3",
    "0103213": "Autumn Collection 4",
    "0103214": "Autumn Finale",
}

KR_TOKEN_REPLACEMENTS: List[Tuple[str, str]] = [
    ("아크레시아", "Accretia"),
    ("벨라토", "Bellato"),
    ("코라", "Cora"),
    ("중급", "Intense"),
    ("고급", "Superior"),
    ("무기 수집", "Weapon Set"),
    ("무기", "Weapon"),
    ("방패", "Shield"),
    ("투구", "Helmet"),
    ("상의", "Upper"),
    ("하의", "Lower"),
    ("장갑", "Gauntlets"),
    ("신발", "Shoes"),
    ("망토", "Cloak"),
    ("반지", "Ring"),
    ("아뮬렛", "Amulet"),
    ("장신구", "Accessory"),
    ("액세서리", "Accessory"),
    ("방어구", "Armor"),
    ("수집", "Collection"),
    ("보상", "Reward"),
    ("이벤트", "Event"),
    ("스페셜", "Special"),
    ("프리미엄", "Premium"),
    ("레벨", "Lv"),
    ("강", ""),
]


def sanitize_ascii(text: str, fallback: str) -> str:
    cleaned = "".join(ch if 32 <= ord(ch) <= 126 else " " for ch in text)
    cleaned = re.sub(r"\s+", " ", cleaned).strip()
    return cleaned if cleaned else fallback


def parse_civil_race_mask(civil: str) -> int:
    s = civil.strip()
    if len(s) >= 5:
        mask = 0
        if s[0] == "1" or s[1] == "1":
            mask |= 0x01  # Bellato
        if s[2] == "1" or s[3] == "1":
            mask |= 0x02  # Cora
        if s[4] == "1":
            mask |= 0x04  # Accretia
        return mask if mask != 0 else 0x07
    return 0x07


def load_server_items(script_dir: Path) -> Dict[str, Tuple[int, int, int, int]]:
    """Return map: lower(item_code) -> (tableCode, itemIndex, itemGrade, raceMask)."""
    items: Dict[str, Tuple[int, int, int, int]] = {}
    if not script_dir.exists():
        raise FileNotFoundError(f"Server script dir not found: {script_dir}")

    # Case-insensitive lookup for filenames
    dir_entries = {p.name.lower(): p for p in script_dir.iterdir() if p.is_file()}
    for fname, tbl_code, grade_off, civil_off in SERVER_DAT_SPECS:
        fp = dir_entries.get(fname.lower())
        if fp is None:
            continue
        data = fp.read_bytes()
        if len(data) < 12:
            continue
        cnt, _cols, rsz = struct.unpack_from("<III", data, 0)
        for i in range(cnt):
            off = 12 + i * rsz
            if off + rsz > len(data):
                break
            dw_idx = struct.unpack_from("<I", data, off)[0]
            raw_code = data[off + 4 : off + 68].split(b"\x00", 1)[0].decode("latin1", "ignore").strip()
            if not raw_code:
                continue
            grade = 0
            if grade_off is not None and grade_off + 4 <= rsz:
                g = struct.unpack_from("<I", data, off + grade_off)[0]
                if g <= 11:
                    grade = int(g)
            race_mask = 0x07
            if civil_off is not None and civil_off + 8 <= rsz:
                civil = data[off + civil_off : off + civil_off + 64].split(b"\x00", 1)[0].decode("latin1", "ignore")
                race_mask = parse_civil_race_mask(civil)
            items[raw_code.lower()] = (tbl_code, int(dw_idx), grade, race_mask)
    return items


def translate_collection_name(code: str, kr: str, idx: int) -> Tuple[str, int]:
    """Produce crisp ASCII display name & inferred race mask from name_kr."""
    inferred_race = 0
    if "벨라토" in kr:
        inferred_race |= 0x01
    if "코라" in kr:
        inferred_race |= 0x02
    if "아크레시아" in kr:
        inferred_race |= 0x04

    if code in SPECIAL_EXACT_NAMES:
        return SPECIAL_EXACT_NAMES[code], inferred_race

    # Extract level / grade / upgrade metadata from trailing "(...)" if present
    lv_tag = ""
    grade_tag = ""
    m_paren = re.search(r"\(([^)]+)\)", kr)
    if m_paren:
        inner = m_paren.group(1)
        m_lv = re.search(r"(\d+)\s*레벨", inner)
        if m_lv:
            lv_tag = f"Lv{m_lv.group(1)}"
        parts = [p.strip() for p in inner.split("/")]
        for p in parts:
            if p in ("N", "B", "C", "D", "R", "S"):
                grade_tag = p
                break

    base = re.sub(r"\([^)]*\)", "", kr).strip()
    out = base
    for src, dst in KR_TOKEN_REPLACEMENTS:
        out = out.replace(src, dst)
    out = sanitize_ascii(out, f"Collection {code}")

    meta_bits = []
    if lv_tag:
        meta_bits.append(lv_tag)
    if grade_tag and grade_tag != "N":
        meta_bits.append(f"Type {grade_tag}")
    if meta_bits:
        out = f"{out} ({' '.join(meta_bits)})"
    if len(out) > 63:
        out = out[:63].rstrip()
    return out, inferred_race


def parse_upgrade_code(raw: str) -> Tuple[int, int]:
    """Parse RF 4.55 TTLL upgrade string -> (talicType, minUpgrade)."""
    s = raw.strip()
    if not s or s == "-1" or len(s) < 4:
        return TALIC_NONE, 0
    try:
        tt = int(s[:2], 10)
        ll = int(s[2:4], 10)
    except ValueError:
        return TALIC_NONE, 0
    if tt < 0 or tt >= 14 or ll < 0 or ll > 7:
        return TALIC_NONE, 0
    return tt, ll


class StringPool:
    """Deterministic deduplicated null-terminated ASCII string pool."""

    def __init__(self) -> None:
        self._buf = bytearray(b"\x00")
        self._offsets: Dict[str, int] = {"": 0}

    def add(self, text: str) -> int:
        s = sanitize_ascii(text, "")
        off = self._offsets.get(s)
        if off is not None:
            return off
        off = len(self._buf)
        self._buf.extend(s.encode("ascii"))
        self._buf.append(0)
        self._offsets[s] = off
        return off

    def raw_bytes(self) -> bytes:
        return bytes(self._buf)


def build_catalog(csv_path: Path, script_dir: Path) -> Tuple[bytes, dict]:
    server_items = load_server_items(script_dir)
    pool = StringPool()

    entry_blobs: List[bytes] = []
    active_count = 0
    resolved_active_slots = 0
    unresolved_active_slots = 0
    reward_resolved = 0

    with csv_path.open("r", encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))

    # Deterministic order by integer index
    rows.sort(key=lambda r: int(r["index"]))

    for r in rows:
        col_idx = int(r["index"])
        code_str = r["code"].strip()
        try:
            code_num = int(code_str, 10)
        except ValueError:
            code_num = col_idx
        is_active = r["use"].strip() == "1"
        category = int(r["category_id"])
        apply_race = int(r["apply_race"])
        period_type = int(r["period_type"])
        period_raw = r["period_raw"].strip()
        # CRITICAL: Ignore period_raw when period_type == -1 (Permanent)!
        if period_type == 0:
            try:
                period_sec = max(0, int(period_raw))
            except ValueError:
                period_sec = 0
        else:
            period_sec = 0

        reward_type = int(r["reward_type_id"])
        parity_summary = r["row_parity_summary"].strip()

        entry_flags = 0
        if is_active:
            entry_flags |= ENTRY_FLAG_ACTIVE
            active_count += 1
        if parity_summary == "HAS_MISMATCH":
            entry_flags |= ENTRY_FLAG_HAS_MISMATCH
        elif parity_summary == "HAS_MISSING":
            entry_flags |= ENTRY_FLAG_HAS_MISSING
        if col_idx == MISMATCH_0002500_IDX:
            entry_flags |= ENTRY_FLAG_MISMATCH_0002500

        display_name, inferred_race = translate_collection_name(code_str, r["name_kr"], col_idx)
        name_off = pool.add(display_name)

        # Reward item resolution
        reward_tbl = 0xFF
        reward_idx = 0xFFFF
        reward_name_off = 0
        rew_code = r["reward_item_code"].strip()
        if reward_type == 1 and rew_code:
            hit = server_items.get(rew_code.lower())
            if hit is not None:
                reward_tbl, reward_idx, _g, _rm = hit
                if is_active:
                    reward_resolved += 1
            rew_name = sanitize_ascii(r["reward_item_name_en"], rew_code)
            reward_name_off = pool.add(rew_name)

        # Effects (up to 3) -> converted to native server float unit
        effects_packed: List[bytes] = []
        eff_count = 0
        for i in range(1, 4):
            ec_raw = r[f"effect{i}_code"].strip()
            if not ec_raw:
                continue
            ec = int(ec_raw)
            if ec == 999 or ec < 0:
                continue
            val_csv = float(r[f"effect{i}_value"])
            eflags = 0
            if ec in PERCENT_EFFECT_CODES:
                eflags |= EFF_FLAG_PERCENT_DISPLAY
            if ec in PLUS_PCT_POINT_CODES:
                eflags |= EFF_FLAG_PLUS_PCT_POINTS
                val_native = val_csv
            elif ec in PERCENT_EFFECT_CODES:
                # CSV stores percentage points (x100); server Rate/Have uses fractions!
                val_native = val_csv / 100.0
            else:
                val_native = val_csv
            if ec == 57:
                eflags |= EFF_FLAG_PARTIAL_MAU_415
            effects_packed.append(struct.pack("<HBBf", ec, eflags, 0, val_native))
            eff_count += 1
        while len(effects_packed) < 3:
            effects_packed.append(struct.pack("<HBBf", 0, 0, 0, 0.0))

        # Slots (up to 6) -> pre-resolved (tableCode, itemIndex, itemGrade)
        slots_packed: List[bytes] = []
        slot_count = 0
        slot_race_intersection = 0x07
        for s in range(1, 7):
            ic = r[f"item{s}_code"].strip()
            if not ic:
                continue
            talic_type, min_upg = parse_upgrade_code(r[f"item{s}_upgrade"])
            raw_tier = r[f"item{s}_count"].strip()
            try:
                t_val = int(raw_tier)
                tier = t_val if 1 <= t_val <= 6 else 0
            except ValueError:
                tier = 0
            s_parity = r[f"item{s}_parity"].strip()
            s_flags = 0
            tbl = 0xFF
            idx = 0xFFFF
            grade = 0
            hit = server_items.get(ic.lower())
            if hit is not None:
                tbl, idx, grade, item_rm = hit
                s_flags |= SLOT_FLAG_VALID_415
                slot_race_intersection &= item_rm
                if is_active:
                    resolved_active_slots += 1
            else:
                if is_active:
                    unresolved_active_slots += 1
            if s_parity == "MISMATCH/COLLISION":
                s_flags |= SLOT_FLAG_MISMATCH
            item_name = sanitize_ascii(r[f"item{s}_name_en"], ic)
            if not item_name:
                item_name = ic
            item_name_off = pool.add(item_name)
            slots_packed.append(
                struct.pack("<BBHBBBBI", tbl, talic_type, idx, min_upg, tier, grade, s_flags, item_name_off)
            )
            slot_count += 1
        while len(slots_packed) < 6:
            slots_packed.append(struct.pack("<BBHBBBBI", 0xFF, TALIC_NONE, 0xFFFF, 0, 0, 0, 0, 0))

        # Determine display/filter raceMask
        if inferred_race != 0:
            race_mask = inferred_race
        elif slot_count > 0 and slot_race_intersection != 0:
            race_mask = slot_race_intersection
        else:
            race_mask = 0x07

        head = struct.pack(
            "<HIBBBBbBIBHBIIBB",
            col_idx,
            code_num,
            category & 0xFF,
            apply_race & 0xFF,
            race_mask & 0xFF,
            entry_flags & 0xFF,
            period_type,
            reward_type & 0xFF,
            period_sec,
            reward_tbl & 0xFF,
            reward_idx & 0xFFFF,
            slot_count & 0xFF,
            name_off,
            reward_name_off,
            eff_count & 0xFF,
            0,
        )
        entry_blob = head + b"".join(effects_packed) + b"".join(slots_packed)
        assert len(entry_blob) == 126, f"Unexpected entry size {len(entry_blob)}"
        entry_blobs.append(entry_blob)

    entries_payload = b"".join(entry_blobs)
    pool_bytes = pool.raw_bytes()
    str_pool_offset = 32 + len(entries_payload)
    body = entries_payload + pool_bytes
    crc = zlib.crc32(body) & 0xFFFFFFFF

    file_header = struct.pack(
        "<4sHHIIIIII",
        CATALOG_MAGIC,
        CATALOG_VERSION,
        0,
        crc,
        len(entry_blobs),
        active_count,
        str_pool_offset,
        len(pool_bytes),
        0,
    )
    assert len(file_header) == 32
    full_bytes = file_header + body

    stats = {
        "total_entries": len(entry_blobs),
        "active_entries": active_count,
        "resolved_active_slots": resolved_active_slots,
        "unresolved_active_slots": unresolved_active_slots,
        "active_rewards_resolved": reward_resolved,
        "string_pool_bytes": len(pool_bytes),
        "total_bytes": len(full_bytes),
        "crc32": f"0x{crc:08X}",
        "sha256": hashlib.sha256(full_bytes).hexdigest(),
    }
    return full_bytes, stats


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description="Build deterministic ItemCollection.bin catalog")
    parser.add_argument(
        "--csv",
        type=Path,
        default=repo_root / "Docs" / "RF455_ITEM_COLLECTION_CODEX_FULL.csv",
    )
    parser.add_argument(
        "--script-dir",
        type=Path,
        default=repo_root / "RFO_AoP_415" / "Server" / "Zoneserver" / "RF_Bin" / "script",
    )
    parser.add_argument(
        "--server-out",
        type=Path,
        default=repo_root / "SynaptixGuard" / "content" / "server" / "Synaptix" / "Data" / "ItemCollection.bin",
    )
    parser.add_argument(
        "--client-out",
        type=Path,
        default=repo_root / "SynaptixGuard" / "content" / "client" / "Synaptix" / "Data" / "ItemCollection.bin",
    )
    args = parser.parse_args()

    blob, stats = build_catalog(args.csv, args.script_dir)
    if len(blob) > 1024 * 1024:
        print(f"[ERROR] Catalog size {len(blob)} exceeds 1 MiB ceiling!", file=sys.stderr)
        return 1
    if stats["unresolved_active_slots"] != 0:
        print(f"[ERROR] Unresolved active slots: {stats['unresolved_active_slots']}", file=sys.stderr)
        return 1

    for out_path in (args.server_out, args.client_out):
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_bytes(blob)

    print("[ItemCollectionCatalog] Build OK:")
    for k, v in stats.items():
        print(f"  {k}: {v}")
    print(f"  server_out: {args.server_out}")
    print(f"  client_out: {args.client_out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
