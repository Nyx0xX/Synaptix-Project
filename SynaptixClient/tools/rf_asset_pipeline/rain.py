"""MapEntity rain only. Profiles join the existing EBP references by entity_id."""
from __future__ import annotations

import io
import re
from pathlib import Path

from .binary_readers import EbpFile, normalize_rpk_key, parse_r3e, parse_r3m, parse_r3t
from .effects import _members
from .gltf_writer import RF_TO_GODOT_SCALE as UNIT


_SCRIPTS = {"m_tree/spt/t_rain01.spt", "m_tree/spt/t_rain02.spt"}
_SPRITE = "m_tree/t_rain02/t_rain02"
_KEYS = _SCRIPTS | {_SPRITE + ext for ext in (".r3e", ".r3m", ".r3t")}
_SLOTS = 23304  # 182 * 120 + 488 * 3; stock ceiling, not a density setting


def _sources(directory: Path) -> dict:
    """Index just the five virtual keys, without loading any pack bodies."""
    found = {}
    # All five stock members are in 52. Only inspect other directories if
    # the install has been repacked; the path checks below still apply.
    for pack in sorted(directory.glob("MapEntity*.rpk"), key=lambda p: p.name.lower() != "mapentity52.rpk"):
        with pack.open("rb") as stream:
            for entry in _members(stream):
                key = entry["path"].lower()
                if key in _KEYS:
                    if key in found:
                        raise ValueError(f"ambiguous rain source: {key}")
                    found[key] = (pack, entry["offset"], entry["size"])
        if len(found) == len(_KEYS):
            break
    return found


def _read(sources: dict, key: str) -> bytes:
    if key not in sources:
        raise ValueError(f"missing MapEntity rain member: {key}")
    pack, offset, size = sources[key]
    with pack.open("rb") as stream:
        stream.seek(offset)
        data = stream.read(size)
    if len(data) != size:
        raise ValueError(f"truncated rain member: {key}")
    return data


def _profile(data: bytes) -> dict:
    """Accept only the observed centered XZ boxes, gravity and four keyed ramps.

    A leading '-' is part of the token: neither -start_power nor -y_billboard
    matches the native strcmp. Reject unsupported active directives.
    """
    lines = [line.partition(b";")[0].strip() for line in data.splitlines()]
    tokens = b" ".join(lines).decode("ascii").lower()
    tokens = re.sub(r"rand\(\s*(-?\d+)\s*,\s*(\d+)\s*\)", r"rand(\1,\2)", tokens)
    words = iter(tokens.split())

    def take(expected: str = "") -> str:
        word = next(words, "")
        if not word or (expected and word != expected):
            raise ValueError(f"unsupported rain SPT token {word!r}, expected {expected!r}")
        return word

    def extent() -> float:
        match = re.fullmatch(r"rand\((-?\d+),(\d+)\)", take())
        if not match or int(match[1]) != -int(match[2]):
            raise ValueError("unsupported rain box")
        return int(match[2]) * UNIT

    take("[particle]")
    take("entity_file")
    entity = normalize_rpk_key(take())
    if entity != _SPRITE + ".r3e":
        raise ValueError(f"unsupported rain sprite: {entity}")
    take("num")
    count = int(take())
    take("pos")
    take("box")
    x = extent()
    take("0")
    z = extent()
    take("live_time")
    life = float(take())
    take("time_speed")
    speed = float(take())
    take("gravity")
    take("0")
    gravity = float(take())
    take("0")
    take("create_time_epsilon")
    epsilon = float(take())
    take("-start_power")
    extent()
    take("0")
    extent()
    take("start_color")
    for _ in range(3):
        take("255")
    take("start_scale")
    scale = float(take())
    take("start_alpha")
    alpha = int(take())
    take("alpha_type")
    take("3")
    take("-y_billboard")
    keys = [[0.0, alpha, scale]]
    for _ in range(4):
        take("time")
        time = float(take())
        take("alpha")
        alpha = int(take())
        take("scale")
        scale = float(take())
        if not keys[-1][0] < time <= life:
            raise ValueError("invalid rain key time")
        keys.append([time, alpha, scale])
    take("end")
    if (next(words, None) is not None or not 0 < count <= 120 or not speed > 0
            or not gravity < 0 or not epsilon >= 0
            or any(not (0 <= a <= 255 and s > 0) for _, a, s in keys)):
        raise ValueError("unsupported rain profile")
    return dict(entity_file=entity, num=count, box_half_xz_m=[x, z], live_time=life,
                time_speed=speed, gravity_y_m=gravity * UNIT, create_time_epsilon=epsilon,
                alpha_type=3, time_alpha_scale=keys)


