extends RefCounted
## Chat commands %sky, %time, %tod and %weather. Returns the line to show in chat.
## Everything here is local and cosmetic. Nothing is sent to the server.

const NAMES: Array[String] = ["sky", "time", "tod", "weather"]
const HOURS: Dictionary[String, float] = {"midnight": 0.0, "dawn": 6.2, "sunrise": 6.2, "noon": 12.0, "dusk": 17.8, "sunset": 17.8}
const WINNERS: Array[String] = ["bellato", "cora", "accretia"]
const PHASES: Array[String] = ["CALM", "OMEN", "WAR", "CLIMAX", "AFTERMATH"]

static func run(director: Node, command: String, arg: String) -> String:
	var words: PackedStringArray = arg.to_lower().replace(",", ".").split(" ", false)
	var said: String = ""
	match command:
		"sky":
			said = _sky(director, words)
		"time":
			said = _time(director, words)
		"tod":
			said = _tod(director, words)
		"weather":
			said = _weather(director, words)
		_:
			return "Unknown sky command: %" + command
	# The sky style itself can always be chosen, except where there is no sky.
	var note: String = "" if command == "sky" and bool(director.call("can_toggle")) else str(director.call("get_note"))
	return said if note.is_empty() or said.begins_with("Usage") else "%s  (%s)" % [said, note]

static func clock_text(hour: float) -> String:
	var minutes: int = int(roundf(hour * 60.0)) % 1440
	return "%02d:%02d" % [floori(minutes / 60.0), minutes % 60]

## Hour of the day from "18", "18.5", "18:30" or a name. -1 when it is not a time.
static func parse_hour(word: String) -> float:
	if HOURS.has(word):
		return HOURS[word]
	var parts: PackedStringArray = word.split(":")
	if parts.size() == 2 and parts[0].is_valid_int() and parts[1].is_valid_int():
		var h: int = parts[0].to_int()
		var m: int = parts[1].to_int()
		return float(h) + float(m) / 60.0 if h >= 0 and h < 24 and m >= 0 and m < 60 else -1.0
	if word.is_valid_float():
		var value: float = word.to_float()
		return value if value >= 0.0 and value <= 24.0 else -1.0
	return -1.0

static func _hour(director: Node) -> float:
	return float(director.call("current_day_fraction")) * 24.0

static func _sky(director: Node, words: PackedStringArray) -> String:
	var word: String = words[0] if not words.is_empty() else ""
	match word:
		"":
			return "Sky: %s, %s, weather %s" % ["PROCEDURAL" if bool(director.get("procedural_enabled")) else "CLASSIC", clock_text(_hour(director)), str(director.call("get_weather_id")).to_upper()]
		"procedural", "classic":
			director.call("set_procedural", word == "procedural")
			return "Sky -> %s" % word.to_upper()
		"war":
			var phase: int = words[1].to_int() if words.size() > 1 and words[1].is_valid_int() else -1
			if phase < 0 or phase > 4:
				return "Usage: %sky war <0-4> [bellato|cora|accretia]   0 calm, 1 omen, 2 war, 3 climax, 4 aftermath"
			var winner: int = WINNERS.find(words[2]) if words.size() > 2 else -1
			var refused: String = str(director.call("preview_chip_war", phase, winner))
			return refused if not refused.is_empty() else "Chip War sky preview -> %s" % PHASES[phase]
	return "Usage: %sky [procedural|classic|next|panel|war <0-4>]"

static func _time(director: Node, words: PackedStringArray) -> String:
	if words.is_empty():
		return "Time: %s" % clock_text(_hour(director))
	if words[0] == "auto":
		return _tod(director, words)
	var hour: float = parse_hour(words[0])
	if hour < 0.0:
		return "Usage: %time <0-24>, %time 18:30, %time noon|dusk|midnight|dawn, %time auto"
	director.call("set_world_time", hour / 24.0)
	return "Time -> %s" % clock_text(hour)

static func _tod(director: Node, words: PackedStringArray) -> String:
	var word: String = words[0] if not words.is_empty() else ""
	match word:
		"auto":
			director.call("set_clock_auto")
			return "Clock -> AUTO (shared time)"
		"pause":
			director.call("set_clock_paused", true)
			return "Clock -> PAUSED"
		"resume":
			director.call("set_clock_paused", false)
			return "Clock -> RUNNING"
		"speed":
			if words.size() > 1 and words[1].is_valid_float() and words[1].to_float() > 0.0:
				director.call("set_clock_speed", words[1].to_float())
				return "Clock speed -> x%s" % String.num(float(director.call("get_clock_speed")), 2)
	return "Usage: %tod auto|pause|resume|speed <x>"

static func _weather(director: Node, words: PackedStringArray) -> String:
	var choices: Array[StringName] = director.call("get_weather_choices")
	if words.is_empty():
		return "Weather: %s. Choices: %s, auto" % [str(director.call("get_weather_id")).to_upper(), ", ".join(PackedStringArray(choices))]
	if words[0] == "auto":
		director.call("set_weather_auto")
		return "Weather -> AUTO (shared weather)"
	if not StringName(words[0]) in choices:
		return "Usage: %%weather <id> [0-1] [seconds]   ids: %s, auto" % ", ".join(PackedStringArray(choices))
	for i: int in range(1, mini(words.size(), 3)):
		if not words[i].is_valid_float():
			return "Usage: %weather <id> [0-1] [seconds]"
	var amount: float = clampf(words[1].to_float(), 0.0, 1.0) if words.size() > 1 else 1.0
	var seconds: float = clampf(words[2].to_float(), 0.0, 600.0) if words.size() > 2 else 8.0
	director.call("set_weather_state", StringName(words[0]), amount, seconds)
	return "Weather -> %s %d%% in %d s" % [words[0].to_upper(), roundi(amount * 100.0), roundi(seconds)]
