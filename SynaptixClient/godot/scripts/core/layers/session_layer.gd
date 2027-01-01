extends Node
## The bottom of the session's layers. One game system is one layer: a script that extends the layer below it;
## `client_session.gd` (the autoload) extends the top one. A layer may override the four hooks and must call `super`.
## No two scripts of the chain may use the same member name (checked by the layer test).

## -- Hooks of a layer --

## Once, when the session is ready: connect the store's signals here.
func _setup_layer() -> void:
	pass

## True when the event was this layer's and nothing else has to read it.
func _apply_event(_ev: Dictionary) -> bool:
	return false

## The character is on a map and the client has said it is ready. Also after every map change.
func _entered_world() -> void:
	pass

## Lobby, logout or leaving the field: forget what belonged to the character.
func _left_world() -> void:
	pass

## -- Given by the session --

func _call_bridge(_method: String, _args: Array = []) -> bool:
	return false

func is_in_world() -> bool:
	return false

func _own_serial() -> int:
	return 0

func _own_name() -> String:
	return ""

func _own_net_index() -> int:
	return 0

func _player_name(_serial: int) -> String:
	return ""

## The server's new totals.
func _set_money(_dalant: int, _gold: int) -> void:
	pass

## A request of one Rust system file (`synaptix-protocol/src/systems/`).
func system_request(system: String, data: Dictionary) -> bool:
	return _call_bridge("system_request", [system, JSON.stringify(data)])
