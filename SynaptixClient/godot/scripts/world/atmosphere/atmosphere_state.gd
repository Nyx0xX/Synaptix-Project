extends RefCounted
## Everything one frame needs, computed once and then written out by the director.

var day_fraction: float = 0.5
var sun_dir: Vector3 = Vector3.UP
var moon_dir: Vector3 = Vector3.DOWN
var light_dir: Vector3 = Vector3.UP
var light_color: Color = Color.WHITE
var light_energy: float = 1.0
var ambient_energy: float = 1.0
var exposure: float = 1.0
var bake_weight: float = 1.0
var horizon: Vector3 = Vector3.ONE
var zenith: Vector3 = Vector3.ONE
var coverage: float = 0.0
var density: float = 1.0
var cirrus: float = 0.0
var haze: float = 1.0
var light_share: float = 1.0
var wind: float = 5.0
var night: float = 0.0
var rain: float = 0.0
var snow: float = 0.0
var dust: float = 0.0
var ash: float = 0.0
var strikes: float = 0.0
var dark: float = 0.0
var fog_scale: float = 1.0
var blood: float = 0.0
var eclipse: float = 0.0
var aurora: float = 0.0
var gap: float = 0.0
