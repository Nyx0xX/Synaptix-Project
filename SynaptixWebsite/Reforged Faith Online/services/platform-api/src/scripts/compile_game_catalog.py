"""Compile RF Online 4.15 game catalog JSON files and item sprites from live binary EDF/SPR/DAT sources."""

from __future__ import annotations

import io
import json
import os
import re
import struct
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

try:
    import openpyxl  # type: ignore
except ImportError:
    openpyxl = None

MATERIALS_ROOT = Path(
    r"D:\Coding Zone\Synaptix_Project\Materials\Parser_GU_Clean_English_Fixed_2019\gu_in"
)
CLASS_XLSX_PATH = MATERIALS_ROOT / "Character.edf" / "Class.xlsx"
ITEM_EDF_DIR = MATERIALS_ROOT / "Item.edf"
REFERENCE_ITEM_MAP_PATH = Path(
    r"D:\RF CONTINUUM\Website\rf-lumerion-api\itemMap_output.json"
)

CLIENT_DATATABLE_DIR = Path(
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable"
)
CLIENT_ITEM_EDF = CLIENT_DATATABLE_DIR / "Item.edf"
CLIENT_NDITEM_EDF = CLIENT_DATATABLE_DIR / "en-ph" / "NDItem.edf"
CLIENT_ITEM_SPR = Path(
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\item.spr"
)
SYNAPTIX_STUDIO_ITEM_SHEETS_DIR = Path(
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Sprite\output\item_sheets"
)
SYNAPTIX_STUDIO_MANIFEST = SYNAPTIX_STUDIO_ITEM_SHEETS_DIR / "manifest.json"
SERVER_SCRIPT_DIR = Path(
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\script"
)

WEBSITE_ROOT = Path(__file__).resolve().parents[4]
CATALOG_DIR = WEBSITE_ROOT / "services" / "platform-api" / "data" / "catalog"
SPRITE_OUTPUT_DIR = (
    WEBSITE_ROOT / "applications" / "web-platform" / "public" / "assets" / "item-sprites"
)
TALIC_OUTPUT_DIR = (
    WEBSITE_ROOT / "applications" / "web-platform" / "public" / "assets" / "talics"
)

EDF_MAGIC = b"RF Online by OdinTeam s(^O^)z"

# (f1_block_key, rf_world_tbl_code, prefix, server_dat_stem)
F1_TABLE_SPECS: list[tuple[int, int, str, str]] = [
    (0, 14, "if", "FaceItem"),
    (1, 0, "iu", "UpperItem"),
    (2, 1, "il", "LowerItem"),
    (3, 2, "ig", "GauntletItem"),
    (4, 3, "is", "ShoeItem"),
    (5, 4, "ih", "HelmetItem"),
    (6, 6, "iw", "WeaponItem"),
    (7, 5, "id", "ShieldItem"),
    (8, 7, "ik", "cloaKItem"),
    (9, 8, "ii", "RingItem"),
    (10, 9, "ia", "AmuletItem"),
    (11, 10, "ib", "BulletItem"),
    (12, 11, "im", "MakeToolItem"),
    (13, 13, "ip", "PotionItem"),
    (14, 12, "ie", "bagItem"),
    (15, 16, "it", "baTteryItem"),
    (16, 17, "io", "OreItem"),
    (17, 18, "ir", "ResourceItem"),
    (18, 15, "ic", "ForceItem"),
    (19, 19, "in", "UnitKeyItem"),
    (20, 20, "iy", "BootyItem"),
    (21, 21, "iz", "MapItem"),
    (22, 22, "iq", "TOWNItem"),
    (23, 23, "ix", "BattleDungeonItem"),
    (24, 24, "ij", "AnimusItem"),
    (25, 25, "gt", "GuardTowerItem"),
    (26, 26, "tr", "TrapItem"),
    (27, 27, "sk", "SiegeKitItem"),
    (28, 28, "ti", "TicketItem"),
    (29, 29, "ev", "EventItem"),
    (30, 30, "re", "RecoveryItem"),
    (31, 31, "bx", "BoxItem"),
    (32, 32, "fi", "FireCracker"),
    (33, 33, "un", "UnmannedMiner"),
    (34, 34, "rd", "RadarItem"),
    (35, 35, "lk", "NPCLinkItem"),
    (36, 36, "cu", "CouponItem"),
]

CATEGORY_PREFIX_MAP: dict[str, int] = {
    prefix: tbl_code for _, tbl_code, prefix, _ in F1_TABLE_SPECS
}

RACE_NAME_MAP: dict[int, str] = {
    0: "Bellato",
    1: "Cora",
    2: "Accretia",
}

