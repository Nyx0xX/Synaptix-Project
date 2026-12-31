"""Verified binary readers for RF Online Age of Patron 4.15 client formats.

Citations & Reverse-Engineering Authority:
- `.rfs` archives: `sub_9207A0`, `sub_91FDE0`, `sub_91FC40` (`RF_Online_415.bin.c:806876-807186`)
- `UnLockDDS` 128B XOR: `r3d3dtex.cpp:104-128`, `03. Rebuild/src/assets/DdsFile.cpp`
- `.bsp` v39 sequential loader: `sub_8E63B0` (`RF_Online_415.bin.c:766076-766180`, `CLIENT_ASSET_FORMATS.md`)
- `.ebp` v20 collision/entity loader: `R-ASSET-01` §7
- `.r3m` & `.r3t` / `Lgt.r3t`: `R-ASSET-02` §1-2
- `.bn`, `.msh` (Legacy & `MESH08`), `.ani`, `.bbx`: `.aether/Specs/Engine/Engine Reference/skeletal_file_formats.md` (`sub_90AF30`, `sub_9246E0`, `sub_923210`, `sub_924380`)
- `.spr` v1.1 (`0x3F8CCCCD`): `SynaptixStudio/crates/synaptix-sprite/src/format.rs`
"""

from __future__ import annotations

from dataclasses import dataclass
from math import isfinite
from pathlib import Path
import struct

DDS_MAGIC = b"DDS "
DDS_HEADER_SIZE = 128
DDS_HEADER_KEY = bytes([
    0x2E, 0x80, 0x4D, 0x76, 0x2E, 0xF8, 0xD1, 0xF0, 0xBD, 0x3F, 0x86, 0x81, 0x58, 0x2C, 0x3F, 0x3F,
    0x2E, 0x2E, 0x67, 0x6F, 0x3F, 0x40, 0x3F, 0x78, 0x3C, 0x3F, 0xF1, 0xC0, 0xA5, 0xF6, 0x3B, 0x9F,
    0xC1, 0x20, 0x3F, 0xD7, 0xC8, 0xC1, 0xE9, 0x85, 0x86, 0xBD, 0xEF, 0x56, 0x3F, 0xA1, 0xFB, 0x2E,
    0x87, 0x86, 0x61, 0x4C, 0x21, 0x3B, 0x4E, 0xB4, 0x78, 0x57, 0xAE, 0x97, 0x3F, 0x2E, 0x4A, 0x2E,
    0x3F, 0x4C, 0x2E, 0x44, 0xCD, 0xC5, 0x5F, 0xE8, 0xE9, 0xEC, 0xEB, 0xBD, 0xBE, 0xBB, 0xF7, 0x6C,
    0x2E, 0xF2, 0xE4, 0x2E, 0x3F, 0x3F, 0x97, 0x9F, 0x9D, 0xB3, 0x21, 0xB9, 0x76, 0x65, 0x54, 0x3F,
    0xE6, 0xF6, 0xC6, 0xF0, 0x79, 0xDB, 0xE2, 0xB2, 0x4B, 0x2E, 0x2E, 0xEB, 0xD3, 0xD3, 0xCA, 0xAB,
    0xEA, 0xC7, 0xED, 0x9C, 0xC7, 0xD9, 0xD0, 0x65, 0x48, 0xB4, 0xFA, 0x35, 0x2E, 0x2E, 0x6A, 0x9B,
])

RFS_ENTRY_SIZE = 64
BSP_EXPECTED_VERSION = 39
BSP_DIR_COUNT = 85
BSP_HEADER_SIZE = 4 + BSP_DIR_COUNT * 8  # 684 bytes

EBP_EXPECTED_VERSION = 20
EBP_DIR_COUNT = 48
EBP_HEADER_SIZE = 4 + EBP_DIR_COUNT * 8  # 388 bytes

OBJECT_RECORD_SIZE = 693
MESH08_MAGIC = b"MESH08"
ANI_TRACK_HEADER_SIZE = 140
BBX_EXACT_SIZE = 280
SPR_EXPECTED_VERSION_BITS = 0x3F8CCCCD


class RfBinaryFormatError(ValueError):
    """Raised when a binary file violates a verified RF Online 4.15 format contract."""


class RiffCursorError(RfBinaryFormatError):
    """Raised when an `.ani` file is a Windows `RIFF/ACON` cursor rather than a skeletal animation."""


def _require(data: bytes, offset: int, length: int, label: str) -> None:
    if offset < 0 or offset + length > len(data):
        raise RfBinaryFormatError(
            f"{label}: truncated at {offset} (needed {length} bytes, file has {len(data)})"
        )


def _cstr(raw: bytes) -> str:
    nul = raw.find(0)
    b = raw if nul < 0 else raw[:nul]
    return b.decode("latin-1").strip()


def _rfs_name(raw_56: bytes) -> tuple[str, bool]:
    end = 0
    truncated = False
    for b in raw_56:
        if b == 0:
            break
        if b < 0x20 or b > 0x7E:
            truncated = True
            break
        end += 1
    return raw_56[:end].decode("ascii"), truncated


# ============================================================================
# 1. `.rfs` Archive & Directory Resolver (`sub_9207A0`, `sub_91FDE0`, `sub_91FC40`)
# ============================================================================


@dataclass(frozen=True)
class RfsEntry:
    name: str
    name_truncated: bool
    offset: int
    size: int


class RfsArchive:
    """Read-only `.rfs` flat archive reader (`[u32 count]` + `count * 64B` directory)."""

    def __init__(self, entries: list[RfsEntry], raw_bytes: bytes) -> None:
        self.entries = entries
        self._raw = raw_bytes
        self._lookup: dict[str, RfsEntry] = {}
        for entry in entries:
            key = entry.name.lower()
            if key not in self._lookup:  # First insertion wins (`sub_91FC40`)
                self._lookup[key] = entry

    @classmethod
    def from_bytes(cls, data: bytes) -> RfsArchive:
        _require(data, 0, 4, "RFS count")
        (count,) = struct.unpack_from("<I", data, 0)
        _require(data, 4, count * RFS_ENTRY_SIZE, "RFS directory")
        entries: list[RfsEntry] = []
        cursor = 4
        for idx in range(count):
            raw_name, offset, size = struct.unpack_from("<56sII", data, cursor)
            cursor += RFS_ENTRY_SIZE
            if offset + size > len(data):
                raise RfBinaryFormatError(
                    f"RFS entry {idx} range ({offset} + {size}) exceeds archive size {len(data)}"
                )
            name, trunc = _rfs_name(raw_name)
            entries.append(RfsEntry(name=name, name_truncated=trunc, offset=offset, size=size))
        return cls(entries, data)

    @classmethod
    def from_file(cls, path: Path) -> RfsArchive:
        return cls.from_bytes(path.read_bytes())

    def find(self, name: str) -> RfsEntry | None:
        clean = name.replace("\\", "/").rsplit("/", 1)[-1].lower()
        return self._lookup.get(clean)

    def read_entry(self, name: str) -> bytes:
        entry = self.find(name)
        if entry is None:
            raise KeyError(f"'{name}' not found in RFS archive")
        return self._raw[entry.offset : entry.offset + entry.size]


