extends RefCounted
## Tuning data: light by sun elevation, cloud states, quality tiers.

## [elevation, key energy, key colour, ambient energy, exposure, baked daylight weight, sky gain]
const LIGHT_KEYS: Array[Array] = [
	[-18.0, 0.00, "#a9c1ff", 0.62, 1.42, 0.00, 1.0],
	[-8.0, 0.00, "#a9c1ff", 0.62, 1.38, 0.08, 1.0],
	[-4.0, 0.00, "#ff8f52", 0.68, 1.30, 0.25, 1.0],
	[0.0, 0.30, "#ff8f52", 0.78, 1.22, 0.55, 1.0],
	[6.0, 1.15, "#ffc48a", 0.92, 1.13, 0.85, 1.0],
	[20.0, 1.55, "#ffe9c9", 1.02, 1.08, 1.00, 1.0],
	[45.0, 1.66, "#fff7ea", 1.05, 1.05, 1.00, 1.0],
]

const MOON_COLOR: Color = Color("#a9c1ff")
const GIANT_COLOR: Color = Color("#c9b7a4")
const MOON_ENERGY: float = 0.34
const GIANT_ENERGY: float = 0.24

## coverage, density, cirrus, haze, key light share, wind m/s,
## rain, snow, dust, ash, lightning chance per slot, extra darkness, fog distance factor,
## blood sky, eclipse, aurora, opening in the clouds around the sun
const STATES: Dictionary[StringName, PackedFloat32Array] = {
	&"clear": [0.12, 0.75, 0.25, 0.9, 1.00, 5.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0],
	&"fair": [0.36, 0.95, 0.35, 1.0, 1.00, 7.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0],
	&"cloudy": [0.60, 1.10, 0.45, 1.2, 0.86, 9.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0],
	&"overcast": [0.96, 1.30, 0.30, 1.6, 0.34, 9.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0],
	&"mist": [0.55, 0.70, 0.30, 2.8, 0.55, 2.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.8, 0.0, 0.0, 0.0, 0.0],
	&"rain": [1.14, 1.30, 0.20, 1.9, 0.30, 10.0, 0.7, 0.0, 0.0, 0.0, 0.0, 0.15, 0.75, 0.0, 0.0, 0.0, 0.0],
	&"storm": [1.20, 1.60, 0.10, 2.2, 0.20, 17.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.45, 0.55, 0.0, 0.0, 0.0, 0.0],
	&"thunder": [1.20, 1.60, 0.10, 2.0, 0.20, 15.0, 0.9, 0.0, 0.0, 0.0, 0.75, 0.50, 0.60, 0.0, 0.0, 0.0, 0.0],
	&"snow": [1.12, 1.00, 0.20, 1.8, 0.42, 6.0, 0.0, 0.8, 0.0, 0.0, 0.0, -0.35, 0.60, 0.0, 0.0, 0.0, 0.0],
	&"dust": [0.30, 0.70, 0.30, 2.6, 0.50, 16.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.30, 0.0, 0.0, 0.0, 0.0],
	&"ash": [1.12, 1.40, 0.00, 1.8, 0.28, 5.0, 0.0, 0.0, 0.0, 0.9, 0.0, 0.20, 0.65, 0.0, 0.0, 0.0, 0.0],
	&"ether": [0.26, 0.70, 0.30, 0.7, 1.00, 6.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0],
	&"etherfall": [0.62, 1.10, 0.20, 1.6, 0.60, 6.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.9, 0.45, 1.0, 0.0, 0.9],
	&"omen": [1.14, 1.30, 0.10, 2.0, 0.32, 15.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.20, 0.80, 0.22, 0.0, 0.0, 0.0],
	&"blood": [1.20, 1.50, 0.00, 2.2, 0.32, 13.0, 0.0, 0.0, 0.0, 0.45, 0.25, 0.10, 0.65, 1.0, 0.0, 0.0, 0.0],
	&"climax": [1.20, 1.60, 0.00, 2.0, 0.30, 16.0, 0.0, 0.0, 0.0, 0.60, 0.60, 0.10, 0.62, 1.0, 1.0, 0.0, 1.0],
	&"aftermath": [1.16, 1.20, 0.00, 1.6, 0.85, 5.0, 0.0, 0.0, 0.0, 0.18, 0.0, -0.20, 0.85, 0.04, 0.0, 0.0, 1.0],
}

enum W { COVERAGE, DENSITY, CIRRUS, HAZE, LIGHT, WIND, RAIN, SNOW, DUST, ASH, STRIKES, DARK, FOG, BLOOD, ECLIPSE, AURORA, GAP }

