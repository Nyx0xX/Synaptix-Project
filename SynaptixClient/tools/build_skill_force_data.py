"""Builds godot/data/skill_force.json, the only skill and force table the player build needs.

Source: the canonical tables in SynaptixData (tables/combat/Skill.jsonl, Force.jsonl; read only).
They hold the server's Skill.dat and Force.dat. The result has the fields the client reads and
nothing else, in the shape of the bridge's SkillForceEdfRecord.

    python -B tools/build_skill_force_data.py [--data DIR] [--out FILE] [--compare FILE]

--compare checks the result against a JSON dump of SkillForce.edf and exits 1 on any difference.
The import policy below is the whole policy; change it here, not in the output.
"""
import argparse
import json
import pathlib
import sys

CLIENT = pathlib.Path(__file__).resolve().parents[1]
# `Class` of a skill row: 0 melee, 1 range, 2 item, 4 leader and link, 5 race. 6 is monsters only.
FIRST_MONSTER_CLASS = 6
WEAPON_FAMILY = {0: "MELEE", 1: "RANGED", 2: "RANGED"}
REQUIRED_PT = {0: 1, 1: 30, 2: 50, 3: 80}


def rows(path):
    with open(path, encoding="utf-8") as handle:
        table = [json.loads(line) for line in handle if line.strip()]
    return sorted(table, key=lambda row: row["legacy_index"])


def record(index, is_force, mastery_class, tier, fields, default_category):
    # A field with its default value is left out of the canonical tables.
    return {
        "index": index,
        "is_force": is_force,
        "mastery_class": mastery_class,
        "tier_grade": tier,
        "required_pt": REQUIRED_PT[tier],
        "weapon_family": "ANY" if is_force else WEAPON_FAMILY.get(mastery_class, "ANY"),
        "category": (fields.get("MastEngName") or "").strip() or default_category,
        "name": (fields.get("EngName") or "").strip(),
    }


def build(data_dir):
    skills = []
    for row in rows(data_dir / "tables/combat/Skill.jsonl"):
        fields = row["fields"]
        mastery_class = fields.get("Class", 0)
        if mastery_class >= FIRST_MONSTER_CLASS:
            continue
        # Melee masteries are 0..3, range masteries 4..7; the place in the four is the tier.
        tier = fields.get("MastIndex", 0) - 4 * mastery_class if mastery_class in (0, 1) else 0
        entry = record(row["legacy_index"], False, mastery_class, tier, fields, "Combat")
        if entry["name"] not in ("", "0"):
            skills.append(entry)
    forces = []
    for place, row in enumerate(rows(data_dir / "tables/combat/Force.jsonl")):
        # Kept as the client had it: the tier follows the row order, six rows each. The table's own
        # `Class` and `MastIndex` say something else; which is right is not decided.
        entry = record(row["legacy_index"], True, 3, min(place // 6, 3), row["fields"], "Force")
        if entry["name"] not in ("", "0"):
            forces.append(entry)
    return {"skills": skills, "forces": forces}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--data", type=pathlib.Path, default=CLIENT.parent / "SynaptixData")
    parser.add_argument("--out", type=pathlib.Path, default=CLIENT / "godot/data/skill_force.json")
    parser.add_argument("--compare", type=pathlib.Path)
    args = parser.parse_args()
    table = build(args.data)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    for key in ("skills", "forces"):
        body = ",\n".join(json.dumps(entry, ensure_ascii=False, separators=(",", ":")) for entry in table[key])
        lines.append('"%s":[\n%s\n]' % (key, body))
    args.out.write_bytes(("{\n" + ",\n".join(lines) + "\n}\n").encode("utf-8"))
    print("skills %d, forces %d -> %s" % (len(table["skills"]), len(table["forces"]), args.out))
    if args.compare:
        original = json.loads(args.compare.read_text(encoding="utf-8"))
        if table != original:
            sys.exit("DIFFERENT from %s" % args.compare)
        print("same as %s" % args.compare)


if __name__ == "__main__":
    main()