RF_MAPS: dict[int, str] = {
    0: "Bellato HQ",
    1: "Cora HQ",
    2: "Crag Mine Field",
    3: "Accretia HQ",
    4: "Solus",
    5: "Anacaade",
    6: "Haram",
    7: "Numerus",
    8: "Armory 213",
    9: "Armory 117",
    10: "Ether of Heaven",
    11: "Sette Desert",
    12: "Cauldron Volcanic",
    13: "Elan Plateau",
    14: "Battle Dungeon",
    15: "Cartella Ship",
    16: "Battle Dungeon",
    17: "Accretia Guildroom",
    18: "Bellato Guildroom",
    19: "Cora Guildroom",
    20: "Accretia Guildroom",
    21: "Bellato Guildroom",
    22: "Cora Guildroom",
    23: "Hora Dark Hall",
    24: "Outcast's Land",
    25: "Beast's Mountain",
    26: "Cartella Bionic Laboratory",
    27: "Hidden Land of Elf",
    28: "Chaos Hole",
    29: "Cartella Bionic Laboratory 2nd",
    30: "Instant Dungeon",
    31: "Destroyed Novajan's Fortress",
    32: "Beasts' Earth",
    33: "Belphegor Holy Land",
    34: "Historic Elven Site",
    35: "Garden of Heaven",
    36: "Immortal Tower",
    37: "Time Paused Forest",
    38: "Hill of the Deceased",
    39: "Outcasts' Castle",
    40: "Cemetery of Ancient People",
    41: "Insect's Maze",
    42: "Beast's Maze",
    43: "Mutation's Maze",
    44: "Novajan's Maze",
    45: "Shell's Maze",
    46: "Plant's Maze",
    47: "Light's Exit",
    48: "Darkness Exit",
    49: "Central Maze",
    50: "Bellato Land's",
    51: "Cartella Bio-Labor B3",
    52: "Caravan's Space-time",
    53: "Elite Training School",
    54: "Land Of Ancient Elf's",
    55: "Feisil Sectia Land",
    56: "Beast's Earth (B)",
    57: "Beast's Earth (C)",
    58: "Beast's Earth (A)",
    59: "Station Dome",
}