const DECK_TINT: Vector3 = Vector3(0.96, 1.0, 1.10)
const DUST_TINT: Vector3 = Vector3(1.10, 0.75, 0.42)
const ASH_TINT: Vector3 = Vector3(1.05, 0.66, 0.46)
const BLOOD_TINT: Vector3 = Vector3(2.30, 0.27, 0.12)
const ECLIPSE_GLOW: Vector3 = Vector3(0.200, 0.046, 0.018)

## Chip War phases 0 to 4: weather state and seconds to blend into it. Only the war may use these states.
const WAR_STATES: Array[StringName] = [&"", &"omen", &"blood", &"climax", &"aftermath"]
const WAR_BLEND: PackedFloat32Array = [75.0, 18.0, 16.0, 14.0, 12.0]
const WAR_MAPS: Array[String] = ["resources"]
## The sky glides to this hour behind the omen clouds, so the eclipse is always in view.
const WAR_DAY_FRACTION: float = 0.655
const WAR_AFTERMATH_SEC: float = 75.0
## F5 rehearsal: phase by seconds since the start. After the last row it stays in phase 2.
const WAR_REHEARSAL: Array[Vector2] = [Vector2(0.0, 1.0), Vector2(25.0, 2.0), Vector2(85.0, 3.0), Vector2(155.0, 2.0)]
## Light after the war by winner: none, Bellato, Cora, Accretia.
const WAR_WINNER: Array[Color] = [Color("#ffd9a0"), Color("#ffcf6a"), Color("#c9a2ff"), Color("#ff8a5c")]

const WET_SEC: float = 40.0
const DRY_SEC: float = 180.0
const SNOW_SETTLE_SEC: float = 150.0
const SNOW_MELT_SEC: float = 240.0

## Rain drops, splashes and roof rays by tier.
const DROP_SHARE: PackedFloat32Array = [0.25, 0.45, 0.70, 1.0, 1.0]
const SPLASH_SHARE: PackedFloat32Array = [0.0, 0.35, 0.70, 1.0, 1.0]
const ROOF_RAYS: PackedInt32Array = [6, 8, 12, 12, 12]
const PUDDLES: PackedFloat32Array = [0.0, 0.0, 0.7, 1.0, 1.0]
## Steam, mist and dust near the camera: small sheets up to HIGH, real fog volumes from ULTRA on.
const FOG_VENTS: PackedInt32Array = [0, 4, 8, 12, 16]

## process mode is INCREMENTAL on every tier (REALTIME cost 2.5x more in the probe).
const TIERS: Array[Dictionary] = [
	{"radiance": 64, "steps": 14, "aurora": 5, "light_steps": 2, "half": false, "stars": 0.5, "shadow": 0.0, "volumetric": 0},
	{"radiance": 64, "steps": 16, "aurora": 6, "light_steps": 2, "half": false, "stars": 0.8, "shadow": 1.0, "volumetric": 0},
	{"radiance": 128, "steps": 18, "aurora": 8, "light_steps": 2, "half": false, "stars": 1.0, "shadow": 1.0, "volumetric": 0},
	{"radiance": 256, "steps": 40, "aurora": 18, "light_steps": 5, "half": true, "stars": 1.0, "shadow": 1.0, "volumetric": 64},
	{"radiance": 256, "steps": 64, "aurora": 28, "light_steps": 6, "half": true, "stars": 1.0, "shadow": 1.0, "volumetric": 128},
]

static func sample_light(elevation: float) -> Dictionary:
	var a: Array = LIGHT_KEYS[0]
	var b: Array = LIGHT_KEYS[LIGHT_KEYS.size() - 1]
	for i: int in range(LIGHT_KEYS.size() - 1):
		if elevation >= float(LIGHT_KEYS[i][0]):
			a = LIGHT_KEYS[i]
			b = LIGHT_KEYS[i + 1]
	var span: float = float(b[0]) - float(a[0])
	var t: float = clampf((elevation - float(a[0])) / maxf(0.001, span), 0.0, 1.0)
	return {
		"key": lerpf(float(a[1]), float(b[1]), t),
		"color": Color(str(a[2])).srgb_to_linear().lerp(Color(str(b[2])).srgb_to_linear(), t),
		"ambient": lerpf(float(a[3]), float(b[3]), t),
		"exposure": lerpf(float(a[4]), float(b[4]), t),
		"bake": lerpf(float(a[5]), float(b[5]), t),
		"sky": lerpf(float(a[6]), float(b[6]), t),
	}
