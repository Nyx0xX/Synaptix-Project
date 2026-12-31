"""Zero-dependency binary glTF 2.0 (`.glb`) writer for Godot 4.8 Forward+ import.

Exports:
- Static & sub-object RF `.bsp` v39 level geometry partitioned into 2D XZ spatial sector
  chunks (`<= 64` surfaces per glTF `Mesh`, strictly below Godot 4.8's
  `RenderingServerEnums::MAX_MESH_SURFACES = 256`), merged per `(sector, mtl_id)` for draw-call
  efficiency and frustum culling, converted from RF DirectX9 LHS `(x, y, z)` to Godot 4.8 RHS
  metric `(x * 0.1, y * 0.1, -z * 0.1)`, with `TEXCOORD_0`, `TEXCOORD_1` (lightmap UV), `COLOR_0`,
  and external `StreamedTexture2D`-ready `.webp`/`.dds` material bindings.
- Multi-part skinned RF `.bn` + `.msh` + `.ani` characters with spec-compliant TRS bone
  decomposition, exact `matBindWorld * inv(bone.matBindWorld)` skinning (`skeletal_runtime_contracts.md`
  §4.3 Loop 2), 3ds Max `+Z` up -> Godot `+Y` up (`-Z` forward) root orientation, and `5000.0` ticks/sec
  (`160` ticks/frame = `31.25` FPS, `sub_75EE60`) animation tracks with `sub_9064C0` `negate qw`.
"""

from __future__ import annotations

from collections import defaultdict
import json
import math
from pathlib import Path
import struct
from typing import Any, Sequence

from .protected import refuse
from .binary_readers import (
    AniFile,
    BspFile,
    MeshFile,
    R3eAniObject,
    R3eFile,
    R3mFile,
    RfBinaryFormatError,
    SkeletonFile,
)
from .bsp_objects import add_object_motion, object_local_xyz, parse_objects
from .geometry import fan_geometry, normal_groups, protect_fans, split_boundary

GLB_MAGIC = 0x46546C67  # b"glTF" LE
GLB_VERSION = 2
CHUNK_TYPE_JSON = 0x4E4F534A  # b"JSON"
CHUNK_TYPE_BIN = 0x004E4942   # b"BIN\0"

# Canonical 4.15 clock (`sub_75EE60`, `skeletal_file_formats.md` §5): 5000.0 ticks/sec (160 ticks = 31.25 FPS)
ANI_TICKS_PER_SECOND = 5000.0

# Canonical metric scale: 10.0 RF world units = 1.0 Godot meter (`_EYE_POINT = 16` -> `1.6 m`, `belmale.bbx` `16.5` -> `1.65 m`)
RF_TO_GODOT_SCALE = 0.1

# Hard surface ceiling per glTF Mesh (`<< 256` Godot `RenderingServerEnums::MAX_MESH_SURFACES`)
MAX_SURFACES_PER_MESH = 64

# Default 2D XZ macro-sector grid size in RF world units (`24576.0` RF units = `2,457.6 m` per sector).
# Centered on the map's XZ bounding box so entire HQ fortresses + sky/vista rings merge shared materials
# into 1 sector (~102 draw calls instead of 246), while massive open battlefields still partition cleanly.
DEFAULT_BSP_SECTOR_SIZE_RF = 24576.0

# Pure rotation (det = +1) mapping 3ds Max Biped (+Z up, -Y front) -> Godot 4.8 (+Y up, -Z forward):
# R = RotY(180 deg) * RotX(-90 deg) => (x, y, z) -> (-x, z, y)
CHAR_ZUP_TO_GODOT_YUP_QUAT = [0.0, math.sqrt(0.5), math.sqrt(0.5), 0.0]


def pack_glb(gltf_dict: dict[str, Any], bin_blob: bytes) -> bytes:
    """Pack logical (unpadded) BIN data, without mutating the exporter's document."""
    import re
    from urllib.parse import quote, unquote

    doc = gltf_dict.copy()
    if bin_blob and "buffers" not in doc:
        doc["buffers"] = [{"byteLength": len(bin_blob)}]
    buffers = doc.get("buffers", [])
    if bin_blob:
        if (not buffers or "uri" in buffers[0] or type(buffers[0].get("byteLength")) is not int
                or buffers[0]["byteLength"] != len(bin_blob)):
            raise RfBinaryFormatError("GLB buffers[0] must describe the unpadded BIN payload")
    elif buffers and "uri" not in buffers[0]:
        raise RfBinaryFormatError("Missing GLB BIN payload")

    # All four exporters supply filesystem-relative names, not necessarily URI escaped.
    # Preserve already-escaped octets on a second packing pass.
    images = [image.copy() for image in doc.get("images", [])]
    for image in images:
        uri = image.get("uri", "")
        if uri and not re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", uri):
            path = re.sub(r"%(?![0-9A-Fa-f]{2})", "%25", uri.replace("\\", "/"))
            image["uri"] = quote(path, safe="/%:@!$&'()*+,;=")
    if images:
        doc["images"] = images

    # Core texture.source is PNG/JPEG only. Preserve explicit extension + fallback
    # pairs. With no fallback the codec extension must also be required.
    textures = [tex.copy() for tex in doc.get("textures", [])]
    for tex in textures:
        if "source" not in tex:
            continue
        source = tex["source"]
        if type(source) is not int or not 0 <= source < len(images):
            raise RfBinaryFormatError("Invalid texture.source image index")
        image = images[source]
        uri = image.get("uri", "")
        mime = image.get("mimeType", "").lower()
        if uri.startswith("data:"):
            mime = uri[5:].split(";", 1)[0].lower()
        elif uri:
            mime = {".webp": "image/webp", ".dds": "image/vnd-ms.dds"}.get(
                Path(unquote(uri)).suffix.lower(), mime)
        ext = {"image/webp": "EXT_texture_webp", "image/vnd-ms.dds": "MSFT_texture_dds"}.get(mime)
        if ext:
            tex["extensions"] = {**tex.get("extensions", {}), ext: {"source": tex.pop("source")}}
            for key in ("extensionsUsed", "extensionsRequired"):
                if ext not in doc.get(key, []):
                    doc[key] = [*doc.get(key, []), ext]
    if textures:
        doc["textures"] = textures

    try:
        raw = json.dumps(doc, separators=(",", ":"), allow_nan=False).encode("utf-8")
    except ValueError as exc:
        raise RfBinaryFormatError(f"Invalid GLB JSON: {exc}") from exc
    json_pad, bin_pad = -len(raw) % 4, -len(bin_blob) % 4
    total = 20 + len(raw) + json_pad + (8 + len(bin_blob) + bin_pad if bin_blob else 0)
    if total > 0xFFFFFFFF:
        raise RfBinaryFormatError("GLB exceeds 32-bit container length")
    header = struct.pack("<5I", GLB_MAGIC, GLB_VERSION, total, len(raw) + json_pad, CHUNK_TYPE_JSON)
    bin_header = struct.pack("<II", len(bin_blob) + bin_pad, CHUNK_TYPE_BIN) if bin_blob else b""
    return b"".join((header, raw, b" " * json_pad, bin_header, bin_blob, b"\0" * bin_pad))


def unpack_glb(glb_bytes: bytes) -> tuple[dict[str, Any], bytes]:
    """Check framing before slicing and return logical BIN bytes, excluding padding."""
    if len(glb_bytes) < 20:
        raise RfBinaryFormatError("Truncated GLB header")
    magic, version, total_len = struct.unpack_from("<III", glb_bytes, 0)
    if magic != GLB_MAGIC or version != GLB_VERSION or total_len != len(glb_bytes):
        raise RfBinaryFormatError("Invalid GLB container header")
    json_len, json_type = struct.unpack_from("<II", glb_bytes, 12)
    end = 20 + json_len
    if json_type != CHUNK_TYPE_JSON or json_len % 4 or end > total_len:
        raise RfBinaryFormatError("Invalid GLB JSON chunk")

    def finite_number(value: str) -> float:
        number = float(value)
        if not math.isfinite(number):
            raise ValueError("non-finite number")
        return number

    try:
        doc = json.loads(glb_bytes[20:end].decode("utf-8"), parse_constant=finite_number,
                         parse_float=finite_number)
    except (ValueError, RecursionError) as exc:
        raise RfBinaryFormatError(f"Invalid GLB JSON: {exc}") from exc
    if not isinstance(doc, dict):
        raise RfBinaryFormatError("GLB JSON root is not an object")
    buffers = doc.get("buffers", [])
    if not isinstance(buffers, list) or any(not isinstance(b, dict) for b in buffers):
        raise RfBinaryFormatError("Invalid GLB buffers")
    logical = 0
    if buffers and "uri" not in buffers[0]:
        logical = buffers[0].get("byteLength")
        if type(logical) is not int or logical <= 0:
            raise RfBinaryFormatError("Invalid GLB buffers[0].byteLength")
    offset = end
    blob = b""
    while offset < total_len:
        if offset + 8 > total_len:
            raise RfBinaryFormatError("Truncated GLB chunk header")
        length, kind = struct.unpack_from("<II", glb_bytes, offset)
        start = offset + 8
        if length % 4 or start + length > total_len:
            raise RfBinaryFormatError(f"Invalid GLB chunk length at {offset}")
        if kind == CHUNK_TYPE_JSON or (kind == CHUNK_TYPE_BIN and offset != end):
            raise RfBinaryFormatError("Duplicate or misplaced GLB chunk")
        if kind == CHUNK_TYPE_BIN:
            if not logical or not 0 <= length - logical <= 3:
                raise RfBinaryFormatError("GLB BIN length disagrees with buffers[0]")
            if any(glb_bytes[start + logical:start + length]):
                raise RfBinaryFormatError("Non-zero GLB BIN padding")
            blob = glb_bytes[start:start + logical]
        # GLB 2.0 readers must skip unknown chunks.
        offset = start + length
    if logical and not blob:
        raise RfBinaryFormatError("Missing GLB BIN chunk")
    return doc, blob


class _BinBuilder:
    _FORMATS = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
    _WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}

    def __init__(self) -> None:
        self.buf = bytearray()
        self.buffer_views: list[dict[str, Any]] = []
        self.accessors: list[dict[str, Any]] = []

    def _align4(self) -> None:
        rem = len(self.buf) % 4
        if rem:
            self.buf.extend(b"\x00" * (4 - rem))

    def push_accessor(
        self,
        raw: bytes,
        component_type: int,
        count: int,
        acc_type: str,
        target: int | None = None,
        min_vals: list[float | int] | None = None,
        max_vals: list[float | int] | None = None,
    ) -> int:
        if type(count) is not int or count <= 0:
            raise RfBinaryFormatError("Accessor count must be positive")
        if component_type not in self._FORMATS or acc_type not in self._WIDTHS:
            raise RfBinaryFormatError("Invalid accessor format")
        fmt, width = self._FORMATS[component_type], self._WIDTHS[acc_type]
        size = struct.calcsize("<" + fmt) * width
        if len(raw) != count * size:
            raise RfBinaryFormatError("Accessor byte length disagrees with count and format")
        if target not in (None, 34962, 34963):
            raise RfBinaryFormatError("Invalid bufferView target")
        if target == 34963 and (acc_type != "SCALAR" or component_type not in (5121, 5123, 5125)):
            raise RfBinaryFormatError("Index accessor must be unsigned SCALAR")
        if target == 34962 and (size % 4 or component_type == 5125):
            raise RfBinaryFormatError("Unsupported tightly packed vertex attribute")
        if acc_type.startswith("MAT") and (size // int(acc_type[-1])) % 4:
            raise RfBinaryFormatError("Matrix columns require four-byte alignment")
        if component_type == 5126 and not all(math.isfinite(v) for v, in struct.iter_unpack("<f", raw)):
            raise RfBinaryFormatError("Non-finite FLOAT accessor")

        def bounds(values: list[float | int]) -> list[float | int]:
            # JSON bounds must compare equal at the accessor's stored precision.
            layout = struct.Struct(f"<{width}{fmt}")
            try:
                result = list(layout.unpack(layout.pack(*values)))
            except (struct.error, OverflowError) as exc:
                raise RfBinaryFormatError("Invalid accessor bounds") from exc
            if not all(map(math.isfinite, result)):
                raise RfBinaryFormatError("Non-finite accessor bounds")
            return result

        if min_vals is not None:
            min_vals = bounds(min_vals)
        if max_vals is not None:
            max_vals = bounds(max_vals)
        self._align4()
        offset = len(self.buf)
        self.buf.extend(raw)
        bv: dict[str, Any] = {
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(raw),
        }
        if target is not None:
            bv["target"] = target
        bv_idx = len(self.buffer_views)
        self.buffer_views.append(bv)

        acc: dict[str, Any] = {
            "bufferView": bv_idx,
            "componentType": component_type,
            "count": count,
            "type": acc_type,
        }
        if min_vals is not None:
            acc["min"] = min_vals
        if max_vals is not None:
            acc["max"] = max_vals
        acc_idx = len(self.accessors)
        self.accessors.append(acc)
        return acc_idx


def _face_normal(
    a: tuple[float, float, float],
    b: tuple[float, float, float],
    c: tuple[float, float, float],
) -> tuple[float, float, float]:
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    nx = uy * vz - uz * vy
    ny = uz * vx - ux * vz
    nz = ux * vy - uy * vx
    norm = math.sqrt(nx * nx + ny * ny + nz * nz)
    if norm <= 1e-8:
        return (0.0, 1.0, 0.0)
    return (nx / norm, ny / norm, nz / norm)


# ============================================================================
# 4x4 Row-Vector `D3DXMATRIX` Algebra Helpers (`skeletal_file_formats.md` §3.2)
# ============================================================================

_IDENT_MAT4: tuple[float, ...] = (
    1.0, 0.0, 0.0, 0.0,
    0.0, 1.0, 0.0, 0.0,
    0.0, 0.0, 1.0, 0.0,
    0.0, 0.0, 0.0, 1.0,
)


def _mat4_det3x3(m: Sequence[float]) -> float:
    return (
        m[0] * (m[5] * m[10] - m[6] * m[9])
        - m[1] * (m[4] * m[10] - m[6] * m[8])
        + m[2] * (m[4] * m[9] - m[5] * m[8])
    )


def _mat4_transform_point(p: tuple[float, float, float], m: Sequence[float]) -> tuple[float, float, float]:
    x, y, z = p
    return (
        x * m[0] + y * m[4] + z * m[8] + m[12],
        x * m[1] + y * m[5] + z * m[9] + m[13],
        x * m[2] + y * m[6] + z * m[10] + m[14],
    )


def _mat4_transform_normal(v: tuple[float, float, float], m: Sequence[float]) -> tuple[float, float, float]:
    """Transforms a surface normal by the inverse-transpose (cofactor) of the upper 3x3 of
    row-vector D3DXMATRIX `m`, preserving perpendicularity under non-uniform scale."""
    a00, a01, a02 = float(m[0]), float(m[1]), float(m[2])
    a10, a11, a12 = float(m[4]), float(m[5]), float(m[6])
    a20, a21, a22 = float(m[8]), float(m[9]), float(m[10])
    # Cofactor matrix C of upper 3x3 A: (A^-T) = C / det(A); row-vector n * C
    c00 = a11 * a22 - a12 * a21
    c01 = -(a10 * a22 - a12 * a20)
    c02 = a10 * a21 - a11 * a20
    c10 = -(a01 * a22 - a02 * a21)
    c11 = a00 * a22 - a02 * a20
    c12 = -(a00 * a21 - a01 * a20)
    c20 = a01 * a12 - a02 * a11
    c21 = -(a00 * a12 - a02 * a10)
    c22 = a00 * a11 - a01 * a10
    det = a00 * c00 + a01 * c01 + a02 * c02
    if abs(det) <= 1e-10:
        return _mat4_transform_dir(v, m)
    sign = -1.0 if det < 0.0 else 1.0
    nx, ny, nz = float(v[0]), float(v[1]), float(v[2])
    rx = sign * (nx * c00 + ny * c10 + nz * c20)
    ry = sign * (nx * c01 + ny * c11 + nz * c21)
    rz = sign * (nx * c02 + ny * c12 + nz * c22)
    length = math.sqrt(rx * rx + ry * ry + rz * rz)
    if length > 1e-8:
        return (rx / length, ry / length, rz / length)
    return _mat4_transform_dir(v, m)


def _mat4_transform_dir(n: tuple[float, float, float], m: Sequence[float]) -> tuple[float, float, float]:
    x, y, z = n
    ox = x * m[0] + y * m[4] + z * m[8]
    oy = x * m[1] + y * m[5] + z * m[9]
    oz = x * m[2] + y * m[6] + z * m[10]
    ln = math.sqrt(ox * ox + oy * oy + oz * oz)
    if ln <= 1e-8:
        return (0.0, 0.0, 1.0)
    return (ox / ln, oy / ln, oz / ln)


def _mat4_invert(m: Sequence[float]) -> tuple[float, ...]:
    """General 4x4 analytic matrix inverse (`D3DXMatrixInverse` parity)."""
    inv = [0.0] * 16
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10]
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10]
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9]
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9]

    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10]
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10]
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9]
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9]

    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6]
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6]
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5]
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5]

    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6]
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6]
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5]
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5]

    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12]
    if abs(det) <= 1e-12:
        return _IDENT_MAT4
    inv_det = 1.0 / det
    return tuple(v * inv_det for v in inv)


