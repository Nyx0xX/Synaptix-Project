"""Offline NPC bundles. File-stem matches are not Resource.edf model IDs."""

from __future__ import annotations

from dataclasses import dataclass
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import struct
from typing import Any, Iterator

from . import (
    RF_TO_GODOT_SCALE, export_character_to_glb, inspect_dds,
    parse_ani, parse_bbx, parse_bn, parse_msh,
)
from .binary_readers import _rfs_name


@dataclass(frozen=True)
class Source:
    path: Path
    name: str
    offset: int
    size: int

    def read(self, limit: int | None = None) -> bytes:
        length = self.size if limit is None else min(limit, self.size)
        with self.path.open("rb") as stream:
            stream.seek(self.offset)
            data = stream.read(length)
        if len(data) != length:
            raise ValueError(f"Short read: {self.path.name}:{self.name}")
        return data

    def describe(self) -> dict[str, Any]:
        return dict(file=self.path.name, entry=self.name, offset=self.offset, size=self.size)


def entries(path: Path) -> Iterator[Source]:
    """Read just the RFS table, never materialize an entire archive."""
    size = path.stat().st_size
    with path.open("rb") as stream:
        if size < 4:
            raise ValueError(f"Truncated RFS count: {path}")
        count, = struct.unpack("<I", stream.read(4))
        end = 4 + count * 64
        if end > size:
            raise ValueError(f"Truncated RFS table: {path}")
        for i in range(count):
            raw, offset, length = struct.unpack("<56sII", stream.read(64))
            if offset < end or offset + length > size:
                raise ValueError(f"Invalid RFS range: {path} entry {i}")
            yield Source(path, _rfs_name(raw)[0], offset, length)


def selected(files: dict[str, Path]) -> Iterator[Path]:
    """Same order as RfsDirectoryResolver._load_selected_archives."""
    if "rfsinfo.dat" in files:
        seen = set()
        for line in files["rfsinfo.dat"].read_text(encoding="latin1").splitlines():
            token = line.strip()
            if not token or token.startswith(("#", ";")):
                continue
            key = token.replace("\\", "/").rsplit("/", 1)[-1].lower()
            path = files.get(key) or files.get(key + ".rfs")
            if path and path not in seen:
                seen.add(path)
                yield path
    else:
        for i in range(1024):
            path = files.get(f"data{i}.rfs")
            if not path:
                break
            yield path


class Directory:
    """Case-insensitive, first selected RFS entry wins, then loose files."""

    def __init__(self, directory: Path):
        self.files = {p.name.lower(): p for p in sorted(directory.iterdir()) if p.is_file()}
        self.archives = list(selected(self.files))
        self.index: dict[str, Source] = {}
        for path in self.archives:
            for source in entries(path):
                self.index.setdefault(source.name.lower(), source)
        for name, path in self.files.items():
            if path.suffix.lower() not in (".rfs", ".dat"):
                self.index.setdefault(name, Source(path, path.name, 0, path.stat().st_size))

    def texture(self, name: str) -> Source | None:
        base = name.replace("\\", "/").rsplit("/", 1)[-1].strip().lower()
        stem = Path(base).stem
        for candidate in (base, stem + ".dds", stem + ".rft"):
            source = self.index.get(candidate)
            if source and source.size >= 128:
                return source
        return None


def _clips(stem: str, ani: Directory, bones: set[str]):
    # Keep variants distinct. Do not bind similarly named models or invent
    # a walk/attack if the only motion is a peace stand.
    pattern = re.compile(re.escape(stem) + r"_([a-z0-9]+_\d\d_\d\d)\.ani")
    matches = {m[1]: src for key, src in ani.index.items() if (m := pattern.fullmatch(key))}
    priority = ("peacestand_01_00", "peacestand_02_00", "peaceidle_01_00", "peaceidle_02_00")
    animations, sources = [], {}
    for key in dict.fromkeys((*priority, *sorted(matches))):
        if key not in matches:
            continue
        source = matches[key]
        clip = parse_ani(source.read())
        if not any(t.bind_gate and t.name.lower() in bones and (t.rotations or t.positions or t.scales)
                   for t in clip.tracks):
            raise ValueError(f"Unbound ANI: {source.name}")
        label = "Idle" if not animations and key in priority else key
        animations.append((label, clip))
        sources[label] = source.describe()
    if not animations:
        raise ValueError("No matching ANI")
    return animations, sources


