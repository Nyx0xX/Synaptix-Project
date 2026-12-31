extends Node
## Weather ambience and thunder, using the stock RF sounds read-only.
## Two players crossfade between beds and also hide the loop point of files without one.

const DIR: String = "ambience/"
const BEDS: Dictionary[StringName, String] = {
	&"rain_heavy": "new/HeavyRain_00.wav",
	&"rain": "new/Rain_00.wav",
	&"rain_light": "new/ThinRain_00.wav",
	&"snow": "Snow_Wind_00.wav",
	&"dust": "Desert_GhostWind_00.wav",
	&"ash": "Volcano_00.wav",
	&"wind": "Strong_Wind_00.wav",
}
## The stock files differ by 20 dB. These gains bring them to one level (measured RMS),
## with light rain and wind kept a little softer.
const BED_GAIN_DB: Dictionary[StringName, float] = {
	&"rain_heavy": 0.7,
	&"rain": 1.6,
	&"rain_light": 3.2,
	&"snow": 0.3,
	&"dust": 7.0,
	&"ash": -13.5,
	&"wind": 3.3,
}
const THUNDER_NEAR: String = "new/Thunder_01.wav"
const THUNDER_FAR: String = "new/Thunder_00.wav"
const WAR_SIREN: String = "W_Siren_00.wav"
const FADE_SEC: float = 2.5
const BUS: StringName = &"Atmosphere"

var current_bed: StringName = &""
var thunder_count: int = 0

var _beds: Array[AudioStreamPlayer] = []
var _gain: PackedFloat32Array = PackedFloat32Array([0.0, 0.0])
var _file_db: PackedFloat32Array = PackedFloat32Array([0.0, 0.0])
var _active: int = 0
var _thunder: Array[AudioStreamPlayer] = []
var _thunder_next: int = 0
var _siren: AudioStreamPlayer = null
var _pending: Array[Vector2] = []
var _filter: AudioEffectLowPassFilter = null

func _ready() -> void:
	if AudioServer.get_bus_index(BUS) < 0:
		AudioServer.add_bus()
		var index: int = AudioServer.bus_count - 1
		AudioServer.set_bus_name(index, BUS)
		AudioServer.set_bus_send(index, &"Master")
		AudioServer.add_bus_effect(index, AudioEffectLowPassFilter.new())
	_filter = AudioServer.get_bus_effect(AudioServer.get_bus_index(BUS), 0) as AudioEffectLowPassFilter
	for i: int in range(2):
		_beds.append(_player("Bed_%d" % i))
		_thunder.append(_player("Thunder_%d" % i))
	_siren = _player("Siren")

## One long warning when a Chip War starts.
func play_siren() -> void:
	_siren.stream = _load(WAR_SIREN)
	_siren.volume_db = _db(_sfx_linear() * 0.85)
	if _siren.stream != null and DisplayServer.get_name() != "headless":
		_siren.play()

func _player(node_name: String) -> AudioStreamPlayer:
	var p: AudioStreamPlayer = AudioStreamPlayer.new()
	p.name = node_name
	p.bus = BUS
	p.volume_db = -80.0
	add_child(p)
	return p

## Which bed fits the weather. Rain, snow and so on are the visible amounts, 0 to 1.
static func choose_bed(rain: float, snow: float, dust: float, ash: float, wind: float) -> StringName:
	if rain > 0.8:
		return &"rain_heavy"
	if rain > 0.4:
		return &"rain"
	if rain > 0.05:
		return &"rain_light"
	if dust > 0.1:
		return &"dust"
	if snow > 0.05:
		return &"snow"
	if ash > 0.05:
		return &"ash"
	return &"wind" if wind > 12.0 else &""

func update_ambience(bed: StringName, level: float, exposure: float, delta: float) -> void:
	if bed != current_bed:
		current_bed = bed
		_start(bed)
	elif bed != &"" and _beds[_active].playing:
		var left: float = _beds[_active].stream.get_length() - _beds[_active].get_playback_position()
		if left < FADE_SEC:
			_start(bed)
	_filter.cutoff_hz = lerpf(700.0, 20000.0, exposure * exposure)
	var sfx: float = _sfx_linear() * lerpf(0.55, 1.0, exposure)
	for i: int in range(2):
		var want: float = 1.0 if i == _active and current_bed != &"" else 0.0
		_gain[i] = move_toward(_gain[i], want, delta / FADE_SEC)
		_beds[i].volume_db = _db(sfx * level * sqrt(_gain[i]) * 0.7) + _file_db[i]
		if _gain[i] <= 0.0 and _beds[i].playing:
			_beds[i].stop()
	for i: int in range(_pending.size() - 1, -1, -1):
		var item: Vector2 = _pending[i]
		item.x -= delta
		_pending[i] = item
		if item.x <= 0.0:
			_play_thunder(item.y, sfx)
			_pending.remove_at(i)

func queue_thunder(distance_km: float) -> void:
	_pending.append(Vector2(distance_km * 1000.0 / 343.0, distance_km))

func stop_all() -> void:
	_siren.stop()
	current_bed = &""
	_pending.clear()
	for i: int in range(2):
		_gain[i] = 0.0
		_beds[i].stop()
		_thunder[i].stop()

func _start(bed: StringName) -> void:
	_active = 1 - _active
	_beds[_active].stop()
	_gain[_active] = 0.0
	if bed == &"":
		return
	_beds[_active].stream = _load(BEDS[bed])
	_file_db[_active] = BED_GAIN_DB[bed]
	if _beds[_active].stream != null and DisplayServer.get_name() != "headless":
		_beds[_active].play()

func _play_thunder(distance_km: float, sfx: float) -> void:
	thunder_count += 1
	var p: AudioStreamPlayer = _thunder[_thunder_next]
	_thunder_next = 1 - _thunder_next
	p.stream = _load(THUNDER_NEAR if distance_km < 1.8 else THUNDER_FAR)
	p.volume_db = _db(sfx * lerpf(1.0, 0.35, clampf(distance_km / 6.0, 0.0, 1.0)))
	p.pitch_scale = 0.92 + fposmod(distance_km * 7.3, 0.16)
	if p.stream != null and DisplayServer.get_name() != "headless":
		p.play()

func _load(rel: String) -> AudioStream:
	return AudioDirector.load_stock_wav(DIR + rel)

func _sfx_linear() -> float:
	if GraphicsSettings.audio_muted:
		return 0.0
	return clampf(GraphicsSettings.master_volume * GraphicsSettings.sfx_volume, 0.0, 1.0)

static func _db(linear: float) -> float:
	return -80.0 if linear <= 0.0005 else linear_to_db(linear)