SPRITE_SHEET_MAP: list[dict[str, Any]] = [
    {"category": 0, "url": "/assets/item-sprites/item-1-15.png", "columns": 32, "iconSize": 64},
    {"category": 1, "url": "/assets/item-sprites/item-1-16.png", "columns": 32, "iconSize": 64},
    {"category": 2, "url": "/assets/item-sprites/item-1-17.png", "columns": 32, "iconSize": 64},
    {"category": 3, "url": "/assets/item-sprites/item-1-18.png", "columns": 32, "iconSize": 64},
    {"category": 4, "url": "/assets/item-sprites/item-1-14.png", "columns": 32, "iconSize": 64},
    {"category": 5, "url": "/assets/item-sprites/item-1-19.png", "columns": 8, "iconSize": 64},
    {"category": 6, "url": "/assets/item-sprites/item-1-1.png", "columns": 32, "iconSize": 64},
    {"category": 7, "url": "/assets/item-sprites/item-1-20.png", "columns": 32, "iconSize": 64},
    {"category": 8, "url": "/assets/item-sprites/item-1-20.png", "columns": 32, "iconSize": 64},
    {"category": 9, "url": "/assets/item-sprites/item-1-20.png", "columns": 32, "iconSize": 64},
    {"category": 10, "url": "/assets/item-sprites/item-1-5.png", "columns": 16, "iconSize": 64},
    {"category": 11, "url": "/assets/item-sprites/item-1-10.png", "columns": 4, "iconSize": 64},
    {"category": 12, "url": "/assets/item-sprites/item-1-7.png", "columns": 2, "iconSize": 64},
    {"category": 13, "url": "/assets/item-sprites/item-1-6.png", "columns": 32, "iconSize": 64},
    {"category": 14, "url": "/assets/item-sprites/item-1-14.png", "columns": 32, "iconSize": 64},
    {"category": 15, "url": "/assets/item-sprites/item-1-4.png", "columns": 16, "iconSize": 64},
    {"category": 16, "url": "/assets/item-sprites/item-1-11.png", "columns": 4, "iconSize": 64},
    {"category": 17, "url": "/assets/item-sprites/item-1-8.png", "columns": 8, "iconSize": 64},
    {"category": 18, "url": "/assets/item-sprites/item-1-9.png", "columns": 16, "iconSize": 64},
    {"category": 19, "url": "/assets/item-sprites/item-1-12.png", "columns": 4, "iconSize": 64},
    {
        "category": 20,
        "url": "/assets/item-sprites/item-1-13.png",
        "columns": 32,
        "iconSize": 64,
        "iconIndexRange": {"start": 0, "end": 1023},
    },
    {
        "category": 20,
        "url": "/assets/item-sprites/item-1-38.png",
        "columns": 32,
        "iconSize": 64,
        "iconIndexRange": {"start": 1024, "end": 2047},
    },
    {
        "category": 20,
        "url": "/assets/item-sprites/item-1-39.png",
        "columns": 32,
        "iconSize": 64,
        "iconIndexRange": {"start": 2048, "end": 3071},
    },
    {
        # 40th live sprite sheet (0-based index 39 -> item-1-40.png)
        "category": 20,
        "url": "/assets/item-sprites/item-1-40.png",
        "columns": 32,
        "iconSize": 64,
        "iconIndexRange": {"start": 3072, "end": 4095},
    },
    {"category": 21, "url": "/assets/item-sprites/item-1-21.png", "columns": 2, "iconSize": 64},
    {"category": 22, "url": "/assets/item-sprites/item-1-22.png", "columns": 8, "iconSize": 64},
    {"category": 23, "url": "/assets/item-sprites/item-1-23.png", "columns": 4, "iconSize": 64},
    {"category": 24, "url": "/assets/item-sprites/item-1-24.png", "columns": 4, "iconSize": 64},
    {"category": 25, "url": "/assets/item-sprites/item-1-26.png", "columns": 4, "iconSize": 64},
    {"category": 26, "url": "/assets/item-sprites/item-1-30.png", "columns": 4, "iconSize": 64},
    {"category": 27, "url": "/assets/item-sprites/item-1-31.png", "columns": 32, "iconSize": 64},
    {"category": 28, "url": "/assets/item-sprites/item-1-32.png", "columns": 2, "iconSize": 64},
    {"category": 29, "url": "/assets/item-sprites/item-1-6.png", "columns": 32, "iconSize": 64},
    {"category": 30, "url": "/assets/item-sprites/item-1-6.png", "columns": 32, "iconSize": 64},
    {"category": 31, "url": "/assets/item-sprites/item-1-6.png", "columns": 32, "iconSize": 64},
    {"category": 32, "url": "/assets/item-sprites/item-1-6.png", "columns": 32, "iconSize": 64},
    {"category": 33, "url": "/assets/item-sprites/item-1-34.png", "columns": 4, "iconSize": 64},
    {"category": 34, "url": "/assets/item-sprites/item-1-35.png", "columns": 2, "iconSize": 64},
    {"category": 35, "url": "/assets/item-sprites/item-1-36.png", "columns": 16, "iconSize": 64},
    {"category": 36, "url": "/assets/item-sprites/item-1-38.png", "columns": 32, "iconSize": 64},
]

_CODE_NIBBLE: tuple[int, ...] = (
    4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0,
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
)


def decrypt_edf(path: Path) -> bytes:
    """Decrypt an OdinTeam AoP 4.15 `.edf` file using the PlusMinus cipher."""
    data = path.read_bytes()
    if len(data) < 289 or data[: len(EDF_MAGIC)] != EDF_MAGIC:
        raise RuntimeError(f"Invalid EDF header in {path}")
    size = struct.unpack_from("<I", data, 29)[0]
    raw_key = list(data[33 + size : 33 + size + 256])
    k = [
        ((b - (1 << ((i + 1) % 8))) & 0xFF)
        if i % 2 == 0
        else ((b + (1 << ((i + 1) % 8))) & 0xFF)
        for i, b in enumerate(raw_key)
    ]
    k.reverse()
    for i in range(0, 256, 2):
        k[i], k[i + 1] = k[i + 1], k[i]

    arr = np.frombuffer(data, dtype=np.uint8, count=size, offset=33).copy()
    k_arr = np.array(k, dtype=np.uint8)[(np.arange(size, dtype=np.uint32) + 1) & 0xFF]
    arr[0::2] = (arr[0::2].astype(np.int16) - k_arr[0::2].astype(np.int16)) & 0xFF
    arr[1::2] = (arr[1::2].astype(np.int16) + k_arr[1::2].astype(np.int16)) & 0xFF
    return arr.tobytes()