class RfsDirectoryResolver:
    """Models `sub_9207A0` / `sub_91FDE0` directory lookup (`RFSINFO.DAT` else `DATA0..1023.RFS`)."""

    def __init__(self, directory: Path) -> None:
        self.directory = directory
        self._files_lower: dict[str, Path] = {}
        self.archives: list[tuple[str, RfsArchive]] = []
        if directory.is_dir():
            for child in sorted(directory.iterdir(), key=lambda p: p.name.lower()):
                if child.is_file():
                    self._files_lower.setdefault(child.name.lower(), child)
            self._load_selected_archives()

    def _load_selected_archives(self) -> None:
        selected: list[Path] = []
        rfsinfo = self._files_lower.get("rfsinfo.dat")
        if rfsinfo is not None:
            for line in rfsinfo.read_bytes().decode("latin-1").splitlines():
                token = line.strip()
                if not token or token.startswith(";") or token.startswith("#"):
                    continue
                base = token.replace("\\", "/").rsplit("/", 1)[-1].lower()
                cand = self._files_lower.get(base) or self._files_lower.get(f"{base}.rfs")
                if cand is not None and cand not in selected:
                    selected.append(cand)
        else:
            for idx in range(1024):
                cand = self._files_lower.get(f"data{idx}.rfs")
                if cand is None:
                    break
                selected.append(cand)

        for path in selected:
            self.archives.append((path.name, RfsArchive.from_file(path)))

    def resolve_bytes(self, filename: str, *, rfs_first: bool = True, allow_rfs: bool = True) -> bytes | None:
        base = filename.replace("\\", "/").rsplit("/", 1)[-1].lower()
        if not rfs_first:
            loose = self._files_lower.get(base)
            if loose is not None:
                return loose.read_bytes()
        if allow_rfs:
            for _, arc in self.archives:
                if arc.find(base) is not None:
                    return arc.read_entry(base)
        if rfs_first:
            loose = self._files_lower.get(base)
            if loose is not None:
                return loose.read_bytes()
        return None

    def resolve_texture_dds(self, tex_path: str) -> tuple[str, bytes] | None:
        """Models `sub_91C520` / `sub_91CE20`: strips path prefix and probes `<name>`, `.dds`, and `.rft`."""
        base = tex_path.replace("\\", "/").rsplit("/", 1)[-1].strip()
        if not base:
            return None
        stem = Path(base).stem
        candidates = []
        for cand in (base.lower(), f"{stem.lower()}.dds", f"{stem.lower()}.rft"):
            if cand not in candidates:
                candidates.append(cand)
        for cand in candidates:
            raw = self.resolve_bytes(cand, rfs_first=True, allow_rfs=True)
            if raw is not None and len(raw) >= DDS_HEADER_SIZE:
                unlocked, _ = unlock_dds_bytes(raw)
                return stem, unlocked
        return None


# ============================================================================
# 2. `UnLockDDS` 128-Byte XOR Header Unlocker (`DdsFile.cpp`)
# ============================================================================


@dataclass(frozen=True)
class DdsInfo:
    width: int
    height: int
    mip_count: int
    fourcc: str
    rgb_bit_count: int
    was_locked: bool


def unlock_dds_bytes(data: bytes) -> tuple[bytes, bool]:
    _require(data, 0, DDS_HEADER_SIZE, "DDS header")
    if data[:4] == DDS_MAGIC:
        unlocked = data
        was_locked = False
    else:
        hdr = bytes(b ^ k for b, k in zip(data[:DDS_HEADER_SIZE], DDS_HEADER_KEY))
        if hdr[:4] != DDS_MAGIC:
            raise RfBinaryFormatError("DDS: neither plain nor XOR-locked DDS magic")
        unlocked = hdr + data[DDS_HEADER_SIZE:]
        was_locked = True

    (dw_size,) = struct.unpack_from("<I", unlocked, 4)
    if dw_size != 124:
        raise RfBinaryFormatError(f"DDS: expected dwSize == 124, got {dw_size}")
    return unlocked, was_locked


def inspect_dds(data: bytes) -> tuple[DdsInfo, bytes]:
    unlocked, was_locked = unlock_dds_bytes(data)
    height, width, _, _, mip_count = struct.unpack_from("<5I", unlocked, 12)
    pf_flags = struct.unpack_from("<I", unlocked, 80)[0]
    fourcc_raw = unlocked[84:88]
    fourcc = fourcc_raw.decode("ascii", errors="replace") if (pf_flags & 0x4) else ""
    (rgb_bits,) = struct.unpack_from("<I", unlocked, 88)
    return (
        DdsInfo(
            width=width,
            height=height,
            mip_count=max(1, mip_count),
            fourcc=fourcc,
            rgb_bit_count=rgb_bits,
            was_locked=was_locked,
        ),
        unlocked,
    )


# ============================================================================
# 3. `.bsp` v39 (`sub_8E63B0`), `.ebp` v20, `.r3m`, `.r3t` / `Lgt.r3t`
# ============================================================================


@dataclass(frozen=True)
class DirEntry:
    stored_offset: int
    size: int


@dataclass(frozen=True)
class BspFace:
    v_num: int
    v_start_id: int


@dataclass(frozen=True)
class BspMatGroup:
    attr: int
    face_num: int
    face_start_id: int
    mtl_id: int
    lgt_id: int
    bb_min: tuple[int, int, int]
    bb_max: tuple[int, int, int]
    pos: tuple[float, float, float]
    scale: float
    object_id: int


@dataclass
class BspFile:
    version: int
    directory: list[DirEntry]
    offset_mismatch_count: int
    f_vertices: list[tuple[float, float, float]]
    vertex_colors: list[tuple[float, float, float, float]]
    uvs: list[tuple[float, float]]
    lgt_uvs: list[tuple[float, float]]
    faces: list[BspFace]
    face_ids: list[int]
    vertex_ids: list[int]
    mat_groups: list[BspMatGroup]
    collision_membership: bytes = b""
    object_records: bytes = b""
    object_keys: bytes = b""
    root_node: bytes = b""


def parse_bsp(data: bytes) -> BspFile:
    """Parses `.bsp` v39 strictly sequentially (`684 + sum(size[0..52]) == len(data)`),
    tolerating non-canonical `stored_offset` headers such as `Dungeon00/dungeon00.bsp`."""
    _require(data, 0, BSP_HEADER_SIZE, "BSP header")
    (version,) = struct.unpack_from("<I", data, 0)
    if version != BSP_EXPECTED_VERSION:
        raise RfBinaryFormatError(f"BSP: expected version 39, got {version}")

    directory: list[DirEntry] = []
    for i in range(BSP_DIR_COUNT):
        off, sz = struct.unpack_from("<II", data, 4 + i * 8)
        if sz > 0 and off + sz > len(data):
            raise RfBinaryFormatError(f"BSP entry {i} stored range ({off} + {sz}) exceeds file size")
        directory.append(DirEntry(stored_offset=off, size=sz))

    for i in range(53, BSP_DIR_COUNT):
        if directory[i].size != 0:
            raise RfBinaryFormatError(f"BSP FreeSpare entry {i} has non-zero size {directory[i].size}")

    cursor = BSP_HEADER_SIZE
    mismatch_count = 0
    slices: dict[int, bytes] = {}
    for i in range(53):
        sz = directory[i].size
        if sz > 0 and directory[i].stored_offset != cursor:
            mismatch_count += 1
        _require(data, cursor, sz, f"BSP sequential section {i}")
        slices[i] = data[cursor : cursor + sz]
        cursor += sz

    if cursor != len(data):
        raise RfBinaryFormatError(
            f"BSP sequential end {cursor} != physical file size {len(data)}"
        )

    def _check_stride(sec_idx: int, stride: int) -> bytes:
        buf = slices[sec_idx]
        if len(buf) % stride != 0:
            raise RfBinaryFormatError(f"BSP section {sec_idx} size {len(buf)} not divisible by {stride}")
        return buf

    fv_buf = _check_stride(45, 12)
    f_vertices = [struct.unpack_from("<3f", fv_buf, o) for o in range(0, len(fv_buf), 12)]

    vc_buf = _check_stride(46, 4)
    vertex_colors: list[tuple[float, float, float, float]] = []
    for o in range(0, len(vc_buf), 4):
        b, g, r, a = vc_buf[o], vc_buf[o + 1], vc_buf[o + 2], vc_buf[o + 3]
        vertex_colors.append((r / 255.0, g / 255.0, b / 255.0, a / 255.0))

    uv_buf = _check_stride(47, 8)
    uvs = [struct.unpack_from("<2f", uv_buf, o) for o in range(0, len(uv_buf), 8)]
    if not all(isfinite(v) for stream in (f_vertices, uvs) for row in stream for v in row):
        raise RfBinaryFormatError("BSP non-finite position or UV")

    luv_buf = _check_stride(48, 4)
    lgt_uvs = [
        (s[0] / 32767.0, s[1] / 32767.0)
        for s in (struct.unpack_from("<2h", luv_buf, o) for o in range(0, len(luv_buf), 4))
    ]

    face_buf = _check_stride(49, 6)
    faces = [BspFace(*struct.unpack_from("<HI", face_buf, o)) for o in range(0, len(face_buf), 6)]

    # Native collision queries traverse section 3 spans into section 1, not
    # the draw list in section 50. Distinct leaves can reference the same face.
    collision_ids = memoryview(_check_stride(1, 4))
    leaves = _check_stride(3, 25)
    membership = bytearray(len(faces)) if leaves else bytearray()
    for _, count, start, group_count, group_start in struct.iter_unpack("<BHIHI12x", leaves):
        if count and start + count > len(collision_ids) // 4:
            raise RfBinaryFormatError("BSP leaf exceeds collision list")
        if group_count and group_start + group_count > len(slices[4]) // 2:
            raise RfBinaryFormatError("BSP leaf exceeds material-group list")
        for (face_id,) in struct.iter_unpack("<I", collision_ids[4 * start:4 * (start + count)]):
            if face_id >= len(faces):
                raise RfBinaryFormatError(f"BSP collision face {face_id} outside section 49")
            membership[face_id] = 1

    fid_buf = _check_stride(50, 4)
    face_ids = [struct.unpack_from("<I", fid_buf, o)[0] for o in range(0, len(fid_buf), 4)]

    vid_buf = _check_stride(51, 4)
    vertex_ids = [struct.unpack_from("<I", vid_buf, o)[0] for o in range(0, len(vid_buf), 4)]
    if (vertex_colors and len(vertex_colors) != len(f_vertices)) or any(
        stream and len(stream) != len(vertex_ids) for stream in (uvs, lgt_uvs)
    ):
        raise RfBinaryFormatError("BSP attribute count mismatch")
    if any(i >= len(f_vertices) for i in vertex_ids) or any(i >= len(faces) for i in face_ids):
        raise RfBinaryFormatError("BSP draw list contains an invalid vertex or face index")
    if any(f.v_num < 3 or f.v_start_id + f.v_num > len(vertex_ids) for f in faces):
        raise RfBinaryFormatError("BSP face has an invalid corner range")

    mg_buf = _check_stride(52, 42)
    mat_groups: list[BspMatGroup] = []
    for o in range(0, len(mg_buf), 42):
        (
            attr,
            face_num,
            face_start_id,
            mtl_id,
            lgt_id,
            min0,
            min1,
            min2,
            max0,
            max1,
            max2,
            px,
            py,
            pz,
            scale,
            obj_id,
        ) = struct.unpack_from("<HHIhh6h3ffH", mg_buf, o)
        if face_num and face_start_id + face_num > len(face_ids):
            raise RfBinaryFormatError("BSP material group exceeds draw list")
        if not all(map(isfinite, (px, py, pz, scale))):
            raise RfBinaryFormatError("BSP non-finite group transform")
        mat_groups.append(
            BspMatGroup(
                attr=attr,
                face_num=face_num,
                face_start_id=face_start_id,
                mtl_id=mtl_id,
                lgt_id=lgt_id,
                bb_min=(min0, min1, min2),
                bb_max=(max0, max1, max2),
                pos=(px, py, pz),
                scale=scale,
                object_id=obj_id,
            )
        )

    return BspFile(
        version=version,
        directory=directory,
        offset_mismatch_count=mismatch_count,
        f_vertices=f_vertices,
        vertex_colors=vertex_colors,
        uvs=uvs,
        lgt_uvs=lgt_uvs,
        faces=faces,
        face_ids=face_ids,
        vertex_ids=vertex_ids,
        mat_groups=mat_groups,
        collision_membership=bytes(membership),
        object_records=_check_stride(5, 88),
        object_keys=slices[6],
        root_node=_check_stride(2, 24)[24:48],
    )


