"""Check the RF exporter profile, not an implementation of every glTF extension.

Run from tools: python -B -m rf_asset_pipeline.glb_check <output_root>
No network access, file modifications, external validator or rendering required.
"""
from __future__ import annotations

import argparse
from collections import Counter
import math
import os
from pathlib import Path
import re
import struct
import sys
from urllib.parse import unquote

from .gltf_writer import unpack_glb


_FORMATS = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
_WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
_CODECS = {"EXT_texture_webp": "image/webp", "MSFT_texture_dds": "image/vnd-ms.dds"}
_SUFFIX = {".png": "image/png", ".jpeg": "image/jpeg", ".jpg": "image/jpeg",
           ".webp": "image/webp", ".dds": "image/vnd-ms.dds"}


def _require(condition, why):
    if not condition:
        raise ValueError(why)


def _integer(value, minimum=0):
    return type(value) is int and value >= minimum


def _ref(items, index, label):
    _require(_integer(index) and index < len(items), f"{label}: invalid reference {index!r}")
    return items[index]


def _image_type(header, length):
    if header.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") and length >= 45:
        return "image/png"
    if header.startswith(b"\xff\xd8\xff") and length >= 4:
        return "image/jpeg"
    if header.startswith(b"RIFF") and header[8:12] == b"WEBP" and length >= 20:
        _require(struct.unpack_from("<I", header, 4)[0] + 8 == length, "WebP RIFF length mismatch")
        return "image/webp"
    if header.startswith(b"DDS |") and length >= 128:
        return "image/vnd-ms.dds"
    raise ValueError("unsupported or truncated image header")


def _external_type(uri, directory, root):
    # The offline pipeline should only emit local references. Decode once before
    # checking containment, including on hosts accepting Windows path separators.
    _require(re.fullmatch(r"(?:[a-zA-Z0-9._~!$&'()*+,;=@/-]|%[\da-fA-F]{2})+", uri),
             "expected a percent-encoded relative image URI")
    name = unquote(uri, errors="strict")
    _require(not name.startswith("/") and not any(x in name for x in ("\\", ":", "\0")),
             "non-local image URI")
    path = directory / name
    _require(path.resolve().is_relative_to(root), "image escapes output root")
    # Check actual spelling too: e.g. Texture.PNG may exist only on Windows.
    current = directory
    for part in Path(name).parts:
        if part == "..":
            current = current.parent
        else:
            with os.scandir(current) as entries:
                _require(any(e.name == part for e in entries), "missing image or wrong path case")
            current /= part
    with path.open("rb") as f:
        mime = _image_type(f.read(16), os.fstat(f.fileno()).st_size)
    _require(_SUFFIX.get(path.suffix.lower()) == mime, "image suffix and bytes disagree")
    return mime


def _textures(doc, blob, directory, root, stats):
    used, required = doc.get("extensionsUsed", []), doc.get("extensionsRequired", [])
    _require(len(set(used)) == len(used) and len(set(required)) == len(required)
             and set(required) <= set(used), "invalid extensionsUsed/extensionsRequired")
    _require(set(required) <= {*_CODECS, "KHR_materials_unlit"}, "unsupported required extension")
    mimes = []
    for i, image in enumerate(doc.get("images", [])):
        uri = image.get("uri")
        try:
            _require(("uri" in image) != ("bufferView" in image), "expected uri XOR bufferView")
            if "uri" in image:
                mime = _external_type(uri, directory, root)
            else:
                view = _ref(doc["bufferViews"], image["bufferView"], "image.bufferView")
                _require("mimeType" in image and "target" not in view and "byteStride" not in view,
                         "invalid embedded image")
                start = view.get("byteOffset", 0)
                mime = _image_type(blob[start:start + min(16, view["byteLength"])], view["byteLength"])
            _require(image.get("mimeType", mime) == mime, "image MIME and bytes disagree")
        except (OSError, ValueError) as exc:
            raise ValueError(f"images[{i}] {uri!r}: {exc}") from exc
        mimes.append(mime)
        stats[mime] += 1
    textures = doc.get("textures", [])
    for i, tex in enumerate(textures):
        label = f"textures[{i}]"
        if "sampler" in tex:
            _ref(doc.get("samplers", []), tex["sampler"], label + ".sampler")
        if "source" in tex:
            mime = _ref(mimes, tex["source"], label + ".source")
            _require(mime in ("image/png", "image/jpeg"), f"{label}.source cannot be {mime}")
        extensions = tex.get("extensions", {})
        formats = extensions.keys() & _CODECS.keys()
        _require("source" in tex or formats, f"{label}: no supported source")
        for ext in formats:
            mime = _ref(mimes, extensions[ext]["source"], label + "." + ext)
            _require(ext in used and mime == _CODECS[ext], f"{label}: undeclared or invalid {ext}")
            if "source" not in tex:
                _require(ext in required, f"{label}: {ext} must be required without a core fallback")
                stats["extension_only"] += 1
    for material in doc.get("materials", []):
        _require(set(material.get("extensions", {})) <= set(used), "undeclared material extension")
        for group in (material, material.get("pbrMetallicRoughness", {})):
            for key, value in group.items():
                if key.endswith("Texture"):
                    _ref(textures, value["index"], key)