def _sprite(sources: dict, out_map_dir: Path, map_name: str) -> dict:
    from PIL import Image

    mesh = parse_r3e(_read(sources, _SPRITE + ".r3e"))
    mats = parse_r3m(_read(sources, _SPRITE + ".r3m")).materials
    textures = parse_r3t(_read(sources, _SPRITE + ".r3t")).textures
    if (len(mesh.mat_groups) != 1 or len(mesh.faces) != 1 or len(mesh.vertex_ids) != 4
            or len(mesh.uvs) != 4 or len(mats) != 1 or mesh.mat_groups[0].mtl_id != 0):
        raise ValueError("unsupported rain quad")
    slot = mats[0].layers[0].tex_id
    if not 1 <= slot <= len(textures):
        raise ValueError("invalid rain texture slot")
    texture = textures[slot - 1]
    left, bottom, _ = map(min, zip(*mesh.vertices))
    right, top, _ = map(max, zip(*mesh.vertices))
    # QuadMesh +Z: U increases with X and V decreases with Y.
    for index, uv in zip(mesh.vertex_ids, mesh.uvs):
        x, y, _ = mesh.vertices[index]
        if uv != ((x - left) / (right - left), (top - y) / (top - bottom)):
            raise ValueError("unsupported rain sprite UVs")
    rel = f"{map_name}_entities/textures/t_rain02.png"
    path = out_map_dir / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    with Image.open(io.BytesIO(texture.unlocked_dds)) as image:
        image.convert("RGBA").save(path, "PNG")
    return dict(texture_rel=rel, texture_source=texture.name, tex_id=slot,
                size_m=[(right - left) * UNIT, (top - bottom) * UNIT],
                center_m=[(right + left) * UNIT / 2, (top + bottom) * UNIT / 2])


def export_rain(client_root: Path, out_map_dir: Path, map_name: str, ebp: EbpFile) -> dict:
    """Merge at manifest root; references already contain the transformed rows."""
    definitions = {d.entity_id: d for d in ebp.entity_defs
                   if d.is_particle and normalize_rpk_key(d.name) in _SCRIPTS}
    result = dict(rain_emitter_count=0, rain_particle_count=0, rain_profiles=[])
    if not definitions:
        return result
    counts = dict.fromkeys(definitions, 0)
    for row in ebp.entity_placements:
        if row.entity_id in counts:
            counts[row.entity_id] += 1
    if not any(counts.values()):
        return result
    sources = _sources(client_root / "Map" / "Entity")
    for eid, count in counts.items():
        if not count:
            continue
        definition = definitions[eid]
        key = normalize_rpk_key(definition.name)
        profile = _profile(_read(sources, key))
        profile.update(entity_id=eid, source_key=key, placements=count,
                       fade_m=[definition.fade_start * UNIT, definition.fade_end * UNIT])
        result["rain_profiles"].append(profile)
        result["rain_emitter_count"] += count
        result["rain_particle_count"] += count * profile["num"]
    if result["rain_particle_count"] > _SLOTS:
        raise ValueError("rain exceeds supported map particle budget")
    result["rain_sprite"] = _sprite(sources, out_map_dir, map_name)
    return result