def _decompose_d3d_matrix_to_trs(
    m: Sequence[float],
) -> tuple[list[float], list[float], list[float]]:
    """Decomposes a row-vector `D3DXMATRIX` (whose flat 16-float memory layout equals
    a column-major glTF `MAT4`) into spec-compliant glTF TRS `(translation, rotation_xyzw, scale)`."""
    tx, ty, tz = float(m[12]), float(m[13]), float(m[14])

    # Column 0, 1, 2 of glTF column-major matrix = Row 0, 1, 2 of D3DXMATRIX
    c0x, c0y, c0z = float(m[0]), float(m[1]), float(m[2])
    c1x, c1y, c1z = float(m[4]), float(m[5]), float(m[6])
    c2x, c2y, c2z = float(m[8]), float(m[9]), float(m[10])

    sx = math.sqrt(c0x * c0x + c0y * c0y + c0z * c0z)
    sy = math.sqrt(c1x * c1x + c1y * c1y + c1z * c1z)
    sz = math.sqrt(c2x * c2x + c2y * c2y + c2z * c2z)

    if sx <= 1e-8 or sy <= 1e-8 or sz <= 1e-8:
        return [tx, ty, tz], [0.0, 0.0, 0.0, 1.0], [sx or 1.0, sy or 1.0, sz or 1.0]

    if _mat4_det3x3(m) < 0.0:
        sx = -sx

    # Normalized column vectors of column-vector rotation matrix R_col:
    # R_col[row, col]: r00=c0x/sx, r10=c0y/sx, r20=c0z/sx, r01=c1x/sy, ...
    r00, r10, r20 = c0x / sx, c0y / sx, c0z / sx
    r01, r11, r21 = c1x / sy, c1y / sy, c1z / sy
    r02, r12, r22 = c2x / sz, c2y / sz, c2z / sz

    trace = r00 + r11 + r22
    if trace > 0.0:
        s = math.sqrt(trace + 1.0) * 2.0
        qw = 0.25 * s
        qx = (r21 - r12) / s
        qy = (r02 - r20) / s
        qz = (r10 - r01) / s
    elif r00 > r11 and r00 > r22:
        s = math.sqrt(1.0 + r00 - r11 - r22) * 2.0
        qw = (r21 - r12) / s
        qx = 0.25 * s
        qy = (r01 + r10) / s
        qz = (r02 + r20) / s
    elif r11 > r22:
        s = math.sqrt(1.0 + r11 - r00 - r22) * 2.0
        qw = (r02 - r20) / s
        qx = (r01 + r10) / s
        qy = 0.25 * s
        qz = (r12 + r21) / s
    else:
        s = math.sqrt(1.0 + r22 - r00 - r11) * 2.0
        qw = (r10 - r01) / s
        qx = (r02 + r20) / s
        qy = (r12 + r21) / s
        qz = 0.25 * s

    qnorm = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
    if qnorm > 1e-8:
        qx, qy, qz, qw = qx / qnorm, qy / qnorm, qz / qnorm, qw / qnorm
    else:
        qx, qy, qz, qw = 0.0, 0.0, 0.0, 1.0

    return [tx, ty, tz], [qx, qy, qz, qw], [sx, sy, sz]


