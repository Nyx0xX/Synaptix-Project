"""Shared infrastructure for the RF Online AoP 4.15 full-corpus exporter suite.

Provides:
- Strict read-only guardrail protecting `RFO_AoP_415/` from any write.
- Global SHA-256 content-addressed texture deduplication (`_shared_textures/<sha256[:16]>.webp`).
- Alpha-channel histogram classification (`OPAQUE` / `MASK` / `BLEND`).
- Resumable fingerprint cache (`--resume`) and atomic JSON manifest writing.
- Reusable `.ANI` clip discovery, socket extraction, `.spr` frame decoding, and
  race/domain-aware GLB PBR normalization (`normalize_glb_pbr`).
"""

from __future__ import annotations

from dataclasses import dataclass, field
from datetime import datetime, timezone
from hashlib import sha256
import io
import json
import math
import os
from pathlib import Path
import re
import struct
from typing import Any, Iterable

from PIL import Image

from .. import (
    RF_TO_GODOT_SCALE,
    AniFile,
    MeshFile,
    SprFrame,
    inspect_dds,
    parse_ani,
    parse_bbx,
)
from ..actors import Directory as RfsDir, Source as RfsSource

from ..protected import refuse

DEFAULT_CLIENT_REL = Path("RFO_AoP_415") / "Client"


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def enforce_readonly_guardrail(client_root: Path, target_path: Path) -> None:
    """Abort immediately if a write target resolves inside `client_root` or `RFO_AoP_415`."""
    c_res = client_root.resolve()
    t_res = target_path.resolve()
    try:
        t_res.relative_to(c_res)
        raise PermissionError(f"WRITE BLOCKED: target {t_res} is inside read-only client_root {c_res}")
    except ValueError:
        pass
    for part in t_res.parts:
        if part.lower() == "rfo_aop_415":
            raise PermissionError(f"WRITE BLOCKED: target {t_res} is inside immutable RFO_AoP_415 tree")


def sha256_bytes(data: bytes) -> str:
    return sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def write_json_atomic(path: Path, payload: Any, client_root: Path | None = None) -> None:
    if client_root is not None:
        enforce_readonly_guardrail(client_root, path)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(tmp, path)


def safe_slug(text: str) -> str:
    slug = re.sub(r"[^a-z0-9_]+", "_", text.strip().lower()).strip("_")
    return slug or "unnamed"


def classify_rgba_alpha(img: Image.Image) -> str:
    """Classify an RGBA image's alpha channel into `OPAQUE`, `MASK`, or `BLEND`."""
    rgba = img.convert("RGBA")
    alpha = rgba.getchannel("A")
    hist = alpha.histogram()
    total = sum(hist)
    if total <= 0:
        return "OPAQUE"
    transparent = sum(hist[:16])
    semi = sum(hist[16:240])
    if transparent == 0 and semi == 0:
        return "OPAQUE"
    if semi > max(16, int(total * 0.015)):
        return "BLEND"
    return "MASK"


def decode_dds_or_image(raw_bytes: bytes) -> tuple[Image.Image, str]:
    """Decode unlocked/locked RF `.dds`/`.rft`/`.tga`/`.bmp`/`.png` bytes into PIL Image + alpha mode."""
    payload = raw_bytes
    if len(raw_bytes) >= 128:
        try:
            _, unlocked = inspect_dds(raw_bytes)
            payload = unlocked
        except Exception:
            payload = raw_bytes
    img = Image.open(io.BytesIO(payload))
    img.load()
    alpha_mode = classify_rgba_alpha(img)
    return img, alpha_mode


