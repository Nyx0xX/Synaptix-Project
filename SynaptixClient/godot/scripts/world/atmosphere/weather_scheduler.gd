extends RefCounted
## Seeded weather and lightning timing. Pure maths on UTC time and a map seed, so every
## client (and later the server) works out the same weather without any messages.

const BLOCK_SEC: float = 720.0
const BLEND_SEC: float = 60.0
const STRIKE_SLOT_SEC: float = 8.0
## Strikes start in the first part of a slot, so two are never closer than this gap.
const STRIKE_WINDOW_SEC: float = 4.5

const POOLS: Dictionary[String, Dictionary] = {
	"bellato": {&"clear": 2.0, &"fair": 4.0, &"cloudy": 2.0, &"rain": 1.0},
	"cora": {&"fair": 4.0, &"cloudy": 2.0, &"mist": 1.0, &"rain": 1.0},
	"accretia": {&"fair": 4.0, &"overcast": 2.0, &"dust": 1.0},
	"desert": {&"clear": 4.0, &"dust": 1.5},
	"crag": {&"fair": 2.0, &"cloudy": 3.0, &"snow": 3.0, &"storm": 1.0},
	"ether": {&"clear": 4.0, &"ether": 2.0, &"thunder": 1.0},
	"volcano": {&"ash": 3.0, &"overcast": 2.0, &"storm": 1.0},
	"elan": {&"clear": 3.0, &"fair": 4.0, &"thunder": 1.0},
	"highland": {&"rain": 3.0, &"storm": 2.0, &"thunder": 2.0, &"mist": 2.0},
	"wasteland": {&"overcast": 3.0, &"dust": 2.0, &"storm": 1.0},
	"amber": {&"mist": 3.0, &"fair": 2.0},
	"teal": {&"mist": 3.0, &"fair": 2.0},
}

## FNV-1a over the lower-case map name. Written out so a server can repeat it exactly.
static func map_seed(map_name: String) -> int:
	var h: int = 2166136261
	for b: int in map_name.to_lower().to_utf8_buffer():
		h = ((h ^ b) * 16777619) & 0xFFFFFFFF
	return h

static func hash01(a: int, b: int) -> float:
	var x: int = (a ^ ((b * 2654435761) & 0xFFFFFFFF)) & 0xFFFFFFFF
	x = ((x ^ (x >> 16)) * 73244475) & 0xFFFFFFFF
	x = ((x ^ (x >> 16)) * 73244475) & 0xFFFFFFFF
	x = x ^ (x >> 16)
	return float(x) / 4294967296.0

static func block_index(unix_sec: float) -> int:
	return int(floorf(unix_sec / BLOCK_SEC))

## Returns [state id, intensity] for one 12-minute block. Empty when the biome has no pool.
static func pick(biome: String, seed_value: int, block: int) -> Array:
	if not POOLS.has(biome):
		return []
	var pool: Dictionary = POOLS[biome]
	var total: float = 0.0
	for id: StringName in pool:
		total += float(pool[id])
	var roll: float = hash01(seed_value, block) * total
	var chosen: StringName = &""
	for id: StringName in pool:
		chosen = id
		roll -= float(pool[id])
		if roll < 0.0:
			break
	return [chosen, lerpf(0.8, 1.0, hash01(seed_value + 1, block))]

## Lightning for one slot: empty, or [start second in slot, azimuth rad, distance km, shape seed, pulses].
static func strike(seed_value: int, slot: int, rate: float) -> Array:
	if hash01(seed_value + 11, slot) >= rate:
		return []
	var near: float = hash01(seed_value + 13, slot)
	return [
		hash01(seed_value + 12, slot) * STRIKE_WINDOW_SEC,
		hash01(seed_value + 14, slot) * TAU,
		lerpf(0.6, 6.0, near),
		hash01(seed_value + 15, slot) * 97.0,
		2 + int(hash01(seed_value + 16, slot) * 2.0),
	]

## Brightness of a strike, 0 to 1. Two or three pulses within 0.35 s, or one soft glow.
static func flash_level(age: float, pulses: int, soft: bool) -> float:
	if age < 0.0 or age > 1.2:
		return 0.0
	if soft:
		return 0.30 * smoothstep(0.0, 0.25, age) * (1.0 - smoothstep(0.35, 1.2, age))
	var level: float = 0.0
	for i: int in range(pulses):
		var t: float = age - float(i) * 0.14
		if t >= 0.0:
			level = maxf(level, exp(-t * 11.0) * (1.0 - 0.22 * float(i)))
	return level