def _load(stem: str, dirs: dict[str, Directory]):
    if not re.fullmatch(r"[a-z0-9_]+", stem):
        raise ValueError("Unsupported NPC stem")
    bone = dirs["Bone"].index.get(stem + ".bn")
    if not bone:
        raise ValueError("No same-stem BN")
    skeleton = parse_bn(bone.read())
    mesh_source = dirs["Mesh"].index[stem + ".msh"]
    mesh = parse_msh(mesh_source.read())
    if not any(o.vertices and o.indices for o in mesh.objects):
        raise ValueError("No triangles")
    animations, clips = _clips(stem, dirs["Ani"], {b.record.name.lower() for b in skeleton.bones})
    record = dict(kind="npc", name=stem, skeleton=bone.name, source_msh=mesh_source.name,
                  unit_scale=RF_TO_GODOT_SCALE, clips={k: v["entry"] for k, v in clips.items()},
                  sources=dict(mesh=mesh_source.describe(), bone=bone.describe(), animations=clips))
    box = dirs["Bone"].index.get(stem + ".bbx")
    if box:
        bounds = parse_bbx(box.read())
        if not all(math.isfinite(x) for x in (*bounds.bb_max, *bounds.bb_min)):
            raise ValueError("Non-finite BBX")
        record["bounds_rf"] = dict(name=bounds.name, maximum=bounds.bb_max, minimum=bounds.bb_min,
                                   ordered=all(lo <= hi for lo, hi in zip(bounds.bb_min, bounds.bb_max)))
        record["sources"]["bbx"] = box.describe()
    textures = {}
    for obj in mesh.objects:
        ref = obj.record.diffuse_tex
        if obj.vertices and ref:
            src = dirs["Tex"].texture(ref)
            if not src:
                raise ValueError(f"Missing diffuse: {ref}")
            key = Path(ref.replace("\\", "/")).stem.lower()
            if textures.setdefault(key, src) != src:
                raise ValueError(f"Ambiguous diffuse: {ref}")
    record["sources"]["textures"] = {k: v.describe() for k, v in textures.items()}
    return record, skeleton, mesh, animations, textures


def export_npcs(client_root: Path, out_dir: Path) -> list[dict[str, Any]]:
    """Export complete same-stem candidates, with explicit exceptions in npcs/coverage.json."""
    # Late import: convert_rf_assets also imports this module for CLI dispatch.
    from convert_rf_assets import (
        _append_manifest, enforce_write_guardrail, maybe_transcode_dds_to_webp, sha256_file,
    )

    folder = out_dir / "npcs"
    enforce_write_guardrail(client_root, out_dir)
    enforce_write_guardrail(client_root, folder)
    enforce_write_guardrail(client_root, folder / "textures")
    root = client_root / "Character" / "Npc"
    dirs = {name: Directory(root / name) for name in ("Bone", "Mesh", "Ani", "Tex")}
    stems = sorted(name[:-4] for name in dirs["Mesh"].index if name.endswith(".msh"))
    saved: dict[Source, str] = {}
    results, skipped = [], {}
    for stem in stems:
        try:
            record, skeleton, mesh, animations, textures = _load(stem, dirs)
            uris = {}
            for key, src in textures.items():
                if src not in saved:
                    _, dds = inspect_dds(src.read())
                    # Never pass an asset-supplied path to the filesystem.
                    target = folder / "textures" / sha256(dds).hexdigest()
                    saved[src] = maybe_transcode_dds_to_webp(dds, target).relative_to(folder).as_posix()
                uris[key] = saved[src]
            glb = folder / f"npc_{stem}.glb"
            stats = export_character_to_glb(skeleton, [mesh], animations, glb,
                                            texture_uris=uris, unit_scale=RF_TO_GODOT_SCALE)
        except (ValueError, struct.error) as exc:
            skipped[stem] = str(exc)
            continue
        record.update(stats=stats, textures_extracted=len(uris), glb_file=str(glb.relative_to(out_dir)),
                      glb_sha256=sha256_file(glb))
        _append_manifest(out_dir, record)
        results.append(record)
    folder.mkdir(parents=True, exist_ok=True)
    coverage = dict(mesh_candidates=len(stems), exported=len(results), skipped=skipped)
    (folder / "coverage.json").write_text(json.dumps(coverage, indent=2), encoding="utf8")
    print(f"NPCs: {len(results)}/{len(stems)} exported; exclusions in {folder / 'coverage.json'}")
    if not results:
        raise ValueError("No exportable NPC bundles")
    return results