def decode_spr_frame_to_rgba(frame: SprFrame) -> Image.Image:
    """Decode a single RF `.spr` v1.1 frame (`DXT1`/`DXT3`/`DXT5`/`A8R8G8B8`/`R5G6B5`) to RGBA."""
    w, h = frame.width, frame.height
    fmt = frame.d3d_format
    raw = frame.pixels
    fourcc = struct.pack("<I", fmt)
    if fourcc in (b"DXT1", b"DXT3", b"DXT5"):
        ddsd_caps = 0x1
        ddsd_height = 0x2
        ddsd_width = 0x4
        ddsd_pixelformat = 0x1000
        ddsd_linearsize = 0x80000
        flags = ddsd_caps | ddsd_height | ddsd_width | ddsd_pixelformat | ddsd_linearsize
        header = bytearray(128)
        header[0:4] = b"DDS "
        struct.pack_into("<IIIIIII", header, 4, 124, flags, h, w, len(raw), 0, 0)
        struct.pack_into("<II4sIIIII", header, 76, 32, 0x4, fourcc, 0, 0, 0, 0, 0)
        struct.pack_into("<I", header, 108, 0x1000)
        img = Image.open(io.BytesIO(bytes(header) + raw))
        img.load()
        return img.convert("RGBA")
    if fmt == 21:  # D3DFMT_A8R8G8B8 (BGRA in little-endian memory)
        return Image.frombytes("RGBA", (w, h), raw, "raw", "BGRA")
    if fmt == 23:  # D3DFMT_R5G6B5
        out = bytearray(w * h * 4)
        for idx, (val,) in enumerate(struct.iter_unpack("<H", raw)):
            r = ((val >> 11) & 0x1F) * 255 // 31
            g = ((val >> 5) & 0x3F) * 255 // 63
            b = (val & 0x1F) * 255 // 31
            off = idx * 4
            out[off] = r
            out[off + 1] = g
            out[off + 2] = b
            # Strip legacy magenta color-key (255, 0, 255) on 16-bit UI frames
            out[off + 3] = 0 if (r >= 247 and g <= 8 and b >= 247) else 255
        return Image.frombytes("RGBA", (w, h), bytes(out))
    raise ValueError(f"Unsupported SPR frame format: {fmt}")


def normalize_glb_pbr(
    glb_path: Path,
    *,
    metallic: float,
    roughness: float,
    bind_primary_on_untextured: bool = True,
    strip_emissive: bool = True,
    preserve_blend_materials: bool = True,
) -> bool:
    """Post-process a glTF 2.0 `.glb` JSON chunk to enforce realistic PBR factors and cover blank sub-materials."""
    data = glb_path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        return False
    json_len, json_type = struct.unpack_from("<II", data, 12)
    if json_type != 0x4E4F534A:
        return False
    json_end = 20 + json_len
    doc = json.loads(data[20:json_end].decode("utf-8"))
    mats = doc.get("materials")
    if not isinstance(mats, list) or not mats:
        return False

    primary_tex_idx: int | None = None
    for m in mats:
        if not isinstance(m, dict):
            continue
        pbr = m.get("pbrMetallicRoughness")
        if isinstance(pbr, dict) and isinstance(pbr.get("baseColorTexture"), dict):
            primary_tex_idx = int(pbr["baseColorTexture"]["index"])
            break

    changed = False
    for m in mats:
        if not isinstance(m, dict):
            continue
        am = str(m.get("alphaMode", "OPAQUE"))
        pbr = m.setdefault("pbrMetallicRoughness", {})
        if not (preserve_blend_materials and am == "BLEND"):
            if pbr.get("metallicFactor") != metallic:
                pbr["metallicFactor"] = metallic
                changed = True
            if pbr.get("roughnessFactor") != roughness:
                pbr["roughnessFactor"] = roughness
                changed = True
            if strip_emissive and "emissiveFactor" in m:
                del m["emissiveFactor"]
                changed = True
        if bind_primary_on_untextured and "baseColorTexture" not in pbr:
            if primary_tex_idx is not None:
                pbr["baseColorTexture"] = {"index": primary_tex_idx}
                changed = True
            elif "baseColorFactor" not in pbr:
                pbr["baseColorFactor"] = [0.62, 0.60, 0.58, 1.0]
                changed = True

    if not changed:
        return False

    new_json = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    pad = (4 - (len(new_json) % 4)) % 4
    new_json += b" " * pad
    tail = data[json_end:]
    total_len = 20 + len(new_json) + len(tail)
    header = struct.pack("<4sIIII", b"glTF", 2, total_len, len(new_json), 0x4E4F534A)
    refuse(glb_path)
    tmp = glb_path.with_suffix(".glb.tmp")
    tmp.write_bytes(header + new_json + tail)
    os.replace(tmp, glb_path)
    return True