@dataclass(frozen=True)
class EbpWallLine:
    attr: int
    start_v: int
    end_v: int
    height: float
    front: int
    back: int


@dataclass(frozen=True)
class EbpEntityDef:
    entity_id: int
    is_particle: bool
    name: str
    fade_start: float
    fade_end: float
    flag: int
    shader_id: int
    factors: tuple[float, float]


@dataclass(frozen=True)
class EbpEntityPlacement:
    entity_id: int
    scale: float
    pos: tuple[float, float, float]
    rot_x: float
    rot_y: float
    bb_min: tuple[int, int, int] = (0, 0, 0)
    bb_max: tuple[int, int, int] = (0, 0, 0)


@dataclass
class EbpFile:
    version: int
    collision_vertices: list[tuple[float, float, float]]
    wall_lines: list[EbpWallLine]
    entity_placements: list[EbpEntityPlacement]
    entity_defs: list[EbpEntityDef]


def parse_ebp(data: bytes) -> EbpFile:
    _require(data, 0, EBP_HEADER_SIZE, "EBP header")
    (version,) = struct.unpack_from("<I", data, 0)
    if version != EBP_EXPECTED_VERSION:
        raise RfBinaryFormatError(f"EBP: expected version 20, got {version}")

    directory = [
        DirEntry(*struct.unpack_from("<II", data, 4 + i * 8)) for i in range(EBP_DIR_COUNT)
    ]
    cursor = EBP_HEADER_SIZE
    slices: dict[int, bytes] = {}
    for i in range(30):
        sz = directory[i].size
        _require(data, cursor, sz, f"EBP section {i}")
        slices[i] = data[cursor : cursor + sz]
        cursor += sz

    if cursor != len(data) or any(entry.size for entry in directory[30:]):
        raise RfBinaryFormatError("EBP unexpected trailing sections or bytes")
    for section, stride in ((0, 12), (1, 16), (2, 2), (3, 6), (4, 84), (27, 38), (28, 64), (29, 56)):
        if len(slices[section]) % stride:
            raise RfBinaryFormatError(f"EBP partial record in section {section}")

    cv_buf = slices[0]
    c_verts = [struct.unpack_from("<3f", cv_buf, o) for o in range(0, len(cv_buf), 12)]

    line_buf = slices[1]
    lines = [EbpWallLine(*struct.unpack_from("<IHHfHH", line_buf, o)) for o in range(0, len(line_buf), 16)]
    if not all(isfinite(v) for point in c_verts for v in point) or not all(isfinite(w.height) for w in lines):
        raise RfBinaryFormatError("EBP non-finite wall geometry")

    edef_buf = slices[4]
    entity_defs: list[EbpEntityDef] = []
    for idx, o in enumerate(range(0, len(edef_buf), 84)):
        is_part = edef_buf[o] != 0
        raw_name = _cstr(edef_buf[o + 2 : o + 64])
        f_start, f_end, flag, sh_id, fac0, fac1 = struct.unpack_from("<ffHHff", edef_buf, o + 64)
        if not all(map(isfinite, (f_start, f_end, fac0, fac1))):
            raise RfBinaryFormatError(f"EBP non-finite entity fields at {idx}")
        entity_defs.append(
            EbpEntityDef(
                entity_id=idx,
                is_particle=is_part,
                name=raw_name,
                fade_start=f_start,
                fade_end=f_end,
                flag=flag,
                shader_id=sh_id,
                factors=(fac0, fac1),
            )
        )

    ent_buf = slices[27]
    placements: list[EbpEntityPlacement] = []
    for o in range(0, len(ent_buf), 38):
        eid, sc, px, py, pz, rx, ry, bmin0, bmin1, bmin2, bmax0, bmax1, bmax2 = struct.unpack_from(
            "<Hf3f2f6h", ent_buf, o
        )
        if not all(map(isfinite, (sc, px, py, pz, rx, ry))):
            raise RfBinaryFormatError(f"EBP non-finite placement at {o}")
        placements.append(
            EbpEntityPlacement(
                entity_id=eid,
                scale=sc,
                pos=(px, py, pz),
                rot_x=rx,
                rot_y=ry,
                bb_min=(bmin0, bmin1, bmin2),
                bb_max=(bmax0, bmax1, bmax2),
            )
        )

    return EbpFile(
        version=version,
        collision_vertices=c_verts,
        wall_lines=lines,
        entity_placements=placements,
        entity_defs=entity_defs,
    )


@dataclass(frozen=True)
class R3MaterialLayer:
    tex_id: int
    alpha_type: int
    argb_tint: int
    flags: int
    scroll_u: int = 0
    scroll_v: int = 0
    rotate_speed: int = 0
    scale_start: int = 0
    scale_end: int = 0
    scale_speed: int = 0


@dataclass(frozen=True)
class R3Material:
    name: str
    flags: int
    detail_surface: int
    detail_scale: float
    layers: list[R3MaterialLayer]


@dataclass
class R3mFile:
    version: float
    materials: list[R3Material]


