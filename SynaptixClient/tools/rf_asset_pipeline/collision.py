"""Offline BSP v39 / EBP v20 collision evidence, not a physics policy.

All IDs are disk IDs. See evidence/collision.md for the native branches, raw
offsets and limitations (in particular material bits vs runtime face bits).
"""

from __future__ import annotations

import math
from pathlib import Path
import re
import struct

from .binary_readers import (
    BSP_HEADER_SIZE, EBP_HEADER_SIZE, BspFile, EbpFile, R3mFile, RfBinaryFormatError,
)
from .gltf_writer import RF_TO_GODOT_SCALE


def _sections(path: Path, version: int, header_size: int, wanted: tuple[int, ...]):
    """Supplement legacy parsed files without reading the render data again."""
    with path.open("rb") as stream:
        header = stream.read(header_size)
        if len(header) != header_size or struct.unpack_from("<I", header)[0] != version:
            raise RfBinaryFormatError(f"Unexpected collision header: {path}")
        end = path.stat().st_size
        parts = {}
        for i in range(max(wanted) + 1):
            # Native reads sequentially, including Dungeon00's displaced entries.
            size = struct.unpack_from("<I", header, 8 + i * 8)[0]
            if stream.tell() + size > end:
                raise RfBinaryFormatError(f"{path}: truncated section {i}")
            if i in wanted:
                parts[i] = stream.read(size)
            else:
                stream.seek(size, 1)
    return parts


def _bounds(root, vertices):
    if root is not None:
        source = "bsp_node_1"
    elif vertices:
        # This is a raw envelope, not necessarily world space for animated objects.
        source = "bsp_float_vertices"
        root = [fn(p[i] for p in vertices) for fn in (min, max) for i in range(3)]
    else:
        return {"bounds_source": None, "bounds_rf": None, "bounds_m": None}
    if len(root) != 6 or not all(map(math.isfinite, root)) or any(
        root[i] > root[i + 3] for i in range(3)
    ):
        raise RfBinaryFormatError("Invalid BSP bounds")
    labels = ("min_x", "min_y", "min_z", "max_x", "max_y", "max_z")
    x0, y0, z0, x1, y1, z1 = root
    metric = (v * RF_TO_GODOT_SCALE for v in (x0, y0, -z1, x1, y1, -z0))
    return {"bounds_source": source, "bounds_rf": dict(zip(labels, root)),
            "bounds_m": dict(zip(labels, metric))}


def _material_flags(r3m, mtl_id):
    # sub_8DF730:762386-394, sub_8F3620:774487-521. Absent layers are zero-filled.
    if mtl_id == -1:
        return [], 0
    if r3m is None or not 0 <= mtl_id < len(r3m.materials):
        return None, None
    flags = [layer.flags for layer in r3m.materials[mtl_id].layers[:2]]
    first, second = (flags + [0, 0])[:2]
    bits = 0x40 if first & 0x20000 else 0
    if first & 0x40000 or second & 0x8000:
        bits |= 0x20
    return flags, bits


def surface_policies(r3m: R3mFile | None) -> dict:
    """Keep native query bits separate from the Track 7 lava/wading policy."""
    result = {}
    for index, mat in enumerate(r3m.materials if r3m else ()):
        _, flags = _material_flags(r3m, index)
        name = mat.name.lower()
        if flags & 0x20:
            fluid = "WATER"
        elif re.match(r"^(v|cave|tower)_lava(?:_|$)", name):
            fluid = "LAVA"
        elif re.match(r"^polar_water_", name):
            fluid = "WATER"
        else:
            fluid = ""
        result[mat.name] = {
            "face_flags": flags, "fluid": fluid,
            "floor_proxy": fluid == "LAVA" or (fluid == "WATER" and not flags & 0x40),
        }
    return result


def _groups(bsp, r3m):
    # Section 3 indexes repeated IDs in section 1, not the draw order in section 50.
    membership = bsp.collision_membership
    if membership and (len(membership) != len(bsp.faces) or max(membership) > 1):
        raise RfBinaryFormatError("Invalid BSP face membership")
    groups = []
    for i, group in enumerate(bsp.mat_groups):
        start, count = group.face_start_id, group.face_num
        if start < 0 or count < 0 or start + count > len(bsp.face_ids):
            raise RfBinaryFormatError(f"BSP group {i}: invalid face span")
        used = None
        if membership:
            used = 0
            for j in range(start, start + count):
                face = bsp.face_ids[j]
                if not 0 <= face < len(membership):
                    raise RfBinaryFormatError(f"BSP group {i}: invalid face {face}")
                used += membership[face]
        layers, mask = _material_flags(r3m, group.mtl_id)
        groups.append({
            "id": i, "attr": group.attr, "object_id": group.object_id,
            "mtl_id": group.mtl_id, "face_start_id": start, "face_count": count,
            "collision_face_count": used, "layer_flags_0_1": layers,
            "material_face_flags": mask,
            "height_skip_by_material": bool(mask & 0x40) if mask is not None else None,
        })
    return groups


