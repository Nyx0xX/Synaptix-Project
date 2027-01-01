extends RefCounted
## The equipment places of the character window, as one list. A new place (a pet, for example) is one new entry.
## `table` is the server item table. 0..7 are body parts and the part number is the table itself. 8..10 are worn
## in the seven jewel places (part 8..14): `nth` says which worn item of that table goes here. The mount is not in
## the server's lists (the Guard sends it on its own); `part` 15 is where [T7-4] is asked to put it.
## `at` is the column and row: accessories, armour, then the picture, then weapons, then ammunition.

const MOUNT_PART: int = 15
const SLOTS: Array[Dictionary] = [
	{"id": "helmet", "name": "Helmet", "group": "armour", "table": 4, "nth": 0, "at": Vector2(1, 0)},
	{"id": "upper", "name": "Upper armour", "group": "armour", "table": 0, "nth": 0, "at": Vector2(1, 1)},
	{"id": "lower", "name": "Lower armour", "group": "armour", "table": 1, "nth": 0, "at": Vector2(1, 2)},
	{"id": "gauntlet", "name": "Gloves", "group": "armour", "table": 2, "nth": 0, "at": Vector2(1, 3)},
	{"id": "shoe", "name": "Shoes", "group": "armour", "table": 3, "nth": 0, "at": Vector2(1, 4)},
	{"id": "weapon", "name": "Weapon", "group": "weapon", "table": 6, "nth": 0, "at": Vector2(2, 0)},
	{"id": "shield", "name": "Shield", "group": "weapon", "table": 5, "nth": 0, "at": Vector2(2, 1)},
	{"id": "cloak", "name": "Cloak or booster", "group": "weapon", "table": 7, "nth": 0, "at": Vector2(2, 2)},
	{"id": "mount", "name": "Mount", "group": "weapon", "table": -1, "nth": 0, "at": Vector2(2, 3)},
	{"id": "amulet1", "name": "Amulet", "group": "jewel", "table": 9, "nth": 0, "at": Vector2(0, 0)},
	{"id": "amulet2", "name": "Amulet", "group": "jewel", "table": 9, "nth": 1, "at": Vector2(0, 1)},
	{"id": "ring1", "name": "Ring", "group": "jewel", "table": 8, "nth": 0, "at": Vector2(0, 2)},
	{"id": "ring2", "name": "Ring", "group": "jewel", "table": 8, "nth": 1, "at": Vector2(0, 3)},
	{"id": "bullet1", "name": "Bullet", "group": "ammo", "table": 10, "nth": 0, "at": Vector2(3, 0)},
	{"id": "bullet2", "name": "Bullet", "group": "ammo", "table": 10, "nth": 1, "at": Vector2(3, 1)},
	{"id": "bullet3", "name": "Special bullet", "group": "ammo", "table": 10, "nth": 2, "at": Vector2(3, 2)},
]

## Line drawings of the empty places, 24 x 24.
const DRAW: Dictionary = {
	"helmet": "M5 13a7 7 0 0 1 14 0v5h-4v-5h-6v5H5z M12 6V3",
	"upper": "M8 4l4 3 4-3 4 3-2 4-2-1v10H8V10l-2 1-2-4z",
	"lower": "M7 4h10l1 16h-4l-2-10-2 10H6z M7 7h10",
	"gauntlet": "M8 21v-5l-3-5 2-1 2 3V5h2v6V4h2v7V5h2v6V7h2v9l-2 2v3z",
	"shoe": "M7 3h6v11l7 3v3H7z M7 17h6",
	"weapon": "M19 3h2v2L9 17l-2-2z M5 14l5 5 M7 17l-4 4",
	"shield": "M12 3l8 3v6c0 5-4 8-8 9-4-1-8-4-8-9V6z M12 7v10",
	"cloak": "M9 4h6l5 17-4-2-4 2-4-2-4 2z M9 4l3 4 3-4",
	"mount": "M8 21c0-5 1-7 3-9l-5 2-2-3 6-5 1-3 3 3c4 2 6 7 5 15z M11 8h.5",
	"amulet": "M5 3c0 6 3 9 7 9s7-3 7-9 M12 12l4 4-4 5-4-5z",
	"ring": "M12 9a6 6 0 1 0 .1 0z M9 6l3-3 3 3-3 3z",
	"bullet": "M9 21V9c0-3 1-5 3-6 2 1 3 3 3 6v12z M9 17h6",
	"bullet3": "M7 21V11c0-2 1-4 2.5-5 1.500 1 2.500 3 2.500 5v10z M7 17h5 M18 3l1.200 3 3 1.200-3 1.200-1.200 3-1.200-3-3-1.200 3-1.200z",
}

static var _art: Dictionary = {}

static func art(id: String) -> Texture2D:
	var key: String = id if DRAW.has(id) else id.rstrip("123")
	if not _art.has(key):
		var img: Image = Image.new()
		img.load_svg_from_string("<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24' viewBox='0 0 24 24' fill='none' stroke='#ffffff' stroke-width='1.6' stroke-linecap='round' stroke-linejoin='round'><path d='%s'/></svg>" % str(DRAW[key]), 4.0)
		img.generate_mipmaps()
		_art[key] = ImageTexture.create_from_image(img)
	return _art[key]

## Rows of the bullet table with an effect type (`m_strEffBulletType` in the server's `BulletItem.dat`, codes
## ibgld01 to ibgld05, "Purse Charger"). The client's data has no effect type, so the rows are written here.
const EFFECT_BULLETS: Array[int] = [391, 392, 393, 394, 482]
## Mounts count as table 7. First and last row of each block, as in the server's data: the "ikev" mounts of
## `CloakItem.dat`, and every row of `MountItem.dat` (codes "iv...").
const MOUNT_ROWS: Array[Vector2i] = [Vector2i(2040, 2070), Vector2i(2509, 2615)]

## A mount must never be sent as a cloak: every way to equip asks this first.
static func is_mount(table: int, row: int) -> bool:
	return table == 7 and MOUNT_ROWS.any(func(block: Vector2i) -> bool: return row >= block.x and row <= block.y)

## Worn bullets by place: two normal ones, then the special one. An effect bullet takes the special place. The
## server allows three of any kind, so whatever is left takes a free place: nothing worn may be invisible.
static func bullet_places(bullets: Array) -> Array:
	var places: Array = [{}, {}, {}]
	var rest: Array = []
	for item: Dictionary in bullets:
		if (places[2] as Dictionary).is_empty() and EFFECT_BULLETS.has(int(item["item_index"])):
			places[2] = item
		else:
			rest.append(item)
	for i: int in range(3):
		if (places[i] as Dictionary).is_empty() and not rest.is_empty():
			places[i] = rest.pop_front()
	return places

## The worn entry for each place id, from `ClientSession.equipment_items`. An empty place has no key.
static func worn(items: Array) -> Dictionary:
	var by_part: Array = items.duplicate()
	by_part.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["part"]) < int(b["part"]))
	var out: Dictionary = {}
	var of_table: Dictionary = {}
	for item: Dictionary in by_part:
		var table: int = -1 if int(item["part"]) == MOUNT_PART else int(item["table_code"])
		if not of_table.has(table):
			of_table[table] = []
		(of_table[table] as Array).append(item)
	if of_table.has(10):
		of_table[10] = bullet_places(of_table[10])
	for def: Dictionary in SLOTS:
		var list: Array = of_table.get(int(def["table"]), [])
		var nth: int = int(def["nth"])
		if nth < list.size() and not (list[nth] as Dictionary).is_empty():
			out[def["id"]] = list[nth]
	return out
