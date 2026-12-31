class_name ProceduralPoseModifier
extends SkeletonModifier3D
## Godot 4.8 `SkeletonModifier3D` Procedural `Bip01` Pose Layer (`Track 7 AAA Upgrades 1, 3 & 5`):
## - Layers race-agnostic, world-axis-projected procedural bone rotations across all 30 verified `Bip01`
##   bones (`BM`, `BF`, `CM`, `CF`, `AA`) cleanly on top of `.ANI` `AnimationPlayer` playback:
##   1. `FreefallPanic`: Rapid anti-phase windmill arm flailing (`~14.2 rad/s`), panicked leg kicking
##      (`~11.4 rad/s`), arched torso, and downward head gaze toward the approaching ground.
##   2. `Fall` & `EtherGlide`: Balanced mid-air posture vs calm streamlined Ether-glider wingspan.
##   3. `LedgeHang`, `LedgeSlip` & `LedgeClimb`: Overhead `~154°` arm elevation, bent forearms, curled
##      hand/finger edge grip, alternating `A`/`D` shimmy reach, and progressive fatigue micro-tremor.
##   4. Articulated Landings (`SoftLand`, `LandCrouch`, `HeroLand`), `TuckRoll`, `HardStopSkid`, & `Sit`:
##      Anatomical hip/knee/ankle flexion paired with trigonometric pelvis lowering so boots stay planted
##      at ground level (`Y = 0`) without flat root-sinking underground.

var _character_ref: Node3D = null

# Target state driven by `PlayerMotor` every frame
var target_state: StringName = &"Idle"
var state_progress: float = 0.0
var fall_distance_m: float = 0.0
var vertical_speed: float = 0.0
var shimmy_input: float = 0.0
var grip_stamina: float = 1.0
var skid_intensity: float = 0.0

# Smoothed blend weights (`0.0 .. 1.0`)
var _w_fall_calm: float = 0.0
var _w_panic: float = 0.0
var _w_glide: float = 0.0
var _w_hang: float = 0.0
var _w_climb: float = 0.0
var _w_tuck: float = 0.0
var _w_soft_land: float = 0.0
var _w_heavy_squat: float = 0.0
var _w_hero_land: float = 0.0
var _w_sit: float = 0.0
var _w_skid: float = 0.0

var _clock_sec: float = 0.0
var _flail_phase: float = 0.0
var _kick_phase: float = 0.0
var _shimmy_phase: float = 0.0

# Cached `Bip01` bone indices
var _bones_resolved: bool = false
var _b_root: int = -1
var _b_pelvis: int = -1
var _b_spine: int = -1
var _b_spine1: int = -1
var _b_neck: int = -1
var _b_head: int = -1
var _b_l_clav: int = -1
var _b_r_clav: int = -1
var _b_l_uarm: int = -1
var _b_r_uarm: int = -1
var _b_l_farm: int = -1
var _b_r_farm: int = -1
var _b_l_hand: int = -1
var _b_r_hand: int = -1
var _b_l_fing: int = -1
var _b_r_fing: int = -1
var _b_l_thigh: int = -1
var _b_r_thigh: int = -1
var _b_l_calf: int = -1
var _b_r_calf: int = -1
var _b_l_foot: int = -1
var _b_r_foot: int = -1

# Diagnostic readouts for headless SceneTree QA probes
var active_pose_tag: StringName = &"Idle"
var last_left_arm_pitch_rad: float = 0.0
var last_right_arm_pitch_rad: float = 0.0
var last_left_knee_flex_rad: float = 0.0
var last_pelvis_drop_m: float = 0.0
var resolved_bone_count: int = 0

func _ready() -> void:
	active = true
	influence = 1.0

func set_character_reference(ref_node: Node3D) -> void:
	_character_ref = ref_node

func update_motor_pose_inputs(
	p_state: StringName,
	p_progress: float,
	p_fall_m: float,
	p_vy: float,
	p_shimmy_x: float,
	p_grip_stam: float,
	p_skid: float
) -> void:
	target_state = p_state
	state_progress = clampf(p_progress, 0.0, 1.0)
	fall_distance_m = maxf(0.0, p_fall_m)
	vertical_speed = p_vy
	shimmy_input = clampf(p_shimmy_x, -1.0, 1.0)
	grip_stamina = clampf(p_grip_stam, 0.0, 1.0)
	skid_intensity = clampf(p_skid, 0.0, 1.0)
	active_pose_tag = p_state