def _wall_refs(ids, spans, line_count):
    if ids is None or spans is None:
        return None
    refs = set()
    for start, count in spans:
        if start < 0 or count < 0 or start + count > len(ids):
            raise RfBinaryFormatError("Invalid EBP collision leaf span")
        for i in range(start, start + count):
            line = ids[i]
            if not 0 < line < line_count:
                raise RfBinaryFormatError(f"Invalid EBP leaf wall ID {line}")
            refs.add(line)
    return refs


def _walls(ebp, ids, spans):
    lines = ebp.wall_lines
    vertices = ebp.collision_vertices
    references = _wall_refs(ids, spans, len(lines))
    scale = RF_TO_GODOT_SCALE

    def endpoint(idx):
        if not 0 < idx < len(vertices) or not all(map(math.isfinite, vertices[idx])):
            raise RfBinaryFormatError(f"Invalid EBP wall vertex {idx}")
        x, y, z = vertices[idx]
        return [x * scale, y * scale, -z * scale]

    walls = []
    for i, line in enumerate(lines):
        if not i:
            if any((line.attr, line.start_v, line.end_v, line.height, line.front, line.back)):
                raise RfBinaryFormatError("Expected EBP wall sentinel at index 0")
            continue
        if not math.isfinite(line.height) or not (
            0 <= line.front < len(lines) and 0 <= line.back < len(lines)
        ):
            raise RfBinaryFormatError(f"Invalid EBP wall {i}")
        walls.append({
            "id": i, "attr": line.attr, "start_v": line.start_v, "end_v": line.end_v,
            "start_m": endpoint(line.start_v), "end_m": endpoint(line.end_v),
            "height_m": line.height * scale, "front": line.front, "back": line.back,
            "leaf_referenced": i in references if references is not None else None,
        })
    return walls


def map_collision(bsp: BspFile, ebp: EbpFile | None, r3m: R3mFile | None = None,
                  *, bsp_path: Path | None = None, ebp_path: Path | None = None) -> dict:
    """Return JSON metadata; supply the matching original paths for legacy readers.

    Without retained sections or paths the raw float envelope is labelled as such,
    and unknown leaf membership and material-derived flags remain null.
    """
    node = bsp.root_node
    # Native sub_8E3410 starts at node 1. Section 2 record 0 is a sentinel.
    if not any(node) and bsp_path is not None:
        nodes = _sections(bsp_path, 39, BSP_HEADER_SIZE, (2,))[2]
        if len(nodes) < 48 or len(nodes) % 24:
            raise RfBinaryFormatError("Invalid BSP node section")
        node = nodes[24:48]
    if node and len(node) != 24:
        raise RfBinaryFormatError("Invalid BSP root node")
    root = struct.unpack_from("<6h", node, 12) if any(node) else None
    groups = _groups(bsp, r3m)
    walls = []
    if ebp is not None:
        ids = getattr(ebp, "line_ids", None)
        spans = getattr(ebp, "line_spans", None)
        if ebp_path is not None:
            parts = _sections(ebp_path, 20, EBP_HEADER_SIZE, (2, 3))
            if len(parts[2]) % 2 or len(parts[3]) % 6:
                raise RfBinaryFormatError("Invalid EBP collision sections")
            ids = [idx for idx, in struct.iter_unpack("<H", parts[2])]
            spans = list(struct.iter_unpack("<IH", parts[3]))
        if spans is not None and len(bsp.directory) > 3 and len(spans) * 25 != bsp.directory[3].size:
            raise RfBinaryFormatError("BSP/EBP leaf counts disagree")
        walls = _walls(ebp, ids, spans)
    return {
        "schema": 1, "unit_scale": RF_TO_GODOT_SCALE,
        "godot_layers": {"solid_mask": 3, "ground_ray_mask": 2, "wall_mask": 3, "visual_only": 0},
        **_bounds(root, bsp.f_vertices),
        "wall_lines": walls, "wall_height_mode": "relative_to_each_endpoint_y",
        "groups": groups,
        # sub_8D0A90:750245-278. This is a height query, NOT a slope-angle limit.
        "height_query": {
            "source": "sub_8D0A90", "max_step_rf": 25.0,
            "min_half_window_rf": 23.0, "half_window_per_step_rf": 1.730000019073486,
            "skip_face_mask": 0x40,
        },
        "wall_probe_y_offset_rf": 16.0,  # sub_8DD690:760313-315
    }
