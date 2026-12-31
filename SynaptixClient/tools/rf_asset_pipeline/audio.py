"""Read-only AoP sound inventory. The original Snd tree is the playback bank.

No resampling, retagging, renaming or silent-file elimination. Paths in the
manifest are relative to Client. Untrusted script paths are lookup keys only.
"""
from __future__ import annotations

import base64
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path
import re
from struct import unpack_from


def _source(root: Path, path: Path, data: bytes) -> dict:
    return {"path": path.relative_to(root).as_posix(), "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest()}


def _b64(data: bytes) -> str:
    return base64.b64encode(data).decode("ascii")


def _wav(data: bytes) -> dict:
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not RIFF/WAVE")
    if unpack_from("<I", data, 4)[0] + 8 != len(data):
        raise ValueError("RIFF size mismatch")
    pos = 12
    parts = {}
    chunks = []
    loops = []
    while pos < len(data):
        if pos + 8 > len(data):
            raise ValueError("short chunk header")
        kind, size = unpack_from("<4sI", data, pos)
        pos += 8
        end = pos + size + (size & 1)
        if end > len(data):
            raise ValueError("short chunk payload/padding")
        chunks.append([kind.decode("latin1"), pos, size])
        if kind in (b"fmt ", b"data"):
            if kind in parts:
                raise ValueError("multiple fmt or data chunks")
            parts[kind] = memoryview(data)[pos:pos + size]
        if kind == b"smpl":
            if size < 36:
                raise ValueError("short sampler chunk")
            count = unpack_from("<I", data, pos + 28)[0]
            if 36 + 24 * count > size:
                raise ValueError("short sampler loops")
            for j in range(count):
                loops.append(list(unpack_from("<6I", data, pos + 36 + j * 24)))
        pos = end
    if len(parts.get(b"fmt ", b"")) < 16 or b"data" not in parts:
        raise ValueError("missing fmt/data")
    tag, channels, rate, speed, align, bits = unpack_from("<HHIIHH", parts[b"fmt "])
    samples = parts[b"data"]
    info = dict(chunks=chunks, smpl_loops=loops, format_tag=tag, channels=channels,
                sample_rate=rate, bits=bits, block_align=align,
                data_sha256=hashlib.sha256(samples).hexdigest())
    if tag != 1 or bits not in (8, 16) or channels not in (1, 2):
        return dict(info, status="unsupported", reason="outside PCM8/16 mono/stereo profile")
    if (not rate or align != channels * bits // 8 or speed != rate * align
            or not samples or len(samples) % align):
        raise ValueError("empty/misaligned PCM or inconsistent rate")
    # PCM8 is unsigned. Inspect the entire payload, never tags or just a prefix.
    offset = next(o for k, o, _ in chunks if k == "data")
    silent = data.count(b"\x80" if bits == 8 else b"\0", offset, offset + len(samples)) == len(samples)
    return dict(info, status="pcm", frames=len(samples) // align, silent=silent)


def _mp3(data: bytes) -> dict:
    """Conservative shipped profile: complete MPEG-1 Layer III frames, not a decoder."""
    start, end = 0, len(data)
    if data.startswith(b"ID3"):
        if len(data) < 10 or data[3] not in (2, 3, 4) or max(data[6:10]) >= 128:
            raise ValueError("invalid ID3v2 header")
        start = 10 + sum(data[9 - i] << (7 * i) for i in range(4))
        if data[3] == 4 and data[5] & 16:
            start += 10
    if end >= 128 and data[-128:-125] == b"TAG":
        end -= 128
    pos = start
    frames = 0
    profile = None
    rates = Counter()
    while pos < end:
        if end - pos < 4 or data[pos] != 255 or data[pos + 1] not in (250, 251):
            raise ValueError(f"expected MPEG-1 Layer III at {pos}")
        header = data[pos + 2]
        kbps = (0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0)[header >> 4]
        rate = (44100, 48000, 32000, 0)[(header >> 2) & 3]
        channels = 1 if data[pos + 3] >> 6 == 3 else 2
        if not kbps or not rate or profile not in (None, (rate, channels)):
            raise ValueError(f"unsupported MPEG profile at {pos}")
        profile = rate, channels
        rates[kbps] += 1
        pos += 144000 * kbps // rate + ((header >> 1) & 1)
        frames += 1
    if not frames or pos != end:
        raise ValueError("missing or incomplete MPEG frames")
    return dict(status="mp3_framed", sample_rate=rate, channels=channels,
                mpeg_frames=frames, frames=frames * 1152, first_frame=start,
                id3v1_bytes=len(data) - end, kbps_frames={str(k): v for k, v in rates.items()})


def _asset(root: Path, path: Path) -> dict:
    data = path.read_bytes()
    kind = path.suffix[1:].lower()
    item = dict(_source(root, path, data), kind=kind, silent=None)
    try:
        item.update((_wav if kind == "wav" else _mp3)(data))
    except ValueError as exc:
        item.update(status="unsupported", reason=str(exc))
    return item


def _attach_decode_evidence(assets: list[dict]) -> dict | None:
    # Optional offline probe bundled with this drop. Never carry a result over
    # to a different file revision, even when its relative name is identical.
    probe = Path(__file__).resolve().parents[2] / "evidence" / "audio_decode.json"
    if not probe.is_file():
        return None
    data = probe.read_bytes()
    results = json.loads(data)
    matches = {(t["path"], t["sha256"]): t for t in results["tracks"]}
    count = 0
    for item in assets:
        record = matches.get((item["path"], item["sha256"]))
        if item["status"] != "mp3_framed" or not record:
            continue
        item["decode"] = {k: record[k] for k in ("frames", "peak", "diagnostics")}
        item["silent"] = record["silent"]
        count += 1
    if not count:
        return None
    return dict(_source(probe.parent.parent, probe, data), matched=count,
                soundfile=results["soundfile"], libsndfile=results["libsndfile"])


def _resolve(raw: str, bank: dict, *, ebp=False) -> dict:
    key = raw.replace("\\", "/").lstrip("/")
    if key.startswith("./"):
        key = key[2:]
    if ebp:
        key = "Snd/" + key
    if not key.lower().startswith("snd/") or ".." in key.split("/"):
        return {"resolution": "invalid_path"}
    hits = bank.get(key.casefold(), [])
    if len(hits) != 1:
        return {"resolution": "ambiguous" if hits else "missing"}
    hit = hits[0]
    return {"path": hit["path"], "resolution": "exact" if key == hit["path"] else "casefold",
            "silent": hit["silent"], "status": hit["status"]}


def _script(root: Path, path: Path, bank: dict) -> dict:
    data = path.read_bytes()
    rows = []
    ids = Counter()
    offset = 0
    for line, raw in enumerate(data.splitlines(keepends=True), 1):
        start = offset
        offset += len(raw)
        text = raw.decode("cp949", "replace").partition(";")[0].strip()
        if not text or not text[0].isdigit():
            continue
        row = {"line": line, "offset": start, "bytes": len(raw), "resolution": "malformed"}
        rows.append(row)
        match = re.fullmatch(r"(0[xX][\da-fA-F]+|[0-9]+)(?:\s+(.*))?", text)
        if not match:
            continue
        token, tail = match.groups()
        number = int(token, 16 if token.lower().startswith("0x") else 10)
        row.update(id=number, token=token)
        ids[number] += 1
        sound = re.fullmatch(r"(.+?\.(?:wav|mp3))(?:\s+([+-]?[0-9]+))?(?:\s+/.*)?", tail or "", re.I)
        if sound:
            name, loop = sound.groups()
            row.update(raw_path=name, loop=None if loop is None else int(loop))
            row.update(_resolve(name, bank))
        else:
            row.update(resolution="non_audio" if tail else "missing_path", raw_path=tail)
    return dict(_source(root, path, data), raw_base64=_b64(data), rows=rows,
                duplicate_ids={str(i): n for i, n in ids.items() if n > 1},
                resolutions=dict(Counter(r["resolution"] for r in rows)))


def _numbers(tokens: list[str]) -> list[float]:
    try:
        values = list(map(float, tokens))
    except ValueError:
        return []
    return values if all(map(math.isfinite, values)) else []


def _ext(root: Path, path: Path, bgm: dict) -> dict:
    data = path.read_bytes()
    helpers = []
    lines = data.splitlines()
    for line, raw in enumerate(lines, 1):
        text = raw.decode("cp949", "replace").partition(";")[0].strip()
        if text.startswith("*"):
            helpers.append({"line": line, "header": text, "type": "other"})
            fields = text.split()[1:]
            if len(fields) == 6:
                helpers[-1]["bounds"] = _numbers(fields)
        elif helpers and text.lower() == "-node_tm":
            rows = [_numbers(r.decode("ascii", "replace").split()) for r in lines[line:line + 4]]
            if len(rows) == 4 and all(len(r) == 4 for r in rows):
                helpers[-1]["node_tm"] = rows
        elif helpers and text.lower() in ("-music", "-interior"):
            helpers[-1].update(type=text[1:].lower())
        elif helpers and re.fullmatch(r"-id\s+\d+", text, re.I):
            key = int(text.split()[1])
            helpers[-1].update(id=key, id_line=line, bgm_rows=bgm.get(key, []))
    return dict(_source(root, path, data), raw_base64=_b64(data), helpers=helpers)


def _ebp(root: Path, path: Path, bank: dict) -> dict:
    data = path.read_bytes()
    result = _source(root, path, data)
    if len(data) < 388 or unpack_from("<I", data)[0] != 20:
        return dict(result, error="not EBP v20")
    sizes = [unpack_from("<I", data, 8 + i * 8)[0] for i in range(48)]
    if 388 + sum(sizes) != len(data) or sizes[28] % 64 or sizes[29] % 56:
        return dict(result, error="bad EBP directory or sound stride")
    start = 388 + sum(sizes[:28])
    middle = start + sizes[28]
    end = middle + sizes[29]
    names = []
    for off in range(start, middle, 64):
        name = data[off:off + 64].split(b"\0", 1)[0].decode("cp949", "replace")
        names.append(dict(raw_path=name, offset=off, placements=0, **_resolve(name, bank, ebp=True)))
    indices = []
    for off in range(middle, end, 56):
        index = unpack_from("<H", data, off)[0]
        indices.append(index)
        if index < len(names):
            names[index]["placements"] += 1
    # Keep uninterpreted flags, coordinates and all string padding losslessly.
    return dict(result, names=names, names_offset=start, placements_offset=middle,
                names_base64=_b64(data[start:middle]), placements_base64=_b64(data[middle:end]),
                placement_name_indices=indices, invalid_indices=sum(i >= len(names) for i in indices))


def export_audio(client_root: Path, out_dir: Path) -> dict:
    """Write audio_manifest.json. No conversion needed for the shipped profiles."""
    root = Path(client_root).resolve()
    out = Path(out_dir).resolve()
    snd = root / "Snd"
    if not snd.is_dir():
        raise FileNotFoundError(snd)
    if root == out or root in out.parents:
        raise ValueError("audio output must be outside Client")
    files = sorted((p for p in snd.rglob("*") if p.is_file()), key=Path.as_posix)
    assets = [_asset(root, p) for p in files if p.suffix.lower() in (".wav", ".mp3")]
    probe = _attach_decode_evidence(assets)
    bank = defaultdict(list)
    for asset in assets:
        bank[asset["path"].casefold()].append(asset)
    tables = {p.name.lower(): _script(root, p, bank) for p in files
              if p.parent == snd and p.name.lower() in ("wavelist.spt", "bgmlist.spt")}
    bgm = defaultdict(list)
    for row in tables.get("bgmlist.spt", {}).get("rows", []):
        if "id" in row:
            bgm[row["id"]].append(row["line"])
    maps = sorted((root / "Map").rglob("*"), key=Path.as_posix)
    ext = [_ext(root, p, bgm) for p in maps if p.name.lower().endswith("ext.spt") and p.is_file()]
    ebp = [_ebp(root, p, bank) for p in maps if p.suffix.lower() == ".ebp" and p.is_file()]
    summary = dict(files=len(assets), bytes=sum(a["bytes"] for a in assets),
                   formats=dict(Counter(a["kind"] for a in assets)),
                   status=dict(Counter(a["status"] for a in assets)),
                   silent=sum(a["silent"] is True for a in assets),
                   silence_unknown=sum(a["silent"] is None for a in assets),
                   decoder_flagged=sum(bool(a.get("decode", {}).get("diagnostics")) for a in assets),
                   unique_sha256=len({a["sha256"] for a in assets}),
                   tables={k: len(v["rows"]) for k, v in tables.items()},
                   ext_files=len(ext), ebp_files=len(ebp),
                   ebp_errors=sum("error" in e for e in ebp),
                   excluded_extensions=dict(Counter(p.suffix.lower() for p in files
                                                     if p.suffix.lower() not in (".mp3", ".wav", ".spt"))))
    manifest = dict(schema="rf.audio/1", mode="reference_original_client", summary=summary,
                    decode_evidence=probe, assets=assets, tables=tables, map_ext=ext, map_ebp=ebp)
    out.mkdir(parents=True, exist_ok=True)
    target = out / "audio_manifest.json"
    if target.is_symlink():
        raise ValueError("refusing linked audio manifest")
    with target.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump(manifest, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write("\n")
    return manifest
