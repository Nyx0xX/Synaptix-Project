"""RF 4.15 effect source graph. Does not choose game events or simulate scripts.

See evidence/effects.md for native offsets and the distinction between source
rows and runtime visibility. All path joins are virtual, not filesystem reads.
"""
from __future__ import annotations

import json
import math
import os
import re
import struct
from collections import Counter, defaultdict
from pathlib import Path
from typing import BinaryIO, Iterator


def _text(data: bytes) -> str:
    return data.decode("cp949", "backslashreplace")


def _key(path: str) -> str:
    parts = [p for p in path.replace("\\", "/").split("/") if p not in ("", ".")]
    if not parts or ".." in parts or ":" in path or "\0" in path:
        raise ValueError(f"invalid asset path: {path!r}")
    return "/".join(parts).lower()


def _read(stream: BinaryIO, length: int) -> bytes:
    data = stream.read(length)
    if len(data) != length:
        raise ValueError("truncated effect data")
    return data


def _members(stream: BinaryIO) -> Iterator[dict]:
    """RPK 1.0: only the directory is resident. Offsets emitted are absolute."""
    end = stream.seek(0, os.SEEK_END)
    stream.seek(0)
    version, n = struct.unpack("<II", _read(stream, 8))
    base = 8 + 72 * n
    if version != 0x3F800000 or not 1 <= n <= 100_000 or base > end:
        raise ValueError("invalid effect RPK header")
    indices = struct.unpack(f"<{n}I", _read(stream, 4 * n))
    offsets = struct.unpack(f"<{n}i", _read(stream, 4 * n))
    nodes = _read(stream, 64 * n)
    starts = sorted(o for o in offsets if o != -1)
    if (len(set(starts)) != len(starts) or offsets[0] != -1
            or (starts and (starts[0] != 0 or starts[-1] > end - base))
            or (not starts and end != base)):
        raise ValueError("invalid effect RPK offsets")
    limits = dict(zip(starts, starts[1:] + [end - base]))
    todo = [(0, "")]
    visited = set()
    while todo:
        index, prefix = todo.pop()
        if index >= n or index in visited:
            raise ValueError("invalid or repeated RPK child")
        visited.add(index)
        raw, size, length, count, start = struct.unpack_from("<52siHHI", nodes, index * 64)
        name = raw.partition(b"\0")[0]
        if not name or len(name) != length or length > 52:
            raise ValueError("invalid RPK node name")
        part = _text(name)
        if index and (part in {".", ".."} or any(c in part for c in "\\/:")):
            raise ValueError("invalid RPK path component")
        path = prefix + part if index else ""
        if len(path) > 1024:
            raise ValueError("excessive RPK path length")
        offset = offsets[index]
        if offset == -1:
            if start + count > n or len(todo) + count > n:
                raise ValueError("invalid RPK child span")
            todo.extend((i, path + "/" if path else "") for i in indices[start:start + count])
        else:
            actual = limits[offset] - offset
            if count or (size >= 0 and size != actual):
                raise ValueError(f"inconsistent RPK file span: {path}")
            yield dict(node=index, path=path, offset=base + offset, size=actual, stored_size=size)
    if len(visited) != n:
        raise ValueError("unreachable RPK node")


def _float(value: float) -> float:
    if not math.isfinite(value):
        raise ValueError("non-finite effect value")
    return value


def _eff(stream: BinaryIO) -> Iterator[dict]:
    """Read a sequence of length-prefixed records, never a fixed-stride array."""
    while True:
        offset = stream.tell()
        prefix = stream.read(2)
        if not prefix:
            break
        size = int.from_bytes(prefix, "little")
        if len(prefix) != 2 or size not in (172, 176):
            raise ValueError(f"invalid EFF length {size} at {offset}")
        data = prefix + _read(stream, size - 2)
        row = dict(offset=offset, size=size, byte2=data[2])
        for field, start in (("tex1", 3), ("tex2", 23), ("tex_prefix", 43), ("object", 152)):
            # strlen in the native copy can run into adjacent fields. Keep
            # bounded bytes and mark non-terminated fields, never read past.
            value, nul, _ = data[start:start + 20].partition(b"\0")
            row[field] = _text(value)
            if not nul:
                row.setdefault("full_width", []).append(field)
        row["bytes63"] = list(data[63:67])
        row["u32_67"] = struct.unpack_from("<I", data, 67)[0]
        row["f32_71_75"] = [_float(v) for v in struct.unpack_from("<ff", data, 71)]
        row["bytes79"] = list(data[79:84])
        slots = []
        for i, (x, y, z, ident) in enumerate(struct.iter_unpack("<fffI", data[84:148])):
            if ident:
                slots.append(dict(slot=i, table="particle" if i < 3 else "entity",
                                  index=ident, xyz=[_float(v) for v in (x, y, z)]))
        row["slots"] = slots
        row["f32_148"] = _float(struct.unpack_from("<f", data, 148)[0])
        if size == 176:
            row["u32_172"] = struct.unpack_from("<I", data, 172)[0]
        yield row