def _convert_ani_rot_quat(xyzw: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    """Converts `.ANI` quaternion `(qx, qy, qz, qw)` per `sub_9064C0` (`ASM:2175953-2176137`):
    negates `w` (`fchs`) and handles all-zero single-key channels (`(0,0,0,0)` -> identity)."""
    qx, qy, qz, qw = xyzw
    w_neg = -qw
    norm = math.sqrt(qx * qx + qy * qy + qz * qz + w_neg * w_neg)
    if norm <= 1e-8:
        return (0.0, 0.0, 0.0, 1.0)
    return (qx / norm, qy / norm, qz / norm, w_neg / norm)


def _enforce_quat_hemisphere_continuity(
    quats: Sequence[tuple[float, float, float, float]],
    anchor_quat: Sequence[float] | None = None,
) -> list[tuple[float, float, float, float]]:
    """Eliminates antipodal quaternion sign-flips (`q` vs `-q`) across `.ANI` tracks.
    Anchors `quats[0]` to `anchor_quat` (bone rest-pose rotation) so cross-clip blends share a
    consistent hemisphere, then enforces `dot(out[i-1], out[i]) >= 0.0` across all keys."""
    if not quats:
        return []
    out: list[tuple[float, float, float, float]] = []
    q0 = quats[0]
    if anchor_quat is not None and len(anchor_quat) == 4:
        dot0 = q0[0] * anchor_quat[0] + q0[1] * anchor_quat[1] + q0[2] * anchor_quat[2] + q0[3] * anchor_quat[3]
        if dot0 < 0.0:
            q0 = (-q0[0], -q0[1], -q0[2], -q0[3])
    out.append(q0)
    for i in range(1, len(quats)):
        prev = out[i - 1]
        q = quats[i]
        if (prev[0] * q[0] + prev[1] * q[1] + prev[2] * q[2] + prev[3] * q[3]) < 0.0:
            q = (-q[0], -q[1], -q[2], -q[3])
        out.append(q)
    return out


# ============================================================================
# 1. BSP v39 Level Exporter (Spatial Chunking + `<= 64` Surfaces Cap + PBR)
# ============================================================================


class _SurfaceAccum:
    def __init__(self) -> None:
        self.positions: list[tuple[float, float, float]] = []
        self.normals: list[tuple[float, float, float]] = []
        self.uv0s: list[tuple[float, float]] = []
        self.uv1s: list[tuple[float, float]] = []
        self.colors: list[tuple[float, float, float, float]] = []
        self.indices: list[int] = []
        self.tri_count: int = 0


def export_bsp_to_glb(
    bsp: BspFile,
    out_path: Path,
    material_names: list[str] | None = None,
    *,
    r3m: R3mFile | None = None,
    texture_uris: dict[int, str] | None = None,
    texture_has_alpha: dict[int, bool] | None = None,
    lightmap_atlas_grid: tuple[int, ...] | None = None,
    deduplicate_shared_textures: bool = True,
    smooth_crease_angle_deg: float = 55.0,
    weld_epsilon_rf: float = 0.30,
    t_junction_epsilon_rf: float = 0.15,
    unit_scale: float = RF_TO_GODOT_SCALE,
    sector_size_rf: float = DEFAULT_BSP_SECTOR_SIZE_RF,
    max_surfaces_per_mesh: int = MAX_SURFACES_PER_MESH,
) -> dict[str, int]:
    """Exports `.bsp` v39 geometry to a spatially chunked, multi-mesh binary `.glb`
    guaranteeing `<= max_surfaces_per_mesh` (`<= 64 << 256`) primitives per glTF `Mesh`.

    Only RF blend mode 1 alpha-tests. Preserve other blend modes in extras (core glTF
    approximates these with BLEND). Merge duplicate lightmap-page materials only when
    the texture, sampling state, lighting branch and material parameters agree.
    """
    if not (1 <= max_surfaces_per_mesh <= MAX_SURFACES_PER_MESH):
        raise ValueError(f"max_surfaces_per_mesh must be in 1..64, got {max_surfaces_per_mesh}")
    objects = parse_objects(bsp.object_records, bsp.object_keys)

    bb = _BinBuilder()
    images: list[dict[str, Any]] = []
    textures: list[dict[str, Any]] = []
    tex_idx_by_uri: dict[tuple[str, bool], int] = {}
    image_by_uri: dict[str, int] = {}
    samplers: list[dict[str, int]] = []
    sampler_by_clamp: dict[bool, int] = {}
    pages = lightmap_atlas_grid[4] if lightmap_atlas_grid else 0
    lit_materials = {mg.mtl_id for mg in bsp.mat_groups if mg.face_num and 0 <= mg.lgt_id < pages}
    materials: list[dict[str, Any]] = []
    surf_key_to_gltf_mat: dict[tuple[str, int, int], int] = {}
    surf_key_rep_mtl_id: dict[tuple[str, int, int], int] = {}

    def _resolve_surface_key(mtl_id: int) -> tuple[str, int, int]:
        r3m_mat = (
            r3m.materials[mtl_id]
            if (r3m is not None and 0 <= mtl_id < len(r3m.materials))
            else None
        )
        if r3m_mat is not None and r3m_mat.layers:
            layer0 = r3m_mat.layers[0]
            tex_id = int(layer0.tex_id)
            has_real_alpha = bool(texture_has_alpha and texture_has_alpha.get(tex_id, False))
            mode = layer0.alpha_type & 0xF
            if mode == 1 and not has_real_alpha and layer0.argb_tint >> 24 == 255:
                mode = 0
            is_multilayer = len(r3m_mat.layers) > 1
            if (
                deduplicate_shared_textures
                and (not is_multilayer)
                and not (layer0.flags & ~0x10000)
                and r3m_mat.detail_surface <= 0
                and layer0.argb_tint == 0xFFFFFFFF
                and layer0.alpha_type <= 0xF
                and texture_uris is not None
                and tex_id in texture_uris
            ):
                state = (r3m_mat.flags, layer0.flags, mtl_id in lit_materials)
                skey = (f"tex:{state}", tex_id, mode)
                if skey not in surf_key_rep_mtl_id:
                    surf_key_rep_mtl_id[skey] = mtl_id
                return skey
            skey = ("mtl", int(mtl_id), mode)
            surf_key_rep_mtl_id[skey] = mtl_id
            return skey
        skey = ("mtl", int(mtl_id), 0)
        surf_key_rep_mtl_id[skey] = mtl_id
        return skey

    def _get_or_create_gltf_tex(uri: str, clamp: bool) -> int:
        existing = tex_idx_by_uri.get((uri, clamp))
        if existing is not None:
            return existing
        if uri not in image_by_uri:
            image_by_uri[uri] = len(images)
            images.append({"uri": uri})
        if clamp not in sampler_by_clamp:
            sampler_by_clamp[clamp] = len(samplers)
            wrap = 33071 if clamp else 10497  # CLAMP_TO_EDGE or REPEAT
            samplers.append({"wrapS": wrap, "wrapT": wrap, "magFilter": 9729, "minFilter": 9987})
        t_idx = len(textures)
        textures.append({"source": image_by_uri[uri], "sampler": sampler_by_clamp[clamp]})
        tex_idx_by_uri[(uri, clamp)] = t_idx
        return t_idx

    def _get_or_create_material(skey: tuple[str, int, int]) -> int:
        existing = surf_key_to_gltf_mat.get(skey)
        if existing is not None:
            return existing

        rep_mtl_id = surf_key_rep_mtl_id.get(skey, skey[1])
        mode = skey[2]
        r3m_mat = (
            r3m.materials[rep_mtl_id]
            if (r3m is not None and 0 <= rep_mtl_id < len(r3m.materials))
            else None
        )
        m_name = (
            r3m_mat.name
            if (r3m_mat is not None and r3m_mat.name)
            else (
                material_names[rep_mtl_id]
                if (material_names is not None and 0 <= rep_mtl_id < len(material_names))
                else f"rf_mtl_{rep_mtl_id}"
            )
        )
        pbr: dict[str, Any] = {
            "metallicFactor": 0.12,
            "roughnessFactor": 0.80,
        }
        mat_obj: dict[str, Any] = {
            "name": m_name,
            "pbrMetallicRoughness": pbr,
            "alphaMode": "BLEND" if mode else "OPAQUE",
            "doubleSided": False,
        }
        if r3m_mat is not None and r3m_mat.layers:
            layer0 = r3m_mat.layers[0]
            mat_obj["extras"] = {"rfAlphaType": layer0.alpha_type, "rfLayerFlags": layer0.flags,
                                 "rfMaterialFlags": r3m_mat.flags}
            mat_obj["doubleSided"] = len(r3m_mat.layers) > 1 and bool(r3m_mat.layers[1].flags & 0x8000)
            if mode == 1 and texture_has_alpha and texture_has_alpha.get(layer0.tex_id):
                mat_obj["alphaMode"] = "MASK"
                mat_obj["alphaCutoff"] = 8.0 / 255.0
            if layer0.argb_tint != 0xFFFFFFFF:
                tint = layer0.argb_tint
                pbr["baseColorFactor"] = [((tint >> n) & 255) / 255.0 for n in (16, 8, 0, 24)]
            if texture_uris is not None and layer0.tex_id in texture_uris:
                pbr["baseColorTexture"] = {
                    "index": _get_or_create_gltf_tex(texture_uris[layer0.tex_id], bool(layer0.flags & 0x10000))
                }

        idx = len(materials)
        surf_key_to_gltf_mat[skey] = idx
        materials.append(mat_obj)
        return idx

    # Bucket: group_key -> (canonical_surface_key -> _SurfaceAccum)
    # Center the 2D macro-sector grid on the map's overall XZ bounding midpoint so origin-centered
    # HQ maps are not split into 4 quadrants at `(0, 0)`, and merge static sub-object props per sector.
    non_empty_mgs = [mg for mg in bsp.mat_groups if mg.face_num > 0]
    if non_empty_mgs:
        map_min_x = min(mg.bb_min[0] for mg in non_empty_mgs)
        map_max_x = max(mg.bb_max[0] for mg in non_empty_mgs)
        map_min_z = min(mg.bb_min[2] for mg in non_empty_mgs)
        map_max_z = max(mg.bb_max[2] for mg in non_empty_mgs)
        map_cx = 0.5 * (map_min_x + map_max_x)
        map_cz = 0.5 * (map_min_z + map_max_z)
    else:
        map_cx = 0.0
        map_cz = 0.0

    grouped_surfaces: dict[tuple[str, int, int], dict[tuple[str, int, int], _SurfaceAccum]] = defaultdict(
        lambda: defaultdict(_SurfaceAccum)
    )


    num_raw_verts = len(bsp.f_vertices)
    referenced_by_oid: dict[int, set[int]] = defaultdict(set)
    for mg in bsp.mat_groups:
        if mg.face_num == 0:
            continue
        oid = int(mg.object_id)
        for f_off in range(mg.face_start_id, mg.face_start_id + mg.face_num):
            if f_off >= len(bsp.face_ids):
                continue
            f_idx = bsp.face_ids[f_off]
            if f_idx >= len(bsp.faces):
                continue
            fc = bsp.faces[f_idx]
            if fc.v_num < 3 or (fc.v_start_id + fc.v_num - 1) >= len(bsp.vertex_ids):
                continue
            for k in range(fc.v_num):
                vi = bsp.vertex_ids[fc.v_start_id + k]
                if 0 <= vi < num_raw_verts:
                    referenced_by_oid[oid].add(vi)

    def _quantize_godot_pos(rx: float, ry: float, rz: float) -> tuple[float, float, float]:
        return struct.unpack("<3f", struct.pack("<3f", rx * unit_scale, ry * unit_scale, -rz * unit_scale))

    # Map `(oid, raw_v_idx) -> canonical_cluster_id` + canonical RF & float32-quantized Godot coordinates.
    # 1. Collapses bit-identical duplicate `f_vertices` (`42,818` in `NeutralBS1.bsp`) with zero coordinate shift.
    # 2. Welds near-coincident static BSP leaf boundary vertices (`oid == 0`, within `weld_epsilon_rf = 0.30` RF
    #    units / `3.0 cm` in Godot) via a 27-neighbor 3D spatial hash grid so Reverse-Z sky pixels never bleed
    #    through float32 seam micro-gaps under TAA sub-pixel jitter.
    weld_id_map: dict[tuple[int, int], int] = {}
    cluster_rf_pos: dict[tuple[int, int], tuple[float, float, float]] = {}
    cluster_godot_pos: dict[tuple[int, int], tuple[float, float, float]] = {}
    exact_dup_welds = 0
    spatial_drift_welds = 0
    rejected_welds = 0

    for oid in sorted(referenced_by_oid.keys()):
        vids_sorted = sorted(referenced_by_oid[oid])
        exact_coord_to_uid: dict[tuple[float, float, float], int] = {}
        unique_rf_pts: list[tuple[float, float, float]] = []
        vid_to_uid: dict[int, int] = {}
        for vi in vids_sorted:
            pt = bsp.f_vertices[vi]
            uid = exact_coord_to_uid.get(pt)
            if uid is None:
                uid = len(unique_rf_pts)
                exact_coord_to_uid[pt] = uid
                unique_rf_pts.append(pt)
            else:
                exact_dup_welds += 1
            vid_to_uid[vi] = uid

        eps = float(weld_epsilon_rf) if (oid == 0 and weld_epsilon_rf > 0.0) else 0.0
        if eps > 0.0 and unique_rf_pts:
            eps_sq = eps * eps
            inv_cell = 1.0 / eps
            grid: dict[tuple[int, int, int], list[int]] = defaultdict(list)
            anchor_pts: list[tuple[float, float, float]] = []
            cluster_members: list[list[tuple[float, float, float]]] = []
            uid_to_cid: list[int] = [0] * len(unique_rf_pts)

            for uid, pt in enumerate(unique_rf_pts):
                cx_i = int(math.floor(pt[0] * inv_cell))
                cy_i = int(math.floor(pt[1] * inv_cell))
                cz_i = int(math.floor(pt[2] * inv_cell))
                best_cid = -1
                best_d2 = eps_sq
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        for dz in (-1, 0, 1):
                            bucket = grid.get((cx_i + dx, cy_i + dy, cz_i + dz))
                            if not bucket:
                                continue
                            for cand_cid in bucket:
                                anc = anchor_pts[cand_cid]
                                ddx = pt[0] - anc[0]
                                ddy = pt[1] - anc[1]
                                ddz = pt[2] - anc[2]
                                d2 = ddx * ddx + ddy * ddy + ddz * ddz
                                if d2 < best_d2 or (d2 <= best_d2 and (best_cid < 0 or cand_cid < best_cid)):
                                    best_d2 = d2
                                    best_cid = cand_cid
                if best_cid >= 0:
                    uid_to_cid[uid] = best_cid
                    cluster_members[best_cid].append(pt)
                    spatial_drift_welds += 1
                else:
                    new_cid = len(anchor_pts)
                    anchor_pts.append(pt)
                    cluster_members.append([pt])
                    uid_to_cid[uid] = new_cid
                    grid[(cx_i, cy_i, cz_i)].append(new_cid)

            def _centroid_of(members: list[tuple[float, float, float]]) -> tuple[float, float, float]:
                if len(members) == 1:
                    return members[0]
                inv_n = 1.0 / float(len(members))
                return (
                    sum(m[0] for m in members) * inv_n,
                    sum(m[1] for m in members) * inv_n,
                    sum(m[2] for m in members) * inv_n,
                )

            # Pass 2: consolidate adjacent Pass-1 centroids that shifted within `<= eps` of a neighbor
            # while capping merged cluster span at `<= 2.5 * eps` (`7.5 cm`) to prevent transitive chaining.
            max_span_sq = (2.5 * eps) * (2.5 * eps)
            cid_remap: list[int] = list(range(len(cluster_members)))
            c_grid: dict[tuple[int, int, int], list[int]] = defaultdict(list)
            c_pts: list[tuple[float, float, float]] = [_centroid_of(m) for m in cluster_members]
            for cid, cpt in enumerate(c_pts):
                cx_i = int(math.floor(cpt[0] * inv_cell))
                cy_i = int(math.floor(cpt[1] * inv_cell))
                cz_i = int(math.floor(cpt[2] * inv_cell))
                merge_to = -1
                best_cd2 = eps_sq
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        for dz in (-1, 0, 1):
                            for prev_cid in c_grid.get((cx_i + dx, cy_i + dy, cz_i + dz), ()):
                                pcpt = c_pts[prev_cid]
                                cd2 = (cpt[0] - pcpt[0]) ** 2 + (cpt[1] - pcpt[1]) ** 2 + (cpt[2] - pcpt[2]) ** 2
                                if cd2 <= best_cd2:
                                    comb = cluster_members[prev_cid] + cluster_members[cid]
                                    sx_d = max(p[0] for p in comb) - min(p[0] for p in comb)
                                    sy_d = max(p[1] for p in comb) - min(p[1] for p in comb)
                                    sz_d = max(p[2] for p in comb) - min(p[2] for p in comb)
                                    if (sx_d * sx_d + sy_d * sy_d + sz_d * sz_d) <= max_span_sq:
                                        best_cd2 = cd2
                                        merge_to = prev_cid
                if merge_to >= 0:
                    cid_remap[cid] = merge_to
                    cluster_members[merge_to].extend(cluster_members[cid])
                    c_pts[merge_to] = _centroid_of(cluster_members[merge_to])
                    spatial_drift_welds += 1
                else:
                    c_grid[(cx_i, cy_i, cz_i)].append(cid)

            undone = protect_fans(
                bsp, vid_to_uid, uid_to_cid, cid_remap, cluster_members, c_pts, unique_rf_pts
            )
            rejected_welds += undone
            spatial_drift_welds -= undone
            del grid, c_grid, cluster_members, anchor_pts
            for cid, cpt in enumerate(c_pts):
                if cid_remap[cid] != cid:
                    continue
                cluster_rf_pos[(oid, cid)] = cpt
                cluster_godot_pos[(oid, cid)] = _quantize_godot_pos(cpt[0], cpt[1], cpt[2])

            for vi in vids_sorted:
                weld_id_map[(oid, vi)] = cid_remap[uid_to_cid[vid_to_uid[vi]]]
            del uid_to_cid, cid_remap, c_pts
        else:
            for uid, pt in enumerate(unique_rf_pts):
                if oid and objects:
                    if oid > len(objects):
                        raise RfBinaryFormatError(f"BSP group uses missing object {oid}")
                    x, y, z = object_local_xyz(objects[oid - 1], *pt)
                    pt = (x, z, y)
                cluster_rf_pos[(oid, uid)] = pt
                cluster_godot_pos[(oid, uid)] = _quantize_godot_pos(pt[0], pt[1], pt[2])
            for vi in vids_sorted:
                weld_id_map[(oid, vi)] = vid_to_uid[vi]
        del vid_to_uid, unique_rf_pts, exact_coord_to_uid, vids_sorted
    del referenced_by_oid

    # Build polygon records: `(mg_idx, oid, face_idx, orig_normal, corners_list)`
    # where each corner is `(cid, uv0, raw_luv, vcol)`.
    CornerTuple = tuple[int, tuple[float, float], tuple[float, float], tuple[float, float, float, float]]
    poly_records: list[tuple[int, int, int, tuple[float, float, float], list[CornerTuple]]] = []
    static_edge_counts: dict[tuple[int, int], int] = defaultdict(int)
    custom_tris: dict[int, list[tuple[int, int, int]]] = {}
    degenerate_tris = 0
    corrected_tris = 0

    for mg_idx, mg in enumerate(bsp.mat_groups):
        if mg.face_num == 0:
            continue
        oid = int(mg.object_id)
        for f_off in range(mg.face_start_id, mg.face_start_id + mg.face_num):
            if f_off >= len(bsp.face_ids):
                continue
            face_idx = bsp.face_ids[f_off]
            if face_idx >= len(bsp.faces):
                continue
            face = bsp.faces[face_idx]
            if face.v_num < 3 or (face.v_start_id + face.v_num - 1) >= len(bsp.vertex_ids):
                continue
            raw_slots = list(range(face.v_start_id, face.v_start_id + face.v_num))
            raw_vids = [bsp.vertex_ids[s] for s in raw_slots]
            if any(not 0 <= vi < num_raw_verts for vi in raw_vids):
                continue

            raw_corners: list[CornerTuple] = []
            for s, vi in zip(raw_slots, raw_vids):
                cid = weld_id_map[(oid, vi)]
                uv0 = bsp.uvs[s] if s < len(bsp.uvs) else (0.0, 0.0)
                luv = bsp.lgt_uvs[s] if s < len(bsp.lgt_uvs) else (0.5, 0.5)
                vcol = bsp.vertex_colors[vi] if vi < len(bsp.vertex_colors) else (1.0, 1.0, 1.0, 1.0)
                raw_corners.append((cid, uv0, luv, vcol))

            # Preserve original corner/UV slots, including the original fan
            # diagonal when only one of a quad's two triangles is degenerate.
            clean_corners = raw_corners
            if oid and objects:
                # Local object geometry is Z-up. Swapping Y/Z cancels the
                # reflection used by the ordinary BSP fan; keep its diagonal.
                clean_corners = raw_corners[:1] + raw_corners[:0:-1]
            nrm, indices, dropped, corrected = fan_geometry(
                ([cluster_rf_pos[oid, c[0]] for c in clean_corners] if oid and objects
                 else [bsp.f_vertices[vi] for vi in raw_vids]),
                [cluster_godot_pos[(oid, c[0])] for c in clean_corners],
                unit_scale,
            )
            degenerate_tris += dropped
            corrected_tris += corrected
            if nrm is None:
                continue
            if indices is not None:
                custom_tris[len(poly_records)] = indices

            if oid == 0:
                cc_len = len(clean_corners)
                for i in range(cc_len):
                    ca = clean_corners[i][0]
                    cb = clean_corners[(i + 1) % cc_len][0]
                    if ca != cb:
                        ek = (ca, cb) if ca < cb else (cb, ca)
                        static_edge_counts[ek] += 1

            poly_records.append((mg_idx, oid, face_idx, nrm, clean_corners))
    del weld_id_map

    # Optional T-junction boundary edge guard (`oid == 0`): splits un-subdivided BSP boundary edges when an
    # adjacent leaf's welded vertex lies strictly inside the segment within `t_junction_epsilon_rf` (`0.15` RF).
    t_junction_splits = 0
    if t_junction_epsilon_rf > 0.0 and static_edge_counts:
        boundary_cids: set[int] = set()
        for (ea, eb), cnt in static_edge_counts.items():
            if cnt == 1:
                boundary_cids.add(ea)
                boundary_cids.add(eb)
        if boundary_cids:
            tj_eps = float(t_junction_epsilon_rf)
            tj_eps_sq = tj_eps * tj_eps
            tj_cell = 16.0
            inv_tj_cell = 1.0 / tj_cell
            b_grid: dict[tuple[int, int, int], list[int]] = defaultdict(list)
            for bcid in sorted(boundary_cids):
                bpt = cluster_rf_pos[(0, bcid)]
                b_grid[
                    (
                        int(math.floor(bpt[0] * inv_tj_cell)),
                        int(math.floor(bpt[1] * inv_tj_cell)),
                        int(math.floor(bpt[2] * inv_tj_cell)),
                    )
                ].append(bcid)

            def _find_edge_splits(ca: int, cb: int) -> list[tuple[float, int]]:
                # Only edges with one owner reach this point, so no result cache.
                pa = cluster_rf_pos[(0, ca)]
                pb = cluster_rf_pos[(0, cb)]
                abx, aby, abz = pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]
                ab_sq = abx * abx + aby * aby + abz * abz
                if ab_sq <= 4.0 * tj_eps_sq:
                    return []
                min_x = min(pa[0], pb[0]) - tj_eps
                max_x = max(pa[0], pb[0]) + tj_eps
                min_y = min(pa[1], pb[1]) - tj_eps
                max_y = max(pa[1], pb[1]) + tj_eps
                min_z = min(pa[2], pb[2]) - tj_eps
                max_z = max(pa[2], pb[2]) + tj_eps
                ix0, ix1 = int(math.floor(min_x * inv_tj_cell)), int(math.floor(max_x * inv_tj_cell))
                iy0, iy1 = int(math.floor(min_y * inv_tj_cell)), int(math.floor(max_y * inv_tj_cell))
                iz0, iz1 = int(math.floor(min_z * inv_tj_cell)), int(math.floor(max_z * inv_tj_cell))
                if (ix1 - ix0 + 1) * (iy1 - iy0 + 1) * (iz1 - iz0 + 1) > 512:
                    return []
                found: list[tuple[float, int]] = []
                for gx_i in range(ix0, ix1 + 1):
                    for gy_i in range(iy0, iy1 + 1):
                        for gz_i in range(iz0, iz1 + 1):
                            bucket = b_grid.get((gx_i, gy_i, gz_i))
                            if not bucket:
                                continue
                            for cm in bucket:
                                if cm == ca or cm == cb:
                                    continue
                                pm = cluster_rf_pos[(0, cm)]
                                if (
                                    pm[0] < min_x or pm[0] > max_x
                                    or pm[1] < min_y or pm[1] > max_y
                                    or pm[2] < min_z or pm[2] > max_z
                                ):
                                    continue
                                apx, apy, apz = pm[0] - pa[0], pm[1] - pa[1], pm[2] - pa[2]
                                t = (apx * abx + apy * aby + apz * abz) / ab_sq
                                if t <= 1e-3 or t >= 0.999:
                                    continue
                                px_d = apx - t * abx
                                py_d = apy - t * aby
                                pz_d = apz - t * abz
                                if (px_d * px_d + py_d * py_d + pz_d * pz_d) <= tj_eps_sq:
                                    found.append((t, cm))
                if found:
                    found.sort(key=lambda item: (item[0], item[1]))
                    deduped: list[tuple[float, int]] = []
                    for t_val, cm_id in found:
                        if not deduped or (abs(t_val - deduped[-1][0]) > 1e-4 and cm_id != deduped[-1][1]):
                            deduped.append((t_val, cm_id))
                    found = deduped
                return found

            for rec_i, (mg_idx, oid, face_idx, nrm, crns) in enumerate(poly_records):
                if oid != 0 or rec_i in custom_tris:
                    continue
                c_len = len(crns)
                edge_splits = {}
                for i in range(c_len):
                    ca, cb = crns[i][0], crns[(i + 1) % c_len][0]
                    ek = (ca, cb) if ca < cb else (cb, ca)
                    if static_edge_counts.get(ek) == 1:
                        splits = _find_edge_splits(ca, cb)
                        if splits:
                            edge_splits[i] = splits
                if edge_splits:
                    rebuilt, triangles = split_boundary(crns, cluster_godot_pos, edge_splits)
                    if len(rebuilt) > c_len:
                        t_junction_splits += len(rebuilt) - c_len
                        custom_tris[rec_i] = triangles
                        poly_records[rec_i] = (mg_idx, oid, face_idx, nrm, rebuilt)
            del b_grid
        del boundary_cids
    del static_edge_counts, cluster_rf_pos

    use_smooth_normals = smooth_crease_angle_deg > 0.0
    cos_crease = math.cos(math.radians(smooth_crease_angle_deg)) if use_smooth_normals else 1.0
    incident_normals: dict[tuple[int, int], list[tuple[tuple[float, float, float], float]]] = defaultdict(list)

    if use_smooth_normals:
        for _mg_idx, oid, _face_idx, nrm, crns in poly_records:
            m_cnt = len(crns)
            for k in range(m_cnt):
                cid_curr = crns[k][0]
                v_curr = cluster_godot_pos[(oid, cid_curr)]
                v_prev = cluster_godot_pos[(oid, crns[(k - 1) % m_cnt][0])]
                v_next = cluster_godot_pos[(oid, crns[(k + 1) % m_cnt][0])]
                e1x, e1y, e1z = v_prev[0] - v_curr[0], v_prev[1] - v_curr[1], v_prev[2] - v_curr[2]
                e2x, e2y, e2z = v_next[0] - v_curr[0], v_next[1] - v_curr[1], v_next[2] - v_curr[2]
                l1 = math.sqrt(e1x * e1x + e1y * e1y + e1z * e1z)
                l2 = math.sqrt(e2x * e2x + e2y * e2y + e2z * e2z)
                if l1 > 1e-7 and l2 > 1e-7:
                    cos_a = max(-1.0, min(1.0, (e1x * e2x + e1y * e2y + e1z * e2z) / (l1 * l2)))
                    ang_w = max(1e-4, math.acos(cos_a))
                else:
                    ang_w = 1e-4
                incident_normals[(oid, cid_curr)].append((nrm, ang_w))

    total_tris = 0
    total_verts = 0

    mg_meta = {}
    for mg_idx, mg in enumerate(bsp.mat_groups):
        if mg.face_num == 0:
            continue
        oid = int(mg.object_id)
        cx = 0.5 * (mg.bb_min[0] + mg.bb_max[0])
        cz = 0.5 * (mg.bb_min[2] + mg.bb_max[2])
        sx = int(round((cx - map_cx) / sector_size_rf)) if sector_size_rf > 0 else 0
        sz = int(round((cz - map_cz) / sector_size_rf)) if sector_size_rf > 0 else 0
        g_key = ("object", oid, 0) if oid and objects else ("sec" if not oid else "props", sx, sz)
        s_key = _resolve_surface_key(mg.mtl_id)
        acc = grouped_surfaces[g_key][s_key]
        visual = grouped_surfaces[("visual", sx, sz)][s_key] if bsp.collision_membership and not oid else acc

        lgt_col = 0
        lgt_row = 0
        lgt_cols = 1
        lgt_rows = 1
        lgt_mu = 0.0
        lgt_mv = 0.0
        if lightmap_atlas_grid is not None:
            lgt_cols = int(lightmap_atlas_grid[0])
            lgt_rows = int(lightmap_atlas_grid[1])
            tile_w = int(lightmap_atlas_grid[2])
            tile_h = int(lightmap_atlas_grid[3])
            num_lgt = int(lightmap_atlas_grid[4])
            gutter_px = int(lightmap_atlas_grid[5]) if len(lightmap_atlas_grid) >= 6 else 0
            lgt_slot = mg.lgt_id if (0 <= mg.lgt_id < num_lgt) else num_lgt
            lgt_col = lgt_slot % max(1, lgt_cols)
            lgt_row = lgt_slot // max(1, lgt_cols)
            inset_px = (float(gutter_px) + 0.5) if gutter_px > 0 else 1.5
            lgt_mu = inset_px / max(8.0, float(tile_w))
            lgt_mv = inset_px / max(8.0, float(tile_h))
        mg_meta[mg_idx] = (acc, visual, lgt_col, lgt_row, lgt_cols, lgt_rows, lgt_mu, lgt_mv)

    # Reuse one normal per compatible cluster across UV, material and sector
    # boundaries. Consume the incident lists to avoid retaining both forms.
    smooth = {}
    while incident_normals:
        key, inc = incident_normals.popitem()
        if len(inc) > 1:
            smooth[key] = normal_groups(inc, cos_crease)
    del incident_normals
    for rec_i, (mg_idx, oid, _face_idx, nrm, crns) in enumerate(poly_records):
        acc, visual, lgt_col, lgt_row, lgt_cols, lgt_rows, lgt_mu, lgt_mv = mg_meta[mg_idx]
        if bsp.collision_membership and not bsp.collision_membership[_face_idx]:
            acc = visual
        base_v = len(acc.positions)
        for cid, uv0, raw_luv, vcol in crns:
            acc.positions.append(cluster_godot_pos[(oid, cid)])
            group = smooth.get((oid, cid))
            acc.normals.append(group[nrm] if group else nrm)
            acc.uv0s.append(uv0)
            if lightmap_atlas_grid is not None:
                cu = lgt_mu + min(max(raw_luv[0], 0.0), 1.0) * (1.0 - 2.0 * lgt_mu)
                cv = lgt_mv + min(max(raw_luv[1], 0.0), 1.0) * (1.0 - 2.0 * lgt_mv)
                acc.uv1s.append(((lgt_col + cu) / float(lgt_cols), (lgt_row + cv) / float(lgt_rows)))
            else:
                acc.uv1s.append(raw_luv)
            acc.colors.append(vcol)

        triangles = custom_tris.get(rec_i)
        if triangles is not None:
            for a, b, c in triangles:
                acc.indices.extend((base_v+a, base_v+c, base_v+b))
            added = len(triangles)
        else:
            added = len(crns) - 2
            for k in range(added):
                acc.indices.extend((base_v, base_v + k + 2, base_v + k + 1))
        acc.tri_count += added
        total_tris += added

    faces_emitted = len(poly_records)
    del cluster_godot_pos, smooth, poly_records, custom_tris

    gltf_meshes: list[dict[str, Any]] = []
    gltf_nodes: list[dict[str, Any]] = []
    child_node_indices: list[int] = []
    total_primitives = 0
    max_surfaces_seen = 0

    for g_key in sorted(grouped_surfaces.keys()):
        mtl_dict = grouped_surfaces[g_key]
        group_prims: list[dict[str, Any]] = []

        for s_key in sorted(mtl_dict.keys()):
            acc = mtl_dict[s_key]
            if not acc.positions or not acc.indices:
                continue
            total_verts += len(acc.positions)
            xs = [p[0] for p in acc.positions]
            ys = [p[1] for p in acc.positions]
            zs = [p[2] for p in acc.positions]

            pos_acc = bb.push_accessor(
                b"".join(struct.pack("<3f", *p) for p in acc.positions),
                5126,
                len(acc.positions),
                "VEC3",
                target=34962,
                min_vals=[min(xs), min(ys), min(zs)],
                max_vals=[max(xs), max(ys), max(zs)],
            )
            nrm_acc = bb.push_accessor(
                b"".join(struct.pack("<3f", *n) for n in acc.normals),
                5126,
                len(acc.normals),
                "VEC3",
                target=34962,
            )
            uv0_acc = bb.push_accessor(
                b"".join(struct.pack("<2f", *u) for u in acc.uv0s),
                5126,
                len(acc.uv0s),
                "VEC2",
                target=34962,
            )
            uv1_acc = bb.push_accessor(
                b"".join(struct.pack("<2f", *u) for u in acc.uv1s),
                5126,
                len(acc.uv1s),
                "VEC2",
                target=34962,
            )
            col_acc = bb.push_accessor(
                b"".join(struct.pack("<4f", *c) for c in acc.colors),
                5126,
                len(acc.colors),
                "VEC4",
                target=34962,
            )
            idx_acc = bb.push_accessor(
                b"".join(struct.pack("<I", idx) for idx in acc.indices),
                5125,
                len(acc.indices),
                "SCALAR",
                target=34963,
            )
            mat_gltf_idx = _get_or_create_material(s_key)
            group_prims.append(
                {
                    "attributes": {
                        "POSITION": pos_acc,
                        "NORMAL": nrm_acc,
                        "TEXCOORD_0": uv0_acc,
                        "TEXCOORD_1": uv1_acc,
                        "COLOR_0": col_acc,
                    },
                    "indices": idx_acc,
                    "material": mat_gltf_idx,
                    "mode": 4,
                }
            )

        if not group_prims:
            continue

        prefix = {"sec": "Sector", "visual": "BSPVisual", "props": "BSPProps", "object": "BSPObject"}[g_key[0]]
        base_label = f"{prefix}_{g_key[1]}_{g_key[2]}"
        for part_idx, start in enumerate(range(0, len(group_prims), max_surfaces_per_mesh)):
            chunk = group_prims[start : start + max_surfaces_per_mesh]
            total_primitives += len(chunk)
            if len(chunk) > max_surfaces_seen:
                max_surfaces_seen = len(chunk)
            label = base_label if part_idx == 0 else f"{base_label}_p{part_idx}"
            mesh_idx = len(gltf_meshes)
            gltf_meshes.append({"name": f"{label}_Mesh", "primitives": chunk})
            node_idx = len(gltf_nodes)
            gltf_nodes.append({"name": label, "mesh": mesh_idx})
            if g_key[0] == "object":
                gltf_nodes[-1]["extras"] = {"rf_object_id": g_key[1]}
            child_node_indices.append(node_idx)

    scene_nodes: list[int] = []
    if child_node_indices:
        root_idx = len(gltf_nodes)
        gltf_nodes.append({"name": "BSPWorldRoot", "children": child_node_indices})
        scene_nodes = [root_idx]

    motion = add_object_motion(objects, gltf_nodes, bb, unit_scale)
    gltf: dict[str, Any] = {
        "asset": {
            "version": "2.0",
            "generator": "SynaptixClient Track 7 RF 4.15 Offline Pipeline",
        },
        "scene": 0,
        "scenes": [{"name": "RFMapScene", "nodes": scene_nodes}],
        "nodes": gltf_nodes,
        "meshes": gltf_meshes,
        "materials": materials,
        "accessors": bb.accessors,
        "bufferViews": bb.buffer_views,
        "buffers": [{"byteLength": len(bb.buf)}],
    }
    if motion:
        gltf["animations"] = motion
    if images:
        gltf["images"] = images
    if textures:
        gltf["textures"] = textures
        gltf["samplers"] = samplers

    out_path.parent.mkdir(parents=True, exist_ok=True)
    refuse(out_path)
    out_path.write_bytes(pack_glb(gltf, bytes(bb.buf)))
    mask_count = sum(1 for m in materials if m.get("alphaMode") == "MASK")
    blend_count = sum(1 for m in materials if m.get("alphaMode") == "BLEND")
    return {
        "meshes": len(gltf_meshes),
        "max_surfaces_in_any_mesh": max_surfaces_seen,
        "primitives": total_primitives,
        "materials": len(materials),
        "opaque_materials": len(materials) - mask_count - blend_count,
        "alpha_blend_materials": blend_count,
        "alpha_mask_materials": mask_count,
        "vertices": total_verts,
        "triangles": total_tris,
        "exact_duplicate_welds": exact_dup_welds,
        "spatial_drift_welds": spatial_drift_welds,
        "t_junction_splits": t_junction_splits,
        "faces_emitted": faces_emitted,
        "animated_clips": len(motion),
        "object_records": len(objects),
        "unsafe_welds_rejected": rejected_welds,
        "degenerate_triangles_removed": degenerate_tris,
        "float_winding_corrections": corrected_tris,
    }


