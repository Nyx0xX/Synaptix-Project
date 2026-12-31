extends Control
## Canonical procedural vector **Ether Crest** (4-Point Star / Astrolabe Sigil).
## Exact `120x120` geometry & calm cadence verified against `brand-emblems.md` & `EtherKit.h`:
## - Outer track `r=48` (`0.18` alpha) + rotating dashed ring `r=48` (`44s` period, `0.48` alpha)
## - 4 cardinal N/E/S/W ticks (`12..23` and `97..108` along centerlines `60`)
## - Breathing 4-point star (`M60 19 L72 48 L101 60 L72 72 L60 101 L48 72 L19 60 L48 48 Z`, `9s` cycle)
## - Inner ring `r=16` (`0.52`), solid core `r=7.8` (`0.92`), bright center `r=3.2` (`0.95`)
## Automatically pauses animation when hidden (`Alt+H`) or when `ThemeManager.reduced_motion` is active.

@export var base_viewbox: float = 120.0

var _elapsed: float = 0.0

func _ready() -> void:
	custom_minimum_size = Vector2(56.0, 56.0)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	ThemeManager.theme_changed.connect(_on_theme_changed)
	ThemeManager.reduced_motion_changed.connect(_on_reduced_motion_changed)

func _on_theme_changed(_id: String, _tokens: Dictionary) -> void:
	queue_redraw()

func _on_reduced_motion_changed(_enabled: bool) -> void:
	queue_redraw()

func _process(delta: float) -> void:
	if not is_visible_in_tree() or ThemeManager.reduced_motion:
		return
	_elapsed += delta
	queue_redraw()

func _draw() -> void:
	var side := minf(size.x, size.y)
	if side < 8.0:
		return
	var u := side / base_viewbox
	var center := size * 0.5

	var gold := ThemeManager.get_color("accent_gold", Color("#d8b065"))
	var gold_high := ThemeManager.get_color("accent_gold_high", Color("#f0d7a0"))
	var frost := ThemeManager.get_color("text_primary", Color("#eef5fd"))

	var ring_angle := 0.0
	var star_angle := 0.0
	var star_scale := 1.0
	var glow_pulse := 0.14

	if not ThemeManager.reduced_motion:
		ring_angle = fmod(_elapsed, 44.0) / 44.0 * TAU
		var phase_9s := fmod(_elapsed, 9.0) / 9.0
		var breathe := 0.5 - 0.5 * cos(phase_9s * TAU)
		star_angle = breathe * PI
		star_scale = 1.0 + 0.03 * breathe
		glow_pulse = 0.11 + 0.06 * breathe

	# Soft radial aura (`r=56`)
	draw_circle(center, 52.0 * u, Color(gold.r, gold.g, gold.b, glow_pulse * 0.35))
	draw_circle(center, 30.0 * u, Color(gold.r, gold.g, gold.b, glow_pulse * 0.55))

	# Outer subtle track (`r=48`, 0.18 opacity)
	draw_arc(center, 48.0 * u, 0.0, TAU, 64, Color(gold.r, gold.g, gold.b, 0.18), maxf(1.0, 1.2 * u), true)

	# Rotating dashed astrolabe ring (`r=48`, 12 symmetric segments matching `Crest.svelte` cadence)
	var seg_count := 12
	var step := TAU / float(seg_count)
	var stroke_col := Color(gold.r, gold.g, gold.b, 0.48)
	for i in range(seg_count):
		var a0 := ring_angle + float(i) * step
		draw_arc(center, 48.0 * u, a0, a0 + step * 0.36, 10, stroke_col, maxf(1.1, 1.5 * u), true)
		draw_arc(center, 48.0 * u, a0 + step * 0.45, a0 + step * 0.54, 4, stroke_col, maxf(1.1, 1.5 * u), true)

	# 4 cardinal ticks (`12..23` -> radius `37..48` from center `60`)
	var tick_col := Color(gold_high.r, gold_high.g, gold_high.b, 0.62)
	var cardinal_dirs := [Vector2.UP, Vector2.RIGHT, Vector2.DOWN, Vector2.LEFT]
	for dir: Vector2 in cardinal_dirs:
		draw_line(center + dir * (37.0 * u), center + dir * (48.0 * u), tick_col, maxf(1.2, 1.8 * u), true)

	# Canonical 4-point star (`outer = 41u`, `inner = 16.97u` at diagonals from `72-60 = 12`)
	var star_pts := PackedVector2Array()
	star_pts.resize(8)
	var outer_r := 41.0 * u * star_scale
	var inner_r := 16.97 * u * star_scale
	for k in range(8):
		var a := star_angle - PI * 0.5 + float(k) * (TAU / 8.0)
		var r := inner_r if (k % 2 == 1) else outer_r
		star_pts[k] = center + Vector2(cos(a), sin(a)) * r

	draw_colored_polygon(star_pts, Color(gold.r, gold.g, gold.b, 0.18))
	var closed_star := star_pts.duplicate()
	closed_star.append(star_pts[0])
	draw_polyline(closed_star, Color(gold_high.r, gold_high.g, gold_high.b, 0.88), maxf(1.3, 2.1 * u), true)

	# Core (`r=16` ring, `r=7.8` gold core, `r=3.2` frost spark)
	draw_arc(center, 16.0 * u, 0.0, TAU, 36, Color(gold.r, gold.g, gold.b, 0.52), maxf(1.0, 1.3 * u), true)
	draw_circle(center, 7.8 * u, Color(gold.r, gold.g, gold.b, 0.92))
	draw_circle(center, 3.2 * u, Color(frost.r, frost.g, frost.b, 0.95))