def parse_r3m(data: bytes) -> R3mFile:
    _require(data, 0, 8, "R3M header")
    version, count = struct.unpack_from("<fI", data, 0)
    if data[:4] != struct.pack("<f", 1.1):
        raise RfBinaryFormatError(f"R3M unsupported version {version}")
    cursor = 8
    materials: list[R3Material] = []
    for idx in range(count):
        _require(data, cursor, 144, f"R3M material {idx}")
        layer_count, flag, detail_surf, detail_scale, raw_name = struct.unpack_from(
            "<IIif128s", data, cursor
        )
        cursor += 144
        _require(data, cursor, layer_count * 46, f"R3M material {idx} layers")
        layers: list[R3MaterialLayer] = []
        for _ in range(layer_count):
            _, surf_id, alpha_type, tint, lflags = struct.unpack_from("<hiIII", data, cursor)
            motion = struct.unpack_from("<6h", data, cursor + 22)
            layers.append(R3MaterialLayer(surf_id, alpha_type, tint, lflags, *motion))
            cursor += 46
        materials.append(R3Material(_cstr(raw_name), flag, detail_surf, detail_scale, layers))
    if cursor != len(data):
        raise RfBinaryFormatError(f"R3M unexpected trailing bytes: {len(data) - cursor}")
    return R3mFile(version=version, materials=materials)


@dataclass(frozen=True)
class R3TextureEntry:
    name: str
    dds_info: DdsInfo
    unlocked_dds: bytes


@dataclass
class R3tFile:
    version: float
    textures: list[R3TextureEntry]


def parse_r3t(data: bytes, *, is_lightmap: bool = False) -> R3tFile:
    _require(data, 0, 8, "R3T header")
    version, count = struct.unpack_from("<fI", data, 0)
    if data[:4] not in (struct.pack("<f", 1.1), struct.pack("<f", 1.2)):
        raise RfBinaryFormatError(f"R3T unsupported version {version}")
    _require(data, 8, count * 4, "R3T size fields")
    cursor = 8
    names: list[str] = []
    if is_lightmap:
        names = [f"lightmap_{i:04d}.dds" for i in range(count)]
    else:
        _require(data, cursor, count * 128, "R3T name table")
        for i in range(count):
            names.append(_cstr(data[cursor : cursor + 128]) or f"tex_{i:04d}.dds")
            cursor += 128

    textures: list[R3TextureEntry] = []
    for i in range(count):
        _require(data, cursor, 4, f"R3T[{i}] size")
        (blob_size,) = struct.unpack_from("<I", data, cursor)
        cursor += 4
        _require(data, cursor, blob_size, f"R3T[{i}] payload")
        blob = data[cursor : cursor + blob_size]
        cursor += blob_size
        # Skipping an invalid DDS would shift every subsequent 1-based ID.
        if blob_size < DDS_HEADER_SIZE:
            raise RfBinaryFormatError(f"R3T[{i}] truncated DDS header ({blob_size} bytes)")
        info, unlocked = inspect_dds(blob)
        textures.append(R3TextureEntry(name=names[i], dds_info=info, unlocked_dds=unlocked))
    if cursor != len(data):
        raise RfBinaryFormatError(f"R3T unexpected trailing bytes: {len(data) - cursor}")
    return R3tFile(version=version, textures=textures)


# ============================================================================
# 4. Skeletal `.bn`, `.msh` (Legacy & `MESH08`), `.ani`, `.bbx`, `.spr`
# ============================================================================


@dataclass(frozen=True)
class ObjectRecord:
    name: str
    parent_name: str
    world_matrix: tuple[float, ...]
    local_matrix: tuple[float, ...]
    scale_matrix: tuple[float, ...]
    vertex_count: int
    face_count: int
    weight_count: int
    diffuse_tex: str
    effect_tex: str
    bb_max: tuple[float, float, float]
    bb_min: tuple[float, float, float]
    lighting: int
    two_sided: int
    compact_skin_flag: int
    specular_rgb: tuple[float, float, float]
    specular_power: float


def _splitpath_node_name(raw_name: str) -> str:
    return raw_name.replace("\\", "/").rsplit("/", 1)[-1].strip()


def parse_object_record(data: bytes, offset: int = 0) -> ObjectRecord:
    _require(data, offset, OBJECT_RECORD_SIZE, "693B ObjectRecord")
    name = _splitpath_node_name(_cstr(data[offset : offset + 100]))
    parent_name = _splitpath_node_name(_cstr(data[offset + 100 : offset + 200]))
    world_m = struct.unpack_from("<16f", data, offset + 200)
    local_m = struct.unpack_from("<16f", data, offset + 264)
    scale_m = struct.unpack_from("<16f", data, offset + 328)
    n_verts, n_faces, n_weights = struct.unpack_from("<3H", data, offset + 392)
    diff_tex = _cstr(data[offset + 398 : offset + 498])
    eff_tex = _cstr(data[offset + 498 : offset + 598])
    bb_max = struct.unpack_from("<3f", data, offset + 602)
    bb_min = struct.unpack_from("<3f", data, offset + 614)
    lighting = data[offset + 634]
    two_sided = data[offset + 639]
    (compact_flag,) = struct.unpack_from("<I", data, offset + 642)
    spec_rgb = struct.unpack_from("<3f", data, offset + 646)
    (spec_pow,) = struct.unpack_from("<f", data, offset + 658)
    return ObjectRecord(
        name=name,
        parent_name=parent_name,
        world_matrix=world_m,
        local_matrix=local_m,
        scale_matrix=scale_m,
        vertex_count=n_verts,
        face_count=n_faces,
        weight_count=n_weights,
        diffuse_tex=diff_tex,
        effect_tex=eff_tex,
        bb_max=bb_max,
        bb_min=bb_min,
        lighting=lighting,
        two_sided=two_sided,
        compact_skin_flag=compact_flag,
        specular_rgb=spec_rgb,
        specular_power=spec_pow,
    )


@dataclass(frozen=True)
class SkinnedVertex:
    pos: tuple[float, float, float]
    normal: tuple[float, float, float]
    uv: tuple[float, float]
    joints: tuple[int, int, int, int]
    weights: tuple[float, float, float, float]


@dataclass
class MeshObject:
    record: ObjectRecord
    bone_names: list[str]
    vertices: list[SkinnedVertex]
    indices: list[int]


@dataclass
class MeshFile:
    is_mesh08: bool
    objects: list[MeshObject]


@dataclass(frozen=True)
class SkeletonBone:
    record: ObjectRecord
    parent_index: int


@dataclass
class SkeletonFile:
    bones: list[SkeletonBone]


def _disk_normals_point_outward(
    positions: list[tuple[float, float, float]],
    normals: list[tuple[float, float, float]],
    indices: list[int],
) -> bool:
    """Area-weighted vote: do the normals on disk follow the triangle winding?

    RF stores them against the winding, in legacy bodies (`sub_923410` negates them on load)
    and in every `MESH08` file that ships with 4.15 (the client uploads those as they are).
    Only files from the community Blender exporter (`*_DIMENSIONAL*`, `*_CLOAK_005`) follow
    the winding already. Pieces with mixed normals keep the RF rule, so the vote must be clear.
    """
    follow = total = 0.0
    for i in range(0, len(indices) - 2, 3):
        a, b, c = indices[i], indices[i + 1], indices[i + 2]
        ax, ay, az = positions[a]
        bx, by, bz = positions[b]
        cx, cy, cz = positions[c]
        ux, uy, uz = bx - ax, by - ay, bz - az
        vx, vy, vz = cx - ax, cy - ay, cz - az
        gx, gy, gz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
        area = (gx * gx + gy * gy + gz * gz) ** 0.5
        na, nb, nc = normals[a], normals[b], normals[c]
        dot = (gx * (na[0] + nb[0] + nc[0]) + gy * (na[1] + nb[1] + nc[1]) + gz * (na[2] + nb[2] + nc[2]))
        total += area
        if dot > 0.0:
            follow += area
        elif dot < 0.0:
            follow -= area
    return follow > 0.5 * total