def decode_clcode(prefix: str, raw4: bytes) -> str:
    """Decode a 4-byte binary clcode into an RF item code (e.g. iwkna01)."""
    if len(raw4) != 4 or len(prefix) != 2:
        return ""
    o = [raw4[3], raw4[2], raw4[1], raw4[0]]
    p0 = ord(prefix[0].lower()) - ord("a")
    if p0 < 0 or p0 >= 26:
        return ""
    base = 16 * _CODE_NIBBLE[p0]
    for k in (3, 2, 1, 0):
        letters: list[str] = []
        digit: int | None = None
        ok = True
        for i in range(4):
            v = o[0] - base if i == 0 else o[i]
            if v < 0:
                ok = False
                break
            if i < k:
                if v >= 26:
                    ok = False
                    break
                letters.append(chr(ord("a") + v))
            elif i == k:
                if v > 0x99 or (v & 0xF) > 9:
                    ok = False
                    break
                digit = v
            elif v != 0:
                ok = False
                break
        if ok and digit is not None:
            return f"{prefix}{''.join(letters)}{digit:02x}"
    return ""


def parse_item_edf_f1_blocks(buf: bytes) -> dict[int, tuple[int, int, bytes]]:
    """Parse `[u16 0xF1nn][u32 len][u32 self_off][u32 count][u32 rsz][rows]` blocks."""
    blocks: dict[int, tuple[int, int, bytes]] = {}
    off = 0
    while off + 10 <= len(buf):
        tag, blen, _self_off = struct.unpack_from("<HII", buf, off)
        if (tag & 0xFF00) != 0xF100:
            break
        body = buf[off + 10 : off + 10 + blen]
        if len(body) >= 8:
            cnt, rsz = struct.unpack_from("<II", body, 0)
            blocks[tag & 0xFF] = (cnt, rsz, body[8:])
        off += 10 + blen
    return blocks


def parse_nditem_names(buf: bytes, max_blocks: int = 46) -> dict[int, list[str]]:
    """Parse `[u32 count][count * 64-byte string]` name tables from NDItem.edf."""
    nd_names: dict[int, list[str]] = {}
    off = 0
    for block_idx in range(max_blocks):
        if off + 4 > len(buf):
            break
        cnt = struct.unpack_from("<I", buf, off)[0]
        if off + 4 + cnt * 64 > len(buf):
            break
        off += 4
        names: list[str] = []
        for _ in range(cnt):
            raw = buf[off : off + 64]
            off += 64
            names.append(raw.split(b"\x00", 1)[0].decode("cp1252", errors="replace").strip())
        nd_names[block_idx] = names
    return nd_names


def read_server_dat_codes(dat_path: Path) -> list[str]:
    """Read plain item codes from a server `[count][ncols][row_size][rows]` .dat file."""
    if not dat_path.is_file():
        return []
    data = dat_path.read_bytes()
    if len(data) < 12:
        return []
    cnt, _ncols, rsz = struct.unpack_from("<III", data, 0)
    rows = data[12:]
    codes: list[str] = []
    for i in range(cnt):
        row = rows[i * rsz : (i + 1) * rsz]
        if len(row) < 68:
            codes.append("")
            continue
        codes.append(row[4:68].split(b"\x00", 1)[0].decode("cp1252", errors="replace").strip())
    return codes


def read_server_str_names(str_path: Path) -> list[str]:
    """Read item display names from a server `*_str.dat` file."""
    if not str_path.is_file():
        return []
    data = str_path.read_bytes()
    if len(data) < 12:
        return []
    cnt, _ncols, rsz = struct.unpack_from("<III", data, 0)
    rows = data[12:]
    names: list[str] = []
    for i in range(cnt):
        row = rows[i * rsz : (i + 1) * rsz]
        if len(row) < 132:
            names.append("")
            continue
        names.append(
            row[68:132].split(b"\x00", 1)[0].decode("cp1252", errors="replace").strip()
        )
    return names


def _col_ref_to_index(ref: str) -> int:
    letters = "".join(ch for ch in ref if ch.isalpha())
    idx = 0
    for ch in letters:
        idx = idx * 26 + (ord(ch.upper()) - ord("A") + 1)
    return idx - 1