class SharedTextureStore:
    """Global SHA-256 content-addressed `.webp` texture store with deduplication metrics."""

    def __init__(self, shared_tex_dir: Path, client_root: Path, quality: int = 90) -> None:
        self.shared_tex_dir = shared_tex_dir
        self.client_root = client_root
        self.quality = quality
        self._hash_to_file: dict[str, Path] = {}
        self._hash_to_alpha: dict[str, str] = {}
        self.total_requests: int = 0
        self.dedup_hits: int = 0
        self.written_files: int = 0
        self.written_bytes: int = 0
        self.saved_bytes_est: int = 0

    def put_bytes(self, raw_bytes: bytes, *, lossless: bool = False) -> tuple[Path, str, str]:
        """Transcode and deduplicate raw texture bytes. Returns `(abs_path, sha16, alpha_mode)`."""
        self.total_requests += 1
        digest = sha256_bytes(raw_bytes)
        key = digest[:16]
        if key in self._hash_to_file and self._hash_to_file[key].is_file():
            self.dedup_hits += 1
            self.saved_bytes_est += self._hash_to_file[key].stat().st_size
            return self._hash_to_file[key], key, self._hash_to_alpha.get(key, "OPAQUE")

        enforce_readonly_guardrail(self.client_root, self.shared_tex_dir)
        self.shared_tex_dir.mkdir(parents=True, exist_ok=True)
        out_path = self.shared_tex_dir / f"{key}.webp"
        if out_path.is_file():
            img, alpha_mode = decode_dds_or_image(raw_bytes)
            self._hash_to_file[key] = out_path
            self._hash_to_alpha[key] = alpha_mode
            self.dedup_hits += 1
            self.saved_bytes_est += out_path.stat().st_size
            return out_path, key, alpha_mode

        img, alpha_mode = decode_dds_or_image(raw_bytes)
        use_lossless = lossless or (alpha_mode == "BLEND")
        save_img = img.convert("RGBA") if alpha_mode != "OPAQUE" else img.convert("RGB")
        tmp = out_path.with_suffix(".webp.tmp")
        save_img.save(tmp, format="WEBP", lossless=use_lossless, quality=self.quality, method=4)
        os.replace(tmp, out_path)
        size = out_path.stat().st_size
        self._hash_to_file[key] = out_path
        self._hash_to_alpha[key] = alpha_mode
        self.written_files += 1
        self.written_bytes += size
        return out_path, key, alpha_mode

    def relative_uri_from(self, glb_dir: Path, tex_path: Path) -> str:
        rel = os.path.relpath(tex_path.resolve(), glb_dir.resolve())
        return rel.replace("\\", "/")

    def stats(self) -> dict[str, int]:
        return {
            "total_requests": self.total_requests,
            "dedup_hits": self.dedup_hits,
            "unique_written": self.written_files,
            "written_bytes": self.written_bytes,
            "saved_bytes_est": self.saved_bytes_est,
        }


class ResumeCache:
    """Per-domain resumable export cache (`_resume_<domain>.json`)."""

    def __init__(self, cache_path: Path, client_root: Path) -> None:
        self.cache_path = cache_path
        self.client_root = client_root
        self.entries: dict[str, dict[str, Any]] = {}
        if cache_path.is_file():
            try:
                data = json.loads(cache_path.read_text(encoding="utf-8"))
                if isinstance(data, dict):
                    self.entries = data
            except Exception:
                self.entries = {}

    def is_up_to_date(self, key: str, source_sha: str, out_file: Path) -> bool:
        rec = self.entries.get(key)
        if not rec or rec.get("status") != "ok":
            return False
        if rec.get("source_sha") != source_sha:
            return False
        return out_file.is_file() and out_file.stat().st_size > 0

    def record(self, key: str, source_sha: str, out_rel: str, output_bytes: int, status: str = "ok") -> None:
        self.entries[key] = {
            "source_sha": source_sha,
            "output_rel": out_rel,
            "output_bytes": output_bytes,
            "exported_at": utc_now_iso(),
            "status": status,
        }

    def save(self) -> None:
        write_json_atomic(self.cache_path, self.entries, self.client_root)