def _skip_or_read_legacy_body(data: bytes, cursor: int, rec: ObjectRecord, build_geometry: bool) -> tuple[int, MeshObject]:
    v_bytes = rec.vertex_count * 28
    f_bytes = rec.face_count * 88
    _require(data, cursor, v_bytes + f_bytes, f"Legacy body '{rec.name}'")
    v_off = cursor
    f_off = cursor + v_bytes
    cursor += v_bytes + f_bytes

    bone_names: list[str] = []
    skin_by_vtx: dict[int, tuple[tuple[int, int, int, int], tuple[float, float, float, float]]] = {}

    if rec.compact_skin_flag == 0:
        w_bytes = rec.weight_count * 424
        _require(data, cursor, w_bytes, f"Legacy 424B skin '{rec.name}'")
        if build_geometry and rec.weight_count > 0:
            bone_map: dict[str, int] = {}
            for i in range(rec.weight_count):
                base = cursor + i * 424
                # `skeletal_file_formats.md` §4.4: +0 u32 vtxIdx, +4 i32 nBones, +8 char[4][100], +408 float[4]
                vtx_idx, inf_cnt = struct.unpack_from("<Ii", data, base)
                inf_cnt = min(max(0, inf_cnt), 4)
                j_idx = [0, 0, 0, 0]
                w_val = [0.0, 0.0, 0.0, 0.0]
                for k in range(inf_cnt):
                    bname = _splitpath_node_name(_cstr(data[base + 8 + k * 100 : base + 8 + (k + 1) * 100]))
                    if bname not in bone_map:
                        bone_map[bname] = len(bone_names)
                        bone_names.append(bname)
                    j_idx[k] = bone_map[bname]
                    w_val[k] = struct.unpack_from("<f", data, base + 408 + k * 4)[0]
                skin_by_vtx[vtx_idx] = (
                    (j_idx[0], j_idx[1], j_idx[2], j_idx[3]),
                    (w_val[0], w_val[1], w_val[2], w_val[3]),
                )
        cursor += w_bytes
    else:
        _require(data, cursor, 4, f"Legacy skin dict count '{rec.name}'")
        (dict_count,) = struct.unpack_from("<I", data, cursor)
        cursor += 4
        if dict_count != 0:
            dict_bytes = dict_count * 100
            comp_bytes = rec.weight_count * 40
            _require(data, cursor, dict_bytes + comp_bytes, f"Legacy compact skin '{rec.name}'")
            if build_geometry:
                for i in range(dict_count):
                    bone_names.append(_splitpath_node_name(_cstr(data[cursor + i * 100 : cursor + (i + 1) * 100])))
                w_start = cursor + dict_bytes
                for i in range(rec.weight_count):
                    base = w_start + i * 40
                    # `skeletal_file_formats.md` §4.4: +0 u32 vtxIdx, +4 i32 nBones, +8 u32[4] dictIdx, +24 float[4]
                    vtx_idx, cnt, b0, b1, b2, b3, w0, w1, w2, w3 = struct.unpack_from("<Ii4I4f", data, base)
                    cnt = min(max(0, cnt), 4)
                    raw_j = [b0, b1, b2, b3]
                    raw_w = [w0, w1, w2, w3]
                    for k in range(cnt, 4):
                        raw_j[k] = 0
                        raw_w[k] = 0.0
                    skin_by_vtx[vtx_idx] = (
                        (raw_j[0], raw_j[1], raw_j[2], raw_j[3]),
                        (raw_w[0], raw_w[1], raw_w[2], raw_w[3]),
                    )
            cursor += dict_bytes + comp_bytes

    if not build_geometry:
        return cursor, MeshObject(rec, [], [], [])

    base_pos: list[tuple[float, float, float]] = []
    base_nrm: list[tuple[float, float, float]] = []
    for i in range(rec.vertex_count):
        px, py, pz, _, nx, ny, nz = struct.unpack_from("<7f", data, v_off + i * 28)
        base_pos.append((px, py, pz))
        base_nrm.append((nx, ny, nz))
    corners = [vi for i in range(rec.face_count) for vi in struct.unpack_from("<3I", data, f_off + i * 88)]
    if max(corners, default=0) >= len(base_pos) or not _disk_normals_point_outward(base_pos, base_nrm, corners):
        base_nrm = [(-nx, -ny, -nz) for nx, ny, nz in base_nrm]  # Native `sub_923410` `fchs`

    out_verts: list[SkinnedVertex] = []
    out_indices: list[int] = []
    for i in range(rec.face_count):
        fo = f_off + i * 88
        i0, i1, i2 = struct.unpack_from("<3I", data, fo)
        u0, v0 = struct.unpack_from("<2f", data, fo + 48)
        u1, v1 = struct.unpack_from("<2f", data, fo + 60)
        u2, v2 = struct.unpack_from("<2f", data, fo + 72)
        for vi, (u, v) in ((i0, (u0, 1.0 - v0)), (i1, (u1, 1.0 - v1)), (i2, (u2, 1.0 - v2))):
            if vi >= len(base_pos):
                raise RfBinaryFormatError(f"Legacy face vertex index {vi} >= {len(base_pos)}")
            joints, weights = skin_by_vtx.get(vi, ((0, 0, 0, 0), (1.0, 0.0, 0.0, 0.0)))
            out_indices.append(len(out_verts))
            out_verts.append(SkinnedVertex(base_pos[vi], base_nrm[vi], (u, v), joints, weights))

    return cursor, MeshObject(rec, bone_names, out_verts, out_indices)


def parse_bn(data: bytes) -> SkeletonFile:
    _require(data, 0, 2, "BN count")
    (count,) = struct.unpack_from("<H", data, 0)
    cursor = 2
    records: list[ObjectRecord] = []
    for _ in range(count):
        rec = parse_object_record(data, cursor)
        cursor += OBJECT_RECORD_SIZE
        cursor, _ = _skip_or_read_legacy_body(data, cursor, rec, False)
        records.append(rec)

    name_to_idx = {r.name.lower(): idx for idx, r in enumerate(records)}
    bones: list[SkeletonBone] = []
    for r in records:
        pname = r.parent_name.strip()
        pidx = -1 if (not pname or pname.upper() == "NULL") else name_to_idx.get(pname.lower(), -1)
        bones.append(SkeletonBone(record=r, parent_index=pidx))
    return SkeletonFile(bones=bones)


def parse_msh(data: bytes) -> MeshFile:
    if len(data) == 0:
        raise RfBinaryFormatError("empty mesh (0 bytes)")

    if data[:6] == MESH08_MAGIC:
        _require(data, 6, 2, "MESH08 object count")
        (obj_count,) = struct.unpack_from("<H", data, 6)
        if obj_count == 0:
            raise RfBinaryFormatError("empty mesh (0 objects)")
        cursor = 8
        objects: list[MeshObject] = []
        for _ in range(obj_count):
            rec = parse_object_record(data, cursor)
            cursor += OBJECT_RECORD_SIZE

            _require(data, cursor, 2, "MESH08 n_verts")
            (n_verts,) = struct.unpack_from("<H", data, cursor)
            cursor += 2
            _require(data, cursor, n_verts * 64, "MESH08 vertices")
            v_slice = data[cursor : cursor + n_verts * 64]
            cursor += n_verts * 64

            _require(data, cursor, 2, "MESH08 n_indices")
            (n_indices,) = struct.unpack_from("<H", data, cursor)
            cursor += 2
            _require(data, cursor, n_indices * 2, "MESH08 indices")
            indices = [struct.unpack_from("<H", data, cursor + i * 2)[0] for i in range(n_indices)]
            if n_indices % 3 or any(i >= n_verts for i in indices):
                raise RfBinaryFormatError(f"MESH08 invalid triangle list for {rec.name}")
            cursor += n_indices * 2

            _require(data, cursor, 2, "MESH08 n_groups")
            (n_groups,) = struct.unpack_from("<H", data, cursor)
            cursor += 2
            _require(data, cursor, n_groups * 404, "MESH08 bone groups")
            bone_names: list[str] = []
            for g in range(n_groups):
                go = cursor + g * 404
                (g_cnt,) = struct.unpack_from("<I", data, go)
                for k in range(min(g_cnt, 4)):
                    bname = _cstr(data[go + 4 + k * 100 : go + 4 + (k + 1) * 100])
                    if bname and bname not in bone_names:
                        bone_names.append(bname)
            cursor += n_groups * 404

            verts: list[SkinnedVertex] = []
            nrm_sign = 1.0 if _disk_normals_point_outward(
                [struct.unpack_from("<3f", v_slice, i * 64) for i in range(n_verts)],
                [struct.unpack_from("<3f", v_slice, i * 64 + 32) for i in range(n_verts)],
                indices,
            ) else -1.0
            for i in range(n_verts):
                vo = i * 64
                px, py, pz, w0, w1, w2, j0, j1, j2, j3, nx, ny, nz, u, v, _, _, _ = struct.unpack_from(
                    "<3f3f4h3f2f3f", v_slice, vo
                )
                if not all(map(isfinite, (px, py, pz, w0, w1, w2, nx, ny, nz, u, v))):
                    raise RfBinaryFormatError(f"MESH08 non-finite vertex for {rec.name}")
                w3 = max(0.0, 1.0 - w0 - w1 - w2)
                verts.append(
                    SkinnedVertex(
                        pos=(px, py, pz),
                        normal=(nrm_sign * nx, nrm_sign * ny, nrm_sign * nz),
                        uv=(u, v),
                        joints=(max(0, j0), max(0, j1), max(0, j2), max(0, j3)),
                        weights=(w0, w1, w2, w3),
                    )
                )
            objects.append(MeshObject(rec, bone_names, verts, indices))
        return MeshFile(is_mesh08=True, objects=objects)

    _require(data, 0, 2, "Legacy MSH count")
    (obj_count,) = struct.unpack_from("<H", data, 0)
    if obj_count == 0:
        raise RfBinaryFormatError("empty mesh (0 objects)")
    cursor = 2
    objects = []
    for _ in range(obj_count):
        rec = parse_object_record(data, cursor)
        cursor += OBJECT_RECORD_SIZE
        cursor, obj = _skip_or_read_legacy_body(data, cursor, rec, True)
        objects.append(obj)
    return MeshFile(is_mesh08=False, objects=objects)


