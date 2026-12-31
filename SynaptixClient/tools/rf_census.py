"""Offline raw census. Run with python -B; no converter imports, extraction or decoding."""
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct


HERE = Path(__file__).resolve().parent
CLIENT = next(p / "RFO_AoP_415/Client" for p in HERE.parents if (p / "RFO_AoP_415/Client").is_dir())
ROOTS = ("Map", "Character", "Chef", "Effect", "item", "Snd", "SpriteImage", "DataTable")


def check(valid, message):
    if not valid:
        raise ValueError(message)


def u32(data, pos):
    return struct.unpack_from("<I", data, pos)[0]


def totals(paths):
    rows = defaultdict(Counter)
    count = Counter()
    for path in paths:
        size = path.stat().st_size
        rows[path.suffix.lower() or "(none)"].update(files=1, bytes=size)
        count.update(files=1, bytes=size)
    return {**count, "extensions": dict(rows)}


def sections(data, version, header, used):
    """Sequential, not stored offsets (notably Dungeon00)."""
    check(u32(data, 0) == version, "version")
    sizes = struct.unpack_from(f"<{(header - 4)//4}I", data, 4)[1::2]
    check(not any(sizes[used:]) and header + sum(sizes) == len(data), "section sizes")
    parts, displaced = [], []
    view = memoryview(data)
    pos = header
    for i, size in enumerate(sizes[:used]):
        if size and u32(data, 4 + 8*i) != pos:
            displaced.append(i)
        parts.append(view[pos:pos+size])
        pos += size
    return parts, {"section_bytes": {i: n for i, n in enumerate(sizes) if n},
                   "displaced": displaced}


