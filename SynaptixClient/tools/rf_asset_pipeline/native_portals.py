"""Native RF Online 4.15 Portal & Arrival Spawn Coordinate Parser and Graph Builder.

Reads authoritative server map scripts from:
  RFO_AoP_415/Server/Zoneserver/RF_Bin/Map/<map>/<map>-[PORTAL].txt
  RFO_AoP_415/Server/Zoneserver/RF_Bin/Map/<map>/<map>.spt

Falls back to Client/Map/<map>/<map>_dummy.spt strictly tagged with
``"source": "client_fallback"`` only when the server .spt is absent.

All joins between -[PORTAL].txt and .spt [HelperObjectBegin] entries are
performed by exact lowercase ``dm_code`` (never by array index).
Coordinate conversion (RF LHS -> Godot RHS, 0.1 m/unit):
  (rx, ry, rz) -> (rx * 0.1, ry * 0.1, -rz * 0.1)
"""

from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Any

from .protected import is_protected

RF_TO_GODOT_SCALE: float = 0.1


def _default_server_map_root(client_root: Path) -> Path:
    """Resolve RFO_AoP_415/Server/Zoneserver/RF_Bin/Map relative to client_root."""
    # client_root is typically .../RFO_AoP_415/Client
    return client_root.parent / "Server" / "Zoneserver" / "RF_Bin" / "Map"


def _find_ci_dir(root: Path, name: str) -> Path | None:
    """Case-insensitive directory lookup using pathlib (no glob bracket bugs)."""
    if not root or not root.exists():
        return None
    target = name.lower()
    for entry in root.iterdir():
        if entry.is_dir() and entry.name.lower() == target:
            return entry
    return None


def _find_ci_file(directory: Path | None, filename: str) -> Path | None:
    """Case-insensitive file lookup using pathlib (safe for brackets like -[PORTAL].txt)."""
    if not directory or not directory.exists():
        return None
    target = filename.lower()
    for entry in directory.iterdir():
        if entry.is_file() and entry.name.lower() == target:
            return entry
    return None


def rf_to_godot_pos(rx: float, ry: float, rz: float) -> list[float]:
    """Convert RF 4.15 LHS coordinates to Godot RHS meters (0.1x scale, Z negated)."""
    return [
        round(rx * RF_TO_GODOT_SCALE, 3),
        round(ry * RF_TO_GODOT_SCALE, 3),
        round(-rz * RF_TO_GODOT_SCALE, 3),
    ]


def rf_forward_to_godot_yaw_deg(r2x: float, r2z: float) -> float:
    """Convert RF row-2 forward vector (x, z) into Godot Y-up yaw in degrees.

    In Godot, -Z is forward (yaw 0 deg). RF forward (r2x, r2z) maps to
    Godot horizontal forward (fx = r2x, fz = -r2z).
    """
    fx = float(r2x)
    fz = -float(r2z)
    if abs(fx) + abs(fz) <= 1e-6:
        return 0.0
    return round(math.degrees(math.atan2(-fx, -fz)), 2)


def parse_spt_helpers(spt_path: Path | None) -> dict[str, dict[str, Any]]:
    """Parse [HelperObjectBegin]...[HelperObjectEnd] from an RF .spt file.

    Returns a dict keyed by lowercase ``dm_code``.
    """
    helpers: dict[str, dict[str, Any]] = {}
    if not spt_path or not spt_path.exists():
        return helpers

    text = spt_path.read_text(encoding="cp949", errors="replace")
    lines = text.splitlines()
    in_section = False
    cur_code: str | None = None
    cur_bb: list[float] | None = None
    i = 0
    n = len(lines)
    while i < n:
        stripped = lines[i].strip()
        low = stripped.lower()
        if low == "[helperobjectbegin]":
            in_section = True
            cur_code = None
            i += 1
            continue
        if low == "[helperobjectend]":
            in_section = False
            cur_code = None
            i += 1
            continue
        if in_section:
            if stripped.startswith("*"):
                parts = stripped.split()
                cur_code = parts[0][1:].strip()
                cur_bb = None
                if len(parts) >= 7:
                    try:
                        cur_bb = [float(x) for x in parts[1:7]]
                    except ValueError:
                        cur_bb = None
            elif low.startswith("-node_tm") and cur_code:
                rows: list[list[float]] = []
                j = i + 1
                while j < n and len(rows) < 4:
                    rs = lines[j].strip()
                    if rs:
                        rparts = rs.split()
                        if len(rparts) >= 4:
                            try:
                                rows.append([
                                    float(rparts[0]),
                                    float(rparts[1]),
                                    float(rparts[2]),
                                    float(rparts[3]),
                                ])
                            except ValueError:
                                break
                    j += 1
                if len(rows) == 4:
                    rx, ry, rz = rows[3][0], rows[3][1], rows[3][2]
                    yaw_deg = rf_forward_to_godot_yaw_deg(rows[2][0], rows[2][2])
                    key = cur_code.lower()
                    helpers[key] = {
                        "dm_code": cur_code,
                        "pos_rf": [round(rx, 3), round(ry, 3), round(rz, 3)],
                        "pos_godot": rf_to_godot_pos(rx, ry, rz),
                        "yaw_deg": yaw_deg,
                        "bb_rf": cur_bb,
                    }
                    i = j - 1
        i += 1
    return helpers


