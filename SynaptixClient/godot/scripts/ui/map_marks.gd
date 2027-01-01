extends RefCounted
## One icon set for the radar and the large map (`assets/generated/ui_marks/`, drawn by `wave5/build/icons.py`).
## Kinds differ in shape, not only in colour.

const PATH: String = "res://assets/generated/ui_marks/atlas.res"
const CELL: int = 64
const COLS: int = 8
const IDS: Array[String] = ["self", "npc", "npc_bellato", "npc_cora", "npc_accretia", "leader_bellato", "leader_cora",
	"leader_accretia", "archon", "council", "monster", "aggro", "boss", "player", "enemy", "party", "guild", "afk",
	"gm", "portal", "animus", "tower", "chip", "quest"]
## The legend lists only what the client can really tell today. Drawn but not yet recognised kinds stay out.
const LEGEND: Array[Array] = [["self", "You"], ["npc", "NPC"], ["monster", "Monster (radar)"], ["aggro", "Attacking (radar)"],
	["player", "Player"], ["party", "Party member"], ["portal", "Portal"]]

## A test points it elsewhere.
static var path: String = PATH
static var _sheet: ImageTexture = null

static func sheet() -> Texture2D:
	if _sheet == null:
		var image: Image = load(path) as Image
		if image != null:
			image.generate_mipmaps()
			_sheet = ImageTexture.create_from_image(image)
	return _sheet

static func region(id: String) -> Rect2:
	var at: int = maxi(0, IDS.find(id))
	return Rect2(Vector2(at % COLS, floori(at / float(COLS))) * CELL, Vector2(CELL, CELL))

## The canvas item needs `TEXTURE_FILTER_LINEAR_WITH_MIPMAPS`, or small icons flicker.
static func draw(on: CanvasItem, id: String, at: Vector2, px: float) -> void:
	var tex: Texture2D = sheet()
	if tex != null:
		on.draw_texture_rect_region(tex, Rect2((at - Vector2(px, px) * 0.5).round(), Vector2(px, px)), region(id))

## Icon of an actor from the snapshot: `actor` is the nameplate's "rf_actor" meta, empty when there is none.
static func id_of(entry: Dictionary, party: Array) -> String:
	var actor: Dictionary = entry.get("actor", {})
	if bool(entry.get("is_monster", false)):
		if bool(actor.get("boss", false)):
			return "boss"
		return "aggro" if bool(actor.get("aggro", false)) else "monster"
	if str(actor.get("kind", "")) == "npc":
		var race: String = str(actor.get("race", ""))
		var rank: String = "leader_" if bool(actor.get("leader", false)) else "npc_"
		return rank + race if IDS.has(rank + race) else "npc"
	for flag: String in ["gm", "enemy", "afk"]:
		if bool(actor.get(flag, false)):
			return flag
	for member: Variant in party:
		if typeof(member) == TYPE_DICTIONARY and int((member as Dictionary).get("serial", -1)) == int(entry.get("serial", 0)):
			return "party"
	return "guild" if bool(actor.get("guild", false)) else "player"
