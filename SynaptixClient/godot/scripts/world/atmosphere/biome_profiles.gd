extends RefCounted
## One row per catalog map: [class, noon elevation, noon azimuth, sun source, biome, default state].
## Sun source: F = fitted from the baked lightmap (R2 >= 0.3), H = hand value that needs review.
## Fitted noon elevations below 40 degrees are kept, because they match the baked shadows.

const SEALED: int = 0
const HYBRID: int = 1
const OUTDOOR: int = 2
const FIXED: int = 3

const MAPS: Dictionary[String, Array] = {
	"neutralBS1": [OUTDOOR, 63.0, 358.0, "F", "bellato", &"fair"],
	"neutralB": [OUTDOOR, 58.0, 358.0, "H", "bellato", &"fair"],
	"neutralBS2": [OUTDOOR, 59.0, 357.0, "F", "bellato", &"fair"],
	"neutralCS1": [OUTDOOR, 50.0, 357.0, "H", "cora", &"fair"],
	"neutralC": [OUTDOOR, 50.0, 4.0, "F", "cora", &"fair"],
	"neutralCS2": [OUTDOOR, 50.0, 0.0, "H", "cora", &"cloudy"],
	"neutralAS1": [OUTDOOR, 67.0, 4.0, "F", "accretia", &"fair"],
	"neutralA": [OUTDOOR, 64.0, 5.0, "F", "accretia", &"fair"],
	"neutralAS2": [OUTDOOR, 62.0, 2.0, "H", "accretia", &"overcast"],
	"Sette": [OUTDOOR, 60.0, 359.0, "H", "desert", &"clear"],
	"resources": [OUTDOOR, 65.0, 231.0, "F", "crag", &"cloudy"],
	"Platform01": [OUTDOOR, 37.0, 219.0, "F", "ether", &"clear"],
	"Platform02": [OUTDOOR, 37.0, 219.0, "F", "ether", &"clear"],
	"Platform03": [OUTDOOR, 37.0, 219.0, "F", "ether", &"clear"],
	"Platform04": [OUTDOOR, 37.0, 219.0, "F", "ether", &"clear"],
	"Cauldron01": [OUTDOOR, 48.0, 320.0, "H", "volcano", &"overcast"],
	"Cauldron_TowerA": [OUTDOOR, 31.0, 161.0, "F", "volcano", &"overcast"],
	"Cauldron_TowerB": [OUTDOOR, 31.0, 161.0, "F", "volcano", &"overcast"],
	"Cauldron_TowerC": [OUTDOOR, 31.0, 161.0, "F", "volcano", &"overcast"],
	"Elan": [OUTDOOR, 55.0, 330.0, "H", "elan", &"fair"],
	"Mountain_Beast": [OUTDOOR, 52.0, 342.0, "H", "highland", &"overcast"],
	"Exile_Land": [OUTDOOR, 50.0, 4.0, "F", "wasteland", &"cloudy"],
	"Wounded_Land": [OUTDOOR, 55.0, 317.0, "H", "wasteland", &"overcast"],
	"Forrest03A": [OUTDOOR, 73.0, 300.0, "F", "amber", &"mist"],
	"Forrest03B": [OUTDOOR, 73.0, 300.0, "F", "amber", &"mist"],
	"Forrest03C": [OUTDOOR, 73.0, 300.0, "F", "amber", &"mist"],
	"bastiellar_lotronA": [OUTDOOR, 55.0, 0.0, "H", "teal", &"mist"],
	"bastiellar_lotronB": [OUTDOOR, 55.0, 0.0, "H", "teal", &"mist"],
	"bastiellar_lotronC": [OUTDOOR, 55.0, 0.0, "H", "teal", &"mist"],
	"cora": [OUTDOOR, 50.0, 232.0, "H", "cora", &"fair"],
	"Cora2": [OUTDOOR, 52.0, 257.0, "H", "cora", &"fair"],
	"Dungeon04": [OUTDOOR, 50.0, 232.0, "H", "cora", &"fair"],
	"Dungeon01": [HYBRID, 36.0, 229.0, "F", "highland", &"overcast"],
	"Dungeon02": [FIXED, 36.0, 229.0, "F", "highland", &"overcast", 0.80],
	"Dungeon03": [HYBRID, 36.0, 229.0, "F", "highland", &"overcast"],
	"Dungeon05": [HYBRID, 36.0, 229.0, "F", "highland", &"overcast"],
	"Dungeon06": [HYBRID, 36.0, 229.0, "F", "highland", &"overcast"],
	"Etherfall": [FIXED, 60.0, 163.0, "H", "etherfall", &"etherfall", 0.665],
	"bellato": [FIXED, 55.0, 88.0, "F", "bellato", &"fair", 0.42],
	"accretia": [FIXED, 55.0, 226.0, "F", "accretia", &"fair", 0.58],
	"BellaGSP": [SEALED], "BellaGSD": [SEALED], "CoraGSP": [SEALED], "CoraGSD": [SEALED],
	"AccGSP": [SEALED], "AccGSD": [SEALED], "Transport01": [SEALED], "Feisil_Sectia": [SEALED],
	"Medicallab": [SEALED], "Medicallab2": [SEALED], "mustion_disel": [SEALED],
	"Dungeon00": [SEALED], "lobby": [SEALED],
}

