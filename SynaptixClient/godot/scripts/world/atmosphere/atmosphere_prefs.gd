extends RefCounted
## The player's own sky choices. Time and weather are left out on purpose: every start begins
## on the shared clock and the shared weather again.

const SECTION: String = "atmosphere"

## Tests point this at their own file, so a player's choices are never overwritten.
static var path: String = "user://atmosphere.cfg"

const DEFAULTS: Dictionary[String, Variant] = {
	"procedural": true,
	"reduce_flashes": false,
	"cloud_amount": 0.0,
	"wind_amount": 1.0,
}

static func read() -> Dictionary:
	var out: Dictionary = DEFAULTS.duplicate()
	var cfg: ConfigFile = ConfigFile.new()
	if cfg.load(path) != OK:
		return out
	for key: String in DEFAULTS:
		var value: Variant = cfg.get_value(SECTION, key, DEFAULTS[key])
		if typeof(value) == typeof(DEFAULTS[key]):
			out[key] = value
	return out

static func write(values: Dictionary) -> void:
	var cfg: ConfigFile = ConfigFile.new()
	for key: String in DEFAULTS:
		cfg.set_value(SECTION, key, values.get(key, DEFAULTS[key]))
	if cfg.save(path) != OK:
		push_warning("Atmosphere: could not save %s" % path)