def _read_xlsx_sheet_pure(xlsx_path: Path, sheet_index: int = 0) -> list[list[Any]]:
    """Pure-Python fallback XLSX reader using zipfile + xml.etree.ElementTree."""
    ns = {"s": "http://schemas.openxmlformats.org/spreadsheetml/2006/main"}
    with zipfile.ZipFile(xlsx_path, "r") as zf:
        shared_strings: list[str] = []
        if "xl/sharedStrings.xml" in zf.namelist():
            root = ET.fromstring(zf.read("xl/sharedStrings.xml"))
            for si in root.findall("s:si", ns):
                parts = [t.text or "" for t in si.findall(".//s:t", ns)]
                shared_strings.append("".join(parts))

        sheet_files = sorted(
            name for name in zf.namelist() if re.match(r"xl/worksheets/sheet\d+\.xml$", name)
        )
        if sheet_index >= len(sheet_files):
            return []

        ws_root = ET.fromstring(zf.read(sheet_files[sheet_index]))
        rows: list[list[Any]] = []
        for row_el in ws_root.findall(".//s:sheetData/s:row", ns):
            row_vals: list[Any] = []
            for c_el in row_el.findall("s:c", ns):
                ref = c_el.attrib.get("r", "")
                col_idx = _col_ref_to_index(ref) if ref else len(row_vals)
                while len(row_vals) <= col_idx:
                    row_vals.append(None)
                c_type = c_el.attrib.get("t", "")
                v_el = c_el.find("s:v", ns)
                if v_el is None or v_el.text is None:
                    is_el = c_el.find("s:is/s:t", ns)
                    row_vals[col_idx] = is_el.text if is_el is not None else None
                    continue
                raw = v_el.text
                if c_type == "s":
                    row_vals[col_idx] = shared_strings[int(raw)]
                elif c_type in ("str", "inlineStr", "b"):
                    row_vals[col_idx] = raw
                else:
                    try:
                        row_vals[col_idx] = int(raw) if "." not in raw else float(raw)
                    except ValueError:
                        row_vals[col_idx] = raw
            rows.append(row_vals)
        return rows


def read_sheet_rows(xlsx_path: Path, preferred_sheet: str | None = None) -> list[list[Any]]:
    """Read rows from an XLSX sheet in read-only mode."""
    if openpyxl is not None:
        wb = openpyxl.load_workbook(xlsx_path, read_only=True, data_only=True)
        try:
            sheet_name = wb.sheetnames[0]
            if preferred_sheet:
                for name in wb.sheetnames:
                    if preferred_sheet.lower() in name.lower():
                        sheet_name = name
                        break
            ws = wb[sheet_name]
            return [list(r) for r in ws.iter_rows(values_only=True)]
        finally:
            wb.close()
    return _read_xlsx_sheet_pure(xlsx_path, 0)


def _safe_int(value: Any, default: int = 0) -> int:
    if value is None or value == "":
        return default
    try:
        return int(float(value))
    except (TypeError, ValueError):
        return default


def _safe_str(value: Any, default: str = "") -> str:
    if value is None:
        return default
    text = str(value).strip()
    return default if text in ("-1", "None") else text


def compile_classes() -> dict[str, dict[str, Any]]:
    """Parse Class.xlsx and merge live Server Class.dat / Class_str.dat."""
    classes: dict[str, dict[str, Any]] = {}

    if CLASS_XLSX_PATH.is_file():
        rows = read_sheet_rows(CLASS_XLSX_PATH, preferred_sheet="Class")
        if len(rows) >= 3:
            headers = [str(h).strip() if h is not None else "" for h in rows[1]]
            col_idx = {h: i for i, h in enumerate(headers) if h}
            code_i = col_idx["Code"]
            race_i = col_idx["Race"]
            grade_i = col_idx["Grade"]
            kor_i = col_idx.get("KorName", -1)
            eng_i = col_idx.get("EngName", -1)

            for row in rows[2:]:
                if code_i >= len(row):
                    continue
                code = _safe_str(row[code_i])
                if not code:
                    continue
                kor_name = _safe_str(row[kor_i]) if 0 <= kor_i < len(row) else ""
                eng_name = _safe_str(row[eng_i]) if 0 <= eng_i < len(row) else ""
                display_name = kor_name or (eng_name.title() if eng_name else code)
                race_num = _safe_int(row[race_i] if race_i < len(row) else 0, 0)
                tier = _safe_int(row[grade_i] if grade_i < len(row) else 0, 0)
                classes[code] = {
                    "code": code,
                    "name": display_name,
                    "race": RACE_NAME_MAP.get(race_num, f"Race-{race_num}"),
                    "tier": tier,
                }

    class_dat = SERVER_SCRIPT_DIR / "Class.dat"
    class_str_dat = SERVER_SCRIPT_DIR / "Class_str.dat"
    if class_dat.is_file() and class_str_dat.is_file():
        data = class_dat.read_bytes()
        sdata = class_str_dat.read_bytes()
        cnt, _nc, rsz = struct.unpack_from("<III", data, 0)
        scnt, _snc, srsz = struct.unpack_from("<III", sdata, 0)
        rows = data[12:]
        srows = sdata[12:]
        for i in range(cnt):
            row = rows[i * rsz : (i + 1) * rsz]
            code = row[4:68].split(b"\x00", 1)[0].decode("cp1252", errors="replace").strip()
            if not code or (code in classes and classes[code].get("name", code) != code):
                continue
            name = code
            if i < scnt:
                srow = srows[i * srsz : (i + 1) * srsz]
                raw_name = (
                    srow[68:132].split(b"\x00", 1)[0].decode("cp1252", errors="replace").strip()
                )
                if raw_name and raw_name != "-1":
                    name = raw_name
            first = code[0].upper()
            race_name = (
                "Bellato" if first == "B" else "Cora" if first == "C" else "Accretia"
            )
            tier = int(code[3]) if len(code) >= 4 and code[3].isdigit() else 0
            classes[code] = {
                "code": code,
                "name": name,
                "race": race_name,
                "tier": tier,
            }

    return classes