## zenith tint, horizon tint, share of the stock fog colour, haze gain, cloud tint, night glow (linear RGB)
const BIOMES: Dictionary[String, Array] = {
	"bellato": ["#ffffff", "#ffffff", 0.25, 1.0, "#ffffff", Vector3.ZERO],
	"cora": ["#efe6ff", "#f4ecff", 0.35, 0.9, "#f8f2ff", Vector3.ZERO],
	"accretia": ["#fff2de", "#ffe6c4", 0.45, 1.8, "#fff3e2", Vector3.ZERO],
	"desert": ["#fff8ec", "#ffe9cb", 0.45, 1.7, "#fff6e8", Vector3.ZERO],
	"crag": ["#dfeaff", "#e6eeff", 0.35, 0.8, "#eef3ff", Vector3.ZERO],
	"ether": ["#9dbcff", "#d3e4ff", 0.30, 0.5, "#f2f7ff", Vector3.ZERO],
	"volcano": ["#c9a690", "#e6b08c", 0.55, 1.5, "#9a8074", Vector3(0.085, 0.024, 0.006)],
	"elan": ["#ffffff", "#ffffff", 0.25, 0.9, "#ffffff", Vector3.ZERO],
	"highland": ["#cdd6e0", "#d8dee6", 0.45, 1.6, "#dfe5ec", Vector3.ZERO],
	"wasteland": ["#e2d2c0", "#e8d2ba", 0.60, 2.2, "#dccfc2", Vector3.ZERO],
	"amber": ["#ffe2bb", "#ffcf93", 0.60, 2.4, "#ffe9cf", Vector3.ZERO],
	"teal": ["#c4f0e4", "#c9f2e6", 0.60, 2.0, "#e2f7f1", Vector3.ZERO],
	"etherfall": ["#c08aa0", "#ff6a5a", 0.60, 1.8, "#8f6470", Vector3(0.050, 0.008, 0.012)],
}

## aurora at night, sea of clouds below the map, orbital debris, meteors
const FEATURES: Dictionary[String, PackedFloat32Array] = {
	"ether": [0.75, 1.0, 1.0, 1.0],
	"cora": [0.45, 0.0, 0.0, 0.5],
	"elan": [0.0, 0.0, 0.0, 1.0],
	"desert": [0.0, 0.0, 0.0, 1.0],
	"crag": [0.0, 0.0, 0.0, 0.7],
	"volcano": [0.0, 0.0, 0.0, 2.0],
}

## Steam and mist colour, dust colour, glow at the foot of a vent.
const VENT_LOOKS: Dictionary[String, Array] = {
	"volcano": [Color(0.66, 0.58, 0.46), Color(0.42, 0.36, 0.32), 0.55],
	"crag": [Color(0.70, 0.72, 0.76), Color(0.60, 0.54, 0.47), 0.0],
	"desert": [Color(0.82, 0.78, 0.70), Color(0.86, 0.70, 0.48), 0.0],
	"wasteland": [Color(0.60, 0.56, 0.52), Color(0.62, 0.52, 0.42), 0.12],
}

static func get_vent_look(biome: String) -> Array:
	return VENT_LOOKS[biome] if VENT_LOOKS.has(biome) else [Color(0.80, 0.83, 0.86), Color(0.72, 0.62, 0.50), 0.0]

static func get_features(biome: String) -> PackedFloat32Array:
	return FEATURES[biome] if FEATURES.has(biome) else PackedFloat32Array([0.0, 0.0, 0.0, 0.3])

static func get_row(map_name: String) -> Array:
	if MAPS.has(map_name):
		return MAPS[map_name]
	for k: String in MAPS:
		if k.to_lower() == map_name.to_lower():
			return MAPS[k]
	return [SEALED]