def _lines(data: bytes):
    offset = 0
    for line, raw in enumerate(data.splitlines(keepends=True), 1):
        body = raw.partition(b";")[0].strip()
        if body:
            yield line, offset, body
        offset += len(raw)


def _profile(data: bytes, name: str) -> dict:
    """Preserve section number separately from INDEX, including out-of-loop rows."""
    tag = name.upper()
    sections = {}
    current = None
    for line, offset, raw in _lines(data):
        text = _text(raw)
        if text.startswith("[") and text.endswith("]"):
            key = text[1:-1].upper()
            if key in sections:
                raise ValueError(f"duplicate section {key} at {line}")
            current = sections[key] = dict(line=line, offset=offset, fields={})
        elif current and "=" in text:
            key, value = text.split("=", 1)
            current["fields"][key.strip().upper()] = value.strip()
    maximum = int(sections.pop(tag + "_INFO")["fields"]["MAX" + tag])
    if not 0 <= maximum <= 100_000:
        raise ValueError("invalid INI maximum")
    rows = []
    numbers = set()
    for key, row in sections.items():
        if not re.fullmatch(tag + r"[0-9]+", key):
            raise ValueError(f"unexpected INI section {key}")
        fields = row.pop("fields")
        number = int(key[len(tag):])
        numbers.add(number)
        ident = int(fields["INDEX"])
        row.update(section=number, index=ident, path=fields[tag],
                   in_range=1 <= number <= maximum and 0 <= ident < 0xC00,
                   absaxis=_float(float(fields.get("ABSAXIS", "1"))),
                   scale=[_float(float(fields.get("SCALE" + axis, "1"))) for axis in "XYZ"])
        if tag == "ENTITY":
            row["rot"] = [_float(float(fields.get("ROT" + axis, "0"))) for axis in "XYZ"]
        rows.append(row)
    return dict(maximum=maximum, missing_sections=sorted(set(range(1, maximum + 1)) - numbers), rows=rows)


def _registry(data: bytes, magic: bool) -> dict:
    """Extract explicit same-line pairs; don't repair missing paths with the next ID."""
    header = b"[MagcicSptList]" if magic else b"[EffectEntityList]"
    active = False
    first = {}
    rows, rejected = [], []
    for line, offset, raw in _lines(data):
        words = raw.split()
        if not active:
            active = words[0] == header
            continue
        if not words[0][:1].isdigit():
            continue
        token = words[0]
        if not re.fullmatch(rb"(?:[0-9]{1,10}|0[xX][a-fA-F0-9]{1,8})", token):
            reason = "invalid_id"
        elif not 0 < (ident := int(token, 16 if token.lower().startswith(b"0x") else 10)) <= 0xFFFFFFFF:
            reason = "id_out_of_range"
        elif len(words) < 2 or len(words[1]) > 89:
            reason = "missing_or_long_path"
        elif not words[1].lower().endswith((b".spt",) if magic else (b".spt", b".r3e")):
            reason = "unexpected_extension"
        else:
            path = _text(words[1])
            row = dict(line=line, offset=offset, token=_text(token), id=ident, path=path,
                       key=_key(("Effect/" if magic else "") + path))
            if ident in first:
                row["prior_line"] = first[ident]
            first.setdefault(ident, line)
            rows.append(row)
            continue
        rejected.append(dict(line=line, offset=offset, text=_text(raw), reason=reason))
    if not active:
        raise ValueError(f"missing registry header: {header!r}")
    return dict(rows=rows, rejected=rejected)