def _decode_civil_bits(civil_bytes: bytes) -> str:
    if len(civil_bytes) < 4:
        return "11111"
    # RF AoP stores 5 race flags inside the 4-byte stb or 5 nibbles; keep clean 0/1 flags
    bits = "".join("1" if b else "0" for b in civil_bytes[:4])
    return bits + ("1" if (civil_bytes[2] or civil_bytes[3]) else "0")


def validate_item_edf_415(blocks: dict[int, tuple[int, int, bytes]]) -> None:
    """Guard against silently misreading RF Online 4.55 / incompatible Item.edf layouts."""
    expected_min_blocks = len(F1_TABLE_SPECS)  # 37 tables (0..36) in AoP 4.15
    if len(blocks) < expected_min_blocks:
        raise RuntimeError(
            f"Incompatible Item.edf format: expected >= {expected_min_blocks} F1 blocks (AoP 4.15), "
            f"found {len(blocks)}. Refusing to parse to avoid 4.55 offset corruption."
        )
    # In AoP 4.15, Armor/Weapon blocks (F1 keys 1..10) carry level@168 and grade@152.
    # 4.55 / mismatched layouts shift row sizes drastically outside the 170..1024-byte range.
    for equip_key in range(1, 11):
        blk = blocks.get(equip_key)
        if blk is None:
            raise RuntimeError(
                f"Incompatible Item.edf format: missing AoP 4.15 equipment block 0xF1{equip_key:02X}."
            )
        cnt, rsz, rows = blk
        if rsz < 170 or rsz > 1024:
            raise RuntimeError(
                f"Incompatible Item.edf format in block 0xF1{equip_key:02X}: row size {rsz} bytes "
                f"is outside AoP 4.15 bounds (170..1024). Detected possible 4.55 / custom layout."
            )
        if len(rows) < cnt * rsz:
            raise RuntimeError(
                f"Truncated Item.edf block 0xF1{equip_key:02X}: expected {cnt * rsz} bytes, got {len(rows)}."
            )


def compile_items_from_binary() -> dict[str, dict[str, Any]]:
    """Sync all 37 item tables directly from live Client Item.edf + NDItem.edf + Server *.dat."""
    item_buf = decrypt_edf(CLIENT_ITEM_EDF)
    blocks = parse_item_edf_f1_blocks(item_buf)
    validate_item_edf_415(blocks)

    nd_names: dict[int, list[str]] = {}
    if CLIENT_NDITEM_EDF.is_file():
        nd_buf = decrypt_edf(CLIENT_NDITEM_EDF)
        nd_names = parse_nditem_names(nd_buf, len(blocks))

    items: dict[str, dict[str, Any]] = {}
    for f1_key, tbl_code, prefix, dat_stem in F1_TABLE_SPECS:
        block = blocks.get(f1_key)
        if not block:
            continue
        cnt, rsz, rows = block
        nd_list = nd_names.get(f1_key, [])
        srv_codes = read_server_dat_codes(SERVER_SCRIPT_DIR / f"{dat_stem}.dat")
        srv_names = read_server_str_names(SERVER_SCRIPT_DIR / f"{dat_stem}_str.dat")

        for idx in range(cnt):
            row = rows[idx * rsz : (idx + 1) * rsz]
            if len(row) < 84:
                continue

            code = srv_codes[idx] if idx < len(srv_codes) and srv_codes[idx] else ""
            if not code:
                code = decode_clcode(prefix, row[4:8]) or f"{prefix}_{idx}"

            name = nd_list[idx] if idx < len(nd_list) and nd_list[idx] else ""
            if not name and idx < len(srv_names) and srv_names[idx]:
                name = srv_names[idx]
            if not name:
                name = code

            model_u32 = struct.unpack_from("<I", row, 72)[0]
            icon_i32 = struct.unpack_from("<i", row, 76)[0]
            icon_index = max(0, icon_i32)

            level = 0
            if 1 <= f1_key <= 10 and len(row) >= 169:
                lv_byte = row[168]
                if 0 < lv_byte <= 99:
                    level = lv_byte

            grade: int | None = None
            if 1 <= f1_key <= 10 and len(row) >= 156:
                raw_grade = struct.unpack_from("<I", row, 152)[0]
                if 0 <= raw_grade <= 11:
                    grade = int(raw_grade)

            unique_id = (tbl_code << 16) | idx
            item_entry: dict[str, Any] = {
                "id": unique_id,
                "code": code,
                "name": name,
                "category": tbl_code,
                "iconIndex": icon_index,
                "level": level,
                "raceCode": _decode_civil_bits(row[80:84]),
                "modelCode": f"{model_u32:08x}",
            }
            if grade is not None:
                item_entry["grade"] = grade
            items[str(unique_id)] = item_entry

    return items