def parse_portal_txt(txt_path: Path | None) -> list[dict[str, Any]]:
    """Parse <map>-[PORTAL].txt tab-separated portal definition rows."""
    rows: list[dict[str, Any]] = []
    if not txt_path or not txt_path.exists():
        return rows

    text = txt_path.read_text(encoding="cp949", errors="replace")
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("[") or stripped.startswith("//"):
            continue
        parts = stripped.split("\t")
        if len(parts) < 4:
            parts = stripped.split()
        if len(parts) < 4:
            continue

        dm_code = parts[0].strip()
        low = dm_code.lower()
        if low in ("dm_code", "code", "portal_code") or dm_code.startswith("더미"):
            continue
        if not (low.startswith("dp") or low.startswith("start") or low.startswith("bind")):
            continue

        def _col(idx: int, default: str = "") -> str:
            return parts[idx].strip() if idx < len(parts) else default

        def _int(idx: int, default: int = 0) -> int:
            raw = _col(idx, "")
            if not raw:
                return default
            try:
                return int(raw)
            except ValueError:
                return default

        rows.append({
            "dm_code": dm_code,
            "link_map": _col(1, "0"),
            "link_dm": _col(2, "0"),
            "active_map": _int(3, 0),
            "need_con_check": _int(4, 0),
            "min_level": _int(5, 0),
            "max_level": _int(6, 0),
            "need_item": _col(7, "0"),
            "need_item_count": _int(8, 0),
            "dummy_type": _int(13, 0),
            "use_race": _col(14, "11111"),
        })
    return rows


def _humanize_dm_code(dm_code: str) -> str:
    """Turn a raw RF dummy code like dpgoto_bellato_HQ into a readable label."""
    s = dm_code
    for prefix in ("dpgoto_", "dpfrom_", "dp_"):
        if s.lower().startswith(prefix):
            s = s[len(prefix):]
            break
    s = s.replace("_", " ").strip()
    return s.title() if s else dm_code


def _pick_default_spawn(
    arrivals: list[dict[str, Any]],
    helpers: dict[str, dict[str, Any]],
) -> tuple[list[float] | None, str]:
    """Select the best authoritative default spawn point for a map."""
    # Priority 1: explicit bind / start / respawn helper in .spt
    for key in sorted(helpers.keys()):
        if any(tok in key for tok in ("start", "bind", "respawn", "town_spawn")):
            h = helpers[key]
            return list(h["pos_godot"]), str(h["dm_code"])

    # Priority 2: dpfrom_town or HQ arrival
    for arr in arrivals:
        low = str(arr.get("dm_code", "")).lower()
        if "town" in low or "hq" in low or "camp" in low:
            return list(arr["pos_godot"]), str(arr["dm_code"])

    # Priority 3: first resolved arrival
    if arrivals:
        first = arrivals[0]
        return list(first["pos_godot"]), str(first["dm_code"])

    # Priority 4: any dpfrom_ helper in .spt
    for key in sorted(helpers.keys()):
        if key.startswith("dpfrom_"):
            h = helpers[key]
            return list(h["pos_godot"]), str(h["dm_code"])

    return None, ""


