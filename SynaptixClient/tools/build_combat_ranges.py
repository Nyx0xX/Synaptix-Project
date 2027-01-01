"""Builds godot/data/combat_ranges.json: the numbers the client needs to know when to walk closer.

Source: the canonical tables in SynaptixData (read only). The rule itself is the ZoneServer's
(zs-sim/src/player_attack.rs); the server stays the judge, this only decides where to stop.

    python -B tools/build_combat_ranges.py [--data DIR] [--out FILE]
"""
import argparse
import json
import pathlib

CLIENT = pathlib.Path(__file__).resolve().parents[1]
# A weapon of this `Type` counts as bare hands (server: `weapon_param`).
NOT_A_WEAPON = 10
# Worn places 0 to 6 in order: the table each one's items come from.
WORN_TABLES = ("UpperItem", "LowerItem", "GauntletItem", "ShoeItem", "HelmetItem", "ShieldItem", "WeaponItem")


def column(path, field, keep=lambda fields: True):
    out = {}
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            if not line.strip():
                continue
            row = json.loads(line)
            # A field with its default value is left out of the canonical tables.
            if keep(row["fields"]):
                out[str(row["legacy_index"])] = row["fields"].get(field, 0)
    return dict(sorted(out.items(), key=lambda item: int(item[0])))


def equip_delay(tables):
    """"part:row" -> attack speed number, only where it is not zero."""
    out = {}
    for part, name in enumerate(WORN_TABLES):
        for row, value in column(tables / ("items/%s.jsonl" % name), "GASpd").items():
            if value:
                out["%d:%s" % (part, row)] = value
    return out


def build(data_dir):
    tables = data_dir / "tables"
    return {
        "weapon_dst": column(tables / "items/WeaponItem.jsonl", "GADst", lambda f: f.get("Type", 0) != NOT_A_WEAPON),
        "monster_width": column(tables / "characters/MonsterCharacter.jsonl", "Width"),
        "player_width": column(tables / "characters/PlayerCharacter.jsonl", "Width"),
        "skill_bonus": column(tables / "combat/Skill.jsonl", "BonusDistance"),
        "force_distance": column(tables / "combat/Force.jsonl", "ActDistance"),
        "equip_delay": equip_delay(tables),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--data", type=pathlib.Path, default=CLIENT.parent / "SynaptixData")
    parser.add_argument("--out", type=pathlib.Path, default=CLIENT / "godot/data/combat_ranges.json")
    args = parser.parse_args()
    table = build(args.data)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes((json.dumps(table, separators=(",", ":")) + "\n").encode("utf-8"))
    print(", ".join("%s %d" % (key, len(value)) for key, value in table.items()), "->", args.out)


if __name__ == "__main__":
    main()