class _Accessor:
    """Bounds-checked view; iterate in place, including interleaved attributes."""

    def __init__(self, i, acc, views, blob):
        self.label = label = f"accessors[{i}]"
        self.doc = acc
        self.view = view = _ref(views, acc["bufferView"], label + ".bufferView")
        self.count = acc["count"]
        self.kind, self.component = acc["type"], acc["componentType"]
        _require(_integer(self.count, 1) and self.component in _FORMATS and self.kind in _WIDTHS
                 and "sparse" not in acc, f"{label}: unsupported format or invalid count")
        self.normalized = acc.get("normalized", False)
        _require(type(self.normalized) is bool and (not self.normalized or self.component < 5125),
                 f"{label}: invalid normalized")
        fmt = _FORMATS[self.component]
        self.width = _WIDTHS[self.kind]
        self.layout = struct.Struct(f"<{self.width}{fmt}")
        size = struct.calcsize("<" + fmt)
        self.stride = view.get("byteStride", self.layout.size)
        self.offset = offset = acc.get("byteOffset", 0)
        _require(_integer(offset) and self.stride >= self.layout.size
                 and offset % size == 0 and view.get("byteOffset", 0) % size == 0,
                 f"{label}: misaligned offset or short stride")
        length = (self.count - 1) * self.stride + self.layout.size
        _require(offset + length <= view["byteLength"], f"{label}: range exceeds bufferView")
        start = view.get("byteOffset", 0) + offset
        self.data = memoryview(blob)[start:start + length]
        if self.component == 5126:
            # For interleaved data, skip other attributes and padding.
            values = (v for v, in struct.iter_unpack("<f", self.data)) if self.stride == self.layout.size else (
                v for row in self for v in row)
            _require(all(map(math.isfinite, values)), f"{label}: non-finite FLOAT")
        for name, reduce in (("min", min), ("max", max)):
            if name in acc:
                bound = self.layout.unpack(self.layout.pack(*acc[name]))
                # Reduce each column without materializing the accessor.
                actual = tuple(reduce(row[j] for row in self) for j in range(self.width))
                _require(bound == actual, f"{label}: {name} disagrees with binary data")

    def __iter__(self):
        if self.stride == self.layout.size:
            return self.layout.iter_unpack(self.data)
        return (self.layout.unpack_from(self.data, i * self.stride) for i in range(self.count))

    def expect(self, kind, component=5126, bounds=False):
        _require((self.kind, self.component) == (kind, component) and not self.normalized,
                 f"{self.label}: expected {kind}/{component}")
        if bounds:
            _require("min" in self.doc and "max" in self.doc, f"{self.label}: missing min/max")
        return self

    def vertex(self, count):
        _require(self.view.get("target", 34962) == 34962 and self.count == count
                 and not self.offset % 4 and not self.stride % 4 and self.component != 5125,
                 f"{self.label}: vertex target, count or alignment")