@dataclass
class ExportContext:
    client_root: Path
    out_root: Path
    shared_tex: SharedTextureStore
    dry_run: bool = False
    resume: bool = False
    limit: int | None = None
    filter_re: re.Pattern[str] | None = None
    workers: int = 1


@dataclass
class DomainReport:
    domain: str
    discovered: int = 0
    matched_filter: int = 0
    succeeded: int = 0
    skipped_resume: int = 0
    failed: int = 0
    output_bytes: int = 0
    est_raw_bytes: int = 0
    est_dedup_bytes: int = 0
    catalog_rel: str = ""
    gaps: list[dict[str, str]] = field(default_factory=list)
    errors: list[dict[str, str]] = field(default_factory=list)
    samples: list[str] = field(default_factory=list)

    def to_dict(self) -> dict[str, Any]:
        return {
            "domain": self.domain,
            "discovered": self.discovered,
            "matched_filter": self.matched_filter,
            "succeeded": self.succeeded,
            "skipped_resume": self.skipped_resume,
            "failed": self.failed,
            "output_bytes": self.output_bytes,
            "est_raw_mb": round(self.est_raw_bytes / (1024 * 1024), 2),
            "est_dedup_mb": round(self.est_dedup_bytes / (1024 * 1024), 2),
            "catalog_rel": self.catalog_rel,
            "gap_count": len(self.gaps),
            "gaps": self.gaps[:50],
            "error_count": len(self.errors),
            "errors": self.errors[:50],
            "samples": self.samples[:12],
        }


def matches_filter(name: str, ctx: ExportContext) -> bool:
    if ctx.filter_re is None:
        return True
    return bool(ctx.filter_re.search(name))


def write_bbx_json(bbx_src: RfsSource | None, out_glb: Path, client_root: Path) -> dict[str, Any] | None:
    if bbx_src is None:
        return None
    bounds = parse_bbx(bbx_src.read())
    if not all(math.isfinite(x) for x in (*bounds.bb_max, *bounds.bb_min)):
        return None
    mn_rf = bounds.bb_min
    mx_rf = bounds.bb_max
    xs = [mn_rf[0] * RF_TO_GODOT_SCALE, mx_rf[0] * RF_TO_GODOT_SCALE]
    ys = [mn_rf[2] * RF_TO_GODOT_SCALE, mx_rf[2] * RF_TO_GODOT_SCALE]
    zs = [-mx_rf[1] * RF_TO_GODOT_SCALE, -mn_rf[1] * RF_TO_GODOT_SCALE]
    rec = {
        "name": bounds.name,
        "minimum_m": [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)],
        "maximum_m": [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)],
        "bounds_rf": {"min": list(mn_rf), "max": list(mx_rf)},
    }
    bbx_out = out_glb.with_suffix(".bbx.json")
    write_json_atomic(bbx_out, rec, client_root)
    return rec


def extract_mesh_sockets(mesh: MeshFile) -> dict[str, list[float]]:
    """Extract socket/dummy object positions (`effect1`, `effect2`, `muzzle`, `fire`, `grip`, `dummy`)."""
    sockets: dict[str, list[float]] = {}
    for obj in mesh.objects:
        nm = obj.record.name.strip()
        low = nm.lower()
        if any(tok in low for tok in ("effect", "muzzle", "fire", "grip", "hand", "trace", "dummy", "point", "blade")):
            m = obj.record.local_matrix
            if len(m) >= 15:
                tx, ty, tz = float(m[12]), float(m[13]), float(m[14])
                if all(math.isfinite(v) for v in (tx, ty, tz)):
                    sockets[nm] = [
                        round(tx * RF_TO_GODOT_SCALE, 4),
                        round(tz * RF_TO_GODOT_SCALE, 4),
                        round(-ty * RF_TO_GODOT_SCALE, 4),
                    ]
    return sockets