def _load_studio_manifest() -> tuple[int, dict[int, dict[str, Any]]] | None:
    """Load Synaptix Studio pre-extracted item_sheets/manifest.json if available."""
    if not SYNAPTIX_STUDIO_MANIFEST.is_file():
        return None
    try:
        raw = json.loads(SYNAPTIX_STUDIO_MANIFEST.read_text(encoding="utf-8"))
        cell_size = int(raw.get("cell_size", 64))
        sheets: dict[int, dict[str, Any]] = {}
        for entry in raw.get("sheets", []):
            sheet_idx = int(entry["sheet"])
            png_path = SYNAPTIX_STUDIO_ITEM_SHEETS_DIR / str(entry["file"])
            if not png_path.is_file():
                return None
            sheets[sheet_idx] = {**entry, "_path": png_path}
        if not sheets:
            return None
        return cell_size, sheets
    except (OSError, ValueError, KeyError, TypeError):
        return None


def extract_item_sprites(force: bool = False) -> tuple[int, str]:
    """Sync sprite sheets from Synaptix Studio item_sheets (preferred) or decode live item.spr."""
    SPRITE_OUTPUT_DIR.mkdir(parents=True, exist_ok=True)

    studio = _load_studio_manifest()
    if studio is not None:
        _cell_size, sheets = studio
        synced = 0
        for sheet_idx in sorted(sheets):
            src_path: Path = sheets[sheet_idx]["_path"]
            out_path = SPRITE_OUTPUT_DIR / f"item-1-{sheet_idx + 1}.png"
            if (
                force
                or not out_path.is_file()
                or src_path.stat().st_mtime > out_path.stat().st_mtime
            ):
                with Image.open(src_path) as img:
                    img.convert("RGBA").save(out_path, format="PNG", compress_level=6)
            synced += 1
        return synced, f"Synaptix Studio item_sheets ({SYNAPTIX_STUDIO_ITEM_SHEETS_DIR})"

    if not CLIENT_ITEM_SPR.is_file():
        print(f"Client item.spr not found at {CLIENT_ITEM_SPR}; skipping sprite extraction.")
        return 0, "none"

    spr = CLIENT_ITEM_SPR.read_bytes()
    off = 8
    num_images = struct.unpack_from("<L", spr, off)[0]
    off += 4

    written = 0
    for idx in range(num_images):
        dt = spr[off : off + 4].decode("ascii", errors="ignore").strip("\x00")
        off += 4
        _wrf, _hrf, aw, ah, ds = struct.unpack_from("<5L", spr, off)
        off += 20
        raw = spr[off : off + ds]
        off += ds

        fourcc = dt.encode("ascii").ljust(4, b"\x00")[:4]
        dds_hdr = struct.pack(
            "<4s7I44s8I5I",
            b"DDS ",
            124,
            0x00081007,
            ah,
            aw,
            len(raw),
            0,
            0,
            b"\x00" * 44,
            32,
            0x4,
            int.from_bytes(fourcc, "little"),
            0,
            0,
            0,
            0,
            0,
            0x1000,
            0,
            0,
            0,
            0,
        )
        img = Image.open(io.BytesIO(dds_hdr + raw)).convert("RGBA")
        out_path = SPRITE_OUTPUT_DIR / f"item-1-{idx + 1}.png"
        img.save(out_path, format="PNG", compress_level=6)
        written += 1

    return written, f"Client item.spr ({CLIENT_ITEM_SPR})"