def _mesh(prim, accessors, materials, joint_count, stats):
    _require(prim.get("mode", 4) == 4, "expected TRIANGLES")
    attrs = {k: _ref(accessors, v, k) for k, v in prim["attributes"].items()}
    vertex_count = attrs["POSITION"].expect("VEC3", bounds=True).count
    stats["vertices"] += vertex_count
    for attr in attrs.values():
        attr.vertex(vertex_count)
    normals = attrs["NORMAL"].expect("VEC3")
    _require(all(abs(math.hypot(*v) - 1) <= 0.0005 for v in normals),
             f"{normals.label}: non-unit NORMAL")
    if "TANGENT" in attrs:
        tangents = attrs["TANGENT"].expect("VEC4")
        for normal, (x, y, z, sign) in zip(normals, tangents):
            _require(abs(math.hypot(x, y, z) - 1) <= 0.0005 and sign in (-1.0, 1.0)
                     and abs(x * normal[0] + y * normal[1] + z * normal[2]) <= 0.0005,
                     f"{tangents.label}: invalid TANGENT basis")
        stats["tangent_vertices"] += vertex_count
    for key, attr in attrs.items():
        if key.startswith("TEXCOORD_"):
            attr.expect("VEC2")
        if key.startswith("COLOR_"):
            attr.expect("VEC4")
            _require(all(min(v) >= 0 and max(v) <= 1 for v in attr), "COLOR outside [0,1]")
    if "material" in prim:
        mat = _ref(materials, prim["material"], "primitive.material")
        for group in (mat, mat.get("pbrMetallicRoughness", {})):
            for name, binding in group.items():
                if name.endswith("Texture"):
                    uv = binding.get("texCoord", 0)
                    _require(_integer(uv) and f"TEXCOORD_{uv}" in attrs, f"{name}: missing UV set")
    indices = _ref(accessors, prim["indices"], "indices")
    _require(indices.component in (5121, 5123, 5125) and indices.kind == "SCALAR"
             and not indices.normalized and indices.view.get("target", 34963) == 34963
             and "byteStride" not in indices.view and not indices.count % 3,
             f"{indices.label}: invalid TRIANGLES index format, target or count")
    limit = min(vertex_count, (1 << (indices.layout.size * 8)) - 1)
    _require(all(i < limit for i, in indices), f"{indices.label}: out-of-range or restart index")
    stats["indices"] += indices.count
    if joint_count or "JOINTS_0" in attrs or "WEIGHTS_0" in attrs:
        joints = attrs["JOINTS_0"]
        _require(joint_count and joints.component in (5121, 5123), "invalid JOINTS_0 or missing skin")
        joints.expect("VEC4", joints.component)
        weights = attrs["WEIGHTS_0"].expect("VEC4")
        for ids, ws in zip(joints, weights):
            _require(max(ids) < joint_count, "JOINTS_0 exceeds skin joint count")
            _require(min(ws) >= 0 and abs(sum(ws) - 1) <= 0.00001, "invalid WEIGHTS_0")
            active = [j for j, w in zip(ids, ws) if w]
            _require(len(set(active)) == len(active), "duplicate weighted joint")
            if any(j and not w for j, w in zip(ids, ws)):
                stats["unused_joint_vertices"] += 1