def _script(data: bytes) -> dict:
    """Ordered directives; keep rand(...), unknown opcodes and repeated time keys."""
    script = dict(kind="unknown", directives=[], refs=[])
    pending = None
    for line, offset, body in _lines(data):
        # Native %s accepts a line break before a filename (EffectEntity29).
        if pending:
            if body.lower().endswith(b".r3e"):
                line, offset = pending
                body = b"entity_file " + body
            else:
                script.setdefault("invalid_refs", []).append(pending[0])
                script["directives"].append([pending[0], "entity_file", ""])
            pending = None
        words = body.split(None, 1)
        if script["kind"] == "unknown":
            if words[0] in (b"[Particle]", b"[MagicTrack]"):
                script.update(kind=_text(words[0][1:-1]), header_line=line)
            continue
        op = _text(words[0]).lower()
        if op == "end":
            script["end_line"] = line
            break
        args = _text(words[1]) if len(words) == 2 else ""
        if op == "entity_file" and not args and script["kind"] == "Particle":
            pending = (line, offset)
            continue
        script["directives"].append([line, op, args])
        arg = args.split(None, 1)[0] if args else ""
        if op == "entity_id" and script["kind"] == "MagicTrack":
            if re.fullmatch("[0-9]{1,10}", arg):
                script["refs"].append(dict(line=line, offset=offset, entity_id=int(arg)))
            else:
                script.setdefault("invalid_refs", []).append(line)
        elif op == "entity_file" and script["kind"] == "Particle":
            if arg:
                script["refs"].append(dict(line=line, offset=offset, key=_key(arg)))
            else:
                script.setdefault("invalid_refs", []).append(line)
    if pending:
        script.setdefault("invalid_refs", []).append(pending[0])
    return script


TABLES = ("Monster.ini", "Npc.ini", "Unit.ini", "GuardTower.ini", "siege.ini",
          "recall.ini", "EffectFileList.txt", "PatternList.txt", "ItemEffectList.txt")


def _table(data: bytes, name: str) -> list[dict]:
    rows = []
    for line, offset, raw in _lines(data):
        fields = _text(raw).split()
        row = dict(line=line, offset=offset)
        if name == "ItemEffectList.txt":
            if len(fields) != 7:
                raise ValueError(f"invalid item at {line}")
            row.update(item=int(fields[0], 16), token=fields[0], patterns=list(map(int, fields[1:])))
        elif name == "PatternList.txt":
            if len(fields) != 10:
                raise ValueError(f"invalid pattern at {line}")
            index = int(fields[0])
            row.update(index=index, effects=list(map(int, fields[1:])),
                       in_range=len(rows) < 2099 and 0 <= index < 2100)
        else:
            if name == "recall.ini":
                index, level, path = fields
                row.update(level=int(level), in_range=0 <= int(index) < 8 and 0 <= int(level) < 82)
            elif name == "EffectFileList.txt":
                index, path, value = fields
                row["value"] = int(value)
            else:
                index, path = fields
            row.update(index=int(index), path=path, key=_key(path))
        rows.append(row)
    return rows


def _json(value) -> str:
    return json.dumps(value, allow_nan=False, ensure_ascii=False, separators=(",", ":"))


def _write_rows(path: Path, rows: Iterator[dict]) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write("[")
        for i, row in enumerate(rows):
            output.write(",\n" if i else "\n")
            output.write(_json(row))
        output.write("\n]\n")


def _packed(root: Path, stats: dict, sources: Counter) -> list:
    archives = []
    for folder in ("Chef", "Effect"):
        counts = Counter()
        packs = sorted((root / folder).glob(f"{folder}Entity*.rpk"))
        for pack in packs:
            with pack.open("rb") as stream:
                entries = sorted(_members(stream), key=lambda e: e["offset"])
                for entry in entries:
                    key = _key(folder + "/" + entry["path"])
                    sources[key] += 1
                    entry["key"] = key
                    ext = key.rsplit(".", 1)[-1]
                    counts[ext] += 1
                    if ext == "r3e":
                        if entry["size"] < 4:
                            raise ValueError(f"short R3E in {pack}: {key}")
                        stream.seek(entry["offset"])
                        entry["version"] = struct.unpack("<I", _read(stream, 4))[0]
                        counts[f"r3e_v{entry['version']}"] += 1
                    if entry["stored_size"] < 0:
                        counts["negative_size"] += 1
            archives.append(dict(source=pack.relative_to(root).as_posix(), entries=entries))
        stats[f"{folder}_packed"] = dict(counts, archives=len(packs))
    return archives


