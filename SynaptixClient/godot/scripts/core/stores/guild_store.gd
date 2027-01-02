extends RefCounted
## Guild state (`MSG_TYPE = 27`). Codes and values only; zero player sentences.

signal guild_updated()
signal guild_result(op: String, code: int)

var guild: Dictionary

func _init(shared_guild: Dictionary) -> void:
	guild = shared_guild
	_init_dict()

func _init_dict() -> void:
	guild["in_guild"] = false
	guild["serial"] = 0
	guild["name"] = ""
	guild["grade"] = 0
	guild["dalant"] = 0.0
	guild["gold"] = 0.0
	guild["emblem_back"] = 0
	guild["emblem_mark"] = 0
	guild["members"] = []
	guild["appliers"] = []
	guild["list_page"] = 0
	guild["list_max_page"] = 0
	guild["guild_list"] = []
	guild["online_serials"] = {}

func reset() -> void:
	_init_dict()
	guild_updated.emit()

## Returns `[dalant, gold]` when server sent authoritative character money, else `[]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"ActionResult":
			var sub: int = int(d.get("sub", 0))
			var code: int = int(d.get("code", -1))
			var op: String = "action_" + str(sub)
			if sub == 2:
				op = "establish"
			elif sub == 11:
				op = "cancel_apply"
			elif sub == 17:
				op = "leave"
				if code == 0:
					_init_dict()
					guild_updated.emit()
			elif sub == 124:
				op = "manage"
			guild_result.emit(op, code)
		"Download":
			guild["in_guild"] = true
			guild["serial"] = int(d.get("guild_serial", 0))
			guild["name"] = str(d.get("name", ""))
			guild["grade"] = int(d.get("grade", 0))
			guild["dalant"] = float(d.get("dalant", 0.0))
			guild["gold"] = float(d.get("gold", 0.0))
			guild["emblem_back"] = int(d.get("emblem_back", 0))
			guild["emblem_mark"] = int(d.get("emblem_mark", 0))
			guild["members"] = (d.get("members", []) as Array).duplicate(true)
			guild_updated.emit()
		"Appliers":
			guild["appliers"] = (d.get("appliers", []) as Array).duplicate(true)
			guild_updated.emit()
		"ApplierAdded":
			var ap: Variant = d.get("applier", null)
			if ap is Dictionary:
				(guild["appliers"] as Array).append((ap as Dictionary).duplicate(true))
				guild_updated.emit()
		"ApplierRemoved":
			var ser: int = int(d.get("serial", -1))
			var kept: Array = []
			for a: Variant in guild["appliers"]:
				if a is Dictionary and int((a as Dictionary).get("serial", -2)) != ser:
					kept.append(a)
			guild["appliers"] = kept
			guild_updated.emit()
		"ApplyResult":
			guild_result.emit("apply", int(d.get("ret", -1)))
		"MemberJoined":
			var m: Variant = d.get("member", null)
			if m is Dictionary:
				(guild["members"] as Array).append((m as Dictionary).duplicate(true))
				guild_updated.emit()
		"MemberLeft":
			var ser: int = int(d.get("serial", -1))
			var kept_m: Array = []
			for m: Variant in guild["members"]:
				if m is Dictionary and int((m as Dictionary).get("serial", -2)) != ser:
					kept_m.append(m)
			guild["members"] = kept_m
			guild_updated.emit()
		"MemberLogin":
			var online: Dictionary = guild["online_serials"]
			online[int(d.get("serial", 0))] = int(d.get("map_code", 0))
			guild_updated.emit()
		"MemberLogoff":
			var online: Dictionary = guild["online_serials"]
			online.erase(int(d.get("serial", 0)))
			guild_updated.emit()
		"PushMoneyResult":
			var ret: int = int(d.get("ret", -1))
			guild_result.emit("push_money", ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0)), int(d.get("left_gold", 0))]
		"MoneyIo":
			guild["dalant"] = float(d.get("total_dalant", float(guild.get("dalant", 0.0))))
			guild["gold"] = float(d.get("total_gold", float(guild.get("gold", 0.0))))
			guild_updated.emit()
		"GuildList":
			guild["list_page"] = int(d.get("page", 0))
			guild["list_max_page"] = int(d.get("max_page", 0))
			guild["guild_list"] = (d.get("guilds", []) as Array).duplicate(true)
			guild_updated.emit()
		"InfoUpdated":
			if int(d.get("guild_serial", -1)) == int(guild.get("serial", 0)):
				guild["grade"] = int(d.get("grade", int(guild.get("grade", 0))))
				guild["emblem_back"] = int(d.get("emblem_back", 0))
				guild["emblem_mark"] = int(d.get("emblem_mark", 0))
				guild_updated.emit()
		"VoteResult":
			guild_result.emit("vote", int(d.get("ret", -1)))
	return []