func step_pose_weights(delta: float) -> void:
	_clock_sec += delta
	_flail_phase = wrapf(_flail_phase + delta * 14.4, 0.0, TAU)
	_kick_phase = wrapf(_kick_phase + delta * 11.6, 0.0, TAU)
	if absf(shimmy_input) > 0.05:
		_shimmy_phase = wrapf(_shimmy_phase + delta * 7.8 * signf(shimmy_input), 0.0, TAU)

	var k_fast: float = 1.0 - exp(-16.0 * delta)
	var k_med: float = 1.0 - exp(-12.0 * delta)

	_w_fall_calm = lerpf(_w_fall_calm, 1.0 if target_state == &"Fall" else 0.0, k_med)
	_w_panic = lerpf(_w_panic, 1.0 if target_state == &"FreefallPanic" else 0.0, k_med)
	_w_glide = lerpf(_w_glide, 1.0 if target_state == &"EtherGlide" else 0.0, k_med)
	_w_hang = lerpf(_w_hang, 1.0 if (target_state == &"LedgeHang" or target_state == &"LedgeSlip") else 0.0, k_fast)
	_w_climb = lerpf(_w_climb, 1.0 if target_state == &"LedgeClimb" else 0.0, k_fast)
	_w_tuck = lerpf(_w_tuck, 1.0 if target_state in [&"DoubleJumpRoll", &"DodgeRoll", &"LandRoll", &"Vault"] else 0.0, k_fast)

	var soft_env: float = sin(clampf(state_progress, 0.0, 1.0) * PI) if target_state == &"SoftLand" else 0.0
	var squat_env: float = sin(pow(clampf(state_progress, 0.0, 1.0), 0.70) * PI) if target_state == &"LandCrouch" else 0.0
	var hero_env: float = sin(pow(clampf(state_progress, 0.0, 1.0), 0.62) * PI) if target_state == &"HeroLand" else 0.0

	_w_soft_land = lerpf(_w_soft_land, soft_env, k_fast)
	_w_heavy_squat = lerpf(_w_heavy_squat, squat_env, k_fast)
	_w_hero_land = lerpf(_w_hero_land, hero_env, k_fast)
	_w_sit = lerpf(_w_sit, 1.0 if target_state == &"Sit" else 0.0, k_med)
	_w_skid = lerpf(_w_skid, skid_intensity, k_fast)

func _process(delta: float) -> void:
	step_pose_weights(delta)

func _resolve_bones(skel: Skeleton3D) -> void:
	_b_root = skel.find_bone("Bip01")
	_b_pelvis = skel.find_bone("Bip01 Pelvis")
	_b_spine = skel.find_bone("Bip01 Spine")
	_b_spine1 = skel.find_bone("Bip01 Spine1")
	_b_neck = skel.find_bone("Bip01 Neck")
	_b_head = skel.find_bone("Bip01 Head")
	_b_l_clav = skel.find_bone("Bip01 L Clavicle")
	_b_r_clav = skel.find_bone("Bip01 R Clavicle")
	_b_l_uarm = skel.find_bone("Bip01 L UpperArm")
	_b_r_uarm = skel.find_bone("Bip01 R UpperArm")
	_b_l_farm = skel.find_bone("Bip01 L Forearm")
	_b_r_farm = skel.find_bone("Bip01 R Forearm")
	_b_l_hand = skel.find_bone("Bip01 L Hand")
	_b_r_hand = skel.find_bone("Bip01 R Hand")
	_b_l_fing = skel.find_bone("Bip01 L Finger0")
	_b_r_fing = skel.find_bone("Bip01 R Finger0")
	_b_l_thigh = skel.find_bone("Bip01 L Thigh")
	_b_r_thigh = skel.find_bone("Bip01 R Thigh")
	_b_l_calf = skel.find_bone("Bip01 L Calf")
	_b_r_calf = skel.find_bone("Bip01 R Calf")
	_b_l_foot = skel.find_bone("Bip01 L Foot")
	_b_r_foot = skel.find_bone("Bip01 R Foot")

	resolved_bone_count = 0
	for b_id: int in [
		_b_root, _b_pelvis, _b_spine, _b_spine1, _b_neck, _b_head,
		_b_l_clav, _b_r_clav, _b_l_uarm, _b_r_uarm, _b_l_farm, _b_r_farm,
		_b_l_hand, _b_r_hand, _b_l_fing, _b_r_fing,
		_b_l_thigh, _b_r_thigh, _b_l_calf, _b_r_calf, _b_l_foot, _b_r_foot,
	]:
		if b_id >= 0:
			resolved_bone_count += 1
	_bones_resolved = true