def _scene(doc, accessors, stats):
    nodes, meshes, skins = doc["nodes"], doc["meshes"], doc.get("skins", [])
    _ref(doc["scenes"], doc.get("scene", 0), "scene")
    for scene in doc["scenes"]:
        for root in scene.get("nodes", []):
            _ref(nodes, root, "scene.nodes")
    for skin in skins:
        joints = skin["joints"]
        _require(joints and len(set(joints)) == len(joints), "invalid skin.joints")
        for joint in joints:
            _ref(nodes, joint, "skin.joints")
        if "inverseBindMatrices" in skin:
            ibm = _ref(accessors, skin["inverseBindMatrices"], "inverseBindMatrices").expect("MAT4")
            _require(ibm.count >= len(joints), "not enough inverse bind matrices")
    counts = {}
    for node in nodes:
        for child in node.get("children", []):
            _ref(nodes, child, "node.children")
        if "rotation" in node:
            _require(len(node["rotation"]) == 4 and abs(math.hypot(*node["rotation"]) - 1) <= 0.0005,
                     "node rotation is not a unit quaternion")
        if "mesh" in node:
            _ref(meshes, node["mesh"], "node.mesh")
        if "skin" in node:
            n = len(_ref(skins, node["skin"], "node.skin")["joints"])
            counts[node["mesh"]] = min(n, counts.get(node["mesh"], n))
    for i, mesh in enumerate(meshes):
        _require(0 < len(mesh["primitives"]) <= 64, f"meshes[{i}] outside 1..64 surface budget")
        for prim in mesh["primitives"]:
            _mesh(prim, accessors, doc.get("materials", []), counts.get(i), stats)
    previous_targets = None
    for animation in doc.get("animations", []):
        stats["clips"] += 1
        targets = set()
        for channel in animation["channels"]:
            target = channel["target"]
            _ref(nodes, target["node"], "animation target")
            key = target["node"], target["path"]
            _require(key not in targets and key[1] in ("rotation", "translation", "scale"),
                     "duplicate or unsupported animation target")
            targets.add(key)
            s = _ref(animation["samplers"], channel["sampler"], "animation sampler")
            times = _ref(accessors, s["input"], "animation input").expect("SCALAR", bounds=True)
            values = _ref(accessors, s["output"], "animation output")
            _require(s.get("interpolation", "LINEAR") in ("LINEAR", "STEP") and times.count == values.count,
                     "animation interpolation or key count")
            previous = -1
            for t, in times:
                _require(t >= 0 and t > previous, f"{times.label}: animation times must increase")
                previous = t
            if key[1] == "rotation":
                anchor = nodes[key[0]].get("rotation", (0, 0, 0, 1))
                for q in values.expect("VEC4"):
                    _require(abs(math.hypot(*q) - 1) <= 0.0005, f"{values.label}: non-unit rotation")
                    _require(sum(a * b for a, b in zip(anchor, q)) >= -1e-6,
                             f"{values.label}: quaternion hemisphere discontinuity")
                    anchor = q
                stats["rotation_keys"] += values.count
            else:
                values.expect("VEC3")
        if skins and previous_targets is not None:
            _require(previous_targets == targets, "mismatched cross-clip skin channels")
        previous_targets = targets


def check_glb(path: Path, root: Path) -> Counter:
    """Return per-file counts, or raise on the first error in this export."""
    doc, blob = unpack_glb(path.read_bytes())
    _require(doc["asset"]["version"] == "2.0", "expected glTF 2.0")
    _require(len(doc["buffers"]) == 1 and blob, "expected one embedded buffer")
    for key, value in doc.items():
        if isinstance(value, list):
            _require(value, f"empty {key}")
    views = doc["bufferViews"]
    for i, view in enumerate(views):
        start, length = view.get("byteOffset", 0), view["byteLength"]
        _require(view["buffer"] == 0 and _integer(start) and _integer(length, 1)
                 and start + length <= len(blob) and view.get("target", 34962) in (34962, 34963),
                 f"bufferViews[{i}]: invalid buffer, range or target")
        if "byteStride" in view:
            stride = view["byteStride"]
            _require(_integer(stride, 4) and stride <= 252 and stride % 4 == 0,
                     f"bufferViews[{i}]: invalid byteStride")
    accessors = [_Accessor(i, acc, views, blob) for i, acc in enumerate(doc["accessors"])]
    stats = Counter(accessors=len(accessors), views=len(views))
    _scene(doc, accessors, stats)
    _textures(doc, blob, path.parent, root.resolve(), stats)
    return stats


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_root", type=Path)
    root = parser.parse_args(argv).output_root.resolve()
    paths = sorted(p for p in root.rglob("*") if p.suffix.lower() == ".glb" and p.is_file())
    if not paths:
        print(f"No GLB files under {root}", file=sys.stderr)
        return 2
    failed, totals = 0, Counter()
    for path in paths:
        try:
            totals.update(check_glb(path, root))
        except (OSError, ValueError, TypeError, KeyError, IndexError, AttributeError, OverflowError, struct.error) as exc:
            failed += 1
            print(f"FAIL {path.relative_to(root).as_posix()}: {exc}", file=sys.stderr)
    print(f"GLB files={len(paths)} failed={failed} passed={len(paths)-failed}",
          *(f"{k}={v}" for k, v in sorted(totals.items())))
    return int(bool(failed))


if __name__ == "__main__":
    sys.exit(main())