def _loose(root: Path, stats: dict, sources: Counter) -> list[str]:
    files = []
    for folder in ("Chef", "Effect", "Synaptix/Assets/Mounts"):
        counts = Counter()
        for directory, _, names in os.walk(root / folder):
            for name in names:
                ext = name.rsplit(".", 1)[-1].lower()
                counts[ext] += 1
                if ext in ("spt", "r3e", "eff", "dds", "rft", "r3m", "r3t"):
                    path = (Path(directory) / name).relative_to(root).as_posix()
                    sources[_key(path)] += 1
                    files.append(path)
        stats[f"{folder}_loose"] = dict(sorted(counts.items()))
    return sorted(files)


def _scripts(root: Path, archives: list, files: list, entities: dict,
             sources: Counter, counts: Counter) -> Iterator[dict]:
    def parse(source, key, stream, offset, size):
        if size > 4 * 1024 * 1024:
            raise ValueError(f"oversized script: {source} at {offset}")
        stream.seek(offset)
        row = _script(_read(stream, size))
        row.update(source=source, key=key, offset=offset, size=size)
        counts[row["kind"]] += 1
        if row["kind"] != "unknown" and "end_line" not in row:
            counts["missing_end"] += 1
        counts["invalid_refs"] += len(row.get("invalid_refs", []))
        for _, op, _ in row["directives"]:
            if op in ("time", "dynamic_light", "magic_light", "quake_time", "screen_blur_time"):
                counts[op] += 1
        for ref in row["refs"]:
            if "entity_id" in ref:
                counts["entity_id"] += 1
                target = entities.get(ref["entity_id"])
                if target is None:
                    counts["unknown_entity_id"] += 1
                    continue
                ref.update(registry_line=target["line"], key=target["key"])
            else:
                counts["entity_file"] += 1
            ref["candidates"] = sources[ref["key"]]
            if not ref["candidates"]:
                counts["missing_ref_path"] += 1
        return row

    for archive in archives:
        source = archive["source"]
        with (root / source).open("rb") as stream:
            for e in archive["entries"]:
                if e["key"].endswith(".spt"):
                    yield parse(source, e["key"], stream, e["offset"], e["size"])
    for path in files:
        key = _key(path)
        if key.endswith(".spt") and key not in ("effect/magicsptlist.spt", "effect/effectentitylist.spt"):
            with (root / path).open("rb") as stream:
                yield parse(path, key, stream, 0, stream.seek(0, os.SEEK_END))


def _records(root: Path, files: list, profiles: dict, sources: Counter, counts: Counter):
    # Only unambiguous INDEX values are joined. A duplicate is still preserved
    # in the profile, rather than guessed to be first- or last-wins here.
    indices = defaultdict(list)
    for table, profile in profiles.items():
        for item in profile["rows"]:
            if item["in_range"]:
                indices[table, item["index"]].append(item)
    for path in files:
        if not path.lower().endswith(".eff"):
            continue
        scope = path.split("/", 1)[0]
        counts[f"{scope}_files"] += 1
        with (root / path).open("rb") as stream:
            for record in _eff(stream):
                record.update(source=path, key=_key(path))
                counts[f"{scope}_{record['size']}"] += 1
                for field in record.get("full_width", []):
                    counts["full_width_" + field] += 1
                for field in ("tex1", "tex2"):
                    if record[field] and not {field, "tex_prefix"}.intersection(record.get("full_width", [])):
                        try:
                            key = _key(record["tex_prefix"] + record[field])
                        except ValueError:
                            counts["invalid_texture_path"] += 1
                        else:
                            record[field + "_key"] = key
                            if not sources[key]:
                                counts["unmatched_texture_path"] += 1
                for slot in record["slots"]:
                    table = slot["table"]
                    counts[f"{scope}_{table}_slots"] += 1
                    matches = indices[table, slot["index"]]
                    if len(matches) == 1:
                        target = matches[0]
                        slot.update(section=target["section"], key=target["key"],
                                    candidates=target["candidates"])
                        if not target["candidates"]:
                            counts["missing_slot_path"] += 1
                    else:
                        counts["ambiguous_index" if matches else "unknown_index"] += 1
                yield record


