extends RefCounted
## Flattens ten pointed ends of the invisible wall outline in front of the hall gates of Crag Mine.
## Each end is side, tip, side. The tip line is laid straight between the outer ends of the two sides and the sides go, so the outline stays closed.
## SynaptixZoneServer makes the same change in crates/zs-world/src/wall_edits.rs. Change both or neither: the server pulls back a player who crosses a wall it still has.

const JOIN_M: float = 0.02

## [tip line, side at its start, side at its end]
const ENDS: Dictionary = {"resources": [
	[1711, 1710, 1712],   # p01b
	[4529, 4528, 4530],   # p01b
	[1692, 1691, 1693],   # p01c
	[4510, 4509, 4511],   # p01c
	[1578, 1577, 1579],   # p01d
	[4898, 4897, 4899],   # p01d
	[1560, 1559, 1561],   # p01e
	[4880, 4879, 4881],   # p01e
	[2096, 2095, 2097],   # p02b
	[4670, 4669, 4671],   # p02b
	[2115, 2114, 2116],   # p02d
	[4689, 4688, 4690],   # p02d
	[2001, 2000, 2002],   # p02f
	[4813, 4812, 4814],   # p02f
	[1981, 1980, 1982],   # p02g
	[4793, 4792, 4794],   # p02g
	[1322, 1321, 1323],   # p04a
	[5206, 5205, 5207],   # p04a
	[1938, 1937, 1939],   # p06c
	[3946, 3945, 3947],   # p06c
]}

## The lines to build. Returns the original list when a line is not where it is expected.
static func apply(map_name: String, lines: Array) -> Array:
	var ends: Array = ENDS.get(map_name, []) as Array
	if ends.is_empty():
		return lines
	var by_id: Dictionary = {}
	for line_v: Variant in lines:
		by_id[int((line_v as Dictionary)["id"])] = line_v
	var changed: Dictionary = {}
	for end_v: Variant in ends:
		var end: Array = end_v as Array
		var parts: Array[Dictionary] = []
		for id_v: Variant in end:
			if not by_id.has(int(id_v)):
				push_warning("[WallEdits] %s: line %d is missing, walls stay as they are" % [map_name, int(id_v)])
				return lines
			parts.append(by_id[int(id_v)] as Dictionary)
		var tip: Dictionary = parts[0].duplicate()
		var from: Array = _other_end(parts[1], tip["start_m"] as Array)
		var to: Array = _other_end(parts[2], tip["end_m"] as Array)
		if from.is_empty() or to.is_empty():
			push_warning("[WallEdits] %s: line %d does not join its neighbours, walls stay as they are" % [map_name, int(end[0])])
			return lines
		tip["start_m"] = from
		tip["end_m"] = to
		changed[int(end[0])] = tip
		changed[int(end[1])] = null
		changed[int(end[2])] = null
	var out: Array = []
	for line_v: Variant in lines:
		var id: int = int((line_v as Dictionary)["id"])
		if not changed.has(id):
			out.append(line_v)
		elif changed[id] != null:
			out.append(changed[id])
	return out


static func _other_end(line: Dictionary, joint: Array) -> Array:
	var a: Array = line["start_m"] as Array
	var b: Array = line["end_m"] as Array
	if _point(a).distance_to(_point(joint)) < JOIN_M:
		return b
	return a if _point(b).distance_to(_point(joint)) < JOIN_M else []


static func _point(v: Array) -> Vector3:
	return Vector3(float(v[0]), float(v[1]), float(v[2]))
