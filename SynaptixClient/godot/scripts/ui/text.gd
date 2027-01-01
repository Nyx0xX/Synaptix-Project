extends RefCounted
## All player text of the interface. A language is one folder `lang/<locale>/lang.json`; English is the source and
## fills every gap. Keys name the meaning (`party.invite.received`), values use named parts (`{player}`).
## Text written by players or the server is never passed in as a key: it goes into a part, or straight to the label.
##
## Changing the language sends `NOTIFICATION_TRANSLATION_CHANGED` to every node: a window rebuilds its words there.

const DIR: String = "res://scripts/ui/lang"
const SOURCE: String = "en"
const PREF_PATH: String = "user://ui_theme.cfg"

static var _packs: Dictionary = {}
static var _part: RegEx = null
static var _locale: String = SOURCE
## Keys asked for that English does not have. Tests read this.
static var missing: Dictionary = {}

## Reads every language below `dirs`. Tests add a folder of their own.
static func load_languages(dirs: Array[String] = [DIR]) -> void:
	_packs = {}
	for dir: String in dirs:
		for folder: String in DirAccess.get_directories_at(dir):
			var path: String = "%s/%s/lang.json" % [dir, folder]
			var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
			if data is Dictionary and data.get("texts") is Dictionary and not str(data.get("locale", "")).is_empty():
				_packs[str(data["locale"])] = data
			else:
				push_error("Text: %s is not a language" % path)
	var cfg: ConfigFile = ConfigFile.new()
	if cfg.load(PREF_PATH) == OK:
		var saved: String = str(cfg.get_value("ui", "language", SOURCE))
		if _packs.has(saved):
			_locale = saved

static func _ensure() -> void:
	if _packs.is_empty():
		load_languages()

## `[[locale, own name], ...]` for the settings.
static func languages() -> Array[Array]:
	_ensure()
	var out: Array[Array] = []
	for id: String in _packs:
		out.append([id, str(_packs[id].get("name", id))])
	return out

static func language() -> String:
	return _locale

static func set_language(locale: String, save: bool = true) -> void:
	_ensure()
	if not _packs.has(locale):
		return
	_locale = locale
	if save:
		var cfg: ConfigFile = ConfigFile.new()
		cfg.load(PREF_PATH)
		cfg.set_value("ui", "language", locale)
		cfg.save(PREF_PATH)
	TranslationServer.set_locale(locale)
	var tree: SceneTree = Engine.get_main_loop() as SceneTree
	if tree != null:
		tree.root.propagate_notification(Node.NOTIFICATION_TRANSLATION_CHANGED)

## Calls `rebuild` whenever the language changes, for as long as `owner` lives. For windows that are not nodes.
static func watch(owner: Node, rebuild: Callable) -> void:
	var ear: Ear = Ear.new()
	ear.rebuild = rebuild
	owner.add_child(ear, false, Node.INTERNAL_MODE_BACK)

class Ear extends Node:
	var rebuild: Callable
	func _notification(what: int) -> void:
		if what == NOTIFICATION_TRANSLATION_CHANGED and rebuild.is_valid():
			rebuild.call()

## A value of the language itself: "name", "plural", "thousands", "date", "min_font_size", "font".
static func setting(key: String, fallback: Variant) -> Variant:
	_ensure()
	var pack: Dictionary = _packs.get(_locale, {})
	return pack.get(key, (_packs.get(SOURCE, {}) as Dictionary).get(key, fallback))

static func _entry(key: String) -> Variant:
	_ensure()
	for id: String in [_locale, SOURCE]:
		var value: Variant = ((_packs.get(id, {}) as Dictionary).get("texts", {}) as Dictionary).get(key)
		if value != null and not str(value).is_empty():
			return value
	missing[key] = true
	return null

static func has(key: String) -> bool:
	_ensure()
	return ((_packs.get(SOURCE, {}) as Dictionary).get("texts", {}) as Dictionary).has(key)

## Fills `{named}` parts in one pass: a value that holds `{count}` itself stays as it is.
static func fill(text: String, args: Dictionary) -> String:
	if _part == null:
		_part = RegEx.create_from_string("\\{(\\w+)\\}")
	var out: String = ""
	var from: int = 0
	for found: RegExMatch in _part.search_all(text):
		var name: String = found.get_string(1)
		if args.has(name):
			out += text.substr(from, found.get_start() - from) + str(args[name])
			from = found.get_end()
	return out + text.substr(from)

## The text of `key` with its `{named}` parts filled. An unknown key gives readable words, never the key itself.
static func t(key: String, args: Dictionary = {}) -> String:
	var value: Variant = _entry(key)
	if value == null:
		return key.get_slice(".", key.get_slice_count(".") - 1).capitalize()
	if value is Dictionary:
		value = (value as Dictionary).get("other", "")
	return fill(str(value), args)

## A text with plural forms. `{count}` is filled in.
static func n(key: String, count: int, args: Dictionary = {}) -> String:
	var value: Variant = _entry(key)
	if not value is Dictionary:
		return t(key, args.merged({"count": number(count)}))
	var forms: Dictionary = value
	return fill(str(forms.get(_form(count), forms.get("other", ""))), args.merged({"count": number(count)}))

static func _form(count: int) -> String:
	var rule: String = str(setting("plural", "one_other"))
	var c: int = absi(count)
	if rule == "none":
		return "other"
	if rule == "slavic":
		if c % 10 == 1 and c % 100 != 11:
			return "one"
		if c % 10 >= 2 and c % 10 <= 4 and (c % 100 < 12 or c % 100 > 14):
			return "few"
		return "many"
	return "one" if c == 1 else "other"

static func number(value: int) -> String:
	var digits: String = str(absi(value))
	var mark: String = str(setting("thousands", ","))
	var out: String = ""
	for i: int in range(digits.length()):
		if i > 0 and (digits.length() - i) % 3 == 0:
			out += mark
		out += digits[i]
	return ("-" if value < 0 else "") + out

static func money(value: int, currency_key: String) -> String:
	return t("format.money", {"amount": number(value), "currency": t(currency_key)})

## Time left, the two largest units.
static func time_left(seconds: int) -> String:
	var s: int = maxi(seconds, 0)
	if s >= 86400:
		return t("time.days_hours", {"days": s / 86400, "hours": s % 86400 / 3600})
	if s >= 3600:
		return t("time.hours_minutes", {"hours": s / 3600, "minutes": s % 3600 / 60})
	if s >= 60:
		return t("time.minutes_seconds", {"minutes": s / 60, "seconds": s % 60})
	return t("time.seconds", {"seconds": s})

static func date(unix: int) -> String:
	var d: Dictionary = Time.get_datetime_dict_from_unix_time(unix)
	return str(setting("date", "{day}/{month}/{year}")).format({"day": "%02d" % d["day"], "month": "%02d" % d["month"], "year": d["year"]})