def canonical_clip_label(raw_suffix: str, existing: set[str]) -> str:
    """Map RF `.ANI` suffix tokens to canonical Godot animation clip labels."""
    low = raw_suffix.lower()
    if any(k in low for k in ("peacestand", "peaceidle", "idle", "stand", "wait", "stop")) and "Idle" not in existing:
        return "Idle"
    if "walk" in low and "Walk" not in existing:
        return "Walk"
    if "run" in low and "Run" not in existing:
        return "Run"
    if any(k in low for k in ("attack", "atk", "att")) and "Attack" not in existing:
        return "Attack"
    if any(k in low for k in ("skill", "force", "cast")) and "Skill" not in existing:
        return "Skill"
    if any(k in low for k in ("damage", "hit", "dam")) and "Hit" not in existing:
        return "Hit"
    if any(k in low for k in ("death", "die", "dead")) and "Death" not in existing:
        return "Death"
    if any(k in low for k in ("create", "spawn", "born")) and "Create" not in existing:
        return "Create"
    return raw_suffix


def collect_actor_clips(
    stem: str,
    ani_dir: RfsDir,
    bone_names_lower: set[str],
    *,
    max_clips: int = 24,
    extra_prefixes: Iterable[str] = (),
) -> tuple[list[tuple[str, AniFile]], dict[str, str]]:
    """Collect and validate bound `.ANI` clips for an actor stem."""
    prefixes = [stem.lower()] + [p.lower() for p in extra_prefixes if p]
    matched: list[tuple[str, RfsSource]] = []
    seen_keys: set[str] = set()
    for pref in prefixes:
        p_under = pref + "_"
        for key in sorted(ani_dir.index.keys()):
            if not key.endswith(".ani") or key in seen_keys:
                continue
            if key.startswith(p_under):
                suffix = key[len(p_under) : -4]
                matched.append((suffix, ani_dir.index[key]))
                seen_keys.add(key)
        if matched:
            break

    def _prio(item: tuple[str, RfsSource]) -> tuple[int, str]:
        s = item[0].lower()
        for idx, tok in enumerate(("idle", "stand", "wait", "walk", "run", "attack", "atk", "skill", "hit", "dam", "death", "die", "create", "spawn")):
            if tok in s:
                return (idx, s)
        return (50, s)

    matched.sort(key=_prio)
    animations: list[tuple[str, AniFile]] = []
    clip_map: dict[str, str] = {}
    used_labels: set[str] = set()
    for suffix, src in matched:
        if len(animations) >= max_clips:
            break
        try:
            clip = parse_ani(src.read())
        except Exception:
            continue
        if not any(
            t.bind_gate and t.name.lower() in bone_names_lower and (t.rotations or t.positions or t.scales)
            for t in clip.tracks
        ):
            continue
        label = canonical_clip_label(suffix, used_labels)
        if label in used_labels:
            label = suffix
        used_labels.add(label)
        animations.append((label, clip))
        clip_map[label] = src.name
    return animations, clip_map


def resolve_mesh_textures(
    meshes: list[MeshFile],
    tex_dirs: list[RfsDir],
    shared_tex: SharedTextureStore,
    glb_dir: Path,
) -> tuple[dict[str, str], list[str]]:
    """Resolve and deduplicate all diffuse textures referenced by one or more `MeshFile`s."""
    uris: dict[str, str] = {}
    missing: list[str] = []
    for mesh in meshes:
        for obj in mesh.objects:
            ref = obj.record.diffuse_tex
            if not obj.vertices or not ref:
                continue
            stem = Path(ref.replace("\\", "/")).stem.lower()
            if stem in uris:
                continue
            found: RfsSource | None = None
            for td in tex_dirs:
                found = td.texture(ref)
                if found is not None:
                    break
            if found is None:
                missing.append(ref)
                continue
            tex_path, _sha, _alpha = shared_tex.put_bytes(found.read())
            uris[stem] = shared_tex.relative_uri_from(glb_dir, tex_path)
    return uris, missing


def scan_chef_folder_index(client_root: Path) -> dict[str, list[str]]:
    """Index all `.EFF` files under `Client/Chef/` grouped by lowercase stem/folder tokens."""
    chef_dir = client_root / "Chef"
    by_folder: dict[str, list[str]] = {}
    if not chef_dir.is_dir():
        return by_folder
    for p in sorted(chef_dir.rglob("*.eff")):
        rel = p.relative_to(chef_dir).as_posix()
        top = rel.split("/", 1)[0].lower()
        by_folder.setdefault(top, []).append(rel)
    return by_folder