@dataclass(frozen=True)
class AniRotKey:
    xyzw: tuple[float, float, float, float]
    tick: int


@dataclass(frozen=True)
class AniVec3Key:
    xyz: tuple[float, float, float]
    tick: int


@dataclass(frozen=True)
class AniAlphaKey:
    value: float
    tick: int


@dataclass
class AniTrack:
    name: str
    bind_gate: int
    max_tick: int
    rotations: list[AniRotKey]
    positions: list[AniVec3Key]
    scales: list[AniVec3Key]
    alphas: list[AniAlphaKey]


@dataclass
class AniFile:
    stored_track_count: int
    tracks: list[AniTrack]


def parse_ani(data: bytes) -> AniFile:
    if data[:4] == b"RIFF":
        raise RiffCursorError("windows animated cursor (RIFF/ACON)")
    _require(data, 0, 2, "ANI track count")
    (stored_count,) = struct.unpack_from("<H", data, 0)
    active_count = stored_count & 0xFF  # Native `sub_923210` iterates low byte
    cursor = 2
    tracks: list[AniTrack] = []
    for _ in range(active_count):
        _require(data, cursor, ANI_TRACK_HEADER_SIZE, "ANI 140B track header")
        name = _splitpath_node_name(_cstr(data[cursor : cursor + 100]))
        bind_gate, max_tick = struct.unpack_from("<2H", data, cursor + 100)
        cursor += ANI_TRACK_HEADER_SIZE

        _require(data, cursor, 2, "ANI n_rot")
        (n_rot,) = struct.unpack_from("<H", data, cursor)
        cursor += 2
        _require(data, cursor, n_rot * 20, "ANI rot keys")
        rots = [
            AniRotKey((vals[0], vals[1], vals[2], vals[3]), vals[4])
            for vals in (struct.unpack_from("<4fI", data, cursor + i * 20) for i in range(n_rot))
        ]
        cursor += n_rot * 20

        _require(data, cursor, 2, "ANI n_pos")
        (n_pos,) = struct.unpack_from("<H", data, cursor)
        cursor += 2
        _require(data, cursor, n_pos * 16, "ANI pos keys")
        poss = [
            AniVec3Key((vals[0], vals[1], vals[2]), vals[3])
            for vals in (struct.unpack_from("<3fI", data, cursor + i * 16) for i in range(n_pos))
        ]
        cursor += n_pos * 16

        _require(data, cursor, 2, "ANI n_scale")
        (n_scale,) = struct.unpack_from("<H", data, cursor)
        cursor += 2
        _require(data, cursor, n_scale * 16, "ANI scale keys")
        scales = [
            AniVec3Key((vals[0], vals[1], vals[2]), vals[3])
            for vals in (struct.unpack_from("<3fI", data, cursor + i * 16) for i in range(n_scale))
        ]
        cursor += n_scale * 16

        _require(data, cursor, 2, "ANI n_alpha")
        (n_alpha,) = struct.unpack_from("<H", data, cursor)
        cursor += 2
        _require(data, cursor, n_alpha * 8, "ANI alpha keys")
        alphas = [
            AniAlphaKey(vals[0], vals[1])
            for vals in (struct.unpack_from("<fI", data, cursor + i * 8) for i in range(n_alpha))
        ]
        cursor += n_alpha * 8

        if (not all(isfinite(v) for key in rots for v in key.xyzw)
                or not all(isfinite(v) for stream in (poss, scales) for key in stream for v in key.xyz)
                or not all(isfinite(key.value) for key in alphas)):
            raise RfBinaryFormatError(f"ANI non-finite key in {name}")
        tracks.append(AniTrack(name, bind_gate, max_tick, rots, poss, scales, alphas))
    return AniFile(stored_track_count=stored_count, tracks=tracks)


@dataclass(frozen=True)
class BbxFile:
    name: str
    bb_max: tuple[float, float, float]
    bb_min: tuple[float, float, float]


def parse_bbx(data: bytes) -> BbxFile:
    if len(data) != BBX_EXACT_SIZE:
        raise RfBinaryFormatError(f"BBX: expected exactly 280 bytes, got {len(data)}")
    raw_name = data[:256]
    bmax = struct.unpack_from("<3f", data, 256)
    bmin = struct.unpack_from("<3f", data, 268)
    if not all(map(isfinite, (*bmin, *bmax))):
        raise RfBinaryFormatError("BBX non-finite bounds")
    return BbxFile(name=_cstr(raw_name), bb_max=bmax, bb_min=bmin)


@dataclass(frozen=True)
class SprFrame:
    d3d_format: int
    org_width: int
    org_height: int
    width: int
    height: int
    pixels: bytes


@dataclass
class SprAction:
    frames: list[SprFrame]


@dataclass
class SprFile:
    version_bits: int
    actions: list[SprAction]


