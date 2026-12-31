extends Control
## Square radar, north up, own arrow in the middle. Shows what the client really knows: players and monsters near you.

const NEAR: float = 24.0
const FAR: float = 192.0

var radar_range_m: float = 48.0
var show_monsters: bool = true
var show_players: bool = true
var actors_snapshot: Array = []

func set_actors_snapshot(snap: Array) -> void:
	actors_snapshot = snap

func zoom(factor: float) -> void:
	radar_range_m = clampf(radar_range_m * factor, NEAR, FAR)

func _process(_delta: float) -> void:
	if is_visible_in_tree():
		queue_redraw()

func _draw() -> void:
	var hair: Color = ThemeManager.get_color("border_hairline")
	draw_rect(Rect2(Vector2.ZERO, size), Color(ThemeManager.get_color("abyss"), 0.72))
	var center: Vector2 = size * 0.5
	var half: float = minf(size.x, size.y) * 0.5
	var scale_px: float = half / radar_range_m
	var me: Vector3 = ClientSession.local_godot_pos
	# The ground grid moves with you: one square is 12 m, or 48 m when zoomed out.
	var cell: float = (12.0 if radar_range_m < 90.0 else 48.0)
	var faint: Color = Color(hair, hair.a * 0.55)
	var x: float = center.x - fposmod(me.x, cell) * scale_px
	while x > 0.0:
		x -= cell * scale_px
	while x < size.x:
		if x > 0.0:
			draw_line(Vector2(x, 0.0), Vector2(x, size.y), faint, 1.0)
		x += cell * scale_px
	var y: float = center.y - fposmod(me.z, cell) * scale_px
	while y > 0.0:
		y -= cell * scale_px
	while y < size.y:
		if y > 0.0:
			draw_line(Vector2(0.0, y), Vector2(size.x, y), faint, 1.0)
		y += cell * scale_px
	draw_arc(center, half * 0.5, 0.0, TAU, 48, hair, 1.0, true)
	draw_arc(center, half - 2.0, 0.0, TAU, 64, hair, 1.0, true)

	for entry: Variant in actors_snapshot:
		if typeof(entry) != TYPE_DICTIONARY:
			continue
		var monster: bool = bool(entry.get("is_monster", false))
		if not (show_monsters if monster else show_players):
			continue
		var at: Vector3 = entry.get("pos", Vector3.ZERO)
		var off: Vector2 = Vector2(at.x - me.x, at.z - me.z) * scale_px
		if off.length() > half - 6.0:
			off = off.normalized() * (half - 6.0)
		var p: Vector2 = center + off
		if monster:
			_triangle(p, 4.5, ThemeManager.get_color("status_danger"))
		else:
			draw_circle(p, 3.0, ThemeManager.get_color("status_ok"), true, -1.0, true)
		if bool(entry.get("is_selected", false)):
			draw_arc(p, 7.5, 0.0, TAU, 24, ThemeManager.get_color("accent_active_high"), 1.5, true)

	# 0 faces -Z, which is up on the radar.
	var yaw: float = ClientSession.local_yaw_rad
	var ahead: Vector2 = Vector2(-sin(yaw), -cos(yaw))
	var side: Vector2 = Vector2(-ahead.y, ahead.x)
	var arrow: PackedVector2Array = [center + ahead * 10.0, center - ahead * 7.0 + side * 6.5, center - ahead * 3.5, center - ahead * 7.0 - side * 6.5]
	draw_colored_polygon(arrow, ThemeManager.get_active_accent(ThemeManager.Scope.RACE))
	arrow.append(arrow[0])
	draw_polyline(arrow, Color(0.0, 0.0, 0.0, 0.7), 1.0, true)

func _triangle(p: Vector2, r: float, tone: Color) -> void:
	draw_colored_polygon(PackedVector2Array([p + Vector2(0.0, -r), p + Vector2(r, r * 0.8), p + Vector2(-r, r * 0.8)]), tone)
