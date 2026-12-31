"""Builds godot/assets/generated/actor_index.json: server table row -> name, level, scale and model.

Reads the original 4.15 tables and our model catalogs, writes one file.
    python -B build_actor_index.py [output]
"""
from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

HERE: Path = Path(__file__).resolve().parent
CLIENT: Path = next(p for p in HERE.parents if (p / "godot" / "project.godot").is_file())
ROOT: Path = CLIENT.parent
sys.path.insert(0, str(CLIENT / "tools"))
from rf_asset_pipeline.corpus.nditem_names import decrypt_edf_bytes  # noqa: E402

DT: Path = ROOT / "RFO_AoP_415/Client/DataTable"
RF: Path = ROOT / "RFO_AoP_415/Server/Zoneserver/RF_Bin/script"
GEN: Path = CLIENT / "godot/assets/generated"


def u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def f32(b: bytes, o: int) -> float:
    return struct.unpack_from("<f", b, o)[0]


def text(b: bytes) -> str:
    return b.split(b"\0")[0].decode("cp1252", "replace").strip()


def table(path: Path) -> list[bytes]:
    b = path.read_bytes()
    n, _fields, stride = struct.unpack_from("<III", b, 0)
    return [b[12 + i * stride : 12 + (i + 1) * stride] for i in range(n)]


def main() -> None:
    res = decrypt_edf_bytes((DT / "Resource.edf").read_bytes())
    files: dict[str, dict[int, str]] = {"monster": {}, "npc": {}}
    for m in re.finditer(rb"(?i)\.\\character\\(monster|npc)\\mesh\\", res):
        o = m.start()
        files[m.group(1).lower().decode()][u32(res, o - 8)] = text(res[o + 128 : o + 192])

    def models(domain: str) -> dict[str, str]:
        items = json.loads((GEN / domain / f"{domain[:-1]}_catalog.json").read_text(encoding="utf-8"))["items"]
        return {i["stem"].lower(): i["glb_rel"] for i in items if (GEN / i["glb_rel"]).is_file()}

    def model(cat: dict[str, str], domain: str, mesh_id: int) -> str:
        mesh = files[domain].get(mesh_id)
        return cat.get(Path(mesh).stem.lower(), "") if mesh else ""

    mon_cat, npc_cat = models("monsters"), models("npcs")
    chars = decrypt_edf_bytes((DT / "Character.edf").read_bytes())
    nd = decrypt_edf_bytes((DT / "en-ph/NDCharacter.edf").read_bytes())
    monsters = []
    for i, row in enumerate(table(RF / "MonsterCharacter.dat")):
        o = 253700 + i * 224
        monsters.append([
            text(nd[175032 + i * 32 : 175064 + i * 32]),
            int(f32(row, 268)),
            int(f32(row, 1708)),
            round(f32(chars, o + 64), 3),
            model(mon_cat, "monster", u32(chars, o + 4) >> 8),
        ])

    store = decrypt_edf_bytes((DT / "Store.edf").read_bytes())
    nds = decrypt_edf_bytes((DT / "en-ph/NDStore.edf").read_bytes())
    npcs = []
    o = 4
    for i in range(278):
        title, name = text(nds[o + 4 : o + 68]), text(nds[o + 68 : o + 132])
        o += 136 + u32(nds, o + 132)
        npcs.append([name, title, model(npc_cat, "npc", u32(store, 8 + i * 2040 + 4))])

    out = Path(sys.argv[1]) if len(sys.argv) > 1 else GEN / "actor_index.json"
    out.write_text(
        json.dumps({"monster_fields": ["name", "level", "hp", "scale", "glb"], "monsters": monsters,
                    "npc_fields": ["name", "title", "glb"], "npcs": npcs}, separators=(",", ":")),
        encoding="utf-8", newline="\n")
    print(f"monsters {len(monsters)} ({sum(bool(m[4]) for m in monsters)} with model), "
          f"npcs {len(npcs)} ({sum(bool(n[2]) for n in npcs)} with model) -> {out}")


if __name__ == "__main__":
    main()