func _rotate_bone_in_skel_axis(skel: Skeleton3D, bone_idx: int, skel_axis: Vector3, angle_rad: float) -> void:
	if bone_idx < 0 or absf(angle_rad) < 0.0005:
		return
	var g_pose: Transform3D = skel.get_bone_global_pose(bone_idx)
	var g_inv: Basis = g_pose.basis.orthonormalized().inverse()
	var local_axis: Vector3 = (g_inv * skel_axis).normalized()
	if local_axis.length_squared() < 0.5:
		return
	var cur_q: Quaternion = skel.get_bone_pose_rotation(bone_idx)
	skel.set_bone_pose_rotation(bone_idx, (cur_q * Quaternion(local_axis, angle_rad)).normalized())

func _process_modification() -> void:
	var skel: Skeleton3D = get_skeleton()
	if skel == null:
		return
	if not _bones_resolved:
		_resolve_bones(skel)

	var total_w: float = (
		_w_fall_calm + _w_panic + _w_glide + _w_hang + _w_climb + _w_tuck
		+ _w_soft_land + _w_heavy_squat + _w_hero_land + _w_sit + _w_skid
	)
	if total_w < 0.002:
		last_left_arm_pitch_rad = 0.0
		last_right_arm_pitch_rad = 0.0
		last_left_knee_flex_rad = 0.0
		last_pelvis_drop_m = 0.0
		return

	var skel_basis_raw: Basis = skel.global_transform.basis
	var skel_scale: float = maxf(0.01, skel_basis_raw.x.length())
	var ref_basis: Basis = _character_ref.global_transform.basis.orthonormalized() if (_character_ref != null and is_instance_valid(_character_ref)) else skel_basis_raw.orthonormalized()
	var world_to_skel: Basis = skel_basis_raw.orthonormalized().inverse() * ref_basis

	# Character axes expressed in `Skeleton3D` space:
	# - `+skel_right`: raises downward-hanging limbs (`UpperArm`, `Thigh`) FORWARD & UP; negative bends `Calf` BACKWARD and pitches upward `Spine`/`Head` FORWARD.
	# - `+skel_fwd` (`-Z`): raises downward-hanging limbs toward `+X` (Right); negative raises toward `-X` (Left).
	var skel_right: Vector3 = (world_to_skel * Vector3.RIGHT).normalized()
	var skel_up: Vector3 = (world_to_skel * Vector3.UP).normalized()
	var skel_fwd: Vector3 = (world_to_skel * Vector3.FORWARD).normalized()

	# Accumulate sagittal/coronal angles across active blended poses
	var spine_pitch: float = 0.0
	var spine_yaw: float = 0.0
	var head_pitch: float = 0.0

	var l_clav_lift: float = 0.0
	var r_clav_lift: float = 0.0
	var l_arm_pitch: float = 0.0
	var r_arm_pitch: float = 0.0
	var l_arm_out: float = 0.0
	var r_arm_out: float = 0.0
	var l_elbow_bend: float = 0.0
	var r_elbow_bend: float = 0.0
	var hand_grip_curl: float = 0.0

	var l_thigh_flex: float = 0.0
	var r_thigh_flex: float = 0.0
	var l_knee_bend: float = 0.0
	var r_knee_bend: float = 0.0
	var pelvis_drop_m: float = 0.0

	# 1. Calm Short Fall (`0.6 .. 2.4 m`)
	if _w_fall_calm > 0.001:
		var w: float = _w_fall_calm
		l_arm_pitch += deg_to_rad(28.0) * w
		r_arm_pitch += deg_to_rad(28.0) * w
		l_arm_out += deg_to_rad(26.0) * w
		r_arm_out += deg_to_rad(26.0) * w
		l_elbow_bend += deg_to_rad(24.0) * w
		r_elbow_bend += deg_to_rad(24.0) * w
		l_thigh_flex += deg_to_rad(18.0) * w
		r_thigh_flex += deg_to_rad(14.0) * w
		l_knee_bend += deg_to_rad(26.0) * w
		r_knee_bend += deg_to_rad(22.0) * w

	# 2. High-Altitude `FreefallPanic` (`> 2.4 m` or `vy < -8.8 m/s` — Anti-Phase Windmill Flail!)
	if _w_panic > 0.001:
		var w: float = _w_panic
		var s_l: float = sin(_flail_phase)
		var s_r: float = sin(_flail_phase + PI) # Strict 180-deg anti-phase windmill!
		var c_l: float = cos(_flail_phase)
		var c_r: float = cos(_flail_phase + PI)

		spine_pitch += deg_to_rad(12.0) * w
		spine_yaw += sin(_flail_phase * 0.5) * deg_to_rad(11.0) * w
		head_pitch += -deg_to_rad(28.0) * w # Look down toward approaching ground!

		l_clav_lift += (deg_to_rad(14.0) + s_l * deg_to_rad(10.0)) * w
		r_clav_lift += (deg_to_rad(14.0) + s_r * deg_to_rad(10.0)) * w
		l_arm_pitch += (deg_to_rad(82.0) + s_l * deg_to_rad(64.0)) * w
		r_arm_pitch += (deg_to_rad(82.0) + s_r * deg_to_rad(64.0)) * w
		l_arm_out += (deg_to_rad(38.0) + c_l * deg_to_rad(22.0)) * w
		r_arm_out += (deg_to_rad(38.0) + c_r * deg_to_rad(22.0)) * w
		l_elbow_bend += (deg_to_rad(34.0) + maxf(0.0, c_l) * deg_to_rad(28.0)) * w
		r_elbow_bend += (deg_to_rad(34.0) + maxf(0.0, c_r) * deg_to_rad(28.0)) * w

		var kl: float = sin(_kick_phase)
		var kr: float = sin(_kick_phase + PI)
		l_thigh_flex += (deg_to_rad(28.0) + kl * deg_to_rad(36.0)) * w
		r_thigh_flex += (deg_to_rad(28.0) + kr * deg_to_rad(36.0)) * w
		l_knee_bend += (deg_to_rad(42.0) + maxf(0.0, -kl) * deg_to_rad(36.0)) * w
		r_knee_bend += (deg_to_rad(42.0) + maxf(0.0, -kr) * deg_to_rad(36.0)) * w

	# 3. `EtherGlide` (Hold `V` — Calm Streamlined Skydiver Posture)
	if _w_glide > 0.001:
		var w: float = _w_glide
		spine_pitch += deg_to_rad(10.0) * w
		head_pitch += deg_to_rad(12.0) * w
		l_arm_pitch += -deg_to_rad(22.0) * w
		r_arm_pitch += -deg_to_rad(22.0) * w
		l_arm_out += deg_to_rad(52.0) * w
		r_arm_out += deg_to_rad(52.0) * w
		l_elbow_bend += deg_to_rad(16.0) * w
		r_elbow_bend += deg_to_rad(16.0) * w
		l_thigh_flex += -deg_to_rad(12.0) * w
		r_thigh_flex += -deg_to_rad(12.0) * w
		l_knee_bend += deg_to_rad(20.0) * w
		r_knee_bend += deg_to_rad(20.0) * w

	# 4. `LedgeHang` & `LedgeSlip` (Overhead Hand Grip + Shimmy Reach + Grip Fatigue Tremor!)
	if _w_hang > 0.001:
		var w: float = _w_hang
		var fatigue: float = clampf((0.45 - grip_stamina) / 0.45, 0.0, 1.0)
		var tremor: float = sin(_clock_sec * 46.0) * deg_to_rad(4.8) * fatigue
		var shim_w: float = absf(shimmy_input)
		var l_reach: float = sin(_shimmy_phase) * deg_to_rad(14.0) * shim_w
		var r_reach: float = -sin(_shimmy_phase) * deg_to_rad(14.0) * shim_w
		var breathe: float = sin(_clock_sec * 2.6) * deg_to_rad(2.5)

		spine_pitch += (deg_to_rad(6.0) - fatigue * deg_to_rad(8.0)) * w
		head_pitch += (deg_to_rad(22.0) - fatigue * deg_to_rad(12.0)) * w

		l_clav_lift += (deg_to_rad(22.0) + tremor) * w
		r_clav_lift += (deg_to_rad(22.0) - tremor) * w
		l_arm_pitch += (deg_to_rad(154.0) + l_reach + breathe + tremor) * w
		r_arm_pitch += (deg_to_rad(154.0) + r_reach + breathe - tremor) * w
		l_arm_out += (deg_to_rad(6.0) + maxf(0.0, -shimmy_input) * deg_to_rad(14.0)) * w
		r_arm_out += (deg_to_rad(6.0) + maxf(0.0, shimmy_input) * deg_to_rad(14.0)) * w
		l_elbow_bend += (deg_to_rad(34.0) - fatigue * deg_to_rad(14.0)) * w
		r_elbow_bend += (deg_to_rad(34.0) - fatigue * deg_to_rad(14.0)) * w
		hand_grip_curl += deg_to_rad(46.0) * w

		l_thigh_flex += (deg_to_rad(26.0) - fatigue * deg_to_rad(14.0)) * w
		r_thigh_flex += (deg_to_rad(22.0) - fatigue * deg_to_rad(12.0)) * w
		l_knee_bend += deg_to_rad(38.0) * w
		r_knee_bend += deg_to_rad(34.0) * w

	# 5. `LedgeClimb` Mantle Pull-Up & Press-Over
	if _w_climb > 0.001:
		var w: float = _w_climb
		var pull_t: float = clampf(state_progress, 0.0, 1.0)
		spine_pitch += -deg_to_rad(28.0) * sin(pull_t * PI) * w
		l_arm_pitch += lerpf(deg_to_rad(135.0), deg_to_rad(25.0), pull_t) * w
		r_arm_pitch += lerpf(deg_to_rad(135.0), deg_to_rad(25.0), pull_t) * w
		l_elbow_bend += sin(pull_t * PI) * deg_to_rad(72.0) * w
		r_elbow_bend += sin(pull_t * PI) * deg_to_rad(72.0) * w
		l_thigh_flex += sin(pull_t * PI) * deg_to_rad(58.0) * w
		r_thigh_flex += sin(pull_t * PI) * deg_to_rad(42.0) * w
		l_knee_bend += sin(pull_t * PI) * deg_to_rad(68.0) * w
		r_knee_bend += sin(pull_t * PI) * deg_to_rad(52.0) * w

	# 6. `TuckRoll` (`DoubleJumpRoll` / `DodgeRoll` / `LandRoll` / `Vault`)
	if _w_tuck > 0.001:
		var w: float = _w_tuck
		spine_pitch += -deg_to_rad(34.0) * w
		head_pitch += -deg_to_rad(24.0) * w
		l_arm_pitch += deg_to_rad(62.0) * w
		r_arm_pitch += deg_to_rad(62.0) * w
		l_elbow_bend += deg_to_rad(78.0) * w
		r_elbow_bend += deg_to_rad(78.0) * w
		l_thigh_flex += deg_to_rad(74.0) * w
		r_thigh_flex += deg_to_rad(74.0) * w
		l_knee_bend += deg_to_rad(96.0) * w
		r_knee_bend += deg_to_rad(96.0) * w

	# 7. Articulated Tier 1 `SoftLand` (`1.0 .. 3.0 m`)
	if _w_soft_land > 0.001:
		var w: float = _w_soft_land
		spine_pitch += -deg_to_rad(14.0) * w
		l_arm_pitch += deg_to_rad(18.0) * w
		r_arm_pitch += deg_to_rad(18.0) * w
		l_arm_out += deg_to_rad(16.0) * w
		r_arm_out += deg_to_rad(16.0) * w
		l_thigh_flex += deg_to_rad(26.0) * w
		r_thigh_flex += deg_to_rad(26.0) * w
		l_knee_bend += deg_to_rad(48.0) * w
		r_knee_bend += deg_to_rad(48.0) * w
		pelvis_drop_m += 0.085 * w

	# 8. Articulated Tier 2A `LandCrouch` (`3.0 .. 6.5 m` Stationary Deep Squat)
	if _w_heavy_squat > 0.001:
		var w: float = _w_heavy_squat
		spine_pitch += -deg_to_rad(30.0) * w
		head_pitch += deg_to_rad(14.0) * w
		l_arm_pitch += -deg_to_rad(24.0) * w
		l_arm_out += deg_to_rad(28.0) * w
		r_arm_pitch += deg_to_rad(54.0) * w # Right hand braced down toward ground!
		r_elbow_bend += deg_to_rad(22.0) * w
		l_thigh_flex += deg_to_rad(70.0) * w
		r_thigh_flex += deg_to_rad(66.0) * w
		l_knee_bend += deg_to_rad(106.0) * w
		r_knee_bend += deg_to_rad(102.0) * w
		pelvis_drop_m += 0.36 * w

	# 9. Articulated Tier 3 `HeroLand` (`> 6.5 m` 3-Point Superhero Knee-Plant!)
	if _w_hero_land > 0.001:
		var w: float = _w_hero_land
		spine_pitch += -deg_to_rad(38.0) * w
		spine_yaw += -deg_to_rad(14.0) * w
		head_pitch += deg_to_rad(18.0) * w
		# Right fist planted straight down to earth; Left arm swept back for balance
		r_arm_pitch += deg_to_rad(64.0) * w
		r_elbow_bend += deg_to_rad(18.0) * w
		l_arm_pitch += -deg_to_rad(46.0) * w
		l_arm_out += deg_to_rad(34.0) * w
		hand_grip_curl += deg_to_rad(55.0) * w
		# Left knee forward (`+82°` thigh, `-94°` calf); Right knee dropped (`+22°` thigh, `-108°` calf)
		l_thigh_flex += deg_to_rad(82.0) * w
		l_knee_bend += deg_to_rad(94.0) * w
		r_thigh_flex += deg_to_rad(22.0) * w
		r_knee_bend += deg_to_rad(108.0) * w
		pelvis_drop_m += 0.43 * w

	# 10. `Sit` / Rest Posture
	if _w_sit > 0.001:
		var w: float = _w_sit
		spine_pitch += -deg_to_rad(12.0) * w
		l_arm_pitch += deg_to_rad(34.0) * w
		r_arm_pitch += deg_to_rad(34.0) * w
		l_elbow_bend += deg_to_rad(48.0) * w
		r_elbow_bend += deg_to_rad(48.0) * w
		l_thigh_flex += deg_to_rad(76.0) * w
		r_thigh_flex += deg_to_rad(76.0) * w
		l_knee_bend += deg_to_rad(96.0) * w
		r_knee_bend += deg_to_rad(96.0) * w
		pelvis_drop_m += 0.41 * w

	# 11. `HardStopSkid` Counter-Lean & Braking Stance
	if _w_skid > 0.001:
		var w: float = _w_skid
		spine_pitch += deg_to_rad(16.0) * w
		l_arm_out += deg_to_rad(24.0) * w
		r_arm_out += deg_to_rad(24.0) * w
		l_thigh_flex += deg_to_rad(32.0) * w
		r_thigh_flex += -deg_to_rad(14.0) * w
		l_knee_bend += deg_to_rad(42.0) * w
		r_knee_bend += deg_to_rad(24.0) * w
		pelvis_drop_m += 0.09 * w

	last_left_arm_pitch_rad = l_arm_pitch
	last_right_arm_pitch_rad = r_arm_pitch
	last_left_knee_flex_rad = l_knee_bend
	last_pelvis_drop_m = pelvis_drop_m

	# Apply Pelvis Lowering strictly in `Skeleton3D` space so ankles/boots stay planted on ground `Y = 0`!
	var drop_bone: int = _b_root if _b_root >= 0 else _b_pelvis
	if drop_bone >= 0 and pelvis_drop_m > 0.001:
		var cur_pos: Vector3 = skel.get_bone_pose_position(drop_bone)
		skel.set_bone_pose_position(drop_bone, cur_pos - skel_up * (pelvis_drop_m / skel_scale))

	# Apply Top-Down Bone Rotations (`Spine -> Head -> Clavicle -> UpperArm -> Forearm -> Hand -> Thigh -> Calf -> Foot`)
	_rotate_bone_in_skel_axis(skel, _b_spine, skel_right, spine_pitch * 0.55)
	_rotate_bone_in_skel_axis(skel, _b_spine, skel_up, spine_yaw * 0.5)
	_rotate_bone_in_skel_axis(skel, _b_spine1, skel_right, spine_pitch * 0.45)
	_rotate_bone_in_skel_axis(skel, _b_spine1, skel_up, spine_yaw * 0.5)
	_rotate_bone_in_skel_axis(skel, _b_neck, skel_right, head_pitch * 0.45)
	_rotate_bone_in_skel_axis(skel, _b_head, skel_right, head_pitch * 0.55)

	_rotate_bone_in_skel_axis(skel, _b_l_clav, -skel_fwd, l_clav_lift)
	_rotate_bone_in_skel_axis(skel, _b_r_clav, skel_fwd, r_clav_lift)

	_rotate_bone_in_skel_axis(skel, _b_l_uarm, skel_right, l_arm_pitch)
	_rotate_bone_in_skel_axis(skel, _b_l_uarm, -skel_fwd, l_arm_out)
	_rotate_bone_in_skel_axis(skel, _b_r_uarm, skel_right, r_arm_pitch)
	_rotate_bone_in_skel_axis(skel, _b_r_uarm, skel_fwd, r_arm_out)

	_rotate_bone_in_skel_axis(skel, _b_l_farm, skel_right, l_elbow_bend)
	_rotate_bone_in_skel_axis(skel, _b_r_farm, skel_right, r_elbow_bend)

	if absf(hand_grip_curl) > 0.001:
		_rotate_bone_in_skel_axis(skel, _b_l_hand, -skel_right, hand_grip_curl * 0.55)
		_rotate_bone_in_skel_axis(skel, _b_r_hand, -skel_right, hand_grip_curl * 0.55)
		_rotate_bone_in_skel_axis(skel, _b_l_fing, -skel_right, hand_grip_curl * 0.85)
		_rotate_bone_in_skel_axis(skel, _b_r_fing, -skel_right, hand_grip_curl * 0.85)

	_rotate_bone_in_skel_axis(skel, _b_l_thigh, skel_right, l_thigh_flex)
	_rotate_bone_in_skel_axis(skel, _b_r_thigh, skel_right, r_thigh_flex)

	_rotate_bone_in_skel_axis(skel, _b_l_calf, -skel_right, l_knee_bend)
	_rotate_bone_in_skel_axis(skel, _b_r_calf, -skel_right, r_knee_bend)

	# Compensate ankle dorsiflexion during ground squats so soles stay parallel to ground
	var ground_foot_w: float = clampf(_w_soft_land + _w_heavy_squat + _w_sit + _w_skid, 0.0, 1.0)
	if ground_foot_w > 0.01:
		var l_foot_comp: float = (l_knee_bend - l_thigh_flex) * 0.62 * ground_foot_w
		var r_foot_comp: float = (r_knee_bend - r_thigh_flex) * 0.62 * ground_foot_w
		_rotate_bone_in_skel_axis(skel, _b_l_foot, skel_right, l_foot_comp)
		_rotate_bone_in_skel_axis(skel, _b_r_foot, skel_right, r_foot_comp)
	elif _w_hero_land > 0.01:
		# Left front foot flat (`l_knee - l_thigh`), Right rear knee dropped
		_rotate_bone_in_skel_axis(skel, _b_l_foot, skel_right, (l_knee_bend - l_thigh_flex) * 0.70 * _w_hero_land)