def extract_talic_icons() -> int:
    """Crop the 14 native Talic icons (iconIndex 21..34) from sheet 8 (item-1-9.png) into 64x64 RGBA PNGs."""
    studio = _load_studio_manifest()
    tile_size = 64
    cols = 16
    if studio is not None and 8 in studio[1]:
        tile_size = studio[0]
        cols = int(studio[1][8].get("cols", 16))
        sheet_path: Path = studio[1][8]["_path"]
    else:
        sheet_path = SPRITE_OUTPUT_DIR / "item-1-9.png"

    if not sheet_path.is_file():
        print(f"Talic sprite sheet not found at {sheet_path}; skipping talic icon extraction.")
        return 0

    TALIC_OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    written = 0
    with Image.open(sheet_path) as sheet:
        rgba_sheet = sheet.convert("RGBA")
        for i in range(14):
            icon_idx = 21 + i
            col = icon_idx % cols
            row = icon_idx // cols
            box = (
                col * tile_size,
                row * tile_size,
                (col + 1) * tile_size,
                (row + 1) * tile_size,
            )
            tile = rgba_sheet.crop(box)
            out_path = TALIC_OUTPUT_DIR / f"talic-{i}.png"
            tile.save(out_path, format="PNG", compress_level=6)
            written += 1

    return written


def compile_maps() -> dict[str, dict[str, Any]]:
    """Build RF Online 0..59 map catalog."""
    return {
        str(map_id): {"id": map_id, "name": map_name}
        for map_id, map_name in RF_MAPS.items()
    }


def compile_sprites() -> dict[str, Any]:
    """Build item category 0..36 sprite sheet mapping, hydrated with Synaptix Studio manifest.json."""
    studio = _load_studio_manifest()
    cell_size = studio[0] if studio is not None else 64
    studio_sheets = studio[1] if studio is not None else {}

    hydrated_sheets: list[dict[str, Any]] = []
    for entry in SPRITE_SHEET_MAP:
        item = dict(entry)
        match = re.search(r"item-1-(\d+)\.png$", str(item.get("url", "")))
        if match and studio_sheets:
            sheet_idx = int(match.group(1)) - 1
            if sheet_idx in studio_sheets:
                item["columns"] = int(studio_sheets[sheet_idx].get("cols", item["columns"]))
                item["iconSize"] = cell_size
        hydrated_sheets.append(item)

    default_cols = int(studio_sheets[11].get("cols", 4)) if 11 in studio_sheets else 4
    return {
        "defaultSprite": {
            "url": "/assets/item-sprites/item-1-12.png",
            "columns": default_cols,
            "iconSize": cell_size,
        },
        "sheets": hydrated_sheets,
    }


def _cross_verify_items(items: dict[str, dict[str, Any]]) -> None:
    if not REFERENCE_ITEM_MAP_PATH.is_file():
        return
    with open(REFERENCE_ITEM_MAP_PATH, "r", encoding="utf-8") as f:
        ref = json.load(f)
    matched = sum(1 for k in ref if k in items)
    print(f"Cross-verification vs itemMap_output.json: {matched}/{len(ref)} IDs matched.")


def write_json(path: Path, data: Any, compact: bool = False) -> int:
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        if compact:
            json.dump(data, f, ensure_ascii=False, separators=(",", ":"))
        else:
            json.dump(data, f, ensure_ascii=False, indent=2)
    return path.stat().st_size


def main() -> None:
    classes = compile_classes()
    items = compile_items_from_binary()
    maps = compile_maps()
    sprites = compile_sprites()
    sprite_count, sprite_source = extract_item_sprites()
    talic_count = extract_talic_icons()

    _cross_verify_items(items)

    c_size = write_json(CATALOG_DIR / "classes.json", classes)
    i_size = write_json(CATALOG_DIR / "items.json", items, compact=True)
    m_size = write_json(CATALOG_DIR / "maps.json", maps)
    s_size = write_json(CATALOG_DIR / "sprites.json", sprites)

    print(f"classes.json: {len(classes)} classes ({c_size:,} bytes)")
    print(f"items.json:   {len(items)} items ({i_size:,} bytes)")
    print(f"maps.json:    {len(maps)} maps ({m_size:,} bytes)")
    print(f"sprites.json: {len(sprites['sheets'])} sprite sheets ({s_size:,} bytes)")
    print(f"item-sprites: {sprite_count} PNG sheets synced from {sprite_source}")
    print(f"talic-icons:  {talic_count} PNG icons extracted from sheet 8 (item_s0_m8 / item-1-9)")


if __name__ == "__main__":
    main()
