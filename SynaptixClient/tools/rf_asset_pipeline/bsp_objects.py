"""BSP v39 animated objects: sections 5/6, not skeletal .ani ticks.

RF_Online_415.bin.c:766148-766171,759950-759988 (load), 759654-759810
(sampling), 759894-759925,761424-761428 (object id, loop and frame clock).
"""

from __future__ import annotations

import math
import struct
from typing import TYPE_CHECKING, Sequence

from .binary_readers import R3eAniObject, RfBinaryFormatError

if TYPE_CHECKING:
    from .gltf_writer import _BinBuilder


_OBJECT = struct.Struct("<HHiiii14fiii")
_POSITION = struct.Struct("<4f")
_ROTATION = struct.Struct("<5f")
_SCALE = struct.Struct("<8f")
_FPS = 30.0


def parse_objects(objects: bytes, tracks: bytes) -> tuple[R3eAniObject, ...]:
    """Read whole records; preserve raw float frames, pre-roll and duplicate keys."""
    if len(objects) % _OBJECT.size:
        raise RfBinaryFormatError("Truncated BSP section 5 object record")

    def keys(oid: int, offset: int, count: int, layout: struct.Struct) -> tuple:
        if not count:
            return ()
        end = offset + count * layout.size
        if count < 0 or offset < 0 or end > len(tracks):
            raise RfBinaryFormatError(f"BSP object {oid}: invalid section 6 range at {offset}")
        result = []
        for key in layout.iter_unpack(memoryview(tracks)[offset:end]):
            if not all(map(math.isfinite, key)) or (result and key[0] < result[-1][0]):
                raise RfBinaryFormatError(f"BSP object {oid}: invalid key at {offset + len(result) * layout.size}")
            # R3eAniObject.scale_track stores frame + XYZ, not the scale-axis quaternion.
            result.append(key[:4] if layout is _SCALE else key)
        return tuple(result)

    result = []
    for oid, row in enumerate(_OBJECT.iter_unpack(objects), 1):
        flag, parent, frames, pc, rc, sc = row[:6]
        if frames < 0 or not all(map(math.isfinite, row[6:20])):
            raise RfBinaryFormatError(f"BSP object {oid}: invalid frame count or rest transform")
        result.append(R3eAniObject(
            flag=flag, parent=parent, frames=frames,
            scale=row[6:9], scale_quat=row[9:13], pos=row[13:16], quat=row[16:20],
            pos_track=keys(oid, row[20], pc, _POSITION),
            rot_track=keys(oid, row[21], rc, _ROTATION),
            scale_track=keys(oid, row[22], sc, _SCALE),
        ))
    return tuple(result)


def _unit(q: Sequence[float]) -> list[float]:
    length = math.hypot(*q)
    if not length or not math.isfinite(length):
        raise RfBinaryFormatError("Invalid BSP object quaternion")
    return [v / length for v in q]


def _rotation(x: float, y: float, z: float, w: float) -> list[float]:
    # Row-vector RF rotation, then change basis to local (x,z,-y).
    return _unit((-x, -z, y, w))


def _scale(x: float, y: float, z: float) -> list[float]:
    return [x, z, y]


def object_local_xyz(obj: R3eAniObject, x: float, y: float, z: float) -> tuple[float, float, float]:
    """Correct static scale orientation in raw local XYZ, *before* vertex axis conversion.

    Native row vectors use p @ inv(A) @ S @ A @ R (759979-759986, 723108-723129).
    A single glTF TRS node only applies S @ R. Bake the residual into the local
    points before computing normals, keeping rotation and translation animatable.
    """
    sx, sy, sz = obj.scale
    qx, qy, qz, qw = obj.scale_quat
    # Rotations that mix only equally scaled axes commute with S.
    if not ((qx and sy != sz) or (qy and sx != sz) or (qz and sx != sy)):
        return x, y, z
    if not all(obj.scale) or obj.scale_track:
        raise RfBinaryFormatError("Cannot bake oriented zero or animated BSP scale")
    qx, qy, qz, qw = _unit(obj.scale_quat)

    def rotate(a: float, b: float, c: float, w: float) -> tuple[float, float, float]:
        u, v, t = 2*(qy*c - qz*b), 2*(qz*a - qx*c), 2*(qx*b - qy*a)
        return a + w*u + qy*t - qz*v, b + w*v + qz*u - qx*t, c + w*t + qx*v - qy*u

    a, b, c = rotate(x, y, z, qw)
    a, b, c = rotate(a*sx, b*sy, c*sz, -qw)
    return a/sx, b/sy, c/sz


