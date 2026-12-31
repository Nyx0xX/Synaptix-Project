extends RefCounted
## Pure time and orbit maths. No scene access, so it can be tested on its own.
## day_fraction: 0 = 00:00, 0.25 = 06:00 sunrise, 0.5 = noon, 0.75 = 18:00 sunset.

const DAY_LENGTH_SEC: float = 6000.0
const DAY_SHARE: float = 0.65
const MOON_PERIOD_DAYS: float = 8.0
const MIN_LIGHT_ELEVATION_DEG: float = 8.0

static func direction(elevation_deg: float, azimuth_deg: float) -> Vector3:
	var e: float = deg_to_rad(elevation_deg)
	var a: float = deg_to_rad(azimuth_deg)
	return Vector3(cos(e) * sin(a), sin(e), -cos(e) * cos(a))

## Real progress through a game day (0..1) to clock time. Day takes 65 % of real time.
static func phase_to_day_fraction(phase: float) -> float:
	var p: float = fposmod(phase, 1.0)
	if p < DAY_SHARE:
		return 0.25 + p / DAY_SHARE * 0.5
	return fposmod(0.75 + (p - DAY_SHARE) / (1.0 - DAY_SHARE) * 0.5, 1.0)

static func day_fraction_to_phase(fraction: float) -> float:
	var f: float = fposmod(fraction - 0.25, 1.0)
	if f < 0.5:
		return f / 0.5 * DAY_SHARE
	return DAY_SHARE + (f - 0.5) / 0.5 * (1.0 - DAY_SHARE)

## Whole and partial game days since the epoch, shared by every client.
static func utc_game_days(unix_sec: float, day_length_sec: float = DAY_LENGTH_SEC) -> float:
	return unix_sec / maxf(1.0, day_length_sec)

static func sun_direction(day_fraction: float, noon_dir: Vector3) -> Vector3:
	var h: float = (day_fraction - 0.5) * TAU
	var west: Vector3 = noon_dir.cross(Vector3.UP)
	west = west.normalized() if west.length_squared() > 0.0001 else Vector3.RIGHT
	return (noon_dir * cos(h) + west * sin(h)).normalized()

## The moon trails the sun by its phase angle. 0 = new, 0.5 = full.
static func moon_phase(game_days: float) -> float:
	return fposmod(game_days / MOON_PERIOD_DAYS, 1.0)

static func moon_direction(day_fraction: float, phase: float, noon_dir: Vector3) -> Vector3:
	var flat: Vector3 = Vector3(noon_dir.x, 0.0, noon_dir.z)
	flat = flat.normalized() if flat.length_squared() > 0.0001 else Vector3.FORWARD
	var n: Vector3 = (flat * cos(deg_to_rad(52.0)) + Vector3.UP * sin(deg_to_rad(52.0))).normalized()
	return sun_direction(day_fraction - phase, n)

static func star_basis(day_fraction: float, noon_dir: Vector3) -> Basis:
	var west: Vector3 = noon_dir.cross(Vector3.UP)
	west = west.normalized() if west.length_squared() > 0.0001 else Vector3.RIGHT
	return Basis(noon_dir.cross(west).normalized(), -(day_fraction - 0.5) * TAU)

static func elevation_deg(dir: Vector3) -> float:
	return rad_to_deg(asin(clampf(dir.y, -1.0, 1.0)))

## Keeps shadows usable near the horizon: the light never drops below 8 degrees.
static func clamp_light_direction(dir: Vector3) -> Vector3:
	var min_y: float = sin(deg_to_rad(MIN_LIGHT_ELEVATION_DEG))
	if dir.y >= min_y:
		return dir
	var flat: Vector3 = Vector3(dir.x, 0.0, dir.z)
	flat = flat.normalized() if flat.length_squared() > 0.000001 else Vector3.FORWARD
	return flat * sqrt(1.0 - min_y * min_y) + Vector3.UP * min_y