# ============================================================================
# 2. Skeletal Character / Equipment Exporter (`.bn` + `.msh` + `.ani` -> `.glb`)
# ============================================================================


def export_character_to_glb(
    skeleton: SkeletonFile | None,
    mesh_file: MeshFile | Sequence[MeshFile],
    animations: list[tuple[str, AniFile]],
    out_path: Path,
    *,
    texture_uris: dict[str, str] | None = None,
    unit_scale: float = RF_TO_GODOT_SCALE,
) -> dict[str, int]:
    """Exports one or more `.msh` equipment parts rigged to a `.bn` skeleton + `.ani` clips into a `.glb`."""
    mesh_list: list[MeshFile] = (
        [mesh_file] if isinstance(mesh_file, MeshFile) else list(mesh_file)
    )

    bb = _BinBuilder()
    nodes: list[dict[str, Any]] = []
    bone_node_by_name: dict[str, int] = {}
    joint_nodes: list[int] = []
    root_bones: list[int] = []

    if skeleton is not None and skeleton.bones:
        children_map: dict[int, list[int]] = {i: [] for i in range(len(skeleton.bones))}
        for idx, bone in enumerate(skeleton.bones):
            bone_node_by_name[bone.record.name.lower()] = idx
            joint_nodes.append(idx)
            if 0 <= bone.parent_index < len(skeleton.bones) and bone.parent_index != idx:
                children_map[bone.parent_index].append(idx)
            else:
                root_bones.append(idx)

        for idx, bone in enumerate(skeleton.bones):
            t_vec, r_quat, s_vec = _decompose_d3d_matrix_to_trs(bone.record.local_matrix)
            node_obj: dict[str, Any] = {
                "name": bone.record.name or f"Bone_{idx}",
                "translation": t_vec,
                "rotation": r_quat,
                "scale": s_vec,
            }
            if children_map[idx]:
                node_obj["children"] = children_map[idx]
            nodes.append(node_obj)

    images: list[dict[str, Any]] = []
    textures: list[dict[str, Any]] = []
    tex_idx_by_uri: dict[str, int] = {}
    materials: list[dict[str, Any]] = []
    mat_idx_by_key: dict[tuple[str, bool], int] = {}

    def _classify_texture_alpha_mode(uri: str, stem: str = "") -> tuple[str | None, float | None]:
        """Inspects an exported texture's alpha channel to distinguish solid armor (`OPAQUE`),
        cutout fringes/feathers (`MASK`), and soft translucent energy/shields (`BLEND`, e.g. `ISIS_SHIELD.webp`, `75lv_go_BEAM01_D.webp`).
        """
        tex_path = (out_path.parent / uri).resolve()
        if not tex_path.is_file():
            return None, None
        try:
            from PIL import Image
            with Image.open(tex_path) as im:
                if "A" not in im.getbands():
                    return None, None
                alpha_band = im.getchannel("A")
                hist = alpha_band.histogram()
                total = sum(hist)
                if total <= 0:
                    return None, None
                zero_px = sum(hist[:16])
                mid_px = sum(hist[16:241])
                frac_zero = zero_px / total
                frac_mid = mid_px / total
                low_stem = stem.lower()
                is_energy_tex = any(
                    tok in low_stem for tok in ("beam", "laser", "shield", "glow", "aura", "energy", "flame")
                )
                if is_energy_tex and (frac_zero + frac_mid) >= 0.01:
                    return "BLEND", None
                if frac_zero >= 0.05 and frac_mid >= 0.03:
                    return "BLEND", None
                if frac_zero >= 0.005:
                    return "MASK", 0.45
        except Exception:
            return None, None
        return None, None

    def _get_char_material(diff_name: str, two_sided: bool, fallback_idx: int) -> int:
        stem = Path(diff_name.replace("\\", "/")).stem.lower() if diff_name else ""
        key = (stem or f"part_{fallback_idx}", two_sided)
        if key in mat_idx_by_key:
            return mat_idx_by_key[key]

        pbr: dict[str, Any] = {
            "metallicFactor": 0.25,
            "roughnessFactor": 0.62,
        }
        alpha_mode: str | None = None
        alpha_cutoff: float | None = None
        if texture_uris is not None and stem in texture_uris:
            uri = texture_uris[stem]
            t_idx = tex_idx_by_uri.get(uri)
            if t_idx is None:
                img_idx = len(images)
                images.append({"uri": uri})
                t_idx = len(textures)
                textures.append({"source": img_idx})
                tex_idx_by_uri[uri] = t_idx
            pbr["baseColorTexture"] = {"index": t_idx}
            alpha_mode, alpha_cutoff = _classify_texture_alpha_mode(uri, stem)

        mat_obj: dict[str, Any] = {
            "name": stem or f"part_mtl_{fallback_idx}",
            "doubleSided": two_sided,
            "pbrMetallicRoughness": pbr,
        }
        if alpha_mode is not None:
            mat_obj["alphaMode"] = alpha_mode
            if alpha_cutoff is not None:
                mat_obj["alphaCutoff"] = alpha_cutoff

        m_idx = len(materials)
        materials.append(mat_obj)
        mat_idx_by_key[key] = m_idx
        return m_idx

    primitives: list[dict[str, Any]] = []
    total_verts = 0
    flat_obj_idx = 0

    for mf in mesh_list:
        # Ref 03 §3: rigid parts must bind to the selected race rather than
        # the reference skeleton used to author the mesh's world matrix.
        parts = {o.record.name.lower(): o.record for o in mf.objects if o.record.name}
        for obj in mf.objects:
            if not obj.vertices or not obj.indices:
                continue
            # Skip invisible "BONE" helper sub-objects (`sub_916A10` `node+5567 != 0`)
            if obj.record.name.upper().startswith("BONE"):
                continue

            wm = obj.record.world_matrix
            rigid_parent_joint = 0
            if not obj.bone_names and joint_nodes and skeleton is not None:
                parent = obj.record.parent_name.lower()
                chain = obj.record.local_matrix
                seen = set()
                while parent in parts and parent not in bone_node_by_name and parent != "null":
                    if parent in seen:
                        raise RfBinaryFormatError(f"Cyclic rigid mesh parent: {parent}")
                    seen.add(parent)
                    chain = _mat4_mul_row(chain, parts[parent].local_matrix)
                    parent = parts[parent].parent_name.lower()
                if parent in bone_node_by_name:
                    rigid_parent_joint = bone_node_by_name[parent]
                    wm = _mat4_mul_row(chain, skeleton.bones[rigid_parent_joint].record.world_matrix)
            if len(obj.indices) % 3 or min(obj.indices) < 0 or max(obj.indices) >= len(obj.vertices):
                raise RfBinaryFormatError(f"Invalid triangle indices: {obj.record.name}")
            flip_winding = _mat4_det3x3(wm) < 0.0
            world_positions = [_mat4_transform_point(v.pos, wm) for v in obj.vertices]
            world_normals = [_mat4_transform_normal(v.normal, wm) for v in obj.vertices]

            obj_indices = list(obj.indices)
            if flip_winding:
                for tri_base in range(0, len(obj_indices) - 2, 3):
                    obj_indices[tri_base + 1], obj_indices[tri_base + 2] = (
                        obj_indices[tri_base + 2],
                        obj_indices[tri_base + 1],
                    )

            total_verts += len(world_positions)
            xs = [p[0] for p in world_positions]
            ys = [p[1] for p in world_positions]
            zs = [p[2] for p in world_positions]

            pos_acc = bb.push_accessor(
                b"".join(struct.pack("<3f", *p) for p in world_positions),
                5126,
                len(world_positions),
                "VEC3",
                target=34962,
                min_vals=[min(xs), min(ys), min(zs)],
                max_vals=[max(xs), max(ys), max(zs)],
            )
            nrm_acc = bb.push_accessor(
                b"".join(struct.pack("<3f", *n) for n in world_normals),
                5126,
                len(world_normals),
                "VEC3",
                target=34962,
            )
            uv_acc = bb.push_accessor(
                b"".join(struct.pack("<2f", *v.uv) for v in obj.vertices),
                5126,
                len(obj.vertices),
                "VEC2",
                target=34962,
            )
            idx_acc = bb.push_accessor(
                b"".join(struct.pack("<I", i) for i in obj_indices),
                5125,
                len(obj_indices),
                "SCALAR",
                target=34963,
            )

            attrs: dict[str, int] = {
                "POSITION": pos_acc,
                "NORMAL": nrm_acc,
                "TEXCOORD_0": uv_acc,
            }

            if joint_nodes:
                remapped_joints: list[tuple[int, int, int, int]] = []
                norm_weights: list[tuple[float, float, float, float]] = []
                for v in obj.vertices:
                    if obj.bone_names:
                        influences: dict[int, float] = {}
                        for k in range(4):
                            local_b = v.joints[k]
                            w = v.weights[k]
                            if math.isfinite(w) and w > 0 and 0 <= local_b < len(obj.bone_names):
                                joint = bone_node_by_name.get(obj.bone_names[local_b].lower())
                                if joint is not None:
                                    influences[joint] = influences.get(joint, 0.0) + w
                        if not influences:
                            influences[bone_node_by_name.get(obj.record.parent_name.lower(), 0)] = 1.0
                        w_sum = sum(influences.values())
                        pad = 4 - len(influences)
                        remapped_joints.append(tuple(influences) + (0,) * pad)
                        norm_weights.append(tuple(w / w_sum for w in influences.values()) + (0.0,) * pad)
                    else:
                        # Rigid sub-mesh (`skeletal_runtime_contracts.md` §5.2: broadcasts `matAnimWorld` of parent)
                        remapped_joints.append((rigid_parent_joint, 0, 0, 0))
                        norm_weights.append((1.0, 0.0, 0.0, 0.0))

                j_acc = bb.push_accessor(
                    b"".join(struct.pack("<4H", *j) for j in remapped_joints),
                    5123,
                    len(remapped_joints),
                    "VEC4",
                    target=34962,
                )
                w_acc = bb.push_accessor(
                    b"".join(struct.pack("<4f", *w) for w in norm_weights),
                    5126,
                    len(norm_weights),
                    "VEC4",
                    target=34962,
                )
                attrs["JOINTS_0"] = j_acc
                attrs["WEIGHTS_0"] = w_acc

            mat_idx = _get_char_material(
                obj.record.diffuse_tex,
                bool(obj.record.two_sided),
                flat_obj_idx,
            )
            primitives.append(
                {
                    "attributes": attrs,
                    "indices": idx_acc,
                    "material": mat_idx,
                    "mode": 4,
                }
            )
            flat_obj_idx += 1

    skins: list[dict[str, Any]] = []
    if joint_nodes and skeleton is not None:
        ibms = [_mat4_invert(skeleton.bones[j].record.world_matrix) for j in joint_nodes]
        ibm_acc = bb.push_accessor(
            b"".join(struct.pack("<16f", *ibm) for ibm in ibms),
            5126,
            len(joint_nodes),
            "MAT4",
        )
        skins.append({"joints": joint_nodes, "inverseBindMatrices": ibm_acc})

    gltf_meshes: list[dict[str, Any]] = []
    mesh_node_indices: list[int] = []
    for part_idx, start in enumerate(range(0, max(1, len(primitives)), MAX_SURFACES_PER_MESH)):
        chunk = primitives[start : start + MAX_SURFACES_PER_MESH]
        if not chunk:
            continue
        m_idx = len(gltf_meshes)
        m_name = "CharacterMesh" if part_idx == 0 else f"CharacterMesh_p{part_idx}"
        gltf_meshes.append({"name": m_name, "primitives": chunk})
        n_idx = len(nodes)
        m_node: dict[str, Any] = {"name": m_name, "mesh": m_idx}
        if skins:
            m_node["skin"] = 0
        nodes.append(m_node)
        mesh_node_indices.append(n_idx)

    root_children = root_bones + mesh_node_indices
    char_root_idx = len(nodes)
    nodes.append(
        {
            "name": "CharacterRoot",
            "rotation": CHAR_ZUP_TO_GODOT_YUP_QUAT,
            "scale": [unit_scale, unit_scale, unit_scale],
            "children": root_children,
        }
    )

    def _sample_window(keys: Sequence[Any], start: int, end: int, rotation: bool = False):
        """One frame-1 clock for all channels. Sample sparse boundaries, hold outside keys."""
        from bisect import bisect_left

        # Stable last sample wins, including identical terminal ticks.
        samples = {k.tick: k.xyzw if rotation else k.xyz for k in keys}
        ticks = sorted(samples)

        def sample(tick: int):
            i = bisect_left(ticks, tick)
            if i == len(ticks):
                return samples[ticks[-1]]
            if i == 0 or ticks[i] == tick:
                return samples[ticks[i]]
            lo, hi = ticks[i - 1], ticks[i]
            a, b = samples[lo], samples[hi]
            if rotation and sum(x*y for x, y in zip(a, b)) < 0.0:
                b = tuple(-x for x in b)
            f = (tick - lo) / (hi - lo)
            return tuple(x + (y - x) * f for x, y in zip(a, b))

        window = [start, *(t for t in ticks if start < t < end), end]
        return ([(t - start) / ANI_TICKS_PER_SECOND for t in window],
                [sample(start), *(samples[t] for t in window[1:-1]), sample(end)])

    def _compose_rotation(q, offset):
        # glTF column quaternion for RF row-vector (thirdMatrix * sampledRotation).
        x, y, z, w = q
        a, b, c, d = offset
        return (w*a + x*d + y*c - z*b, w*b - x*c + y*d + z*a,
                w*c + x*b - y*a + z*d, w*d - x*a - y*b - z*c)

    gltf_anims: list[dict[str, Any]] = []
    anim_clip_meta: list[tuple[set[tuple[int, str]], float]] = []
    all_animated_channels: set[tuple[int, str]] = set()
    for clip_name, ani in animations:
        samplers: list[dict[str, Any]] = []
        channels: list[dict[str, Any]] = []
        present_channels: set[tuple[int, str]] = set()
        end_tick = max((t.max_tick for t in ani.tracks), default=0)
        if not end_tick:
            end_tick = max((k.tick for t in ani.tracks for stream in (t.rotations, t.positions, t.scales)
                            for k in stream), default=0)
        start_tick = 160 if end_tick >= 160 else 0
        end_tick = end_tick if end_tick > start_tick else start_tick + 160
        clip_max_t = (end_tick - start_tick) / ANI_TICKS_PER_SECOND
        bound_nodes: set[int] = set()
        time_accessors: dict[tuple[float, ...], int] = {}

        def emit(node: int, path: str, times: Sequence[float], values: Sequence[Sequence[float]]) -> None:
            clock = tuple(times)
            if clock not in time_accessors:
                time_accessors[clock] = bb.push_accessor(
                    struct.pack(f"<{len(clock)}f", *clock), 5126, len(clock), "SCALAR",
                    min_vals=[clock[0]], max_vals=[clock[-1]],
                )
            width = 4 if path == "rotation" else 3
            value_acc = bb.push_accessor(
                b"".join(struct.pack(f"<{width}f", *v) for v in values), 5126, len(values), f"VEC{width}",
            )
            channels.append({"sampler": len(samplers), "target": {"node": node, "path": path}})
            samplers.append({"input": time_accessors[clock], "output": value_acc, "interpolation": "LINEAR"})
            present_channels.add((node, path))
            all_animated_channels.add((node, path))

        for trk in ani.tracks:
            if trk.bind_gate == 0:
                continue
            target_node = bone_node_by_name.get(trk.name.lower())
            if target_node is None or target_node in bound_nodes or skeleton is None:
                continue
            bound_nodes.add(target_node)
            record = skeleton.bones[target_node].record
            rest_q = nodes[target_node]["rotation"]
            rest_s = nodes[target_node]["scale"]
            # Ref 03 §2, sub_9063B0: replace the local basis on rotation,
            # then left-multiply the third 3x3 unless explicit scales exist.
            third = record.scale_matrix
            has_third = (not trk.scales and sum(abs(third[i]) for i in (0, 5, 10)) > 1e-4
                         and sum(abs(x-y) for x, y in zip(third, _IDENT_MAT4)) > 1e-4)
            base_s = [1.0, 1.0, 1.0] if trk.rotations else rest_s
            static_q = None
            if has_third:
                basis = third if trk.rotations else _mat4_mul_row(third, record.local_matrix)
                _, static_q, base_s = _decompose_d3d_matrix_to_trs(basis)
            if trk.rotations:
                times, r_keys = _sample_window(trk.rotations, start_tick, end_tick, True)
                raw_quats = [_convert_ani_rot_quat(rk) for rk in r_keys]
                if static_q is not None:
                    raw_quats = [_compose_rotation(q, static_q) for q in raw_quats]
            elif static_q is not None:
                times = [0.0, clip_max_t]
                raw_quats = [tuple(static_q)] * 2
            if trk.rotations or static_q is not None:
                quats = _enforce_quat_hemisphere_continuity(raw_quats, rest_q)
                emit(target_node, "rotation", times, quats)
            if trk.positions:
                times, p_keys = _sample_window(trk.positions, start_tick, end_tick)
                emit(target_node, "translation", times, p_keys)
            if trk.scales:
                times, s_keys = _sample_window(trk.scales, start_tick, end_tick)
                emit(target_node, "scale", times, [tuple(a*b for a,b in zip(s, base_s)) for s in s_keys])
            elif any(abs(a-b) > 1e-6 for a,b in zip(base_s, rest_s)):
                emit(target_node, "scale", [0.0, clip_max_t], [base_s, base_s])
        if channels:
            gltf_anims.append({"name": clip_name, "samplers": samplers, "channels": channels})
            anim_clip_meta.append((present_channels, clip_max_t))

    # Enforce strict cross-clip channel parity: pad any `(node_idx, path)` animated in another
    # clip with a 2-key rest-pose track so crossfading between locomotion and combat clips never
    # leaves unkeyed bones (e.g. `Bip01 Pelvis`, `Bip01 L/R Toe0`, `Clavicle`, `Neck`) frozen
    # in the previous clip's pose.
    if len(gltf_anims) > 1 and all_animated_channels:
        ordered_union = sorted(all_animated_channels)
        for anim_obj, (present_channels, clip_dur) in zip(gltf_anims, anim_clip_meta):
            missing = [ch for ch in ordered_union if ch not in present_channels]
            if not missing:
                continue
            pad_t_acc = bb.push_accessor(
                struct.pack("<2f", 0.0, clip_dur),
                5126,
                2,
                "SCALAR",
                min_vals=[0.0],
                max_vals=[clip_dur],
            )
            samplers = anim_obj["samplers"]
            channels = anim_obj["channels"]
            for target_node, path in missing:
                node_dict = nodes[target_node] if 0 <= target_node < len(nodes) else {}
                if path == "rotation":
                    rv = node_dict.get("rotation", [0.0, 0.0, 0.0, 1.0])
                    val_acc = bb.push_accessor(
                        struct.pack("<4f4f", rv[0], rv[1], rv[2], rv[3], rv[0], rv[1], rv[2], rv[3]),
                        5126,
                        2,
                        "VEC4",
                    )
                elif path == "translation":
                    tv = node_dict.get("translation", [0.0, 0.0, 0.0])
                    val_acc = bb.push_accessor(
                        struct.pack("<3f3f", tv[0], tv[1], tv[2], tv[0], tv[1], tv[2]),
                        5126,
                        2,
                        "VEC3",
                    )
                else:
                    sv = node_dict.get("scale", [1.0, 1.0, 1.0])
                    val_acc = bb.push_accessor(
                        struct.pack("<3f3f", sv[0], sv[1], sv[2], sv[0], sv[1], sv[2]),
                        5126,
                        2,
                        "VEC3",
                    )
                s_idx = len(samplers)
                samplers.append({"input": pad_t_acc, "output": val_acc, "interpolation": "LINEAR"})
                channels.append({"sampler": s_idx, "target": {"node": target_node, "path": path}})

    gltf: dict[str, Any] = {
        "asset": {"version": "2.0", "generator": "SynaptixClient Track 7 Skeletal Exporter"},
        "scene": 0,
        "scenes": [{"name": "RFCharacterScene", "nodes": [char_root_idx]}],
        "nodes": nodes,
        "meshes": gltf_meshes,
        "materials": materials,
        "accessors": bb.accessors,
        "bufferViews": bb.buffer_views,
        "buffers": [{"byteLength": len(bb.buf)}],
    }
    if skins:
        gltf["skins"] = skins
    if gltf_anims:
        gltf["animations"] = gltf_anims
    if images:
        gltf["images"] = images
    if textures:
        gltf["textures"] = textures

    out_path.parent.mkdir(parents=True, exist_ok=True)
    refuse(out_path)
    out_path.write_bytes(pack_glb(gltf, bytes(bb.buf)))
    return {
        "meshes": len(gltf_meshes),
        "primitives": len(primitives),
        "vertices": total_verts,
        "animations": len(gltf_anims),
    }


