extends "res://scripts/core/layers/post_layer.gd"
## Guild session layer (`MSG_TYPE = 27`). Server-authoritative.

signal guild_updated()
signal guild_result(op: String, code: int)

const GuildStore: GDScript = preload("res://scripts/core/stores/guild_store.gd")

var guild: Dictionary = {}
var _guild: RefCounted = GuildStore.new(guild)

func _setup_layer() -> void:
	super._setup_layer()
	_guild.guild_updated.connect(func() -> void: guild_updated.emit())
	_guild.guild_result.connect(func(op: String, code: int) -> void: guild_result.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "guild":
		var money: Array = _guild.apply(ev["System"].get("data", null))
		if money.size() == 2:
			_set_money(int(money[0]), int(money[1]))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_guild.reset()

func _send_guild(req: Dictionary) -> bool:
	return is_in_world() and system_request("guild", req)

func guild_establish(guild_name: String) -> bool:
	return _send_guild({"op": "establish", "name": guild_name.strip_edges()})

func guild_list(page: int = 0) -> bool:
	return _send_guild({"op": "list", "page": maxi(0, page)})

func guild_apply(guild_name: String) -> bool:
	return _send_guild({"op": "apply", "name": guild_name.strip_edges()})

func guild_cancel_apply() -> bool:
	return _send_guild({"op": "cancel_apply"})

func guild_accept_applier(accept: bool, applier_serial: int) -> bool:
	return _send_guild({"op": "accept_applier", "accept": accept, "applier_serial": applier_serial})

func guild_leave() -> bool:
	return _send_guild({"op": "leave"})

func guild_push_money(dalant: int, gold: int) -> bool:
	return _send_guild({"op": "push_money", "gold": maxi(0, gold), "dalant": maxi(0, dalant)})

func guild_manage(kind: int, dst: int, obj1: int = 0, obj2: int = 0, obj3: int = 0) -> bool:
	return _send_guild({"op": "manage", "kind": kind, "dst": dst, "obj1": obj1, "obj2": obj2, "obj3": obj3})

func guild_vote(syn_key: int, code: int) -> bool:
	return _send_guild({"op": "vote", "syn_key": syn_key, "code": code})
