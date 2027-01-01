extends RefCounted
## The one table of name colours and marks, for the text over heads (`world_text.gd`) and the target block.
## A kind is never told by colour alone: it has a mark, or (NPC) only its role in capitals is shown.

const COLOURS: Dictionary = {
	"npc": Color("#8fe3a0"),
	"party": Color("#74bcff"),
	"own": Color("#f4f7ff"),
	"enemy": Color("#ff6464"),
	"neutral": Color("#ffeaa0"),
	"aggro": Color("#ff8a3d"),
	"gm": Color("#ffc83d"),
}
## Drawn before the name: diamond (party), cross (enemy), alert (attacking monster), star (GM).
const MARKS: Dictionary = {"party": "diamond", "enemy": "cross", "aggro": "alert", "gm": "star"}
const LEVEL_EASY: Color = Color("#a9b2c3")
const LEVEL_LOW: Color = Color("#86e08f")
const LEVEL_EVEN: Color = Color("#ffffff")
const LEVEL_HIGH: Color = Color("#ffb347")
const LEVEL_DEADLY: Color = Color("#ff5252")

## "npc", "neutral", "aggro", "party", "own", "enemy" or "gm", from the facts T7-4 puts on an actor.
static func kind_of(actor: Dictionary) -> String:
	match str(actor.get("kind", "")):
		"npc":
			return "npc"
		"monster":
			return "aggro" if bool(actor.get("aggro", false)) else "neutral"
		"player":
			if bool(actor.get("gm", false)):
				return "gm"
			if bool(actor.get("enemy", false)):
				return "enemy"
			return "party" if bool(actor.get("party", false)) else "own"
	return ""

static func colour(kind: String) -> Color:
	return COLOURS.get(kind, Color.WHITE)

## Monster level against the own level. The number itself stays; only its colour speaks.
static func level_colour(level: int, own_level: int) -> Color:
	var diff: int = level - own_level
	if diff <= -6:
		return LEVEL_EASY
	if diff <= -3:
		return LEVEL_LOW
	if diff <= 2:
		return LEVEL_EVEN
	return LEVEL_HIGH if diff <= 5 else LEVEL_DEADLY

## The mark as a polygon around the point `at`, `size` high.
static func draw_mark(on: CanvasItem, mark: String, at: Vector2, size: float, tint: Color) -> void:
	var r: float = size * 0.5
	var shape: PackedVector2Array = PackedVector2Array()
	match mark:
		"diamond":
			shape = PackedVector2Array([at + Vector2(0, -r), at + Vector2(r, 0), at + Vector2(0, r), at + Vector2(-r, 0)])
		"alert":
			shape = PackedVector2Array([at + Vector2(0, -r), at + Vector2(r, r), at + Vector2(-r, r)])
		"star":
			for i: int in range(10):
				shape.append(at + Vector2.from_angle(-PI * 0.5 + i * PI / 5.0) * (r if i % 2 == 0 else r * 0.45))
		"chevron":
			shape = PackedVector2Array([at + Vector2(-r, -r * 0.6), at + Vector2(0, r * 0.6), at + Vector2(r, -r * 0.6), at + Vector2(0, -r * 0.1)])
		"cross":
			var t: float = r * 0.35
			for p: Vector2 in [Vector2(-r, -r + t), Vector2(-r + t, -r), Vector2(0, -t), Vector2(r - t, -r), Vector2(r, -r + t),
					Vector2(t, 0), Vector2(r, r - t), Vector2(r - t, r), Vector2(0, t), Vector2(-r + t, r), Vector2(-r, r - t), Vector2(-t, 0)]:
				shape.append(at + p)
	if shape.size() < 3:
		return
	var edge: PackedVector2Array = shape.duplicate()
	edge.append(shape[0])
	on.draw_polyline(edge, Color(0.02, 0.03, 0.06, 0.9), 3.0, true)
	on.draw_colored_polygon(shape, tint)