def build_map_native_portal_payload(
    client_root: Path,
    map_name: str,
    server_map_root: Path | None = None,
) -> dict[str, Any]:
    """Build native portal, arrival, and default-spawn metadata for a single map."""
    srv_root = server_map_root or _default_server_map_root(client_root)
    sdir = _find_ci_dir(srv_root, map_name)
    ptxt = _find_ci_file(sdir, f"{map_name}-[PORTAL].txt") if sdir else None
    sspt = _find_ci_file(sdir, f"{map_name}.spt") if sdir else None

    cdir = _find_ci_dir(client_root / "Map", map_name)
    cspt = _find_ci_file(cdir, f"{map_name}_dummy.spt") if cdir else None

    helpers = parse_spt_helpers(sspt)
    source = "server_spt" if helpers else "none"
    if not helpers and cspt:
        helpers = parse_spt_helpers(cspt)
        if helpers:
            source = "client_fallback"

    prows = parse_portal_txt(ptxt)

    portals: list[dict[str, Any]] = []
    arrivals: list[dict[str, Any]] = []
    arrival_by_key: dict[str, dict[str, Any]] = {}
    unresolved: list[str] = []

    for row in prows:
        dm_code = str(row["dm_code"])
        key = dm_code.lower()
        h = helpers.get(key)
        if h is None:
            unresolved.append(dm_code)
            continue

        link_map = str(row["link_map"])
        link_dm = str(row["link_dm"])
        is_outgoing = key.startswith("dpgoto_") or (
            int(row["dummy_type"]) == 1 and link_map not in ("", "0")
        )

        if is_outgoing:
            portals.append({
                "dm_code": dm_code,
                "label": _humanize_dm_code(dm_code),
                "target_map": link_map,
                "link_dm": link_dm,
                "min_level": int(row["min_level"]),
                "max_level": int(row["max_level"]),
                "need_item": "" if row["need_item"] == "0" else str(row["need_item"]),
                "need_item_count": int(row["need_item_count"]),
                "use_race": str(row["use_race"]),
                "pos_godot": list(h["pos_godot"]),
                "pos_rf": list(h["pos_rf"]),
                "yaw_deg": float(h["yaw_deg"]),
                "source": source,
            })
        else:
            rec = {
                "dm_code": dm_code,
                "label": _humanize_dm_code(dm_code),
                "source_maps": [],
                "pos_godot": list(h["pos_godot"]),
                "pos_rf": list(h["pos_rf"]),
                "yaw_deg": float(h["yaw_deg"]),
                "source": source,
            }
            arrivals.append(rec)
            arrival_by_key[key] = rec

    # Include any dpfrom_* helpers present in .spt that were not listed in -[PORTAL].txt
    for key in sorted(helpers.keys()):
        if key.startswith("dpfrom_") and key not in arrival_by_key:
            h = helpers[key]
            rec = {
                "dm_code": str(h["dm_code"]),
                "label": _humanize_dm_code(str(h["dm_code"])),
                "source_maps": [],
                "pos_godot": list(h["pos_godot"]),
                "pos_rf": list(h["pos_rf"]),
                "yaw_deg": float(h["yaw_deg"]),
                "source": source,
            }
            arrivals.append(rec)
            arrival_by_key[key] = rec

    default_spawn_godot, default_spawn_code = _pick_default_spawn(arrivals, helpers)

    return {
        "map_name": map_name,
        "portal_source": source,
        "has_portal_txt": bool(ptxt),
        "has_server_spt": bool(sspt),
        "portals": portals,
        "arrivals": arrivals,
        "default_spawn_godot": default_spawn_godot,
        "default_spawn_code": default_spawn_code,
        "unresolved_dm_codes": unresolved,
    }


