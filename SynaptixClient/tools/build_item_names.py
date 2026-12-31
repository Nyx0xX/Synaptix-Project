"""Item names by server table and zero-based row, from the 37 server table pairs.

    python -B tools/build_item_names.py [--script-dir <RF_Bin/script>] [--client-root <Client>] [--out <json>]

The bag, loot and tooltips identify an item by (table, row) as the server does. The model
indexes built from the client files are keyed differently and are not touched.

The names are the server's. Where the server only says "Translation" and the client has a real name
in the same place, the client's name is used.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

from rf_asset_pipeline.corpus.nditem_names import (
    decrypt_edf_bytes,
    parse_item_edf_sections,
    parse_nditem_edf_tables,
)

VERSION = 1
ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SCRIPT_DIR = ROOT / "RFO_AoP_415" / "Server" / "Zoneserver" / "RF_Bin" / "script"
DEFAULT_CLIENT_ROOT = ROOT / "RFO_AoP_415" / "Client"
CLIENT_LOCALE = "en-ph"
# Client section for each server table.
CLIENT_SECTIONS: tuple[int, ...] = (
    1, 2, 3, 4, 5, 7, 6, 8, 9, 10, 11, 12, 14, 13, 0, 18, 15, 16, 17, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36,
)
DEFAULT_OUT = Path(__file__).resolve().parents[1] / "godot" / "assets" / "generated" / "item_names_server.json"

# Order and record size as in SynaptixZoneServer/crates/zs-data/src/tables.rs, ITEM_DATA_FILES.
TABLES: tuple[tuple[str, int], ...] = (
    ("UpperItem", 540), ("LowerItem", 540), ("GauntletItem", 540), ("ShoeItem", 540), ("HelmetItem", 540),
    ("ShieldItem", 540), ("WeaponItem", 844), ("CloakItem", 544), ("RingItem", 468), ("AmuletItem", 468),
    ("BulletItem", 640), ("MaketoolItem", 424), ("BagItem", 392), ("PotionItem", 664), ("FaceItem", 276),
    ("ForceItem", 452), ("BatteryItem", 400), ("OreItem", 352), ("ResourceItem", 568), ("UnitKeyItem", 356),
    ("BootyItem", 396), ("MapItem", 456), ("TOWNItem", 536), ("BattleDungeonItem", 688), ("AnimusItem", 392),
    ("GuardTowerItem", 788), ("TrapItem", 660), ("SiegeKitItem", 504), ("TicketItem", 528), ("EventItem", 200),
    ("RecoveryItem", 412), ("BoxItem", 412), ("FIRECRACKER", 412), ("UNmannedminer", 520), ("RadarItem", 524),
    ("NPCLinkItem", 492), ("CouponItem", 420),
)


def _records(path: Path) -> tuple[bytes, int, int]:
    data = path.read_bytes()
    if len(data) < 12:
        raise ValueError(f"{path.name}: no header")
    count, _fields, stride = struct.unpack_from("<III", data, 0)
    if stride < 68 or len(data) != 12 + count * stride:
        raise ValueError(f"{path.name}: {count} records of {stride} bytes do not match {len(data)} bytes")
    return data, count, stride


def _text(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("utf-8")


def read_table(data_path: Path, string_path: Path, stride: int) -> list[str]:
    """Names in row order. A row without a name stays in place as an empty string."""
    data, count, size = _records(data_path)
    strings, string_count, string_size = _records(string_path)
    if size != stride:
        raise ValueError(f"{data_path.name}: record size {size}, expected {stride}")
    if string_count != count:
        raise ValueError(f"{string_path.name}: {string_count} rows, data has {count}")
    names: list[str] = []
    for row in range(count):
        at, text_at = 12 + row * size, 12 + row * string_size
        if struct.unpack_from("<I", data, at)[0] != row:
            raise ValueError(f"{data_path.name}: row {row} carries another row number")
        if _text(data[at + 4:at + 68]) != _text(strings[text_at + 4:text_at + 68]):
            raise ValueError(f"{string_path.name}: row {row} has another item code")
        # The source holds U+FFFD where a character was lost; a player must not see it.
        names.append(_text(strings[text_at + 68:text_at + string_size]).replace("\ufffd", "").strip())
    return names


def is_placeholder(name: str) -> bool:
    return name.casefold() == "translation"


def fill_placeholders(server: list[str], client: list[str]) -> list[str]:
    """Positions only mean the same item when both lists are equally long."""
    if len(server) != len(client):
        return server
    filled: list[str] = []
    for name, other in zip(server, client):
        other = other.strip()
        real = bool(other) and other != "-" and "??" not in other and not is_placeholder(other)
        filled.append(other if is_placeholder(name) and real else name)
    return filled


def read_client_tables(client_root: Path, digest) -> list[list[str]]:
    """Client names for each server table, one per client record."""
    item_path = client_root / "DataTable" / "Item.edf"
    names_path = client_root / "DataTable" / CLIENT_LOCALE / "NDItem.edf"
    sections = parse_item_edf_sections(decrypt_edf_bytes(item_path.read_bytes()))
    tables = parse_nditem_edf_tables(decrypt_edf_bytes(names_path.read_bytes()), len(sections))
    digest.update(item_path.read_bytes())
    digest.update(names_path.read_bytes())
    counts = {section[0]: section[1] for section in sections}
    result: list[list[str]] = []
    for index in CLIENT_SECTIONS:
        names = list(tables[index][:counts[index]])
        result.append(names + [""] * (counts[index] - len(names)))
    return result


def build(script_dir: Path, client_root: Path) -> dict:
    by_name = {p.name.lower(): p for p in script_dir.iterdir()}
    digest = hashlib.sha256()
    tables: dict[str, list[str]] = {}
    client = read_client_tables(client_root, digest)
    for table, (stem, stride) in enumerate(TABLES):
        pair = [by_name.get(f"{stem}{suffix}.dat".lower()) for suffix in ("", "_str")]
        if None in pair:
            raise FileNotFoundError(f"Table {table} {stem}: a file of the pair is missing in {script_dir}")
        tables[str(table)] = fill_placeholders(read_table(pair[0], pair[1], stride), client[table])
        for path in pair:
            digest.update(path.read_bytes())
    return {"schema": "synaptix.item_names", "version": VERSION,
            "source_sha256": digest.hexdigest(), "tables": tables}


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--script-dir", type=Path, default=DEFAULT_SCRIPT_DIR)
    parser.add_argument("--client-root", type=Path, default=DEFAULT_CLIENT_ROOT)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args(argv)
    payload = build(args.script_dir, args.client_root)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(payload, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"[OK] {sum(map(len, payload['tables'].values()))} names, {args.out.stat().st_size} bytes: {args.out}")


if __name__ == "__main__":
    main()