def parse_spr(data: bytes) -> SprFile:
    _require(data, 0, 8, "SPR header")
    ver_bits, n_actions = struct.unpack_from("<II", data, 0)
    if ver_bits != SPR_EXPECTED_VERSION_BITS or n_actions > 64:
        raise RfBinaryFormatError(f"SPR: invalid header magic {ver_bits:#x} or actions {n_actions}")
    cursor = 8
    actions: list[SprAction] = []
    for a in range(n_actions):
        _require(data, cursor, 4, f"SPR action {a} count")
        (n_frames,) = struct.unpack_from("<I", data, cursor)
        cursor += 4
        frames: list[SprFrame] = []
        for f in range(n_frames):
            _require(data, cursor, 24, f"SPR frame {a}:{f} header")
            fmt, oxl, oyl, xl, yl, sz = struct.unpack_from("<6I", data, cursor)
            fourcc = data[cursor:cursor + 4]
            if fourcc in (b"DXT1", b"DXT3", b"DXT5"):
                expected = ((xl + 3) // 4) * ((yl + 3) // 4) * (8 if fourcc == b"DXT1" else 16)
            elif fmt in (21, 23):
                expected = xl * yl * (4 if fmt == 21 else 2)
            else:
                raise RfBinaryFormatError(f"SPR frame {a}:{f} unsupported format {fmt}")
            if not expected or sz != expected:
                raise RfBinaryFormatError(f"SPR frame {a}:{f} expected {expected} bytes, got {sz}")
            cursor += 24
            _require(data, cursor, sz, f"SPR frame {a}:{f} pixels")
            frames.append(SprFrame(fmt, oxl, oyl, xl, yl, data[cursor : cursor + sz]))
            cursor += sz
        actions.append(SprAction(frames=frames))
    if cursor != len(data):
        raise RfBinaryFormatError(f"SPR trailing bytes: {len(data) - cursor}")
    return SprFile(version_bits=ver_bits, actions=actions)


# ============================================================================
# 5. `.rpk` Entity Packages, `.r3e` v113 Sky/Prop Entities & `.r3x` v1.1 Env
# ============================================================================

RPK_EXPECTED_VERSION_BITS = 0x3F800000
R3E_EXPECTED_VERSION = 113
R3E_HEADER_SIZE = 88


def normalize_rpk_key(raw_path: str) -> str:
    clean = raw_path.strip().replace("\\", "/")
    while "//" in clean:
        clean = clean.replace("//", "/")
    clean = clean.lstrip("./").lower()
    if clean.startswith("map/entity/"):
        clean = clean[len("map/entity/") :]
    return clean


class RpkArchiveIndex:
    """Read-only hierarchical `.rpk` v1.0 (`0x3F800000`) directory indexer for `Client/Map/Entity/*.rpk`."""

    def __init__(self, entries: dict[str, tuple[Path, int, int]]) -> None:
        self.entries = entries

    @classmethod
    def index_single_rpk(cls, path: Path) -> dict[str, tuple[Path, int, int]]:
        data = path.read_bytes()
        _require(data, 0, 8, f"RPK header ({path.name})")
        ver_bits, n = struct.unpack_from("<II", data, 0)
        if ver_bits != RPK_EXPECTED_VERSION_BITS:
            raise RfBinaryFormatError(f"RPK ({path.name}): expected version 0x3F800000, got {ver_bits:#x}")
        base = 8 + 72 * n
        _require(data, 0, base, f"RPK directory ({path.name})")
        children = struct.unpack_from(f"<{n}I", data, 8)
        offsets = struct.unpack_from(f"<{n}I", data, 8 + 4 * n)
        starts = sorted(o for o in offsets if o != 0xFFFFFFFF)
        if len(starts) != len(set(starts)):
            raise RfBinaryFormatError(f"RPK ({path.name}) duplicate payload offset")
        ends = dict(zip(starts, starts[1:] + [len(data) - base]))

        out: dict[str, tuple[Path, int, int]] = {}
        todo: list[tuple[int, str]] = [(0, "")]
        seen: set[int] = set()
        while todo:
            idx, parent = todo.pop()
            if idx < 0 or idx >= n or idx in seen:
                raise RfBinaryFormatError(f"RPK ({path.name}) invalid or repeated child {idx}")
            seen.add(idx)
            row_off = 8 + 8 * n + idx * 64
            row = data[row_off : row_off + 64]
            name = _cstr(row[:52])
            full = parent + name
            size, _, count, start = struct.unpack_from("<iHHI", row, 52)
            off = offsets[idx]
            if off == 0xFFFFFFFF:
                prefix = parent if idx == 0 else (full.rstrip("\\/") + "/")
                if count and start + count > n:
                    raise RfBinaryFormatError(f"RPK ({path.name}) directory span outside child table")
                for child_idx in children[start : start + count]:
                    todo.append((child_idx, prefix))
            else:
                actual_size = ends[off] - off
                if size >= 0 and size != actual_size:
                    raise RfBinaryFormatError(f"RPK ({path.name}) payload span mismatch for {full}")
                if actual_size < 0 or base + off + actual_size > len(data):
                    raise RfBinaryFormatError(
                        f"RPK ({path.name}) entry '{full}' range ({off} + {actual_size}) out of bounds"
                    )
                out[normalize_rpk_key(full)] = (path, base + off, actual_size)
        if len(seen) != n:
            raise RfBinaryFormatError(f"RPK ({path.name}) unreachable directory nodes")
        return out

    @classmethod
    def from_directory(cls, entity_dir: Path) -> RpkArchiveIndex:
        merged: dict[str, tuple[Path, int, int]] = {}
        if entity_dir.is_dir():
            for pack in sorted(entity_dir.glob("*.rpk"), key=lambda p: p.name.lower()):
                for k, v in cls.index_single_rpk(pack).items():
                    merged.setdefault(k, v)
        return cls(merged)

    def has(self, key: str) -> bool:
        return normalize_rpk_key(key) in self.entries

    def read(self, key: str) -> bytes | None:
        nk = normalize_rpk_key(key)
        loc = self.entries.get(nk)
        if loc is None:
            return None
        pack_path, file_off, size = loc
        with pack_path.open("rb") as fh:
            fh.seek(file_off)
            payload = fh.read(size)
            if len(payload) != size:
                raise RfBinaryFormatError(f"RPK ({pack_path.name}) truncated member {nk}")
            return payload


@dataclass(frozen=True)
class R3eMatGroup:
    face_num: int
    face_start_id: int
    mtl_id: int
    object_id: int
    bb_min: tuple[int, int, int]
    bb_max: tuple[int, int, int]


@dataclass(frozen=True)
class R3eAniObject:
    flag: int
    parent: int
    frames: int
    scale: tuple[float, float, float]
    scale_quat: tuple[float, float, float, float]
    pos: tuple[float, float, float]
    quat: tuple[float, float, float, float]
    pos_track: tuple[tuple[float, float, float, float], ...] = ()
    rot_track: tuple[tuple[float, float, float, float, float], ...] = ()
    scale_track: tuple[tuple[float, float, float, float], ...] = ()


@dataclass
class R3eFile:
    version: int
    comp_attr: int
    bb_min: tuple[int, int, int]
    bb_max: tuple[int, int, int]
    origin: tuple[float, float, float]
    quant_scale: float
    uv_min: float
    uv_max: float
    vertices: list[tuple[float, float, float]]
    vertex_colors: list[tuple[float, float, float, float]]
    uvs: list[tuple[float, float]]
    faces: list[BspFace]
    face_ids: list[int]
    vertex_ids: list[int]
    mat_groups: list[R3eMatGroup]
    objects: list[R3eAniObject]


def parse_r3e(data: bytes) -> R3eFile:
    """Parses `.r3e` v113 entity & skybox meshes (`sub_8C8F60`, `native_geometry_and_collision_schema.md` §3)."""
    _require(data, 0, R3E_HEADER_SIZE, "R3E header")
    version, _identity = struct.unpack_from("<II", data, 0)
    if version != R3E_EXPECTED_VERSION:
        raise RfBinaryFormatError(f"R3E: expected version 113, got {version}")

    pairs = [DirEntry(*struct.unpack_from("<II", data, 8 + i * 8)) for i in range(10)]
    # All 6,293 inspected loose and packed v113 meshes have contiguous nonempty sections.
    cursor = R3E_HEADER_SIZE
    strides = (38, 1, 4, 4, 6, 2, 2, 22, 88, 1)
    for idx, entry in enumerate(pairs):
        if entry.size > 0:
            if entry.stored_offset != cursor or entry.size % strides[idx]:
                raise RfBinaryFormatError(f"R3E invalid range or partial record in section {idx}")
            _require(data, entry.stored_offset, entry.size, f"R3E section {idx}")
            cursor += entry.size
    if cursor != len(data):
        raise RfBinaryFormatError("R3E trailing bytes")

    def _sec(idx: int) -> bytes:
        e = pairs[idx]
        return data[e.stored_offset : e.stored_offset + e.size] if e.size > 0 else b""

    comp = _sec(0)
    if len(comp) != 38:
        raise RfBinaryFormatError(f"R3E CompHeader expected 38 bytes, got {len(comp)}")
    comp_attr = struct.unpack_from("<H", comp, 0)[0]
    bmin0, bmin1, bmin2, bmax0, bmax1, bmax2 = struct.unpack_from("<6h", comp, 2)
    px, py, pz, qscale, uv_min, uv_max = struct.unpack_from("<6f", comp, 14)
    if not all(map(isfinite, (px, py, pz, qscale, uv_min, uv_max))):
        raise RfBinaryFormatError("R3E non-finite compression header")

    v_buf = _sec(1)
    vertices: list[tuple[float, float, float]] = []
    if comp_attr & 0x8000:
        if len(v_buf) % 3 != 0:
            raise RfBinaryFormatError("R3E byte vertex section not divisible by 3")
        for o in range(0, len(v_buf), 3):
            vx, vy, vz = struct.unpack_from("<3b", v_buf, o)
            vertices.append(
                (
                    (vx / 127.0) * qscale + px,
                    (vy / 127.0) * qscale + py,
                    (vz / 127.0) * qscale + pz,
                )
            )
    elif comp_attr & 0x4000:
        if len(v_buf) % 6 != 0:
            raise RfBinaryFormatError("R3E word vertex section not divisible by 6")
        for o in range(0, len(v_buf), 6):
            vx, vy, vz = struct.unpack_from("<3h", v_buf, o)
            vertices.append(
                (
                    (vx / 32767.0) * qscale + px,
                    (vy / 32767.0) * qscale + py,
                    (vz / 32767.0) * qscale + pz,
                )
            )
    else:
        if len(v_buf) % 12 != 0:
            raise RfBinaryFormatError("R3E float vertex section not divisible by 12")
        vertices = [struct.unpack_from("<3f", v_buf, o) for o in range(0, len(v_buf), 12)]
        if not all(isfinite(v) for point in vertices for v in point):
            raise RfBinaryFormatError("R3E non-finite position")

    vc_buf = _sec(2)
    vertex_colors: list[tuple[float, float, float, float]] = []
    for o in range(0, len(vc_buf) - 3, 4):
        b_c, g_c, r_c, a_c = vc_buf[o], vc_buf[o + 1], vc_buf[o + 2], vc_buf[o + 3]
        vertex_colors.append((r_c / 255.0, g_c / 255.0, b_c / 255.0, a_c / 255.0))

    uv_buf = _sec(3)
    uv_half = (uv_max - uv_min) * 0.5
    uv_mid = (uv_min + uv_max) * 0.5
    uvs: list[tuple[float, float]] = []
    for o in range(0, len(uv_buf) - 3, 4):
        su, sv = struct.unpack_from("<2h", uv_buf, o)
        uvs.append(((su / 32767.0) * uv_half + uv_mid, (sv / 32767.0) * uv_half + uv_mid))

    face_buf = _sec(4)
    faces = [BspFace(*struct.unpack_from("<HI", face_buf, o)) for o in range(0, len(face_buf) - 5, 6)]

    fid_buf = _sec(5)
    face_ids = [struct.unpack_from("<H", fid_buf, o)[0] for o in range(0, len(fid_buf) - 1, 2)]

    vid_buf = _sec(6)
    vertex_ids = [struct.unpack_from("<H", vid_buf, o)[0] for o in range(0, len(vid_buf) - 1, 2)]
    if ((vertex_colors and len(vertex_colors) != len(vertices)) or (uvs and len(uvs) != len(vertex_ids))
            or any(i >= len(vertices) for i in vertex_ids) or any(i >= len(faces) for i in face_ids)
            or any(f.v_num < 3 or f.v_start_id + f.v_num > len(vertex_ids) for f in faces)):
        raise RfBinaryFormatError("R3E invalid corner range, attribute count or draw index")

    mg_buf = _sec(7)
    mat_groups: list[R3eMatGroup] = []
    for o in range(0, len(mg_buf) - 21, 22):
        fn, fs, mtl, oid, m0, m1, m2, x0, x1, x2 = struct.unpack_from("<HIhH6h", mg_buf, o)
        if fn and fs + fn > len(face_ids):
            raise RfBinaryFormatError("R3E material group exceeds draw list")
        mat_groups.append(R3eMatGroup(fn, fs, mtl, oid, (m0, m1, m2), (x0, x1, x2)))

    obj_buf = _sec(8)
    trk_buf = _sec(9)
    objects: list[R3eAniObject] = []
    for o in range(0, len(obj_buf) - 87, 88):
        flag, par, frames, p_cnt, r_cnt, s_cnt = struct.unpack_from("<HHiiii", obj_buf, o)
        osc = struct.unpack_from("<3f", obj_buf, o + 0x14)
        osq = struct.unpack_from("<4f", obj_buf, o + 0x20)
        opos = struct.unpack_from("<3f", obj_buf, o + 0x30)
        oquat = struct.unpack_from("<4f", obj_buf, o + 0x3C)
        p_off, r_off, s_off = struct.unpack_from("<3i", obj_buf, o + 0x4C)
        if not all(map(isfinite, (*osc, *osq, *opos, *oquat))):
            raise RfBinaryFormatError("R3E non-finite rest transform")
        for count, offset, stride in ((p_cnt, p_off, 16), (r_cnt, r_off, 20), (s_cnt, s_off, 32)):
            if count < 0 or (count and (offset < 0 or offset + count * stride > len(trk_buf))):
                raise RfBinaryFormatError("R3E track exceeds key data")
            if count and not all(isfinite(v) for v, in struct.iter_unpack(
                "<f", memoryview(trk_buf)[offset:offset + count * stride]
            )):
                raise RfBinaryFormatError("R3E non-finite track")

        p_keys: list[tuple[float, float, float, float]] = []
        if p_cnt:
            for ki in range(p_cnt):
                p_keys.append(struct.unpack_from("<4f", trk_buf, p_off + ki * 16))

        r_keys: list[tuple[float, float, float, float, float]] = []
        if r_cnt:
            for ki in range(r_cnt):
                r_keys.append(struct.unpack_from("<5f", trk_buf, r_off + ki * 20))

        s_keys: list[tuple[float, float, float, float]] = []
        if s_cnt:
            for ki in range(s_cnt):
                fr, sx, sy, sz = struct.unpack_from("<4f", trk_buf, s_off + ki * 32)
                s_keys.append((fr, sx, sy, sz))

        objects.append(
            R3eAniObject(
                flag,
                par,
                frames,
                osc,
                osq,
                opos,
                oquat,
                tuple(p_keys),
                tuple(r_keys),
                tuple(s_keys),
            )
        )

    return R3eFile(
        version=version,
        comp_attr=comp_attr,
        bb_min=(bmin0, bmin1, bmin2),
        bb_max=(bmax0, bmax1, bmax2),
        origin=(px, py, pz),
        quant_scale=qscale,
        uv_min=uv_min,
        uv_max=uv_max,
        vertices=vertices,
        vertex_colors=vertex_colors,
        uvs=uvs,
        faces=faces,
        face_ids=face_ids,
        vertex_ids=vertex_ids,
        mat_groups=mat_groups,
        objects=objects,
    )


@dataclass(frozen=True)
class R3xFile:
    version: float
    flags: int
    ex_flags: int
    fog1_enabled: bool
    fog1_start: float
    fog1_end: float
    fog1_argb: int
    fog2_enabled: bool
    fog2_start: float
    fog2_end: float
    fog2_argb: int
    lens_flare_enabled: bool
    lens_flare_tex: str
    lens_flare_pos: tuple[float, float, float]
    env1_path: str
    env1_id: int
    env2_path: str
    env2_id: int


def parse_r3x(data: bytes) -> R3xFile:
    """Parses `.r3x` v1.1 map environment files (`1028 B` short & `1036 B` canonical, `sub_8F3330`)."""

    if len(data) not in (1028, 1036):
        raise RfBinaryFormatError(f"R3X: expected 1028 or 1036 bytes, got {len(data)}")
    (version,) = struct.unpack_from("<f", data, 0)
    if data[:4] != struct.pack("<f", 1.1):
        raise RfBinaryFormatError(f"R3X: expected version 1.1, got {version}")
    # Even the short files contain all accessed fields. Never synthesize missing
    # emitter IDs or shift the unconditional v14[131] mask (file offset 528).
    buf = data

    flags, f1s, f1e, f1c, f2s, f2e, f2c = struct.unpack_from("<IffIffI", buf, 4)
    lf_tex = _cstr(buf[0x78:0xF8]) if (flags & 0x10) else ""
    lf_pos = struct.unpack_from("<3f", buf, 0xF8) if (flags & 0x10) else (0.0, 0.0, 0.0)
    for mask, values in ((4, (f1s, f1e)), (8, (f2s, f2e)), (16, lf_pos)):
        if flags & mask and not all(map(isfinite, values)):
            raise RfBinaryFormatError(f"R3X: non-finite values for flag {mask:#x}")
    env1_p = _cstr(buf[0x104:0x184]) if (flags & 0x20) else ""
    (env1_id,) = struct.unpack_from("<I", buf, 0x184) if (flags & 0x20) else (0,)
    env2_p = _cstr(buf[0x18C:0x20C]) if (flags & 0x20) else ""
    (env2_id,) = struct.unpack_from("<I", buf, 0x20C) if (flags & 0x20) else (0,)
    (ex_flags,) = struct.unpack_from("<I", buf, 0x210)

    return R3xFile(
        version=version,
        flags=flags,
        ex_flags=ex_flags,
        fog1_enabled=bool(flags & 0x04),
        fog1_start=f1s,
        fog1_end=f1e,
        fog1_argb=f1c,
        fog2_enabled=bool(flags & 0x08),
        fog2_start=f2s,
        fog2_end=f2e,
        fog2_argb=f2c,
        lens_flare_enabled=bool(flags & 0x10),
        lens_flare_tex=lf_tex,
        lens_flare_pos=lf_pos,
        env1_path=env1_p,
        env1_id=env1_id,
        env2_path=env2_p,
        env2_id=env2_id,
    )