# ============================================================================
# 3. Rigid Weapon / Socket Attachment Exporter (`item/Weapon/Mesh/*.msh` -> `.glb`)
# ============================================================================


def bake_mirrored_nodes(gltf: dict[str, Any], blob: bytearray) -> bool:
    """Move the mirroring of rigid nodes (negative X scale) into their meshes.

    Godot swaps the culled side on a mirrored node, but on a two-sided material it still
    turns the normal of the wrong side around, so the part is lit from behind. Only files
    with such a part change. The tree is conjugated with the X reflection, so every vertex
    and every socket keeps its place in the world.
    """
    nodes = gltf["nodes"]
    parent_mirrored: dict[int, bool] = {}
    mirrored: dict[int, bool] = {}
    stack = [(idx, False) for scene in gltf["scenes"] for idx in scene["nodes"]]
    while stack:
        idx, above = stack.pop()
        sx, sy, sz = nodes[idx].get("scale", (1.0, 1.0, 1.0))
        parent_mirrored[idx] = above
        mirrored[idx] = above != (sx * sy * sz < 0.0)
        stack.extend((child, mirrored[idx]) for child in nodes[idx].get("children", ()))

    def primitives(idx: int) -> list[dict[str, Any]]:
        return gltf["meshes"][nodes[idx]["mesh"]]["primitives"] if "mesh" in nodes[idx] else []

    if not any(gltf["materials"][prim["material"]].get("doubleSided")
               for idx, flag in mirrored.items() if flag for prim in primitives(idx)):
        return False

    def span(acc_idx: int, size: int) -> tuple[int, int]:
        acc = gltf["accessors"][acc_idx]
        start = gltf["bufferViews"][acc["bufferView"]].get("byteOffset", 0) + acc.get("byteOffset", 0)
        return start, start + acc["count"] * size

    for idx, flag in mirrored.items():
        node = nodes[idx]
        if "scale" in node:
            if min(node["scale"][1:]) < 0.0:
                raise RfBinaryFormatError(f"Unexpected Y/Z mirroring: {node.get('name')}")
            node["scale"] = [abs(c) for c in node["scale"]]
        if parent_mirrored[idx]:
            if "translation" in node:
                x, y, z = node["translation"]
                node["translation"] = [0.0 - x, y, z]
            if "rotation" in node:
                x, y, z, w = node["rotation"]
                node["rotation"] = [x, 0.0 - y, 0.0 - z, w]
        for prim in primitives(idx) if flag else ():
            for name in ("POSITION", "NORMAL"):
                start, end = span(prim["attributes"][name], 12)
                for off in range(start, end, 12):
                    struct.pack_into("<f", blob, off, -struct.unpack_from("<f", blob, off)[0])
            acc = gltf["accessors"][prim["attributes"]["POSITION"]]
            acc["min"][0], acc["max"][0] = -acc["max"][0], -acc["min"][0]
            start, end = span(prim["indices"], 4)
            for off in range(start, end, 12):
                a, b, c = struct.unpack_from("<3I", blob, off)
                struct.pack_into("<3I", blob, off, a, c, b)

    for node in nodes:
        sockets = node.get("extras", {}).get("effect_sockets", {})
        for other in nodes:
            if other["name"] in sockets and "mesh" not in other:
                sockets[other["name"]] = [round(c, 4) for c in other["translation"]]
    return True