def _weather(root: Path) -> list:
    # sub_8F3D20, text fallback only. No inferred mapping to magic IDs.
    materials = []
    for path in sorted((root / "Map").glob("*/[Tt][Ee][Xx]/[Mm]ain[Mm]aterial.mst")):
        keys = []
        for line, offset, raw in _lines(path.read_bytes()):
            fields = raw.lower().split()
            if fields[0] == b"end":
                break
            if fields[0] in (b"*weather", b"*haze", b"*special_weather"):
                keys.append(dict(line=line, offset=offset, name=_text(fields[0]),
                                 value=_float(float(fields[1]))))
        materials.append(dict(source=path.relative_to(root).as_posix(), keys=keys))
    return materials


def export_effects(client_root: Path, out_dir: Path) -> dict:
    """Write effects.json + two streaming JSON arrays; return compact counters."""
    root, out = client_root.resolve(), out_dir.resolve()
    if out == root or root in out.parents:
        raise ValueError("effect output must be outside the source client")
    out.mkdir(parents=True, exist_ok=True)
    stats, sources = {}, Counter()
    archives = _packed(root, stats, sources)
    files = _loose(root, stats, sources)
    stats["multi_source_keys"] = sum(v > 1 for v in sources.values())
    registries, profiles, tables = {}, {}, {}
    for name in ("MagicSptList", "EffectEntityList"):
        path = f"Effect/{name}.spt"
        registry = _registry((root / path).read_bytes(), name == "MagicSptList")
        registries[name] = dict(source=path, **registry)
        rows = registry["rows"]
        for row in rows:
            row["candidates"] = sources[row["key"]]
        stats[name] = dict(rows=len(rows), rejected=len(registry["rejected"]),
                           duplicates=sum("prior_line" in row for row in rows),
                           missing=sum(not row["candidates"] for row in rows),
                           several=sum(row["candidates"] > 1 for row in rows))
    entities = {r["id"]: r for r in registries["EffectEntityList"]["rows"] if "prior_line" not in r}
    for name in ("Particle", "Entity"):
        path = f"Chef/{name}.ini"
        profile = _profile((root / path).read_bytes(), name)
        profiles[name.lower()] = dict(source=path, **profile)
        rows = profile["rows"]
        for row in rows:
            row["key"] = _key(row["path"])
            row["candidates"] = sources[row["key"]]
        stats[name] = dict(rows=len(rows), index_differs=sum(r["index"] != r["section"] for r in rows),
                           missing=sum(not r["candidates"] for r in rows),
                           several=sum(r["candidates"] > 1 for r in rows))
    for name in TABLES:
        path = "Chef/" + name
        rows = _table((root / path).read_bytes(), name)
        tables[name] = dict(source=path, rows=rows)
        seen = set()
        for row in rows:
            seen.add((row.get("index", row.get("item")), row.get("level")))
            if "key" in row:
                row["candidates"] = sources[row["key"]]
        stats[name] = dict(rows=len(rows), duplicates=len(rows) - len(seen),
                           missing=sum(r.get("candidates") == 0 for r in rows),
                           outside=sum(r.get("in_range") is False for r in rows))
    weather = _weather(root)
    stats["weather"] = dict(materials=len(weather), directives=sum(len(m["keys"]) for m in weather))
    stats["scripts"] = Counter()
    stats["records"] = Counter()
    _write_rows(out / "effects_scripts.json", _scripts(root, archives, files, entities, sources, stats["scripts"]))
    _write_rows(out / "effects_records.json", _records(root, files, profiles, sources, stats["records"]))
    manifest = dict(schema=1, stats=stats, registries=registries, tables=tables, profiles=profiles,
                    archives=archives, loose=files, weather=weather, scripts="effects_scripts.json",
                    records="effects_records.json")
    (out / "effects.json").write_text(_json(manifest) + "\n", encoding="utf-8")
    return stats