def ebp(data):
    s, info = sections(data, 20, 388, 30)
    check(len(s[1]) >= 16 and not any(s[1][:16]), "wall sentinel")
    walls, rem = divmod(len(s[1]), 16)
    check(not rem, "wall size")
    ids = [n for n, in struct.iter_unpack("<H", s[2])]
    used = set()
    for start, count in struct.iter_unpack("<IH", s[3]):
        check(not count or start + count <= len(ids), "wall span")
        used.update(ids[start:start+count])
    check(all(0 < n < walls for n in used), "wall ID")
    return {**info, "walls_ex_sentinel": walls-1, "leaf_walls": len(used),
            "leaves": len(s[3])//6, "entity_defs": len(s[4])//84,
            "placements": len(s[27])//38}


def materials(data):
    check(data[:4] == bytes.fromhex("cdcc8c3f"), "R3M version")
    pos, table = 8, []
    for i in range(u32(data, 4)):
        layers = u32(data, pos)
        name = data[pos+16:pos+144].split(b"\0", 1)[0].decode("latin1").strip()
        flags = [u32(data, pos + 158 + j*46) for j in range(layers)]
        table.append((name, u32(data, pos+4), flags, pos))
        pos += 144 + 46*layers
    check(pos == len(data), "R3M length")
    return table


def flags_for(layers):
    # IDA sub_8DF730:762386-394. Zeroed absent layers, sub_8F3620:774487-521.
    first, second = (layers + [0, 0])[:2]
    skip = bool(first & 0x20000)
    w0, w1 = bool(first & 0x40000), bool(second & 0x8000)
    return (64*skip + 32*(w0 or w1),
            "+".join(k for k, yes in (("skip", skip), ("water0", w0), ("water1", w1))
                     if yes) or "none")


def name_rules(name):
    """Original SynaptixClient map_loader.gd:408-421 (empty texture path) and converter:774-787."""
    n = name.lower()

    def has(tokens):
        return any(t in n for t in tokens.split())

    kind = ""
    if "bump" not in n:
        if has("lava magma"):
            if not has("wall hall gate"):
                kind = "lava"
        elif has("water river sea lake pond aqua stream ocean pool"):
            kind = "water"
    converter = has("water lava fall river sea lake") and not has(
        "wall gate hall path cliff rock stone bridge pillar floor ground tree door statue etherfall")
    return kind, converter


def bsp(data, table):
    s, info = sections(data, 39, 684, 53)
    fans = [corners - 2 for corners, in struct.iter_unpack("<H4x", s[49])]
    check(all(n >= 1 for n in fans), "face corners")
    leaf = bytearray(len(fans))
    references = 0
    for count, start in struct.iter_unpack("<xHI18x", s[3]):
        check(not count or 4*(start+count) <= len(s[1]), "leaf span")
        for face, in struct.iter_unpack("<I", s[1][4*start:4*(start+count)]):
            check(face < len(fans), "leaf face ID")
            leaf[face] = 1
        references += count

    draw = [i for i, in struct.iter_unpack("<I", s[50])]
    seen = bytearray(len(fans))
    by_id = defaultdict(Counter)
    for count, start, mid in struct.iter_unpack("<2xHIh32x", s[52]):
        check(start + count <= len(draw), "group span")
        hit = triangles = leaf_triangles = 0
        for i in draw[start:start+count]:
            check(i < len(fans) and not seen[i], "face not owned exactly once")
            seen[i] = 1
            hit += leaf[i]
            triangles += fans[i]
            leaf_triangles += fans[i]*leaf[i]
        by_id[mid].update(groups=1, faces=count, leaf_faces=hit, triangles=triangles,
                          leaf_triangles=leaf_triangles)
    check(all(seen) and len(draw) == len(fans), "incomplete draw coverage")

    summary = defaultdict(Counter)
    candidates = []
    flag_ids = defaultdict(list)
    for mid in sorted(set(by_id) | set(range(len(table or [])))):
        check(mid >= -1 and (table is None or mid < len(table)), "material ID")
        counts = by_id[mid]
        if mid < 0 or table is None:
            summary["unassigned" if mid < 0 else "unknown"].update(counts)
            if mid < 0:
                summary["mask_00"].update(counts)
            continue
        name, attr, layers, pos = table[mid]
        flag_ids["/".join(map(hex, [attr, *layers]))].append(mid)
        mask, bits = flags_for(layers)
        kind, converter = name_rules(name)
        counts.update(materials=1)
        keys = [f"mask_{mask:02x}", "source_"+bits, "loader_"+(kind or "none")]
        if mask & 64:
            keys.append("skip")
        if mask & 32:
            keys.append("water_bit")
        for rule, excluded in (("loader", bool(kind)), ("converter", converter)):
            if excluded:
                keys.append(rule+"_excluded")
                keys.append(f"{rule}_{kind if rule == 'loader' else 'excluded'}_{mask:02x}")
            if excluded or mask & 64:
                keys.append(rule+("_both" if excluded and mask & 64 else
                                 "_only" if excluded else "_missed_skip"))
        if "fall" in name.lower():
            keys.extend(("fall_token", f"fall_token_{mask:02x}"))
        if "lava" in name.lower():
            keys.extend(("lava_token", f"lava_token_{mask:02x}"))
        if "seal_rubber" in name.lower():
            keys.append("seal_rubber")
        for key in keys:
            summary[key].update(counts)
        if mask or converter or kind or "fall_token" in keys or "lava_token" in keys:
            candidates.append(dict(id=mid, name=name, offset=pos, attr=hex(attr),
                                   layers=list(map(hex, layers)), mask=hex(mask), bits=bits,
                                   loader=kind, converter=converter, **counts))
    all_counts = summary["all"]
    all_counts.update(groups=len(s[52])//42, faces=len(fans), leaf_faces=sum(leaf),
                      triangles=sum(fans), leaf_triangles=sum(n*b for n, b in zip(fans, leaf)),
                      materials=len(table or []), leaf_references=references,
                      vertices=len(s[45])//12, leaves=len(s[3])//25, objects=len(s[5])//88)
    for unit in ("faces", "triangles"):
        key = "leaf_" + unit
        summary["nonmember"][unit] = all_counts[unit] - all_counts[key]
        summary["height_candidates"][key] = summary["mask_00"][key] + summary["mask_20"][key]
        check(summary["height_candidates"][key] + summary["skip"][key] +
              summary["unknown"][key] == all_counts[key], "membership partition")
    return {**info, "stats": {k: v for k, v in summary.items() if v},
            "flag_ids": dict(flag_ids), "candidates": candidates}


def spr(data):
    """Independent frame walk: exact EOF and D3D level-zero storage, not pixel decoding."""
    check(data[:4] == bytes.fromhex("cdcc8c3f"), "SPR version")
    pos, actions, payload = 8, [], 0
    formats, anomalies = Counter(), []
    for action in range(u32(data, 4)):
        count = u32(data, pos)
        actions.append(count)
        pos += 4
        for frame in range(count):
            fmt, x, y, w, h, size = struct.unpack_from("<6I", data, pos)
            if not (0 < x <= w and 0 < y <= h):
                anomalies.append(dict(action=action, frame=frame, offset=pos,
                                      original=[x, y], stored=[w, h]))
            if fmt in (21, 23):
                expected = w*h*(4 if fmt == 21 else 2)
                key = str(fmt)
            else:
                key = data[pos:pos+4].decode("ascii")
                check(key in ("DXT1", "DXT3", "DXT5"), "SPR format")
                expected = ((w+3)//4)*((h+3)//4)*(8 if key == "DXT1" else 16)
            check(size == expected, "SPR payload size")
            formats[key] += 1
            payload += size
            pos += 24 + size
            check(pos <= len(data), "truncated SPR")
    check(pos == len(data), "trailing SPR bytes")
    return {"actions": len(actions), "frame_counts": actions, "frames": sum(actions),
            "formats": formats, "payload_bytes": payload, "bytes": pos, "anomalies": anomalies}


def inventory():
    corpus, dirs, sources, sprites = {}, defaultdict(list), {}, {}
    for root in ROOTS:
        base = CLIENT / root
        check(base.is_dir(), root)
        paths = sorted((p for p in base.rglob("*") if p.is_file()),
                       key=lambda p: p.as_posix())
        corpus[root] = totals(paths)
        if root == "Map":
            for path in paths:
                rel = path.relative_to(base)
                dirs[rel.parts[0] if len(rel.parts) > 1 else "."].append(path)
                if path.suffix.lower() in (".bsp", ".ebp", ".r3m"):
                    data = path.read_bytes()
                    record = {"bytes": len(data), "sha256": sha256(data).hexdigest()}
                    if path.suffix.lower() == ".ebp":
                        record.update(ebp(data))
                    sources[rel.as_posix()] = record
        elif root == "SpriteImage":
            for path in paths:
                if path.suffix.lower() == ".spr":
                    sprites[path.relative_to(base).as_posix()] = spr(path.read_bytes())

    maps, stats, aliases = {}, defaultdict(Counter), defaultdict(list)
    wall_stats = Counter()
    for rel, rec in sources.items():
        aliases[rec["sha256"]].append(rel)
        if "leaf_walls" in rec:
            wall_stats.update({k: rec[k] for k in ("walls_ex_sentinel", "leaf_walls",
                                                    "placements", "entity_defs")})
    for folder, paths in sorted(dirs.items()):
        record = maps[folder] = totals(paths)
        records = [p for p in paths if p.suffix.lower() in (".bsp", ".ebp", ".r3m")]
        record["sources"] = [p.relative_to(CLIENT / "Map").as_posix() for p in records]
        bsps = [p for p in records if p.suffix.lower() == ".bsp"]
        if not bsps:
            record["kind"] = ("other" if folder in (".", "Entity") else "variant")
            continue
        check(len(bsps) == 1, folder)
        path = bsps[0]
        record["kind"] = "bsp"
        siblings = {p.suffix.lower(): p for p in records if p.parent == path.parent
                    and p.stem.lower() == path.stem.lower()}
        for ext in (".bsp", ".r3m", ".ebp"):
            record[ext[1:]] = (siblings[ext].relative_to(CLIENT / "Map").as_posix()
                               if ext in siblings else None)
        table = materials(siblings[".r3m"].read_bytes()) if ".r3m" in siblings else None
        record.update(bsp(path.read_bytes(), table))
        for key, row in record["stats"].items():
            stats[key].update(row)
    sprite_stats, formats = Counter(), Counter()
    for row in sprites.values():
        sprite_stats.update({k: row[k] for k in ("actions", "frames", "payload_bytes", "bytes")})
        formats.update(row["formats"])
    return dict(corpus=corpus, maps=maps, stats=dict(stats), sources=sources, wall_stats=wall_stats,
                identical_sources=[v for v in aliases.values() if len(v) > 1],
                sprite_stats=dict(files=len(sprites), **sprite_stats, formats=formats), sprites=sprites)


def write_report(folder):
    report = inventory()
    folder.joinpath("inventory.json").write_text(
        json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print(report["sprite_stats"])
    for label, row in sorted(report["stats"].items()):
        print(label, *[row[k] for k in ("materials", "groups", "faces", "leaf_faces",
                                         "triangles", "leaf_triangles")])