def _at_zero(left: list[float], right: list[float], t: float) -> list[float]:
    """Split a pre-roll interval at 0, rather than moving its first key to 0."""
    a, b = 1 - t, t
    if len(left) == 4:
        # Already hemisphere-aligned. Native sub_8A7F50:722930-722970
        # switches to linear blending for nearly coincident rotations.
        dot = sum(x * y for x, y in zip(left, right))
        if 1 - dot >= 0.05:
            angle = math.acos(dot)
            a, b = math.sin(a * angle), math.sin(b * angle)
    value = [a * x + b * y for x, y in zip(left, right)]
    return _unit(value) if len(left) == 4 else value


def _sampler(bb: _BinBuilder, track: tuple, frames: int, convert, rest: list[float]) -> dict:
    if frames <= 0 or track[-1][0] > frames:
        raise RfBinaryFormatError("BSP object track outside declared loop")
    samples = []
    previous = rest
    for frame, *raw in track:
        value = convert(*raw)
        if len(value) == 4 and sum(x * y for x, y in zip(previous, value)) < 0:
            value = [-v for v in value]
        previous = value
        if samples and frame == samples[-1][0]:
            samples.pop()
        if frame <= 0:
            samples.clear()
        elif samples and samples[-1][0] < 0:
            start, left = samples.pop()
            samples.append((0.0, _at_zero(left, value, -start / (frame - start))))
        samples.append((frame, value))

    # sub_8DC730 holds the last key outside all intervals. The loop period
    # is the record's frame count, not necessarily the last key (neutralA #11).
    if samples[-1][0] < 0:
        samples = [(0.0, samples[-1][1])]
    if samples[-1][0] < frames:
        samples.append((frames, samples[-1][1]))

    layout = struct.Struct(f"<{len(samples)}f")
    times = layout.pack(*(frame / _FPS for frame, _ in samples))
    seconds = layout.unpack(times)
    if any(x >= y for x, y in zip(seconds, seconds[1:])):
        raise RfBinaryFormatError("BSP animation times collide at float32 precision")
    width = len(rest)
    values = b"".join(struct.pack(f"<{width}f", *v) for _, v in samples)
    return {
        "input": bb.push_accessor(times, 5126, len(samples), "SCALAR",
                                  min_vals=[seconds[0]], max_vals=[seconds[-1]]),
        "output": bb.push_accessor(values, 5126, len(samples), f"VEC{width}"),
        "interpolation": "LINEAR",
    }


def add_object_motion(objects: Sequence[R3eAniObject], nodes: list[dict],
                      bb: _BinBuilder, unit_scale: float) -> list[dict]:
    """Set rest TRS on tagged nodes in place; return independent runtime-loopable clips."""
    def translation(x: float, y: float, z: float) -> list[float]:
        return [x * unit_scale, z * unit_scale, -y * unit_scale]

    targets: dict[int, list[int]] = {}
    for index, node in enumerate(nodes):
        oid = node.get("extras", {}).get("rf_object_id", 0)
        if oid == 0:
            continue
        if type(oid) is not int or not 1 <= oid <= len(objects) or "matrix" in node:
            raise RfBinaryFormatError(f"Invalid BSP object node {index}: {oid}")
        targets.setdefault(oid, []).append(index)

    clips = []
    for oid, indices in sorted(targets.items()):
        obj = objects[oid - 1]
        if obj.parent:
            raise RfBinaryFormatError(f"BSP object {oid}: non-root motion is not supported")
        channels, samplers = [], []
        for path, raw, track, convert in (
            ("translation", obj.pos, obj.pos_track, translation),
            ("rotation", obj.quat, obj.rot_track, _rotation),
            ("scale", obj.scale, obj.scale_track, _scale),
        ):
            rest = convert(*raw)
            for index in indices:
                nodes[index][path] = rest.copy()
            if track:
                sampler = _sampler(bb, track, obj.frames, convert, rest)
                for index in indices:
                    channels.append({"sampler": len(samplers), "target": {"node": index, "path": path}})
                samplers.append(sampler)
        if channels:
            clips.append({"name": f"BSP_{oid}", "samplers": samplers, "channels": channels})
    return clips