def export_weapon_to_glb(
    mesh_file: MeshFile,
    out_path: Path,
    *,
    texture_uris: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Exports an authentic RF Online 4.15 rigid weapon `.msh` (`W00` + `effect1`/`effect2` sockets)
    into a standalone `.glb` ready to mount directly under `BoneAttachment3D("Bip01 R Finger0")`.

    Per `skeletal_runtime_contracts.md` §4.3 (`sub_90BF70` `C:792502`) & §5.2 (`sub_905650`):
    - Unbound rigid weapon mesh nodes preserve vertices in raw `W00` object-local space and set
      `M_curr = obj.record.local_matrix` (`matBindLocal` @ offset 264).
    - Parenting under `CharacterRoot -> Skeleton3D -> BoneAttachment3D(parent_bone)` composes
      `M_curr * parent->matAnimWorld` + `CharacterRoot` `(0.1 scale, Z-up -> Y-up)` identically across all 5 races.
    """
    bb = _BinBuilder()
    images: list[dict[str, Any]] = []
    textures: list[dict[str, Any]] = []
    tex_idx_by_uri: dict[str, int] = {}
    materials: list[dict[str, Any]] = []
    mat_idx_by_key: dict[tuple[str, bool], int] = {}

    def _get_wpn_material(diff_name: str, two_sided: bool, fallback_idx: int) -> int:
        stem = Path(diff_name.replace("\\", "/")).stem.lower() if diff_name else ""
        key = (stem or f"wpn_{fallback_idx}", two_sided)
        if key in mat_idx_by_key:
            return mat_idx_by_key[key]
        pbr: dict[str, Any] = {
            "metallicFactor": 0.58,
            "roughnessFactor": 0.30,
        }
        alpha = {"alphaMode": "OPAQUE"}
        if texture_uris is not None and stem in texture_uris:
            uri = texture_uris[stem]
            t_idx = tex_idx_by_uri.get(uri)
            if t_idx is None:
                img_idx = len(images)
                images.append({"uri": uri})
                t_idx = len(textures)
                textures.append({"source": img_idx})
                tex_idx_by_uri[uri] = t_idx
            pbr["baseColorTexture"] = {"index": t_idx}
            # The shipped TSWORD_117 has real transparent pixels, unlike
            # TSWORD_156/176. Match character cutout policy without forcing
            # the whole opaque blade into the transparent render queue.
            try:
                from PIL import Image
                with Image.open(out_path.parent / uri) as im:
                    if "A" in im.getbands():
                        hist = im.getchannel("A").histogram()
                        if sum(hist[:16]) >= 0.005 * sum(hist) and sum(hist[16:]):
                            alpha = {"alphaMode": "MASK", "alphaCutoff": 0.45}
            except (ImportError, OSError, ValueError):
                pass
        m_idx = len(materials)
        materials.append(
            {
                "name": stem or f"wpn_mtl_{fallback_idx}",
                **alpha,
                "doubleSided": two_sided,
                "pbrMetallicRoughness": pbr,
            }
        )
        mat_idx_by_key[key] = m_idx
        return m_idx

    nodes: list[dict[str, Any]] = []
    gltf_meshes: list[dict[str, Any]] = []
    mesh_node_by_name: dict[str, int] = {}
    parent_names: list[str] = []
    root_children: list[int] = []
    effect_sockets: dict[str, list[float]] = {}
    parent_bone = "Bip01 R Finger0"
    captured_parent_bone = False
    total_verts = 0
    total_tris = 0

    # Pass 1: Geometry objects (`W00`, etc.)
    for obj_idx, obj in enumerate(mesh_file.objects):
        if not obj.vertices or not obj.indices:
            continue
        if obj.record.name.upper().startswith("BONE"):
            continue
        lm = obj.record.local_matrix
        # Note (glTF 2.0 Section 3.7.4): `lm` is emitted as TRS on the glTF node below (`sx < 0` when
        # `det(lm) < 0`). glTF/Godot automatically inverts front-face culling for negative-det
        # nodes, so manually swapping `obj_indices` here would double-flip mirrored weapons inside-out.
        # Files with a two-sided mirrored part go through `bake_mirrored_nodes` at the end.
        obj_indices = list(obj.indices)
        if len(obj_indices) % 3 or min(obj_indices) < 0 or max(obj_indices) >= len(obj.vertices):
            raise RfBinaryFormatError(f"Invalid weapon triangle indices: {obj.record.name}")

        positions = [v.pos for v in obj.vertices]
        normals = [_mat4_transform_dir(v.normal, _IDENT_MAT4) for v in obj.vertices]
        total_verts += len(positions)
        total_tris += len(obj_indices) // 3
        xs = [p[0] for p in positions]
        ys = [p[1] for p in positions]
        zs = [p[2] for p in positions]

        pos_acc = bb.push_accessor(
            b"".join(struct.pack("<3f", *p) for p in positions),
            5126,
            len(positions),
            "VEC3",
            target=34962,
            min_vals=[min(xs), min(ys), min(zs)],
            max_vals=[max(xs), max(ys), max(zs)],
        )
        nrm_acc = bb.push_accessor(
            b"".join(struct.pack("<3f", *n) for n in normals),
            5126,
            len(normals),
            "VEC3",
            target=34962,
        )
        uv_acc = bb.push_accessor(
            b"".join(struct.pack("<2f", *v.uv) for v in obj.vertices),
            5126,
            len(obj.vertices),
            "VEC2",
            target=34962,
        )
        idx_acc = bb.push_accessor(
            b"".join(struct.pack("<I", i) for i in obj_indices),
            5125,
            len(obj_indices),
            "SCALAR",
            target=34963,
        )
        mat_idx = _get_wpn_material(obj.record.diffuse_tex, bool(obj.record.two_sided), obj_idx)
        m_idx = len(gltf_meshes)
        node_name = obj.record.name or f"WeaponPart_{obj_idx}"
        gltf_meshes.append(
            {
                "name": f"{node_name}_Mesh",
                "primitives": [
                    {
                        "attributes": {"POSITION": pos_acc, "NORMAL": nrm_acc, "TEXCOORD_0": uv_acc},
                        "indices": idx_acc,
                        "material": mat_idx,
                        "mode": 4,
                    }
                ],
            }
        )
        t_vec, r_quat, s_vec = _decompose_d3d_matrix_to_trs(lm)
        n_idx = len(nodes)
        nodes.append(
            {
                "name": node_name,
                "mesh": m_idx,
                "translation": t_vec,
                "rotation": r_quat,
                "scale": s_vec,
            }
        )
        mesh_node_by_name[node_name.lower()] = n_idx
        parent_names.append(obj.record.parent_name)

    # Pass 2: Blade trail effect sockets (`effect1` tip, `effect2` base parented to `W00`)
    for obj in mesh_file.objects:
        if obj.vertices or not obj.record.name.lower().startswith("effect"):
            continue
        t_vec, r_quat, s_vec = _decompose_d3d_matrix_to_trs(obj.record.local_matrix)
        effect_sockets[obj.record.name.lower()] = [round(c, 4) for c in t_vec]
        mesh_node_by_name[obj.record.name.lower()] = len(nodes)
        parent_names.append(obj.record.parent_name)
        nodes.append(
            {
                "name": obj.record.name.lower(),
                "translation": t_vec,
                "rotation": r_quat,
                "scale": s_vec,
            }
        )
    # Resolve ancestors only after all geometry and effect nodes exist. Keep
    # intervening transforms but do not import unrelated editor-only dummies.
    records = {o.record.name.lower(): o.record for o in mesh_file.objects if o.record.name}
    for parent_name in parent_names:
        key = parent_name.lower()
        if key in records and key not in mesh_node_by_name and key != "null":
            record = records[key]
            t, q, s = _decompose_d3d_matrix_to_trs(record.local_matrix)
            mesh_node_by_name[key] = len(nodes)
            nodes.append({"name": record.name, "translation": t, "rotation": q, "scale": s})
            parent_names.append(record.parent_name)

    for idx, parent_name in enumerate(parent_names):
        parent = mesh_node_by_name.get(parent_name.lower())
        if parent is not None:
            nodes[parent].setdefault("children", []).append(idx)
        else:
            root_children.append(idx)
        # Resolve the *external* mount from geometry, not an internal W00
        # or a socket. Reject cycles even when the first mount is known.
        seen = {idx}
        while parent is not None:
            if parent in seen:
                raise RfBinaryFormatError(f"Cyclic weapon parent: {parent_name}")
            seen.add(parent)
            parent_name = parent_names[parent]
            parent = mesh_node_by_name.get(parent_name.lower())
        if "mesh" in nodes[idx] and parent_name and parent_name.lower() != "null":
            if not captured_parent_bone:
                parent_bone = parent_name
                captured_parent_bone = True
            elif parent_name.lower() != parent_bone.lower():
                raise RfBinaryFormatError("A rigid weapon attachment requires a single external bone")
    if not gltf_meshes:
        raise RfBinaryFormatError("Weapon contains no renderable triangles")

    wpn_root_idx = len(nodes)
    nodes.append(
        {
            "name": "WeaponAttachmentRoot",
            "children": root_children,
            "extras": {"parent_bone": parent_bone, "effect_sockets": effect_sockets},
        }
    )
    gltf: dict[str, Any] = {
        "asset": {"version": "2.0", "generator": "SynaptixClient Track 7 Weapon Exporter"},
        "scene": 0,
        "scenes": [{"name": "RFWeaponScene", "nodes": [wpn_root_idx]}],
        "nodes": nodes,
        "meshes": gltf_meshes,
        "materials": materials,
        "accessors": bb.accessors,
        "bufferViews": bb.buffer_views,
        "buffers": [{"byteLength": len(bb.buf)}],
    }
    if images:
        gltf["images"] = images
    if textures:
        gltf["textures"] = textures

    bake_mirrored_nodes(gltf, bb.buf)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    refuse(out_path)
    out_path.write_bytes(pack_glb(gltf, bytes(bb.buf)))
    return {
        "meshes": len(gltf_meshes),
        "vertices": total_verts,
        "triangles": total_tris,
        "parent_bone": parent_bone,
        "effect_sockets": effect_sockets,
    }


# ============================================================================
# 4. `.r3e` v113 Map Entity & Sky Dome Exporter + EBP Transform Helper
# ============================================================================


def rf_ebp_placement_to_godot_trs(
    pos_rf: tuple[float, float, float],
    rot_x_deg: float,
    rot_y_deg: float,
    scale: float,
    *,
    unit_scale: float = RF_TO_GODOT_SCALE,
) -> tuple[tuple[float, float, float], tuple[float, float], float]:
    """Converts an EBP Pair 27 entity placement (`sub_8E3480` + `sub_8A8640`,
    `coordinate_and_placement_contract.md` §3.1) into Godot 4.8 RHS metric parameters:
    - `origin_godot = (px * unit_scale, py * unit_scale, -pz * unit_scale)`
    - `rot_xy_rad_godot = (-radians(rot_x_deg), -radians(rot_y_deg))` applied as
      `Basis(Vector3.UP, rot_y_rad) * Basis(Vector3.RIGHT, rot_x_rad) * scale`
    """
    if not all(math.isfinite(v) for v in (*pos_rf, rot_x_deg, rot_y_deg, scale, unit_scale)):
        raise ValueError("Non-finite EBP placement")
    gx = pos_rf[0] * unit_scale
    gy = pos_rf[1] * unit_scale
    gz = -pos_rf[2] * unit_scale
    rx_rad = -math.radians(rot_x_deg)
    ry_rad = -math.radians(rot_y_deg)
    return (gx, gy, gz), (rx_rad, ry_rad), float(scale)


def _mat4_mul_row(a: Sequence[float], b: Sequence[float]) -> tuple[float, ...]:
    out = [0.0] * 16
    for r in range(4):
        r4 = r * 4
        a0, a1, a2, a3 = a[r4], a[r4 + 1], a[r4 + 2], a[r4 + 3]
        for c in range(4):
            out[r4 + c] = a0 * b[c] + a1 * b[4 + c] + a2 * b[8 + c] + a3 * b[12 + c]
    return tuple(out)


def _build_r3e_object_world_matrices(objects: Sequence[R3eAniObject]) -> list[tuple[float, ...]]:
    locals_m: list[tuple[float, ...]] = []
    for obj in objects:
        sx, sy, sz = obj.scale
        qx, qy, qz, qw = obj.quat
        qn = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
        if qn > 1e-8:
            qx, qy, qz, qw = qx / qn, qy / qn, qz / qn, qw / qn
        else:
            qx, qy, qz, qw = 0.0, 0.0, 0.0, 1.0
        xx, yy, zz = qx * qx, qy * qy, qz * qz
        xy, xz, yz = qx * qy, qx * qz, qy * qz
        wx, wy, wz = qw * qx, qw * qy, qw * qz
        px, py, pz = obj.pos
        locals_m.append(
            (
                sx * (1.0 - 2.0 * (yy + zz)), sx * (2.0 * (xy + wz)), sx * (2.0 * (xz - wy)), 0.0,
                sy * (2.0 * (xy - wz)), sy * (1.0 - 2.0 * (xx + zz)), sy * (2.0 * (yz + wx)), 0.0,
                sz * (2.0 * (xz + wy)), sz * (2.0 * (yz - wx)), sz * (1.0 - 2.0 * (xx + yy)), 0.0,
                px, py, pz, 1.0,
            )
        )

    worlds: list[tuple[float, ...] | None] = [None] * len(objects)

    def _resolve(idx: int, depth: int = 0) -> tuple[float, ...]:
        cached = worlds[idx]
        if cached is not None:
            return cached
        p1 = objects[idx].parent
        if depth < 16 and 1 <= p1 <= len(objects) and (p1 - 1) != idx:
            res = _mat4_mul_row(locals_m[idx], _resolve(p1 - 1, depth + 1))
        else:
            res = locals_m[idx]
        worlds[idx] = res
        return res

    return [_resolve(i) for i in range(len(objects))]


def _sky_suffix_order(mat_name: str, fallback: int) -> int:
    """Decode a target material ID, not a sort key for this material."""
    _, sep, tail = mat_name.rpartition("_")
    return int(tail) if sep and len(tail) <= 5 and tail.isascii() and tail.isdecimal() else fallback


R3E_ZUP_TO_GODOT_YUP_QUAT: tuple[float, float, float, float] = (
    -0.7071067811865476,
    0.0,
    0.0,
    0.7071067811865476,
)


def _r3e_quat_to_godot_rhs(xyzw: Sequence[float]) -> tuple[float, float, float, float]:
    """Conjugates an RF DirectX9 row-vector `D3DXMatrixRotationQuaternion(qx, qy, qz, qw)`
    under `P_Z = diag(1, 1, -1)` into a glTF 2.0 RHS column-vector quaternion `(-qx, -qy, qz, qw)`."""
    qx, qy, qz, qw = float(xyzw[0]), float(xyzw[1]), float(xyzw[2]), float(xyzw[3])
    norm = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
    if norm <= 1e-8:
        return (0.0, 0.0, 0.0, 1.0)
    return (-qx / norm, -qy / norm, qz / norm, qw / norm)


def _r3e_zup_row_quat_to_gltf_col_quat(xyzw: Sequence[float]) -> tuple[float, float, float, float]:
    """Converts a 3ds Max / DirectX9 row-vector quaternion `(qx, qy, qz, qw)` in native RHS Z-up
    into a glTF 2.0 column-vector quaternion `(-qx, -qy, -qz, qw)` in the same RHS Z-up frame."""
    qx, qy, qz, qw = float(xyzw[0]), float(xyzw[1]), float(xyzw[2]), float(xyzw[3])
    norm = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
    if norm <= 1e-8:
        return (0.0, 0.0, 0.0, 1.0)
    return (-qx / norm, -qy / norm, -qz / norm, qw / norm)


def export_r3e_to_glb(
    r3e: R3eFile,
    out_path: Path,
    *,
    r3m: R3mFile | None = None,
    texture_uris: dict[int, str] | None = None,
    texture_has_alpha: dict[int, bool] | None = None,
    unit_scale: float = RF_TO_GODOT_SCALE,
    is_sky: bool = False,
    is_vfx: bool = False,
    daytime_only: bool = True,
    sky_radius_m: float = 480.0,
    r3e_fps: float = 30.0,
) -> dict[str, int]:
    """Exports an `.r3e` v113 map prop, animated creature (`b_bird`, `bat`, `nabi01`),
    sky dome (`is_sky=True`), or combat VFX (`is_vfx=True`) into a binary `.glb`."""
    bb = _BinBuilder()
    images: list[dict[str, Any]] = []
    textures: list[dict[str, Any]] = []
    tex_idx_by_uri: dict[str, int] = {}
    materials: list[dict[str, Any]] = []
    mat_by_key: dict[tuple[int, str, bool], int] = {}

    has_anim_tracks = (
        (not is_sky)
        and bool(r3e.objects)
        and any(
            obj.frames > 0 and (len(obj.pos_track) >= 2 or len(obj.rot_track) >= 2 or len(obj.scale_track) >= 2)
            for obj in r3e.objects
        )
    )
    # Animated `.r3e` wildlife (`b_bird`, `bat`, `nabi01`) are authored in 3ds Max RHS Z-up (+X right, +Y beak/fwd, +Z up).
    use_zup_anim_space = has_anim_tracks and (not is_vfx)
    obj_worlds = _build_r3e_object_world_matrices(r3e.objects) if (r3e.objects and not has_anim_tracks) else []

    eff_scale = unit_scale
    if is_sky and r3e.vertices:
        max_r = max(math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) for v in r3e.vertices)
        if max_r > 1e-4:
            eff_scale = sky_radius_m / max_r

    def _get_or_create_tex(uri: str) -> int:
        existing = tex_idx_by_uri.get(uri)
        if existing is not None:
            return existing
        img_idx = len(images)
        images.append({"uri": uri})
        t_idx = len(textures)
        textures.append({"source": img_idx})
        tex_idx_by_uri[uri] = t_idx
        return t_idx

    sky_extra_passes: dict[int, list[int]] = {}

    def _get_r3e_material(mtl_id: int, draw_rank: int, sky_layer: int = 0) -> int | None:
        r3m_mat = (
            r3m.materials[mtl_id]
            if (r3m is not None and 0 <= mtl_id < len(r3m.materials))
            else None
        )
        if is_sky and daytime_only and r3m_mat is not None and (r3m_mat.flags & 0x08):
            # `sky_night` (`0x08`) fades to alpha 0 during daytime (`N = 0.0`, `sub_8FDC20:782566`)
            return None

        alpha_mode = "OPAQUE"
        blend_tag = ""
        scroll_tag = ""
        uv_scroll_vel = [0.0, 0.0]
        double_sided = is_sky or is_vfx
        tex_id = -1
        base_factor = [1.0, 1.0, 1.0, 1.0]

        if r3m_mat is not None and r3m_mat.layers:
            layer0 = r3m_mat.layers[sky_layer]
            tex_id = int(layer0.tex_id)
            blend_low = int(layer0.alpha_type) & 0xF
            has_alpha = bool(texture_has_alpha and texture_has_alpha.get(tex_id, False))
            if layer0.scroll_u != 0 or layer0.scroll_v != 0:
                # Native `sub_8E8880:767972-767975`: `du = (scrollU / 256.0) * dt * 0.25`
                uv_scroll_vel = [
                    round((float(layer0.scroll_u) / 256.0) * 0.25, 6),
                    round((float(layer0.scroll_v) / 256.0) * 0.25, 6),
                ]
                scroll_tag = f"__SU{int(layer0.scroll_u)}__SV{int(layer0.scroll_v)}"

            if is_vfx:
                alpha_mode = "BLEND"
                if blend_low in (0, 2, 3, 8, 14) or not has_alpha:
                    blend_tag = "__ADD"
            elif is_sky:
                # sub_8E8880:767969 tests both axes together; zero means still.
                su, sv = (layer0.scroll_u, layer0.scroll_v) if layer0.flags & 0x30 else (0, 0)
                rot = layer0.rotate_speed if layer0.flags & 0x40 else 0
                uv_scroll_vel = [su / 1024.0, sv / 1024.0]
                scroll_tag = f"__SU{su}__SV{sv}__ROT{rot}__MID{mtl_id}__L{sky_layer}"
                if r3m_mat.flags & 0x08:
                    scroll_tag += "__NIGHT"
                if r3m_mat.flags & 0x30:
                    scroll_tag += "__DAY"
                if blend_low in (2, 3):
                    alpha_mode = "BLEND"
                    blend_tag = "__ADD" if blend_low == 3 else "__BRIGHT"
                elif blend_low != 0:
                    alpha_mode = "BLEND"
                else:
                    blend_tag = "__OPAQUE"
            else:
                if blend_low in (2, 3):
                    alpha_mode = "BLEND"
                    blend_tag = "__ADD"
                    double_sided = True
                elif blend_low != 0 and has_alpha:
                    alpha_mode = "MASK"
                    double_sided = True

            argb = int(layer0.argb_tint)
            if argb != 0 and argb != 0xFFFFFFFF:
                a_f = ((argb >> 24) & 0xFF) / 255.0
                r_f = ((argb >> 16) & 0xFF) / 255.0
                g_f = ((argb >> 8) & 0xFF) / 255.0
                b_f = (argb & 0xFF) / 255.0
                base_factor = [r_f, g_f, b_f, a_f if a_f > 0.0 else 1.0]
        elif is_vfx:
            alpha_mode = "BLEND"
            blend_tag = "__ADD"

        order_tag = f"__ORD{draw_rank:02d}" if is_sky else ""
        key = (mtl_id, alpha_mode + blend_tag + scroll_tag + order_tag, double_sided)
        if key in mat_by_key:
            return mat_by_key[key]

        raw_name = r3m_mat.name if (r3m_mat is not None and r3m_mat.name) else f"r3e_mtl_{mtl_id}"
        mat_name = f"{raw_name}{blend_tag}{scroll_tag}{order_tag}"

        pbr: dict[str, Any] = {
            "baseColorFactor": base_factor,
            "metallicFactor": 0.0 if (is_sky or is_vfx) else 0.08,
            "roughnessFactor": 1.0 if (is_sky or is_vfx) else 0.84,
        }
        if texture_uris is not None and tex_id in texture_uris:
            pbr["baseColorTexture"] = {"index": _get_or_create_tex(texture_uris[tex_id])}

        mat_obj: dict[str, Any] = {
            "name": mat_name,
            "pbrMetallicRoughness": pbr,
            "alphaMode": alpha_mode,
            "doubleSided": double_sided,
        }
        if alpha_mode == "MASK":
            mat_obj["alphaCutoff"] = 0.42
        if is_sky or is_vfx:
            mat_obj["extensions"] = {"KHR_materials_unlit": {}}
        if uv_scroll_vel[0] != 0.0 or uv_scroll_vel[1] != 0.0:
            mat_obj["extras"] = {"uv_scroll": uv_scroll_vel}

        idx = len(materials)
        mat_by_key[key] = idx
        materials.append(mat_obj)
        return idx

    ordered_groups = list(enumerate(r3e.mat_groups))
    if is_sky and r3m is not None:
        # sub_8FDAC0:782443-475 walks suffixes in R3M file order and
        # appends each matching R3E group. Sorting by suffix inverts the
        # permutation (e.g. Mountain_Beast). Keep ties in R3E order.
        ranks: dict[int, int] = {}
        for i, mat in enumerate(r3m.materials):
            target = _sky_suffix_order(mat.name, i)
            ranks.setdefault(target, i)
        ordered_groups.sort(key=lambda pair: ranks.get(pair[1].mtl_id, len(r3m.materials)))

    def _push_accum_primitive(acc: _SurfaceAccum, mat_gltf_idx: int) -> dict[str, Any] | None:
        nonlocal total_verts
        if not acc.positions or not acc.indices:
            return None
        total_verts += len(acc.positions)
        xs = [p[0] for p in acc.positions]
        ys = [p[1] for p in acc.positions]
        zs = [p[2] for p in acc.positions]
        pos_acc = bb.push_accessor(
            b"".join(struct.pack("<3f", *p) for p in acc.positions),
            5126,
            len(acc.positions),
            "VEC3",
            target=34962,
            min_vals=[min(xs), min(ys), min(zs)],
            max_vals=[max(xs), max(ys), max(zs)],
        )
        nrm_acc = bb.push_accessor(
            b"".join(struct.pack("<3f", *n) for n in acc.normals),
            5126,
            len(acc.normals),
            "VEC3",
            target=34962,
        )
        uv0_acc = bb.push_accessor(
            b"".join(struct.pack("<2f", *u) for u in acc.uv0s),
            5126,
            len(acc.uv0s),
            "VEC2",
            target=34962,
        )
        col_acc = bb.push_accessor(
            b"".join(struct.pack("<4f", *c) for c in acc.colors),
            5126,
            len(acc.colors),
            "VEC4",
            target=34962,
        )
        idx_acc = bb.push_accessor(
            b"".join(struct.pack("<I", i) for i in acc.indices),
            5125,
            len(acc.indices),
            "SCALAR",
            target=34963,
        )
        return {
            "attributes": {
                "POSITION": pos_acc,
                "NORMAL": nrm_acc,
                "TEXCOORD_0": uv0_acc,
                "COLOR_0": col_acc,
            },
            "indices": idx_acc,
            "material": mat_gltf_idx,
            "mode": 4,
        }

    # Bucket by `(bucket_obj_id, mat_gltf_idx)` where `bucket_obj_id == 0` when static/merged
    accum_by_bucket: dict[int, dict[int, _SurfaceAccum]] = defaultdict(lambda: defaultdict(_SurfaceAccum))
    mat_order_by_bucket: dict[int, list[int]] = defaultdict(list)
    total_tris = 0
    total_verts = 0

    for rank_idx, (_orig_idx, mg) in enumerate(ordered_groups):
        if mg.face_num == 0:
            continue
        mat_gltf_idx = _get_r3e_material(mg.mtl_id, len(materials) if is_sky else rank_idx)
        if mat_gltf_idx is None:
            continue
        if is_sky and r3m is not None and 0 <= mg.mtl_id < len(r3m.materials):
            # Additional sky layers reuse this group's geometry, each with
            # its own texture, signed UV transform and consecutive priority.
            for layer_idx in range(1, len(r3m.materials[mg.mtl_id].layers)):
                extra = _get_r3e_material(mg.mtl_id, len(materials), layer_idx)
                if extra is not None:
                    sky_extra_passes.setdefault(mat_gltf_idx, []).append(extra)

        bucket_oid = int(mg.object_id) if (has_anim_tracks and 1 <= mg.object_id <= len(r3e.objects)) else 0
        # Mixed props such as ma_flag_04 store group 0 in RF Y-up, not
        # in the Z-up authoring space of their keyed subobjects.
        group_zup = use_zup_anim_space and bucket_oid != 0
        if mat_gltf_idx not in accum_by_bucket[bucket_oid]:
            mat_order_by_bucket[bucket_oid].append(mat_gltf_idx)
        acc = accum_by_bucket[bucket_oid][mat_gltf_idx]

        obj_m = (
            obj_worlds[mg.object_id - 1]
            if (not has_anim_tracks and 1 <= mg.object_id <= len(obj_worlds))
            else None
        )

        def _transform_r3e_vert(raw_p: tuple[float, float, float]) -> tuple[float, float, float]:
            p = _mat4_transform_point(raw_p, obj_m) if obj_m is not None else raw_p
            if group_zup:
                return (p[0] * eff_scale, p[1] * eff_scale, p[2] * eff_scale)
            return (p[0] * eff_scale, p[1] * eff_scale, -p[2] * eff_scale)

        for f_off in range(mg.face_start_id, mg.face_start_id + mg.face_num):
            if f_off >= len(r3e.face_ids):
                continue
            f_idx = r3e.face_ids[f_off]
            if f_idx >= len(r3e.faces):
                continue
            face = r3e.faces[f_idx]
            if face.v_num < 3:
                continue
            corners = list(range(face.v_start_id, face.v_start_id + face.v_num))
            if corners[-1] >= len(r3e.vertex_ids):
                continue

            p0 = _transform_r3e_vert(r3e.vertices[r3e.vertex_ids[corners[0]]])
            p1 = _transform_r3e_vert(r3e.vertices[r3e.vertex_ids[corners[1]]])
            p2 = _transform_r3e_vert(r3e.vertices[r3e.vertex_ids[corners[2]]])
            nrm = _face_normal(p0, p1, p2) if group_zup else _face_normal(p0, p2, p1)

            base_v = len(acc.positions)
            for c_slot in corners:
                v_idx = r3e.vertex_ids[c_slot]
                acc.positions.append(_transform_r3e_vert(r3e.vertices[v_idx]))
                acc.normals.append(nrm)
                acc.uv0s.append(r3e.uvs[c_slot] if c_slot < len(r3e.uvs) else (0.0, 0.0))
                acc.colors.append(
                    r3e.vertex_colors[v_idx]
                    if v_idx < len(r3e.vertex_colors)
                    else (1.0, 1.0, 1.0, 1.0)
                )

            for k in range(face.v_num - 2):
                if group_zup:
                    acc.indices.extend((base_v, base_v + k + 1, base_v + k + 2))
                else:
                    acc.indices.extend((base_v, base_v + k + 2, base_v + k + 1))
                acc.tri_count += 1
                total_tris += 1

    gltf_meshes: list[dict[str, Any]] = []
    gltf_nodes: list[dict[str, Any]] = []
    gltf_anims: list[dict[str, Any]] = []
    scene_nodes: list[int] = []
    total_prims = 0

    if has_anim_tracks:
        n_objs = len(r3e.objects)
        children_by_obj: dict[int, list[int]] = {i: [] for i in range(n_objs)}
        root_obj_nodes: list[int] = []
        for idx, obj in enumerate(r3e.objects):
            p1 = obj.parent
            if 1 <= p1 <= n_objs and (p1 - 1) != idx:
                children_by_obj[p1 - 1].append(idx)
            else:
                root_obj_nodes.append(idx)

        quat_conv = _r3e_zup_row_quat_to_gltf_col_quat if use_zup_anim_space else _r3e_quat_to_godot_rhs
        for idx, obj in enumerate(r3e.objects):
            oid = idx + 1
            rest_q = list(quat_conv(obj.quat))
            tz = (obj.pos[2] * eff_scale) if use_zup_anim_space else (-obj.pos[2] * eff_scale)
            node_entry: dict[str, Any] = {
                "name": f"Obj_{oid}",
                "translation": [
                    obj.pos[0] * eff_scale,
                    obj.pos[1] * eff_scale,
                    tz,
                ],
                "rotation": rest_q,
                "scale": [obj.scale[0], obj.scale[1], obj.scale[2]],
            }
            if children_by_obj[idx]:
                node_entry["children"] = children_by_obj[idx]
            if oid in accum_by_bucket:
                obj_prims = []
                for m_idx in mat_order_by_bucket[oid]:
                    pr = _push_accum_primitive(accum_by_bucket[oid][m_idx], m_idx)
                    if pr is not None:
                        obj_prims.append(pr)
                if obj_prims:
                    total_prims += len(obj_prims)
                    mesh_id = len(gltf_meshes)
                    gltf_meshes.append({"name": f"Obj_{oid}_Mesh", "primitives": obj_prims})
                    node_entry["mesh"] = mesh_id
            gltf_nodes.append(node_entry)

        root_node: dict[str, Any] = {"name": "R3EEntityRoot", "children": list(root_obj_nodes)}
        if use_zup_anim_space:
            root_node["rotation"] = list(R3E_ZUP_TO_GODOT_YUP_QUAT)
        if 0 in accum_by_bucket:
            root_prims = []
            for m_idx in mat_order_by_bucket[0]:
                pr = _push_accum_primitive(accum_by_bucket[0][m_idx], m_idx)
                if pr is not None:
                    root_prims.append(pr)
            if root_prims:
                total_prims += len(root_prims)
                mesh_id = len(gltf_meshes)
                gltf_meshes.append({"name": "R3EStaticMesh", "primitives": root_prims})
                if use_zup_anim_space:
                    # Avoid applying the animated root correction twice.
                    scene_nodes.append(len(gltf_nodes))
                    gltf_nodes.append({"name": "R3EStaticRoot", "mesh": mesh_id})
                else:
                    root_node["mesh"] = mesh_id
        root_idx = len(gltf_nodes)
        gltf_nodes.append(root_node)
        scene_nodes.append(root_idx)

        samplers: list[dict[str, Any]] = []
        channels: list[dict[str, Any]] = []
        inv_fps = 1.0 / max(1.0, float(r3e_fps))

        def _dedup_frame_keys(raw_seq: Sequence[Sequence[float]], frames: int) -> list[Sequence[float]]:
            # Deduplicate after clamping at serialized float32 precision.
            def seconds(frame: float) -> float:
                return struct.unpack("<f", struct.pack("<f", max(0.0, frame * inv_fps)))[0]

            by_time = {seconds(key[0]): key for key in raw_seq}
            if use_zup_anim_space and by_time and seconds(frames) > max(by_time):
                # acc-gr-entity03: hold final sample at 240 to frame 243.
                by_time[seconds(frames)] = by_time[max(by_time)]
            return [(t, *by_time[t][1:]) for t in sorted(by_time)]

        for idx, obj in enumerate(r3e.objects):
            if len(obj.pos_track) >= 2:
                pk_list = _dedup_frame_keys(obj.pos_track, obj.frames)
                if len(pk_list) >= 2:
                    times = [k[0] for k in pk_list]
                    if use_zup_anim_space:
                        vals = [(k[1] * eff_scale, k[2] * eff_scale, k[3] * eff_scale) for k in pk_list]
                    else:
                        vals = [(k[1] * eff_scale, k[2] * eff_scale, -k[3] * eff_scale) for k in pk_list]
                    t_acc = bb.push_accessor(
                        b"".join(struct.pack("<f", t) for t in times),
                        5126, len(times), "SCALAR", min_vals=[min(times)], max_vals=[max(times)],
                    )
                    v_acc = bb.push_accessor(
                        b"".join(struct.pack("<3f", *v) for v in vals), 5126, len(vals), "VEC3",
                    )
                    s_idx = len(samplers)
                    samplers.append({"input": t_acc, "output": v_acc, "interpolation": "LINEAR"})
                    channels.append({"sampler": s_idx, "target": {"node": idx, "path": "translation"}})

            if len(obj.rot_track) >= 2:
                rk_list = _dedup_frame_keys(obj.rot_track, obj.frames)
                if len(rk_list) >= 2:
                    times = [k[0] for k in rk_list]
                    raw_qs = [quat_conv((k[1], k[2], k[3], k[4])) for k in rk_list]
                    rest_anchor = gltf_nodes[idx].get("rotation")
                    cont_qs = _enforce_quat_hemisphere_continuity(raw_qs, rest_anchor)
                    t_acc = bb.push_accessor(
                        b"".join(struct.pack("<f", t) for t in times),
                        5126, len(times), "SCALAR", min_vals=[min(times)], max_vals=[max(times)],
                    )
                    q_acc = bb.push_accessor(
                        b"".join(struct.pack("<4f", *q) for q in cont_qs), 5126, len(cont_qs), "VEC4",
                    )
                    s_idx = len(samplers)
                    samplers.append({"input": t_acc, "output": q_acc, "interpolation": "LINEAR"})
                    channels.append({"sampler": s_idx, "target": {"node": idx, "path": "rotation"}})

            if len(obj.scale_track) >= 2:
                sk_list = _dedup_frame_keys(obj.scale_track, obj.frames)
                if len(sk_list) >= 2:
                    times = [k[0] for k in sk_list]
                    vals = [(k[1], k[2], k[3]) for k in sk_list]
                    t_acc = bb.push_accessor(
                        b"".join(struct.pack("<f", t) for t in times),
                        5126, len(times), "SCALAR", min_vals=[min(times)], max_vals=[max(times)],
                    )
                    sc_acc = bb.push_accessor(
                        b"".join(struct.pack("<3f", *v) for v in vals), 5126, len(vals), "VEC3",
                    )
                    s_idx = len(samplers)
                    samplers.append({"input": t_acc, "output": sc_acc, "interpolation": "LINEAR"})
                    channels.append({"sampler": s_idx, "target": {"node": idx, "path": "scale"}})

        if channels:
            gltf_anims.append({"name": "DefaultLoop", "samplers": samplers, "channels": channels})
    else:
        prims: list[dict[str, Any]] = []
        for mat_gltf_idx in mat_order_by_bucket[0]:
            pr = _push_accum_primitive(accum_by_bucket[0][mat_gltf_idx], mat_gltf_idx)
            if pr is not None:
                prims.append(pr)
                if is_sky:
                    for extra in sky_extra_passes.get(mat_gltf_idx, ()):
                        prims.append({**pr, "material": extra})
        total_prims = len(prims)
        if prims:
            gltf_meshes.append({"name": "R3ESkyMesh" if is_sky else "R3EEntityMesh", "primitives": prims})
            gltf_nodes.append({"name": "R3ESkyRoot" if is_sky else "R3EEntityRoot", "mesh": 0})
            scene_nodes = [0]

    gltf: dict[str, Any] = {
        "asset": {"version": "2.0", "generator": "SynaptixClient Track 7 R3E Exporter"},
        "scene": 0,
        "scenes": [{"name": "RFR3EScene", "nodes": scene_nodes}],
        "nodes": gltf_nodes,
        "meshes": gltf_meshes,
        "materials": materials,
        "accessors": bb.accessors,
        "bufferViews": bb.buffer_views,
        "buffers": [{"byteLength": len(bb.buf)}],
    }
    if (is_sky or is_vfx) and materials:
        gltf["extensionsUsed"] = ["KHR_materials_unlit"]
    if gltf_anims:
        gltf["animations"] = gltf_anims
    if images:
        gltf["images"] = images
    if textures:
        gltf["textures"] = textures

    out_path.parent.mkdir(parents=True, exist_ok=True)
    refuse(out_path)
    out_path.write_bytes(pack_glb(gltf, bytes(bb.buf)))
    return {
        "meshes": len(gltf_meshes),
        "primitives": total_prims,
        "materials": len(materials),
        "vertices": total_verts,
        "triangles": total_tris,
        "animations": len(gltf_anims),
    }