def export_native_portals_all(
    client_root: Path,
    out_dir: Path,
    server_map_root: Path | None = None,
) -> dict[str, Any]:
    """Patch all existing <map>_environment.json files with native portals/arrivals
    and write ``<out_dir>/maps/portal_graph.json``.

    Preserves exact NTFS filename casing of existing environment JSON files and
    does NOT re-export any BSP .glb geometry.
    """
    maps_dir = out_dir / "maps"
    if not maps_dir.exists():
        raise FileNotFoundError(f"Generated maps directory not found: {maps_dir}")

    env_files = sorted(maps_dir.glob("*_environment.json"), key=lambda p: p.name.lower())
    canonical_by_lower: dict[str, str] = {}
    env_path_by_map: dict[str, Path] = {}
    payloads: dict[str, dict[str, Any]] = {}

    for ef in env_files:
        map_name = ef.name[: -len("_environment.json")]
        canonical_by_lower[map_name.lower()] = map_name
        env_path_by_map[map_name] = ef
        payloads[map_name] = build_map_native_portal_payload(
            client_root, map_name, server_map_root=server_map_root
        )

    # Reverse-index source_maps on every target map's arrival entries
    broken_links: list[dict[str, str]] = []
    for src_map, data in payloads.items():
        for portal in data["portals"]:
            raw_target = str(portal.get("target_map", ""))
            link_dm = str(portal.get("link_dm", ""))
            canon_target = canonical_by_lower.get(raw_target.lower())
            if canon_target is None:
                broken_links.append({
                    "from_map": src_map,
                    "dm_code": str(portal["dm_code"]),
                    "target_map": raw_target,
                    "link_dm": link_dm,
                    "reason": "target_map_not_generated",
                })
                continue

            # Normalize target_map to the exact generated map casing while preserving raw if needed
            portal["target_map"] = canon_target
            target_arrivals = payloads[canon_target]["arrivals"]
            matched_arrival = next(
                (a for a in target_arrivals if str(a["dm_code"]).lower() == link_dm.lower()),
                None,
            )
            if matched_arrival is not None:
                if src_map not in matched_arrival["source_maps"]:
                    matched_arrival["source_maps"].append(src_map)
            else:
                broken_links.append({
                    "from_map": src_map,
                    "dm_code": str(portal["dm_code"]),
                    "target_map": canon_target,
                    "link_dm": link_dm,
                    "reason": "link_dm_missing_in_target",
                })

    # Patch each <map>_environment.json in-place preserving all other fields.
    # A protected sidecar is left as it is; its portals are still listed in portal_graph.json.
    total_portals = 0
    total_arrivals = 0
    graph_maps: dict[str, Any] = {}

    for map_name, ef in env_path_by_map.items():
        env_doc = json.loads(ef.read_text(encoding="utf-8"))
        pdata = payloads[map_name]
        env_doc["portals"] = pdata["portals"]
        env_doc["arrivals"] = pdata["arrivals"]
        env_doc["portal_source"] = pdata["portal_source"]
        if pdata["default_spawn_godot"] is not None:
            env_doc["default_spawn_godot"] = pdata["default_spawn_godot"]
            env_doc["default_spawn_code"] = pdata["default_spawn_code"]
        else:
            env_doc.pop("default_spawn_godot", None)
            env_doc.pop("default_spawn_code", None)

        if is_protected(ef):
            print(f"[SKIP] Protected remaster file left unchanged: {ef.name}")
        else:
            ef.write_text(
                json.dumps(env_doc, allow_nan=False, separators=(",", ":")),
                encoding="utf-8",
            )

        total_portals += len(pdata["portals"])
        total_arrivals += len(pdata["arrivals"])
        graph_maps[map_name] = {
            "portal_source": pdata["portal_source"],
            "portal_count": len(pdata["portals"]),
            "arrival_count": len(pdata["arrivals"]),
            "default_spawn_code": pdata["default_spawn_code"],
            "default_spawn_godot": pdata["default_spawn_godot"],
            "portals": pdata["portals"],
            "arrivals": pdata["arrivals"],
            "unresolved_dm_codes": pdata["unresolved_dm_codes"],
        }

    graph_doc = {
        "schema_version": 1,
        "map_count": len(env_files),
        "total_portals": total_portals,
        "total_arrivals": total_arrivals,
        "broken_links": broken_links,
        "maps": graph_maps,
    }
    graph_path = maps_dir / "portal_graph.json"
    graph_path.write_text(
        json.dumps(graph_doc, indent=2, allow_nan=False),
        encoding="utf-8",
    )
    return graph_doc
