import * as THREE from 'three';
import type { AnimusKey, CameraMode } from '../etherTypes';
import type { CoraLocomotionInput } from '../world/heroAndAnimus';

export type StageMode = 'showcase' | 'explore' | 'photo';
export type PhotoPresetId = 'hero' | 'mirror' | 'archipelago' | 'novus';

export interface ExplorePortalPrompt {
  id: string;
  label: string;
  subtitle: string;
  route: string;
  screenX: number;
  screenY: number;
  visible: boolean;
  distance: number;
}

export interface ExploreHudSnapshot {
  activeAnimus: AnimusKey;
  shardsCollected: number;
  shardsTotal: number;
  collectedIds: number[];
  dashCooldownRatio: number;
  novaCooldownRatio: number;
  isHovering: boolean;
  isPointerLocked: boolean;
  nearbyPortal: { id: string; label: string; subtitle: string; route: string } | null;
}

export interface SanctuaryControllerHost {
  camera: THREE.PerspectiveCamera;
  domElement: HTMLElement;
  sampleHeight(x: number, z: number): number;
  isWalkable(x: number, z: number): boolean;
  getWalkableRadius(): number;
  getObstacles(): ReadonlyArray<{ x: number; z: number; radius: number }>;
  getPortals(): ReadonlyArray<{
    id: string;
    label: string;
    subtitle: string;
    route: string;
    x: number;
    y: number;
    z: number;
  }>;
  getShards(): ReadonlyArray<{
    id: number;
    title: string;
    lore: string;
    x: number;
    y: number;
    z: number;
  }>;
  getHeroPosition(): THREE.Vector3;
  setHeroTransform(x: number, y: number, z: number, yaw: number): void;
  setHeroLocomotion(input: CoraLocomotionInput): void;
  playHeroCast(): void;
  onNovaCast(): void;
  getActiveAnimus(): AnimusKey | null;
  getAnimusHeight(key: AnimusKey): number;
  setAnimusFollowTransform(
    key: AnimusKey,
    x: number,
    groundY: number,
    z: number,
    yaw: number,
    instant?: boolean,
  ): void;
  onDash(pos: THREE.Vector3, forward: THREE.Vector3): void;
  onJumpHover(pos: THREE.Vector3): void;
  onEtherNova(pos: THREE.Vector3): void;
  onPortalPromptUpdate(prompt: ExplorePortalPrompt | null): void;
  onPortalActivate(portal: {
    id: string;
    label: string;
    route: string;
    x: number;
    y: number;
    z: number;
  }): void;
  onShardCollect(
    shard: {
      id: number;
      title: string;
      lore: string;
      x: number;
      y: number;
      z: number;
    },
    totalCollected: number,
  ): void;
  onHudSnapshot(snapshot: ExploreHudSnapshot): void;
  onRequestExitExplore(): void;
  onRequestAnimus(key: AnimusKey): void;
  onRequestTogglePhoto(): void;
  onMovementAudio(speedNorm: number, hovering: boolean, daisProximity: number): void;
  onChromaticKick(amount: number): void;
  onCameraShake(amount: number): void;
}

interface CameraPose {
  pos: THREE.Vector3;
  look: THREE.Vector3;
  fov: number;
}

const SHARD_STORAGE_KEY = 'rfo-sanctuary-shards';

// Canonical Sanctuary layout coordinates
const SHOWCASE_HERO_X = -0.72;
const SHOWCASE_HERO_Y = 0.45;
const SHOWCASE_HERO_Z = 0.35;
// Cora's Absolut Zero GLB faces local +Z; yaw = 0.24 faces the +Z showcase camera angled gently toward her Animus
const SHOWCASE_HERO_YAW = 0.24;

const SHOWCASE_ANIMUS_X = 1.42;
const SHOWCASE_ANIMUS_Y = 0.45;
const SHOWCASE_ANIMUS_Z = -0.35;
const SHOWCASE_ANIMUS_YAW = Math.PI - 0.28;

const POOL_RADIUS = 4.35;
const DAIS_RADIUS = 7.22;

// Showcase framing baselines (camera on +Z looking north toward -Z open Planet Novus & Aurora sightline)
// Heroic low-angle framing: preserves full mirror pool reflection in lower third while lifting starry sky,
// Aurora Borealis (v1), and volcanic storm clouds (v2) cleanly into the upper half of the frame.
const SHOWCASE_HERO_POS = new THREE.Vector3(-0.34, 2.25, 10.35);
const SHOWCASE_HERO_LOOK = new THREE.Vector3(0.32, 2.58, -0.1);
const SHOWCASE_HERO_FOV = 40;

// Cardinal +Z -> -Z Stratosphere establishing shot centered symmetrically between the diagonal obelisks
// (45/135/225/315 deg): foreground jagged cliffs (lower ~25%), 4-obelisk dais & flanking broken bridges
// (middle ~45%), curved Planet Novus limb + Aurora Borealis / volcanic storm sky (upper ~30%).
const SHOWCASE_AERIAL_POS = new THREE.Vector3(0.0, 11.4, 41.5);
const SHOWCASE_AERIAL_LOOK = new THREE.Vector3(0.0, 5.2, -12.0);
const SHOWCASE_AERIAL_FOV = 44;

// Explore physics tuning
const MOVE_ACCEL = 24.0;
const MOVE_FRICTION = 11.0;
const MAX_RUN_SPEED = 6.8;
const JUMP_VELOCITY = 7.8;
const GRAVITY = 18.5;
const MAX_GLIDE_DESCENT = -1.85;
const COYOTE_TIME = 0.11;
const JUMP_BUFFER_TIME = 0.1;

const DASH_SPEED = 18.5;
const DASH_DURATION = 0.24;
const DASH_COOLDOWN = 1.6;
const DASH_FOV_KICK = 9.0;
const DASH_CHROMA_KICK = 0.0038;
const DASH_SHAKE = 0.22;

const NOVA_COOLDOWN = 2.2;
const NOVA_SHAKE = 0.26;

const PORTAL_INTERACT_RADIUS = 3.8;
const PORTAL_PROMPT_Y_OFFSET = 3.2;
const PORTAL_ACTIVATE_COOLDOWN = 0.6;
const SHARD_COLLECT_RADIUS = 2.2;

const HERO_COLLISION_RADIUS = 0.45;
const CLIFF_MARGIN = 0.55;

const EXPLORE_PITCH_MIN = -0.12;
const EXPLORE_PITCH_MAX = 1.18;
const EXPLORE_DIST_MIN = 3.4;
const EXPLORE_DIST_MAX = 22.0;
const EXPLORE_DIST_DEFAULT = 6.4;
const EXPLORE_FOV = 44;
const CAMERA_GROUND_CLEARANCE = 0.55;

const PHOTO_DIST_MIN = 2.2;
const PHOTO_DIST_MAX = 55.0;
const PHOTO_PITCH_MIN = -1.42;
const PHOTO_PITCH_MAX = 1.42;
const PHOTO_FOV_MIN = 18;
const PHOTO_FOV_MAX = 85;

const HUD_COOLDOWN_INTERVAL = 1 / 12; // ~12 Hz throttled cooldown bar ticks
const CLICK_DRAG_THRESHOLD_PX = 6;

const DIGIT_ANIMUS_MAP: Record<string, AnimusKey> = {
  Digit1: 'isis',
  Digit2: 'paimon',
  Digit3: 'hecate',
  Digit4: 'inanna',
};

// Module-level zero-GC scratch math objects
const _vA = new THREE.Vector3();
const _vB = new THREE.Vector3();
const _vC = new THREE.Vector3();
const _vD = new THREE.Vector3();
const _vE = new THREE.Vector3();
const _vRight = new THREE.Vector3();
const _vUp = new THREE.Vector3();
const _vForward = new THREE.Vector3();
const _sph = new THREE.Spherical();
const _proj = new THREE.Vector3();
const _worldUp = new THREE.Vector3(0, 1, 0);

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  if (dt <= 0) return current;
  return target + (current - target) * Math.exp(-lambda * dt);
}

function quinticSmoothstep(t: number): number {
  const k = t <= 0 ? 0 : t >= 1 ? 1 : t;
  return k * k * k * (k * (k * 6 - 15) + 10);
}

function wrapAngle(angle: number): number {
  let a = (angle + Math.PI) % (Math.PI * 2);
  if (a < 0) a += Math.PI * 2;
  return a - Math.PI;
}

function shortestAngleDiff(from: number, to: number): number {
  return wrapAngle(to - from);
}

function expDecayAngle(current: number, target: number, lambda: number, dt: number): number {
  if (dt <= 0) return current;
  const diff = shortestAngleDiff(current, target);
  return wrapAngle(current + diff * (1 - Math.exp(-lambda * dt)));
}

function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v;
}

function loadPersistedShardIds(): number[] {
  if (typeof window === 'undefined' || !window.sessionStorage) return [];
  try {
    const raw = window.sessionStorage.getItem(SHARD_STORAGE_KEY);
    if (!raw) return [];
    const parsed: unknown = JSON.parse(raw);
    if (!Array.isArray(parsed)) return [];
    const unique = new Set<number>();
    for (let i = 0; i < parsed.length; i++) {
      const item = parsed[i];
      if (typeof item === 'number' && Number.isInteger(item) && item >= 0) {
        unique.add(item);
      }
    }
    return Array.from(unique).sort((a, b) => a - b);
  } catch {
    return [];
  }
}

function savePersistedShardIds(ids: readonly number[]): void {
  if (typeof window === 'undefined' || !window.sessionStorage) return;
  try {
    window.sessionStorage.setItem(SHARD_STORAGE_KEY, JSON.stringify(ids));
  } catch {
    // Ignore storage quota or private-mode security errors
  }
}

/**
 * Unified zero-GC camera, Playable Explore Mode, and Photo Mode controller for the
 * Floating Glacial Iceberg Sanctuary.
 */
export class SanctuaryController {
  private readonly host: SanctuaryControllerHost;

  private mode: StageMode = 'showcase';
  private cameraMode: CameraMode = 'hero';
  private reducedMotion = false;
  private paused = false;
  private disposed = false;

  // Showcase camera blend & subtle interaction state
  private readonly camFrom: CameraPose = {
    pos: SHOWCASE_HERO_POS.clone(),
    look: SHOWCASE_HERO_LOOK.clone(),
    fov: SHOWCASE_HERO_FOV,
  };
  private readonly camTo: CameraPose = {
    pos: SHOWCASE_HERO_POS.clone(),
    look: SHOWCASE_HERO_LOOK.clone(),
    fov: SHOWCASE_HERO_FOV,
  };
  private readonly liveBasePos = SHOWCASE_HERO_POS.clone();
  private readonly liveBaseLook = SHOWCASE_HERO_LOOK.clone();
  private readonly liveCamPos = SHOWCASE_HERO_POS.clone();
  private readonly liveCamLook = SHOWCASE_HERO_LOOK.clone();
  private liveBaseFov = SHOWCASE_HERO_FOV;

  private camBlend = 1;
  private camDur = 1.28;
  private travelLift = 0;
  private travelSweep = 0;

  private showcaseYaw = 0;
  private showcaseYawT = 0;
  private showcasePitch = 0;
  private showcasePitchT = 0;
  private showcaseDolly = 0;
  private showcaseDollyT = 0;
  private mouseNormX = 0;
  private mouseNormY = 0;
  private mouseNormXT = 0;
  private mouseNormYT = 0;

  // Explore hero physics & locomotion state
  private heroX = SHOWCASE_HERO_X;
  private heroY = SHOWCASE_HERO_Y;
  private heroZ = SHOWCASE_HERO_Z;
  private heroYaw = SHOWCASE_HERO_YAW;
  private velX = 0;
  private velY = 0;
  private velZ = 0;
  private isGrounded = true;
  private isHovering = false;
  private hoverActivatedThisAirborne = false;
  private coyoteTimer = 0;
  private jumpBufferTimer = 0;

  private locBank = 0;
  private locPitch = 0;
  private locHoverLift = 0;
  private readonly locomotionScratch: CoraLocomotionInput = {
    speedNorm: 0,
    bankAngle: 0,
    pitchAngle: 0,
    hoverLift: 0,
    hovering: false,
    grounded: true,
    velY: 0,
    dashing: false,
    justJumped: false,
    justLanded: false,
    dt: 0.016,
  };

  // Abilities & feedback
  private dashTimeLeft = 0;
  private dashCooldown = 0;
  private dashDirX = 0;
  private dashDirZ = 1;
  private novaCooldown = 0;
  private portalCooldown = 0;

  private fovKick = 0;
  private shake = 0;

  // Explore 3rd-person orbit camera state
  private exploreYaw = 0;
  private exploreYawT = 0;
  private explorePitch = 0.24;
  private explorePitchT = 0.24;
  private exploreDist = EXPLORE_DIST_DEFAULT;
  private exploreDistT = EXPLORE_DIST_DEFAULT;
  private exploreCamBlend = 1;

  // Dynamic Animus spring-damped companion state
  private animusX = SHOWCASE_ANIMUS_X;
  private animusZ = SHOWCASE_ANIMUS_Z;
  private animusVx = 0;
  private animusVz = 0;
  private animusYaw = SHOWCASE_ANIMUS_YAW;
  private lastTrackedAnimus: AnimusKey | null = null;

  // Photo Mode free 3D orbit/pan camera state
  private readonly photoTarget = SHOWCASE_HERO_LOOK.clone();
  private readonly photoTargetT = SHOWCASE_HERO_LOOK.clone();
  private photoYaw = -0.09;
  private photoYawT = -0.09;
  private photoPitch = 0.07;
  private photoPitchT = 0.07;
  private photoDist = 9.75;
  private photoDistT = 9.75;
  private photoFov = SHOWCASE_HERO_FOV;
  private photoFovT = SHOWCASE_HERO_FOV;

  // Input state (keyboard + pointer + touch virtual controls)
  private readonly heldKeys = new Set<string>();
  private virtualMoveX = 0;
  private virtualMoveZ = 0;
  private virtualJumpHeld = false;
  private jumpKeyHeld = false;

  private activePointerId: number | null = null;
  private pointerButton = -1;
  private pointerLastX = 0;
  private pointerLastY = 0;
  private pointerDragDist = 0;
  private pointerShiftPan = false;
  private isPointerLocked = false;
  private lastPointerLockReleaseAt = 0;

  // Collectibles & portal tracking
  private readonly collectedShardSet = new Set<number>();
  private collectedShardIds: number[] = [];
  private portalPromptVisible = false;
  private nearbyPortalId: string | null = null;
  private nearbyPortalIndex = -1;
  private readonly portalPromptScratch: ExplorePortalPrompt = {
    id: '',
    label: '',
    subtitle: '',
    route: '',
    screenX: 0,
    screenY: 0,
    visible: false,
    distance: 0,
  };

  // Throttled HUD snapshot cache (zero per-frame React churn)
  private hudDirty = true;
  private hudThrottleAccum = 0;
  private lastHudAnimus: AnimusKey = 'isis';
  private lastHudShardsCollected = -1;
  private lastHudShardsTotal = -1;
  private lastHudHovering = false;
  private lastHudPointerLocked = false;
  private lastHudPortalId: string | null = null;
  private lastHudDashRatio = -1;
  private lastHudNovaRatio = -1;

  // Audio reset tracker outside explore mode
  private movementAudioZeroed = false;

  constructor(host: SanctuaryControllerHost) {
    this.host = host;

    const restored = loadPersistedShardIds();
    for (let i = 0; i < restored.length; i++) {
      const id = restored[i];
      if (id !== undefined) {
        this.collectedShardSet.add(id);
      }
    }
    this.collectedShardIds = restored;

    // Seed hero & camera cleanly from host initial state
    const initHero = this.host.getHeroPosition();
    if (Number.isFinite(initHero.x) && Number.isFinite(initHero.z)) {
      this.heroX = initHero.x;
      this.heroZ = initHero.z;
      this.heroY = this.host.sampleHeight(this.heroX, this.heroZ);
    }

    this.computeShowcaseShotPose(this.cameraMode, this.camTo);
    this.camFrom.pos.copy(this.camTo.pos);
    this.camFrom.look.copy(this.camTo.look);
    this.camFrom.fov = this.camTo.fov;
    this.liveBasePos.copy(this.camTo.pos);
    this.liveBaseLook.copy(this.camTo.look);
    this.liveCamPos.copy(this.camTo.pos);
    this.liveCamLook.copy(this.camTo.look);
    this.liveBaseFov = this.camTo.fov;

    this.bindEvents();
  }

  // ---------------------------------------------------------------------------
  // Public API
  // ---------------------------------------------------------------------------

  public getMode(): StageMode {
    return this.mode;
  }

  public setMode(mode: StageMode, instant = false): void {
    if (this.disposed) return;
    if (mode === this.mode && !instant) return;

    const prevMode = this.mode;
    this.mode = mode;

    // Clear active pointer drag and held movement keys across mode transitions
    this.clearPointerDrag();
    this.heldKeys.clear();
    this.jumpKeyHeld = false;
    this.virtualMoveX = 0;
    this.virtualMoveZ = 0;
    this.virtualJumpHeld = false;

    if (mode !== 'explore' && this.isPointerLocked) {
      this.releasePointerLockSafe();
    }

    if (mode === 'explore') {
      this.movementAudioZeroed = false;
      this.velX = 0;
      this.velY = 0;
      this.velZ = 0;
      this.dashTimeLeft = 0;
      this.isGrounded = true;
      this.isHovering = false;
      this.hoverActivatedThisAirborne = false;

      // Sync hero coordinates from live stage position
      const pos = this.host.getHeroPosition();
      this.heroX = Number.isFinite(pos.x) ? pos.x : SHOWCASE_HERO_X;
      this.heroZ = Number.isFinite(pos.z) ? pos.z : SHOWCASE_HERO_Z;
      this.heroY = this.host.sampleHeight(this.heroX, this.heroZ);

      // Initialize 3rd-person orbit seamlessly behind Cora along current view direction
      _vA.copy(this.liveCamPos).sub(this.liveCamLook);
      const horizLen = Math.hypot(_vA.x, _vA.z);
      if (horizLen > 0.05) {
        this.exploreYaw = Math.atan2(_vA.x, _vA.z);
        this.exploreYawT = this.exploreYaw;
      } else {
        this.exploreYaw = 0;
        this.exploreYawT = 0;
      }
      this.explorePitch = 0.24;
      this.explorePitchT = 0.24;
      this.exploreDist = EXPLORE_DIST_DEFAULT;
      this.exploreDistT = EXPLORE_DIST_DEFAULT;
      this.camFrom.pos.copy(this.liveCamPos);
      this.camFrom.look.copy(this.liveCamLook);
      this.camFrom.fov = this.host.camera.fov || EXPLORE_FOV;
      this.exploreCamBlend = instant || this.reducedMotion ? 1 : 0;

      if (this.exploreCamBlend >= 1) {
        const anchorY = this.heroY + 1.48;
        const cosP = Math.cos(this.explorePitch);
        const sinP = Math.sin(this.explorePitch);
        this.liveBaseLook.set(this.heroX, anchorY, this.heroZ);
        this.liveBasePos.set(
          this.heroX + Math.sin(this.exploreYaw) * cosP * this.exploreDist,
          anchorY + sinP * this.exploreDist,
          this.heroZ + Math.cos(this.exploreYaw) * cosP * this.exploreDist,
        );
        const terrainY = this.host.sampleHeight(this.liveBasePos.x, this.liveBasePos.z);
        if (Number.isFinite(terrainY)) {
          const minCamY = terrainY + CAMERA_GROUND_CLEARANCE;
          if (this.liveBasePos.y < minCamY) this.liveBasePos.y = minCamY;
        }
        this.liveBaseFov = EXPLORE_FOV;
        this.applyCameraImmediately(this.liveBasePos, this.liveBaseLook, EXPLORE_FOV);
      }

      // Seed companion follower from showcase spot if coming from showcase (smooth glide, zero snap)
      if (prevMode === 'showcase') {
        this.animusX = SHOWCASE_ANIMUS_X;
        this.animusZ = SHOWCASE_ANIMUS_Z;
        this.animusVx = 0;
        this.animusVz = 0;
        this.animusYaw = SHOWCASE_ANIMUS_YAW;
        this.lastTrackedAnimus = this.host.getActiveAnimus();
      }

      this.hudDirty = true;
      this.emitHudSnapshot(true);
    } else if (mode === 'photo') {
      this.clearPortalPrompt();
      this.syncPhotoStateFromLiveCamera();
      this.zeroMovementAudioOnce();
    } else {
      // Returning to 'showcase'
      this.clearPortalPrompt();
      this.zeroMovementAudioOnce();
      this.resetToShowcaseOrigin(instant);
    }
  }

  public setCameraMode(mode: CameraMode, instant = false): void {
    if (this.disposed) return;

    const isReframing = mode === this.cameraMode && this.mode === 'showcase';
    this.camDur = isReframing ? 1.28 : 2.9;
    this.travelLift = isReframing ? 0.26 : 9.5;
    this.travelSweep = isReframing ? 0 : mode === 'aerial' ? 11.5 : -9.5;

    this.camFrom.pos.copy(this.liveBasePos);
    this.camFrom.look.copy(this.liveBaseLook);
    this.camFrom.fov = this.liveBaseFov;

    this.cameraMode = mode;
    this.computeShowcaseShotPose(mode, this.camTo);
    this.camBlend = instant || this.reducedMotion ? 1 : 0;

    if (instant || this.reducedMotion) {
      this.showcaseYaw = 0;
      this.showcaseYawT = 0;
      this.showcasePitch = 0;
      this.showcasePitchT = 0;
      this.showcaseDolly = 0;
      this.showcaseDollyT = 0;
      this.mouseNormX = 0;
      this.mouseNormY = 0;
      this.mouseNormXT = 0;
      this.mouseNormYT = 0;
      this.liveBasePos.copy(this.camTo.pos);
      this.liveBaseLook.copy(this.camTo.look);
      this.liveBaseFov = this.camTo.fov;
      if (this.mode === 'showcase') {
        this.applyCameraImmediately(this.camTo.pos, this.camTo.look, this.camTo.fov);
      }
    } else if (isReframing) {
      this.showcaseYawT = 0;
      this.showcasePitchT = 0;
      this.showcaseDollyT *= 0.35;
    } else {
      this.showcaseYawT = 0;
      this.showcasePitchT = 0;
      this.showcaseDollyT = 0;
    }
  }

  public resetToShowcaseOrigin(instant = false): void {
    if (this.disposed) return;

    const heroGroundY = this.host.sampleHeight(SHOWCASE_HERO_X, SHOWCASE_HERO_Z);
    this.heroX = SHOWCASE_HERO_X;
    this.heroY = Number.isFinite(heroGroundY) ? heroGroundY : SHOWCASE_HERO_Y;
    this.heroZ = SHOWCASE_HERO_Z;
    this.heroYaw = SHOWCASE_HERO_YAW;
    this.velX = 0;
    this.velY = 0;
    this.velZ = 0;
    this.isGrounded = true;
    this.isHovering = false;
    this.dashTimeLeft = 0;
    this.locBank = 0;
    this.locPitch = 0;
    this.locHoverLift = 0;

    this.host.setHeroTransform(this.heroX, this.heroY, this.heroZ, this.heroYaw);
    const loc = this.locomotionScratch;
    loc.speedNorm = 0;
    loc.bankAngle = 0;
    loc.pitchAngle = 0;
    loc.hoverLift = 0;
    loc.hovering = false;
    loc.grounded = true;
    loc.velY = 0;
    loc.dashing = false;
    loc.justJumped = false;
    loc.justLanded = false;
    loc.dt = 0.016;
    this.host.setHeroLocomotion(loc);

    const activeAnimus = this.host.getActiveAnimus();
    const animusGroundY = this.host.sampleHeight(SHOWCASE_ANIMUS_X, SHOWCASE_ANIMUS_Z);
    this.animusX = SHOWCASE_ANIMUS_X;
    this.animusZ = SHOWCASE_ANIMUS_Z;
    this.animusVx = 0;
    this.animusVz = 0;
    this.animusYaw = SHOWCASE_ANIMUS_YAW;
    if (activeAnimus) {
      this.host.setAnimusFollowTransform(
        activeAnimus,
        SHOWCASE_ANIMUS_X,
        Number.isFinite(animusGroundY) ? animusGroundY : SHOWCASE_ANIMUS_Y,
        SHOWCASE_ANIMUS_Z,
        SHOWCASE_ANIMUS_YAW,
        true,
      );
    }

    // Blend showcase camera smoothly from current live camera position
    this.liveBasePos.copy(this.liveCamPos);
    this.liveBaseLook.copy(this.liveCamLook);
    this.liveBaseFov = this.host.camera.fov;
    this.setCameraMode(this.cameraMode, instant);
  }

  public reframeForAnimus(_key?: AnimusKey | null, instant = false): void {
    if (this.disposed) return;
    if (this.mode === 'explore') {
      this.hudDirty = true;
      return;
    }
    if (this.mode !== 'showcase') return;
    if (this.cameraMode !== 'hero') return;

    this.camDur = 1.28;
    this.travelLift = 0.24;
    this.travelSweep = 0;
    this.camFrom.pos.copy(this.liveBasePos);
    this.camFrom.look.copy(this.liveBaseLook);
    this.camFrom.fov = this.liveBaseFov;

    this.computeShowcaseShotPose('hero', this.camTo);
    this.camBlend = instant || this.reducedMotion ? 1 : 0;
    this.showcaseYawT = 0;
    this.showcasePitchT = 0;
    this.showcaseDollyT *= 0.35;

    if (instant || this.reducedMotion) {
      this.showcaseYaw = 0;
      this.showcasePitch = 0;
      this.showcaseDolly = 0;
      this.liveBasePos.copy(this.camTo.pos);
      this.liveBaseLook.copy(this.camTo.look);
      this.liveBaseFov = this.camTo.fov;
      this.applyCameraImmediately(this.camTo.pos, this.camTo.look, this.camTo.fov);
    }
  }

  public addShake(amount: number): void {
    if (this.disposed || this.reducedMotion || amount <= 0) return;
    this.shake = Math.min(this.shake + amount, 1.0);
  }

  public setReducedMotion(reduced: boolean): void {
    this.reducedMotion = reduced;
    if (reduced) {
      this.shake = 0;
      this.fovKick = 0;
      this.mouseNormX = 0;
      this.mouseNormY = 0;
      this.mouseNormXT = 0;
      this.mouseNormYT = 0;
    }
  }

  public setPaused(paused: boolean): void {
    this.paused = paused;
    if (paused) {
      this.heldKeys.clear();
      this.jumpKeyHeld = false;
      this.virtualMoveX = 0;
      this.virtualMoveZ = 0;
      this.virtualJumpHeld = false;
      this.clearPointerDrag();
    }
  }

  public getFovKick(): number {
    return this.fovKick;
  }

  public getCollectedShardIds(): number[] {
    return this.collectedShardIds.slice();
  }

  public requestPointerLock(): void {
    if (this.disposed || this.mode !== 'explore') return;
    const el = this.host.domElement;
    if (!el || typeof el.requestPointerLock !== 'function') return;
    try {
      const result = (el.requestPointerLock as () => void | Promise<void>)();
      if (result && typeof (result as Promise<void>).catch === 'function') {
        void (result as Promise<void>).catch(() => {
          // Swallow transient SecurityError / AbortError when Esc cancels lock immediately
        });
      }
    } catch {
      // Ignore environments that disallow pointer lock
    }
  }

  public setPhotoFov(fov: number): void {
    if (this.disposed || !Number.isFinite(fov)) return;
    this.photoFovT = clamp(fov, PHOTO_FOV_MIN, PHOTO_FOV_MAX);
  }

  public setPhotoPreset(preset: PhotoPresetId, instant = false): void {
    if (this.disposed) return;

    const targetPos = _vA;
    const targetLook = _vB;
    let targetFov = SHOWCASE_HERO_FOV;

    switch (preset) {
      case 'hero': {
        this.computeHeroPoseVectors(targetPos, targetLook);
        targetFov = SHOWCASE_HERO_FOV;
        break;
      }
      case 'mirror': {
        // Ultra-low water-skimming angle showcasing full reflection of Cora, Animus & Aurora
        targetPos.set(0.35, 1.05, 6.85);
        targetLook.set(0.25, 1.32, -0.15);
        targetFov = 36;
        break;
      }
      case 'archipelago': {
        // Majestic slight-off-axis cardinal sweep clear of all 4 diagonal obelisks with full upper-30% sky reveal
        targetPos.set(-6.2, 10.8, 39.5);
        targetLook.set(0.0, 5.4, -12.0);
        targetFov = 43;
        break;
      }
      case 'novus': {
        // Monumental panoramic upward sightline across mirror pool toward Planet Novus limb & Aurora Borealis
        targetPos.set(0.2, 1.35, 8.6);
        targetLook.set(0.15, 4.4, -18.0);
        targetFov = 44;
        break;
      }
    }

    _vC.copy(targetPos).sub(targetLook);
    const dist = clamp(_vC.length(), PHOTO_DIST_MIN, PHOTO_DIST_MAX);
    const yaw = Math.atan2(_vC.x, _vC.z);
    const horiz = Math.hypot(_vC.x, _vC.z);
    const pitch = clamp(Math.atan2(_vC.y, Math.max(horiz, 0.0001)), PHOTO_PITCH_MIN, PHOTO_PITCH_MAX);

    this.photoTargetT.copy(targetLook);
    this.photoYawT = this.photoYaw + shortestAngleDiff(this.photoYaw, yaw);
    this.photoPitchT = pitch;
    this.photoDistT = dist;
    this.photoFovT = clamp(targetFov, PHOTO_FOV_MIN, PHOTO_FOV_MAX);

    if (instant || this.reducedMotion) {
      this.photoTarget.copy(this.photoTargetT);
      this.photoYaw = this.photoYawT;
      this.photoPitch = this.photoPitchT;
      this.photoDist = this.photoDistT;
      this.photoFov = this.photoFovT;
      if (this.mode === 'photo') {
        this.applyCameraImmediately(targetPos, targetLook, this.photoFov);
      }
    }
  }

  /**
   * Sets virtual thumbstick movement vector for touch devices.
   * @param dx Camera-relative horizontal input (`-1` left .. `+1` right).
   * @param dz Camera-relative forward input (`+1` forward .. `-1` backward).
   */
  public setVirtualMove(dx: number, dz: number): void {
    this.virtualMoveX = Number.isFinite(dx) ? clamp(dx, -1, 1) : 0;
    this.virtualMoveZ = Number.isFinite(dz) ? clamp(dz, -1, 1) : 0;
  }

  public setVirtualJump(held: boolean): void {
    const wasHeld = this.virtualJumpHeld;
    this.virtualJumpHeld = held;
    if (held && !wasHeld && this.mode === 'explore' && !this.paused) {
      this.jumpBufferTimer = JUMP_BUFFER_TIME;
    }
  }

  public triggerVirtualDash(): void {
    if (this.disposed || this.paused || this.mode !== 'explore') return;
    this.tryDash();
  }

  public triggerVirtualNova(): void {
    if (this.disposed || this.paused || this.mode !== 'explore') return;
    this.tryEtherNova();
  }

  public triggerVirtualInteract(): void {
    if (this.disposed || this.paused || this.mode !== 'explore') return;
    this.tryActivateNearbyPortal();
  }

  public update(rawDt: number, elapsed: number): void {
    if (this.disposed || this.paused) return;

    const dt = clamp(Number.isFinite(rawDt) ? rawDt : 0, 0, 0.05);

    // Decay global cooldowns, FOV kick, and camera shake cleanly every frame
    if (this.dashCooldown > 0) {
      this.dashCooldown = Math.max(0, this.dashCooldown - dt);
    }
    if (this.novaCooldown > 0) {
      this.novaCooldown = Math.max(0, this.novaCooldown - dt);
    }
    if (this.portalCooldown > 0) {
      this.portalCooldown = Math.max(0, this.portalCooldown - dt);
    }

    if (this.fovKick > 0.001) {
      this.fovKick = expDecay(this.fovKick, 0, 6.2, dt);
      if (this.fovKick < 0.005) this.fovKick = 0;
    } else {
      this.fovKick = 0;
    }

    if (this.shake > 0.0005) {
      this.shake = expDecay(this.shake, 0, 8.5, dt);
      if (this.shake < 0.001) this.shake = 0;
    } else {
      this.shake = 0;
    }

    if (this.mode === 'showcase') {
      this.updateShowcase(dt, elapsed);
    } else if (this.mode === 'explore') {
      this.updateExplore(dt, elapsed);
    } else {
      this.updatePhoto(dt, elapsed);
    }
  }

  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;

    this.unbindEvents();
    this.heldKeys.clear();

    if (this.isPointerLocked) {
      this.releasePointerLockSafe();
    }
    this.clearPortalPrompt();
    this.zeroMovementAudioOnce();
  }

  // ---------------------------------------------------------------------------
  // Showcase Mode
  // ---------------------------------------------------------------------------

  private computeHeroPoseVectors(outPos: THREE.Vector3, outLook: THREE.Vector3): void {
    const aspect = this.host.camera.aspect || 16 / 9;
    const isPortrait = aspect < 0.85;
    const activeAnimus = this.host.getActiveAnimus();
    const animusHeight = activeAnimus ? this.host.getAnimusHeight(activeAnimus) : 2.6;

    outPos.copy(SHOWCASE_HERO_POS);
    outLook.copy(SHOWCASE_HERO_LOOK);

    if (animusHeight > 3.25) {
      // Automatically pull back for tall Animus (e.g. Paimon) keeping wings 100% unclipped below masthead
      // while preserving both the mirror pool reflection and upper starry/aurora sky backdrop
      const tallT = clamp((animusHeight - 3.25) / 1.9, 0, 1);
      const targetLookY = SHOWCASE_HERO_Y + animusHeight * 0.56;
      outLook.set(
        THREE.MathUtils.lerp(SHOWCASE_HERO_LOOK.x, isPortrait ? 0.36 : 0.42, tallT),
        THREE.MathUtils.lerp(SHOWCASE_HERO_LOOK.y, targetLookY, tallT),
        THREE.MathUtils.lerp(SHOWCASE_HERO_LOOK.z, -0.12, tallT),
      );
      const baseDist = SHOWCASE_HERO_POS.distanceTo(SHOWCASE_HERO_LOOK);
      const distance = Math.max(baseDist, animusHeight * (isPortrait ? 3.35 : 2.55));
      _vD.set(-0.62, -0.32 + tallT * 0.44, 10.45).normalize();
      outPos.copy(outLook).addScaledVector(_vD, distance);
    } else if (isPortrait) {
      // Pull back gracefully on vertical/mobile viewports so Cora & Animus both frame cleanly
      outLook.set(0.35, 2.38, -0.08);
      _vD.copy(SHOWCASE_HERO_POS).sub(SHOWCASE_HERO_LOOK);
      outPos.copy(outLook).addScaledVector(_vD, 1.24);
    }
  }

  private computeShowcaseShotPose(cameraMode: CameraMode, out: CameraPose): void {
    if (cameraMode === 'aerial') {
      out.pos.copy(SHOWCASE_AERIAL_POS);
      out.look.copy(SHOWCASE_AERIAL_LOOK);
      out.fov = SHOWCASE_AERIAL_FOV;
      return;
    }

    this.computeHeroPoseVectors(out.pos, out.look);
    out.fov = SHOWCASE_HERO_FOV;
  }

  private updateShowcase(dt: number, elapsed: number): void {
    if (this.camBlend < 1) {
      this.camBlend = Math.min(1, this.camBlend + dt / Math.max(this.camDur, 0.001));
    }
    const e = quinticSmoothstep(this.camBlend);

    this.computeShowcaseShotPose(this.cameraMode, this.camTo);

    _vA.copy(this.camFrom.pos).lerp(this.camTo.pos, e);
    const arcEnv = Math.sin(Math.PI * e);
    _vA.y += arcEnv * this.travelLift;
    if (Math.abs(this.travelSweep) > 0.001) {
      _vA.x += arcEnv * this.travelSweep;
    }
    _vB.copy(this.camFrom.look).lerp(this.camTo.look, e);

    this.liveBasePos.copy(_vA);
    this.liveBaseLook.copy(_vB);
    this.liveBaseFov = THREE.MathUtils.lerp(this.camFrom.fov, this.camTo.fov, e);

    // Frame-rate-independent damping on subtle drag orbit, scroll dolly, and mouse parallax
    this.showcaseYaw = expDecay(this.showcaseYaw, this.showcaseYawT, 5.4, dt);
    this.showcasePitch = expDecay(this.showcasePitch, this.showcasePitchT, 5.4, dt);
    this.showcaseDolly = expDecay(this.showcaseDolly, this.showcaseDollyT, 4.8, dt);
    this.mouseNormX = expDecay(this.mouseNormX, this.mouseNormXT, 4.2, dt);
    this.mouseNormY = expDecay(this.mouseNormY, this.mouseNormYT, 4.2, dt);

    _vC.copy(_vA).sub(_vB);
    _sph.setFromVector3(_vC);
    _sph.theta += this.showcaseYaw;
    _sph.phi = clamp(_sph.phi - this.showcasePitch, 0.14, Math.PI * 0.84);
    _sph.radius *= 1 + this.showcaseDolly;
    _vC.setFromSpherical(_sph);
    _vD.copy(_vB).add(_vC);

    if (!this.reducedMotion) {
      const isAerial = this.cameraMode === 'aerial';
      const parallaxAmp = (isAerial ? 0.58 : 0.22) * e;
      // Compute horizontal right vector from camera look direction for parallax
      _vForward.copy(_vB).sub(_vD).normalize();
      _vRight.crossVectors(_vForward, _worldUp).normalize();
      _vD.addScaledVector(_vRight, this.mouseNormX * parallaxAmp);
      _vD.y += -this.mouseNormY * parallaxAmp * 0.65;

      // Subtle living camera breathing
      const breathScale = (isAerial ? 0.26 : 0.075) * e;
      _vD.x += Math.sin(elapsed * 0.237) * breathScale;
      _vD.y += Math.sin(elapsed * 0.191 + 1.7) * breathScale * 0.72;
    }

    this.applyCameraWithShake(_vD, _vB, this.liveBaseFov, elapsed);
  }

  // ---------------------------------------------------------------------------
  // Playable Explore Mode
  // ---------------------------------------------------------------------------

  private updateExplore(dt: number, elapsed: number): void {
    // 1. Camera-relative directional input (WASD / Arrows + virtual joystick)
    let inputRight = this.virtualMoveX;
    let inputForward = this.virtualMoveZ;

    if (this.heldKeys.has('KeyD') || this.heldKeys.has('ArrowRight')) inputRight += 1;
    if (this.heldKeys.has('KeyA') || this.heldKeys.has('ArrowLeft')) inputRight -= 1;
    if (this.heldKeys.has('KeyW') || this.heldKeys.has('ArrowUp')) inputForward += 1;
    if (this.heldKeys.has('KeyS') || this.heldKeys.has('ArrowDown')) inputForward -= 1;

    let inputMag = Math.hypot(inputRight, inputForward);
    if (inputMag > 1) {
      inputRight /= inputMag;
      inputForward /= inputMag;
      inputMag = 1;
    }

    // Smoothly damp orbit yaw/pitch/distance before projecting movement onto camera basis
    this.exploreYaw = expDecay(this.exploreYaw, this.exploreYawT, 14.0, dt);
    this.explorePitch = expDecay(
      this.explorePitch,
      clamp(this.explorePitchT, EXPLORE_PITCH_MIN, EXPLORE_PITCH_MAX),
      14.0,
      dt,
    );
    this.exploreDist = expDecay(
      this.exploreDist,
      clamp(this.exploreDistT, EXPLORE_DIST_MIN, EXPLORE_DIST_MAX),
      9.0,
      dt,
    );

    const sinYaw = Math.sin(this.exploreYaw);
    const cosYaw = Math.cos(this.exploreYaw);
    // Camera offset is (+sinYaw, y, +cosYaw), so forward on XZ is (-sinYaw, -cosYaw) and right is (+cosYaw, -sinYaw)
    const camFwdX = -sinYaw;
    const camFwdZ = -cosYaw;
    const camRightX = cosYaw;
    const camRightZ = -sinYaw;

    const wishDirX = camRightX * inputRight + camFwdX * inputForward;
    const wishDirZ = camRightZ * inputRight + camFwdZ * inputForward;

    // 2. Horizontal velocity integration (Ether Dash burst vs grounded 3D walk/run stride)
    const isDashing = this.dashTimeLeft > 0;
    if (isDashing) {
      this.dashTimeLeft = Math.max(0, this.dashTimeLeft - dt);
      this.velX = this.dashDirX * DASH_SPEED;
      this.velZ = this.dashDirZ * DASH_SPEED;
      if (this.dashTimeLeft === 0) {
        // Seamless release from dash into brisk sprint momentum
        this.velX = this.dashDirX * (MAX_RUN_SPEED * 1.12);
        this.velZ = this.dashDirZ * (MAX_RUN_SPEED * 1.12);
      }
    } else if (inputMag > 0.01) {
      const targetVx = wishDirX * MAX_RUN_SPEED;
      const targetVz = wishDirZ * MAX_RUN_SPEED;
      const dvx = targetVx - this.velX;
      const dvz = targetVz - this.velZ;
      const dvLen = Math.hypot(dvx, dvz);

      // Extra counter-braking authority when sharply reversing direction
      const reversing = this.velX * wishDirX + this.velZ * wishDirZ < 0;
      const effectiveAccel = reversing ? MOVE_ACCEL * 1.45 : MOVE_ACCEL;
      const maxDelta = effectiveAccel * dt;

      if (dvLen <= maxDelta || dvLen < 1e-5) {
        this.velX = targetVx;
        this.velZ = targetVz;
      } else {
        const scale = maxDelta / dvLen;
        this.velX += dvx * scale;
        this.velZ += dvz * scale;
      }

      // Gently bleed excess post-dash speed down to max run speed
      const speed = Math.hypot(this.velX, this.velZ);
      if (speed > MAX_RUN_SPEED) {
        const clamped = expDecay(speed, MAX_RUN_SPEED, MOVE_FRICTION, dt);
        const ratio = clamped / speed;
        this.velX *= ratio;
        this.velZ *= ratio;
      }
    } else {
      const drag = Math.exp(-MOVE_FRICTION * dt);
      this.velX *= drag;
      this.velZ *= drag;
      if (this.velX * this.velX + this.velZ * this.velZ < 0.0004) {
        this.velX = 0;
        this.velZ = 0;
      }
    }

    // 3. Collision & cliff rim sliding
    this.integrateHeroPositionWithCollision(dt);

    // 4. Vertical physics: Jump (with coyote & buffer) + Wing Hover/Glide
    const groundY = this.host.sampleHeight(this.heroX, this.heroZ);
    const jumpHeld = this.jumpKeyHeld || this.virtualJumpHeld;
    let justJumped = false;
    let justLanded = false;

    if (this.isGrounded) {
      this.coyoteTimer = COYOTE_TIME;
    } else {
      this.coyoteTimer = Math.max(0, this.coyoteTimer - dt);
    }

    if (this.jumpBufferTimer > 0) {
      this.jumpBufferTimer = Math.max(0, this.jumpBufferTimer - dt);
    }

    if (this.jumpBufferTimer > 0 && this.coyoteTimer > 0) {
      this.velY = JUMP_VELOCITY;
      this.isGrounded = false;
      this.isHovering = false;
      this.hoverActivatedThisAirborne = false;
      this.coyoteTimer = 0;
      this.jumpBufferTimer = 0;
      justJumped = true;
      _vE.set(this.heroX, this.heroY, this.heroZ);
      this.host.onJumpHover(_vE);
    }

    if (!this.isGrounded) {
      if (this.dashTimeLeft > 0) {
        // Horizontal air-dash momentarily holds altitude
        if (this.velY < 0) this.velY = 0;
      } else {
        this.velY -= GRAVITY * dt;
      }

      // Hold Space/Jump while descending -> Wing Hover/Glide
      if (jumpHeld && this.velY < 0) {
        if (this.velY < MAX_GLIDE_DESCENT) {
          this.velY = expDecay(this.velY, MAX_GLIDE_DESCENT, 16.0, dt);
          if (this.velY < MAX_GLIDE_DESCENT) this.velY = MAX_GLIDE_DESCENT;
        }
        if (!this.isHovering) {
          this.isHovering = true;
          if (!this.hoverActivatedThisAirborne) {
            this.hoverActivatedThisAirborne = true;
            _vE.set(this.heroX, this.heroY, this.heroZ);
            this.host.onJumpHover(_vE);
          }
        }
      } else {
        this.isHovering = false;
      }

      this.heroY += this.velY * dt;
      if (this.heroY <= groundY && this.velY <= 0) {
        this.heroY = groundY;
        this.velY = 0;
        this.isGrounded = true;
        this.isHovering = false;
        this.hoverActivatedThisAirborne = false;
        justLanded = true;
      }
    } else {
      // Follow gentle terrain slopes & stairs cleanly without stutter-hopping
      const drop = this.heroY - groundY;
      if (drop > 0.36) {
        this.isGrounded = false;
        this.hoverActivatedThisAirborne = false;
      } else {
        this.heroY = expDecay(this.heroY, groundY, 26.0, dt);
        if (Math.abs(this.heroY - groundY) < 0.005) {
          this.heroY = groundY;
        }
        this.velY = 0;
        this.isHovering = false;
      }
    }

    // 5. Character yaw (+Z forward), subtle athletic lean, turn banking & airborne-only hover lift
    const horizSpeed = Math.hypot(this.velX, this.velZ);
    const speedNorm = clamp(horizSpeed / MAX_RUN_SPEED, 0, 1);

    let yawTurnDelta = 0;
    if (horizSpeed > 0.14) {
      // Cora's Absolut Zero GLB faces local +Z -> yaw = atan2(vx, vz)
      const targetYaw = Math.atan2(this.velX, this.velZ);
      yawTurnDelta = shortestAngleDiff(this.heroYaw, targetYaw);
      this.heroYaw = expDecayAngle(this.heroYaw, targetYaw, isDashing ? 20.0 : 12.5, dt);
    }

    const targetBank = clamp(-yawTurnDelta * speedNorm * 0.24, -0.14, 0.14);
    const targetPitch = isDashing ? 0.12 : 0.045 * speedNorm;
    const targetHoverLift = this.isHovering ? 0.16 : 0;

    this.locBank = expDecay(this.locBank, targetBank, 9.5, dt);
    this.locPitch = expDecay(this.locPitch, targetPitch, 10.5, dt);
    this.locHoverLift = expDecay(this.locHoverLift, targetHoverLift, this.isGrounded ? 18.0 : 10.0, dt);
    if (!this.isHovering && Math.abs(this.locHoverLift) < 0.002) {
      this.locHoverLift = 0;
    }

    this.host.setHeroTransform(this.heroX, this.heroY, this.heroZ, this.heroYaw);
    const loc = this.locomotionScratch;
    loc.speedNorm = speedNorm;
    loc.bankAngle = this.locBank;
    loc.pitchAngle = this.locPitch;
    loc.hoverLift = this.locHoverLift;
    loc.hovering = this.isHovering;
    loc.grounded = this.isGrounded;
    loc.velY = this.velY;
    loc.dashing = isDashing;
    loc.justJumped = justJumped;
    loc.justLanded = justLanded;
    loc.dt = dt;
    this.host.setHeroLocomotion(loc);

    // 6. 3rd-person orbit camera with terrain height clearance (computed before companion sightline repulsion)
    const anchorY = this.heroY + 1.48 + this.locHoverLift * 0.65;
    _vB.set(this.heroX, anchorY, this.heroZ);

    const cosPitch = Math.cos(this.explorePitch);
    const sinPitch = Math.sin(this.explorePitch);
    _vA.set(
      _vB.x + Math.sin(this.exploreYaw) * cosPitch * this.exploreDist,
      _vB.y + sinPitch * this.exploreDist,
      _vB.z + Math.cos(this.exploreYaw) * cosPitch * this.exploreDist,
    );

    const terrainUnderCam = this.host.sampleHeight(_vA.x, _vA.z);
    if (Number.isFinite(terrainUnderCam)) {
      const minCamY = terrainUnderCam + CAMERA_GROUND_CLEARANCE;
      if (_vA.y < minCamY) {
        _vA.y = minCamY;
      }
    }

    if (this.exploreCamBlend < 1) {
      this.exploreCamBlend = Math.min(1, this.exploreCamBlend + dt / 0.55);
      const blendE = quinticSmoothstep(this.exploreCamBlend);
      this.liveBasePos.copy(this.camFrom.pos).lerp(_vA, blendE);
      this.liveBaseLook.copy(this.camFrom.look).lerp(_vB, blendE);
      const blendTerrainY = this.host.sampleHeight(this.liveBasePos.x, this.liveBasePos.z);
      if (Number.isFinite(blendTerrainY)) {
        const minY = blendTerrainY + CAMERA_GROUND_CLEARANCE;
        if (this.liveBasePos.y < minY) this.liveBasePos.y = minY;
      }
      this.liveBaseFov = THREE.MathUtils.lerp(this.camFrom.fov, EXPLORE_FOV, blendE);
      this.applyCameraWithShake(this.liveBasePos, this.liveBaseLook, this.liveBaseFov, elapsed);
    } else {
      const camFollowRate = 16.0;
      this.liveBasePos.set(
        expDecay(this.liveBasePos.x, _vA.x, camFollowRate, dt),
        expDecay(this.liveBasePos.y, _vA.y, camFollowRate, dt),
        expDecay(this.liveBasePos.z, _vA.z, camFollowRate, dt),
      );
      this.liveBaseLook.set(
        expDecay(this.liveBaseLook.x, _vB.x, camFollowRate + 4.0, dt),
        expDecay(this.liveBaseLook.y, _vB.y, camFollowRate + 4.0, dt),
        expDecay(this.liveBaseLook.z, _vB.z, camFollowRate + 4.0, dt),
      );
      // Enforce terrain clearance post-damping so camera never dips below ice
      const dampedTerrainY = this.host.sampleHeight(this.liveBasePos.x, this.liveBasePos.z);
      if (Number.isFinite(dampedTerrainY)) {
        const minY = dampedTerrainY + CAMERA_GROUND_CLEARANCE;
        if (this.liveBasePos.y < minY) this.liveBasePos.y = minY;
      }
      this.liveBaseFov = expDecay(this.liveBaseFov, EXPLORE_FOV, 10.0, dt);
      this.applyCameraWithShake(this.liveBasePos, this.liveBaseLook, this.liveBaseFov, elapsed);
    }

    // 7. Dynamic Animus companion spring-damped outer-flank orbit + camera->hero sightline repulsion
    this.updateAnimusCompanion(dt, elapsed);

    // 8. Runestone Portals proximity + zero-GC screen projection
    this.updatePortalsAndPrompt();

    // 9. Ether Shards collection check
    this.updateShardCollection();

    // 10. Movement audio (speedNorm, hovering, daisProximity)
    const daisDist = Math.hypot(this.heroX, this.heroZ);
    const daisProximity = clamp(
      1 - Math.max(0, daisDist - POOL_RADIUS) / Math.max(1, DAIS_RADIUS + 4.2 - POOL_RADIUS),
      0,
      1,
    );
    this.host.onMovementAudio(speedNorm, this.isHovering, daisProximity);

    // 11. Throttled HUD snapshot emission (discrete changes immediate, cooldown ticks ~12 Hz)
    this.hudThrottleAccum += dt;
    this.emitHudSnapshot(false);
  }

  private integrateHeroPositionWithCollision(dt: number): void {
    let nextX = this.heroX + this.velX * dt;
    let nextZ = this.heroZ + this.velZ * dt;

    // 1. Circle push-out against obelisk plinth obstacles
    const obstacles = this.host.getObstacles();
    for (let i = 0; i < obstacles.length; i++) {
      const obs = obstacles[i];
      if (!obs) continue;
      const dx = nextX - obs.x;
      const dz = nextZ - obs.z;
      const minDist = obs.radius + HERO_COLLISION_RADIUS;
      const distSq = dx * dx + dz * dz;
      if (distSq < minDist * minDist) {
        const dist = Math.sqrt(distSq);
        const nx = dist > 1e-5 ? dx / dist : 1;
        const nz = dist > 1e-5 ? dz / dist : 0;
        nextX = obs.x + nx * minDist;
        nextZ = obs.z + nz * minDist;
        // Project out inward radial velocity for silky sliding around plinths
        const vn = this.velX * nx + this.velZ * nz;
        if (vn < 0) {
          this.velX -= vn * nx;
          this.velZ -= vn * nz;
        }
      }
    }

    // 2. Radial soft clamp against walkableRadius - 0.55
    const maxR = Math.max(1.0, this.host.getWalkableRadius() - CLIFF_MARGIN);
    const rSq = nextX * nextX + nextZ * nextZ;
    if (rSq > maxR * maxR) {
      const r = Math.sqrt(rSq);
      const nx = nextX / r;
      const nz = nextZ / r;
      nextX = nx * maxR;
      nextZ = nz * maxR;
      // Slide tangentially along the cliff rim
      const vn = this.velX * nx + this.velZ * nz;
      if (vn > 0) {
        this.velX -= vn * nx;
        this.velZ -= vn * nz;
      }
    }

    // 3. Heightmap walkability check with graceful rim sliding
    if (this.host.isWalkable(nextX, nextZ)) {
      this.heroX = nextX;
      this.heroZ = nextZ;
      return;
    }

    // Try axis-isolated slides first
    const canX = this.host.isWalkable(nextX, this.heroZ);
    const canZ = this.host.isWalkable(this.heroX, nextZ);
    if (canX && !canZ) {
      this.heroX = nextX;
      this.velZ = 0;
      return;
    }
    if (canZ && !canX) {
      this.heroZ = nextZ;
      this.velX = 0;
      return;
    }

    // Try tangential slide perpendicular to outward radial normal
    const curR = Math.hypot(this.heroX, this.heroZ);
    if (curR > 0.05) {
      const rx = this.heroX / curR;
      const rz = this.heroZ / curR;
      const tx = -rz;
      const tz = rx;
      const vt = this.velX * tx + this.velZ * tz;
      const slideX = this.heroX + tx * vt * dt;
      const slideZ = this.heroZ + tz * vt * dt;
      if (this.host.isWalkable(slideX, slideZ)) {
        this.heroX = slideX;
        this.heroZ = slideZ;
        this.velX = tx * vt;
        this.velZ = tz * vt;
        return;
      }
    }

    // Fallback: remain on last valid position and damp outward velocity
    this.velX *= 0.2;
    this.velZ *= 0.2;
  }

  private updateAnimusCompanion(dt: number, elapsed: number): void {
    const activeAnimus = this.host.getActiveAnimus();
    if (!activeAnimus) return;

    const switched = activeAnimus !== this.lastTrackedAnimus;
    this.lastTrackedAnimus = activeAnimus;

    // Camera horizontal basis (used to keep the companion anchored on Cora's outer right / front-right
    // flank and strictly clear of the third-person camera->hero sightline at every orbit angle)
    const camSinYaw = Math.sin(this.exploreYaw);
    const camCosYaw = Math.cos(this.exploreYaw);
    const camFwdX = -camSinYaw;
    const camFwdZ = -camCosYaw;
    const camRightX = camCosYaw;
    const camRightZ = -camSinYaw;

    // Blend hero heading gently when moving forward with the camera, falling back smoothly to camera
    // basis when running back toward the lens so the Animus never crosses across the camera sightline
    // Cora Absolut Zero faces local +Z -> forward = (+sin, +cos), right = fwd x up = (-cos, +sin)
    const heroFwdX = Math.sin(this.heroYaw);
    const heroFwdZ = Math.cos(this.heroYaw);
    const heroRightX = -Math.cos(this.heroYaw);
    const heroRightZ = Math.sin(this.heroYaw);

    const alignDot = heroFwdX * camFwdX + heroFwdZ * camFwdZ;
    const heroBlend = alignDot > 0.25 ? clamp((alignDot - 0.25) * 0.45, 0, 0.35) : 0;

    let basisFwdX = camFwdX + (heroFwdX - camFwdX) * heroBlend;
    let basisFwdZ = camFwdZ + (heroFwdZ - camFwdZ) * heroBlend;
    const fwdLen = Math.hypot(basisFwdX, basisFwdZ) || 1;
    basisFwdX /= fwdLen;
    basisFwdZ /= fwdLen;

    let basisRightX = camRightX + (heroRightX - camRightX) * heroBlend;
    let basisRightZ = camRightZ + (heroRightZ - camRightZ) * heroBlend;
    const rightLen = Math.hypot(basisRightX, basisRightZ) || 1;
    basisRightX /= rightLen;
    basisRightZ /= rightLen;

    // Outer right / front-right flank placement:
    // Winged Animus (Isis/Hecate/Inanna): right * 2.7 + forward * 0.45
    // Paimon (wider silhouette): right * 3.6 - forward * 0.25
    const isPaimon = activeAnimus === 'paimon';
    const rightOffset = isPaimon ? 3.6 : 2.7;
    const fwdOffset = isPaimon ? -0.25 : 0.45;

    // Subtle organic shoulder-orbit drift
    const driftRight = this.reducedMotion ? 0 : Math.sin(elapsed * 0.95) * 0.16;
    const driftFwd = this.reducedMotion ? 0 : Math.cos(elapsed * 0.72) * 0.14;

    let targetX =
      this.heroX + basisRightX * (rightOffset + driftRight) + basisFwdX * (fwdOffset + driftFwd);
    let targetZ =
      this.heroZ + basisRightZ * (rightOffset + driftRight) + basisFwdZ * (fwdOffset + driftFwd);

    // Keep companion gracefully inside the glacial plateau
    const maxCompR = Math.max(1.5, this.host.getWalkableRadius() - 0.85);
    const compR = Math.hypot(targetX, targetZ);
    if (compR > maxCompR) {
      const s = maxCompR / compR;
      targetX *= s;
      targetZ *= s;
    }

    // Apply smooth camera->hero sightline ray-cylinder repulsion to the target first
    const camX = this.liveBasePos.x;
    const camZ = this.liveBasePos.z;
    const minSightlineClearance = isPaimon ? 2.55 : 2.15;

    const repelledTarget = this.repelFromSightline(
      targetX,
      targetZ,
      camX,
      camZ,
      this.heroX,
      this.heroZ,
      camRightX,
      camRightZ,
      minSightlineClearance,
      true,
      _vC,
    );
    targetX = repelledTarget.x;
    targetZ = repelledTarget.z;

    if (switched) {
      // Snap newly summoned companion cleanly to outer flank so summon beam never blocks the lens
      // Animus GLBs face local -Z while Cora Absolut Zero faces +Z -> offset heading by PI
      this.animusX = targetX;
      this.animusZ = targetZ;
      this.animusVx = 0;
      this.animusVz = 0;
      this.animusYaw = wrapAngle(this.heroYaw + Math.PI);
      const gY = this.host.sampleHeight(this.animusX, this.animusZ);
      this.host.setAnimusFollowTransform(
        activeAnimus,
        this.animusX,
        Number.isFinite(gY) ? gY : this.heroY,
        this.animusZ,
        this.animusYaw,
        true,
      );
      return;
    }

    // Critically-damped spring follow
    const stiffness = isPaimon ? 11.5 : 15.5;
    const damping = isPaimon ? 6.8 : 7.8;

    const ax = (targetX - this.animusX) * stiffness - this.animusVx * damping;
    const az = (targetZ - this.animusZ) * stiffness - this.animusVz * damping;
    this.animusVx += ax * dt;
    this.animusVz += az * dt;
    this.animusX += this.animusVx * dt;
    this.animusZ += this.animusVz * dt;

    // Enforce smooth ray-cylinder repulsion on live companion coordinates too so rapid camera orbits
    // or sharp hero reversals NEVER allow the Animus to sweep across the third-person camera lens
    const repelledLive = this.repelFromSightline(
      this.animusX,
      this.animusZ,
      camX,
      camZ,
      this.heroX,
      this.heroZ,
      camRightX,
      camRightZ,
      minSightlineClearance,
      false,
      _vD,
    );
    if (repelledLive.y > 0.5) {
      const pushRate = 1 - Math.exp(-22.0 * dt);
      const prevX = this.animusX;
      const prevZ = this.animusZ;
      this.animusX += (repelledLive.x - this.animusX) * pushRate;
      this.animusZ += (repelledLive.z - this.animusZ) * pushRate;
      // Bleed velocity pushing back into the sightline cylinder
      const pushDx = this.animusX - prevX;
      const pushDz = this.animusZ - prevZ;
      const pushLen = Math.hypot(pushDx, pushDz);
      if (pushLen > 1e-5) {
        const pnx = pushDx / pushLen;
        const pnz = pushDz / pushLen;
        const vn = this.animusVx * pnx + this.animusVz * pnz;
        if (vn < 0) {
          this.animusVx -= vn * pnx;
          this.animusVz -= vn * pnz;
        }
      }
    }

    const followSpeed = Math.hypot(this.animusVx, this.animusVz);
    const desiredYaw =
      followSpeed > 0.35
        ? Math.atan2(-this.animusVx, -this.animusVz)
        : wrapAngle(this.heroYaw + Math.PI - 0.18);
    this.animusYaw = expDecayAngle(this.animusYaw, desiredYaw, 7.5, dt);

    const groundY = this.host.sampleHeight(this.animusX, this.animusZ);
    this.host.setAnimusFollowTransform(
      activeAnimus,
      this.animusX,
      Number.isFinite(groundY) ? groundY : this.heroY,
      this.animusZ,
      this.animusYaw,
      false,
    );
  }

  /**
   * Pushes a world XZ point smoothly outside a clearance cylinder around the camera->hero
   * sightline segment. Target pushes always bias to camera right; live-position pushes exit
   * through the nearest lateral side so rapid camera spins never drag the Animus across the lens.
   * Returns `(x, pushedFlag, z)` in `out`.
   */
  private repelFromSightline(
    px: number,
    pz: number,
    camX: number,
    camZ: number,
    heroX: number,
    heroZ: number,
    camRightX: number,
    camRightZ: number,
    minClearance: number,
    preferRight: boolean,
    out: THREE.Vector3,
  ): THREE.Vector3 {
    const abx = heroX - camX;
    const abz = heroZ - camZ;
    const abLenSq = abx * abx + abz * abz;
    if (abLenSq < 0.04) {
      return out.set(px, 0, pz);
    }

    // Cover slightly behind the lens (-0.18) up to just in front of Cora (0.98)
    const t = clamp(((px - camX) * abx + (pz - camZ) * abz) / abLenSq, -0.18, 0.98);
    const cx = camX + abx * t;
    const cz = camZ + abz * t;
    const ox = px - cx;
    const oz = pz - cz;
    const dist = Math.hypot(ox, oz);

    // Widen clearance near the camera lens itself so wings/halos never clip the near frustum
    const nearLensBoost = t < 0.45 ? (1 - clamp(t / 0.45, 0, 1)) * 0.85 : 0;
    const requiredR = minClearance + nearLensBoost;

    if (dist >= requiredR) {
      return out.set(px, 0, pz);
    }

    const sideSign = preferRight || ox * camRightX + oz * camRightZ >= -0.35 ? 1 : -1;
    return out.set(
      cx + camRightX * requiredR * sideSign,
      1,
      cz + camRightZ * requiredR * sideSign,
    );
  }

  private updatePortalsAndPrompt(): void {
    const portals = this.host.getPortals();
    let bestIdx = -1;
    let bestDistSq = PORTAL_INTERACT_RADIUS * PORTAL_INTERACT_RADIUS;

    for (let i = 0; i < portals.length; i++) {
      const p = portals[i];
      if (!p) continue;
      const dx = p.x - this.heroX;
      const dz = p.z - this.heroZ;
      const dSq = dx * dx + dz * dz;
      if (dSq <= bestDistSq) {
        bestDistSq = dSq;
        bestIdx = i;
      }
    }

    if (bestIdx === -1) {
      this.nearbyPortalIndex = -1;
      if (this.nearbyPortalId !== null) {
        this.nearbyPortalId = null;
        this.hudDirty = true;
      }
      this.clearPortalPrompt();
      return;
    }

    const nearest = portals[bestIdx];
    if (!nearest) return;

    this.nearbyPortalIndex = bestIdx;
    if (this.nearbyPortalId !== nearest.id) {
      this.nearbyPortalId = nearest.id;
      this.hudDirty = true;
    }

    // Ensure camera world matrices reflect this frame's pose for zero-lag screen projection
    this.host.camera.updateMatrixWorld();

    // Project (x, y + 3.2, z) to viewport pixels without allocating any objects
    _proj.set(nearest.x, nearest.y + PORTAL_PROMPT_Y_OFFSET, nearest.z);
    _proj.project(this.host.camera);

    const width = this.host.domElement.clientWidth || (typeof window !== 'undefined' ? window.innerWidth : 1920);
    const height =
      this.host.domElement.clientHeight || (typeof window !== 'undefined' ? window.innerHeight : 1080);

    const inFront = _proj.z >= -1 && _proj.z <= 1;
    const screenX = (_proj.x * 0.5 + 0.5) * width;
    const screenY = (-_proj.y * 0.5 + 0.5) * height;
    const onScreen =
      inFront && screenX >= -80 && screenX <= width + 80 && screenY >= -80 && screenY <= height + 80;

    this.portalPromptScratch.id = nearest.id;
    this.portalPromptScratch.label = nearest.label;
    this.portalPromptScratch.subtitle = nearest.subtitle;
    this.portalPromptScratch.route = nearest.route;
    this.portalPromptScratch.screenX = screenX;
    this.portalPromptScratch.screenY = screenY;
    this.portalPromptScratch.visible = onScreen;
    this.portalPromptScratch.distance = Math.sqrt(bestDistSq);

    this.portalPromptVisible = true;
    this.host.onPortalPromptUpdate(this.portalPromptScratch);
  }

  private clearPortalPrompt(): void {
    if (!this.portalPromptVisible) return;
    this.portalPromptVisible = false;
    this.portalPromptScratch.visible = false;
    this.host.onPortalPromptUpdate(null);
  }

  private updateShardCollection(): void {
    const shards = this.host.getShards();
    const heroCenterY = this.heroY + 0.9;
    const radiusSq = SHARD_COLLECT_RADIUS * SHARD_COLLECT_RADIUS;

    for (let i = 0; i < shards.length; i++) {
      const shard = shards[i];
      if (!shard || this.collectedShardSet.has(shard.id)) continue;

      const dx = shard.x - this.heroX;
      const dy = shard.y - heroCenterY;
      const dz = shard.z - this.heroZ;
      if (dx * dx + dy * dy + dz * dz <= radiusSq) {
        this.collectedShardSet.add(shard.id);
        this.collectedShardIds = Array.from(this.collectedShardSet).sort((a, b) => a - b);
        savePersistedShardIds(this.collectedShardIds);
        this.host.onShardCollect(shard, this.collectedShardSet.size);
        this.hudDirty = true;
      }
    }
  }

  private tryDash(): void {
    if (this.dashCooldown > 0 || this.dashTimeLeft > 0) return;

    // Dash along active directional input, or Cora's current facing vector
    let inputRight = this.virtualMoveX;
    let inputForward = this.virtualMoveZ;
    if (this.heldKeys.has('KeyD') || this.heldKeys.has('ArrowRight')) inputRight += 1;
    if (this.heldKeys.has('KeyA') || this.heldKeys.has('ArrowLeft')) inputRight -= 1;
    if (this.heldKeys.has('KeyW') || this.heldKeys.has('ArrowUp')) inputForward += 1;
    if (this.heldKeys.has('KeyS') || this.heldKeys.has('ArrowDown')) inputForward -= 1;

    const inputLen = Math.hypot(inputRight, inputForward);
    if (inputLen > 0.05) {
      const sinYaw = Math.sin(this.exploreYaw);
      const cosYaw = Math.cos(this.exploreYaw);
      const dx = cosYaw * inputRight - sinYaw * inputForward;
      const dz = -sinYaw * inputRight - cosYaw * inputForward;
      const len = Math.hypot(dx, dz) || 1;
      this.dashDirX = dx / len;
      this.dashDirZ = dz / len;
      this.heroYaw = Math.atan2(this.dashDirX, this.dashDirZ);
    } else {
      this.dashDirX = Math.sin(this.heroYaw);
      this.dashDirZ = Math.cos(this.heroYaw);
    }

    this.dashTimeLeft = DASH_DURATION;
    this.dashCooldown = DASH_COOLDOWN;

    if (!this.reducedMotion) {
      this.fovKick = Math.max(this.fovKick, DASH_FOV_KICK);
      this.host.onChromaticKick(DASH_CHROMA_KICK);
      this.addShake(DASH_SHAKE);
      this.host.onCameraShake(DASH_SHAKE);
    }

    _vD.set(this.heroX, this.heroY, this.heroZ);
    _vE.set(this.dashDirX, 0, this.dashDirZ);
    this.host.onDash(_vD, _vE);
    this.hudDirty = true;
    this.emitHudSnapshot(true);
  }

  private tryEtherNova(): void {
    if (this.novaCooldown > 0) return;

    this.novaCooldown = NOVA_COOLDOWN;
    this.host.onNovaCast();
    if (!this.reducedMotion) {
      this.addShake(NOVA_SHAKE);
      this.host.onCameraShake(NOVA_SHAKE);
    }
    _vD.set(this.heroX, this.heroY, this.heroZ);
    this.host.onEtherNova(_vD);
    this.hudDirty = true;
    this.emitHudSnapshot(true);
  }

  private tryActivateNearbyPortal(): void {
    if (this.portalCooldown > 0 || this.nearbyPortalIndex < 0) return;
    const portals = this.host.getPortals();
    const portal = portals[this.nearbyPortalIndex];
    if (!portal) return;

    this.portalCooldown = PORTAL_ACTIVATE_COOLDOWN;
    if (this.isPointerLocked) {
      this.releasePointerLockSafe();
    }
    this.host.onPortalActivate({
      id: portal.id,
      label: portal.label,
      route: portal.route,
      x: portal.x,
      y: portal.y,
      z: portal.z,
    });
  }

  private emitHudSnapshot(force: boolean): void {
    const activeAnimus: AnimusKey = this.host.getActiveAnimus() ?? 'isis';
    const shardsTotal = this.host.getShards().length;
    const shardsCollected = this.collectedShardSet.size;
    const dashRatio = clamp(this.dashCooldown / DASH_COOLDOWN, 0, 1);
    const novaRatio = clamp(this.novaCooldown / NOVA_COOLDOWN, 0, 1);

    const discreteChanged =
      this.hudDirty ||
      activeAnimus !== this.lastHudAnimus ||
      shardsCollected !== this.lastHudShardsCollected ||
      shardsTotal !== this.lastHudShardsTotal ||
      this.isHovering !== this.lastHudHovering ||
      this.isPointerLocked !== this.lastHudPointerLocked ||
      this.nearbyPortalId !== this.lastHudPortalId;

    const cooldownJustFinished =
      (this.lastHudDashRatio > 0 && dashRatio === 0) ||
      (this.lastHudNovaRatio > 0 && novaRatio === 0);

    const cooldownTickDue =
      (dashRatio > 0 || novaRatio > 0) &&
      this.hudThrottleAccum >= HUD_COOLDOWN_INTERVAL &&
      (Math.abs(dashRatio - this.lastHudDashRatio) > 0.005 ||
        Math.abs(novaRatio - this.lastHudNovaRatio) > 0.005);

    if (!force && !discreteChanged && !cooldownJustFinished && !cooldownTickDue) {
      return;
    }

    this.hudDirty = false;
    this.hudThrottleAccum = 0;
    this.lastHudAnimus = activeAnimus;
    this.lastHudShardsCollected = shardsCollected;
    this.lastHudShardsTotal = shardsTotal;
    this.lastHudHovering = this.isHovering;
    this.lastHudPointerLocked = this.isPointerLocked;
    this.lastHudPortalId = this.nearbyPortalId;
    this.lastHudDashRatio = dashRatio;
    this.lastHudNovaRatio = novaRatio;

    const portals = this.host.getPortals();
    const portal = this.nearbyPortalIndex >= 0 ? portals[this.nearbyPortalIndex] : undefined;

    this.host.onHudSnapshot({
      activeAnimus,
      shardsCollected,
      shardsTotal,
      collectedIds: this.collectedShardIds.slice(),
      dashCooldownRatio: dashRatio,
      novaCooldownRatio: novaRatio,
      isHovering: this.isHovering,
      isPointerLocked: this.isPointerLocked,
      nearbyPortal: portal
        ? {
            id: portal.id,
            label: portal.label,
            subtitle: portal.subtitle,
            route: portal.route,
          }
        : null,
    });
  }

  // ---------------------------------------------------------------------------
  // Photo Mode
  // ---------------------------------------------------------------------------

  private syncPhotoStateFromLiveCamera(): void {
    this.photoTarget.copy(this.liveCamLook);
    this.photoTargetT.copy(this.liveCamLook);

    _vC.copy(this.liveCamPos).sub(this.liveCamLook);
    const dist = clamp(_vC.length(), PHOTO_DIST_MIN, PHOTO_DIST_MAX);
    const yaw = Math.atan2(_vC.x, _vC.z);
    const horiz = Math.hypot(_vC.x, _vC.z);
    const pitch = clamp(Math.atan2(_vC.y, Math.max(horiz, 0.0001)), PHOTO_PITCH_MIN, PHOTO_PITCH_MAX);

    this.photoYaw = yaw;
    this.photoYawT = yaw;
    this.photoPitch = pitch;
    this.photoPitchT = pitch;
    this.photoDist = dist;
    this.photoDistT = dist;

    const currentFov = clamp(this.host.camera.fov || SHOWCASE_HERO_FOV, PHOTO_FOV_MIN, PHOTO_FOV_MAX);
    this.photoFov = currentFov;
    this.photoFovT = currentFov;
  }

  private updatePhoto(dt: number, elapsed: number): void {
    // Keyboard WASD / Arrow / Q-E free damped camera panning
    let panRight = 0;
    let panForward = 0;
    let panUp = 0;

    if (this.heldKeys.has('KeyD') || this.heldKeys.has('ArrowRight')) panRight += 1;
    if (this.heldKeys.has('KeyA') || this.heldKeys.has('ArrowLeft')) panRight -= 1;
    if (this.heldKeys.has('KeyW') || this.heldKeys.has('ArrowUp')) panForward += 1;
    if (this.heldKeys.has('KeyS') || this.heldKeys.has('ArrowDown')) panForward -= 1;
    if (this.heldKeys.has('KeyE') || this.heldKeys.has('Space')) panUp += 1;
    if (this.heldKeys.has('KeyQ') || this.heldKeys.has('ControlLeft')) panUp -= 1;

    if (panRight !== 0 || panForward !== 0 || panUp !== 0) {
      const panSpeed = Math.max(3.5, this.photoDist * 0.65) * dt;
      const sinYaw = Math.sin(this.photoYaw);
      const cosYaw = Math.cos(this.photoYaw);
      const fwdX = -sinYaw;
      const fwdZ = -cosYaw;
      const rightX = cosYaw;
      const rightZ = -sinYaw;

      this.photoTargetT.x += (rightX * panRight + fwdX * panForward) * panSpeed;
      this.photoTargetT.z += (rightZ * panRight + fwdZ * panForward) * panSpeed;
      this.photoTargetT.y += panUp * panSpeed * 0.75;

      // Soft sanctuary envelope so the free camera never gets lost in infinite space
      const radial = Math.hypot(this.photoTargetT.x, this.photoTargetT.z);
      if (radial > 48) {
        const s = 48 / radial;
        this.photoTargetT.x *= s;
        this.photoTargetT.z *= s;
      }
      this.photoTargetT.y = clamp(this.photoTargetT.y, -8, 36);
    }

    const damp = this.reducedMotion ? 24.0 : 8.5;
    this.photoTarget.set(
      expDecay(this.photoTarget.x, this.photoTargetT.x, damp, dt),
      expDecay(this.photoTarget.y, this.photoTargetT.y, damp, dt),
      expDecay(this.photoTarget.z, this.photoTargetT.z, damp, dt),
    );
    this.photoYaw = expDecay(this.photoYaw, this.photoYawT, damp, dt);
    this.photoPitch = expDecay(
      this.photoPitch,
      clamp(this.photoPitchT, PHOTO_PITCH_MIN, PHOTO_PITCH_MAX),
      damp,
      dt,
    );
    this.photoDist = expDecay(
      this.photoDist,
      clamp(this.photoDistT, PHOTO_DIST_MIN, PHOTO_DIST_MAX),
      damp,
      dt,
    );
    this.photoFov = expDecay(
      this.photoFov,
      clamp(this.photoFovT, PHOTO_FOV_MIN, PHOTO_FOV_MAX),
      damp,
      dt,
    );

    const cosPitch = Math.cos(this.photoPitch);
    const sinPitch = Math.sin(this.photoPitch);
    _vA.set(
      this.photoTarget.x + Math.sin(this.photoYaw) * cosPitch * this.photoDist,
      this.photoTarget.y + sinPitch * this.photoDist,
      this.photoTarget.z + Math.cos(this.photoYaw) * cosPitch * this.photoDist,
    );

    this.liveBasePos.copy(_vA);
    this.liveBaseLook.copy(this.photoTarget);
    this.liveBaseFov = this.photoFov;

    this.applyCameraWithShake(_vA, this.photoTarget, this.photoFov, elapsed);
  }

  // ---------------------------------------------------------------------------
  // Shared Camera Application
  // ---------------------------------------------------------------------------

  private applyCameraImmediately(pos: THREE.Vector3, look: THREE.Vector3, fov: number): void {
    const cam = this.host.camera;
    this.liveCamPos.copy(pos);
    this.liveCamLook.copy(look);
    cam.position.copy(pos);
    cam.lookAt(look);
    const finalFov = fov + this.fovKick;
    if (Math.abs(cam.fov - finalFov) > 0.001) {
      cam.fov = finalFov;
      cam.updateProjectionMatrix();
    }
  }

  private applyCameraWithShake(
    basePos: THREE.Vector3,
    baseLook: THREE.Vector3,
    baseFov: number,
    elapsed: number,
  ): void {
    const cam = this.host.camera;
    this.liveCamPos.copy(basePos);
    this.liveCamLook.copy(baseLook);

    if (this.shake > 0.001 && !this.reducedMotion) {
      const mag = this.shake * this.shake * 0.28;
      const sx = Math.sin(elapsed * 47.3) * mag;
      const sy = Math.cos(elapsed * 53.7 + 1.1) * mag * 0.85;
      const sz = Math.sin(elapsed * 39.1 + 2.4) * mag * 0.65;
      cam.position.set(basePos.x + sx, basePos.y + sy, basePos.z + sz);
      _vE.set(baseLook.x + sx * 0.35, baseLook.y + sy * 0.35, baseLook.z + sz * 0.35);
      cam.lookAt(_vE);
    } else {
      cam.position.copy(basePos);
      cam.lookAt(baseLook);
    }

    const finalFov = clamp(baseFov + this.fovKick, 16, 100);
    if (Math.abs(cam.fov - finalFov) > 0.001) {
      cam.fov = finalFov;
      cam.updateProjectionMatrix();
    }
  }

  private zeroMovementAudioOnce(): void {
    if (this.movementAudioZeroed) return;
    this.movementAudioZeroed = true;
    this.host.onMovementAudio(0, false, 1.0);
  }

  // ---------------------------------------------------------------------------
  // Event Handling & Clean Guards
  // ---------------------------------------------------------------------------

  private isKeyboardBlocked(target: EventTarget | null): boolean {
    if (typeof document !== 'undefined' && document.querySelector('dialog[open]')) {
      return true;
    }
    if (!target || !(target instanceof HTMLElement)) return false;
    const tag = target.tagName;
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return true;
    if (target.isContentEditable) return true;
    return false;
  }

  private clearPointerDrag(): void {
    if (this.activePointerId !== null) {
      try {
        if (this.host.domElement.hasPointerCapture?.(this.activePointerId)) {
          this.host.domElement.releasePointerCapture(this.activePointerId);
        }
      } catch {
        // Ignore capture release errors
      }
    }
    this.activePointerId = null;
    this.pointerButton = -1;
    this.pointerDragDist = 0;
    this.pointerShiftPan = false;
  }

  private releasePointerLockSafe(): void {
    if (typeof document === 'undefined') return;
    try {
      if (document.pointerLockElement === this.host.domElement && typeof document.exitPointerLock === 'function') {
        document.exitPointerLock();
      }
    } catch {
      // Ignore browser exitPointerLock errors
    }
  }

  private readonly onPointerDown = (e: PointerEvent): void => {
    if (this.disposed || this.paused) return;

    // In Explore Mode while pointer-locked, a direct left click casts Ether Nova
    if (this.mode === 'explore' && this.isPointerLocked && e.button === 0) {
      this.tryEtherNova();
      return;
    }

    if (this.activePointerId !== null) return;
    // Allow left-drag in all modes, plus right/middle-drag pan in Photo Mode
    if (e.button !== 0 && !(this.mode === 'photo' && (e.button === 1 || e.button === 2))) {
      return;
    }

    this.activePointerId = e.pointerId;
    this.pointerButton = e.button;
    this.pointerLastX = e.clientX;
    this.pointerLastY = e.clientY;
    this.pointerDragDist = 0;
    this.pointerShiftPan = this.mode === 'photo' && (e.button === 2 || e.button === 1 || e.shiftKey);

    try {
      this.host.domElement.setPointerCapture?.(e.pointerId);
    } catch {
      // Ignore synthetic events without active pointer
    }
  };

  private readonly onPointerMove = (e: PointerEvent): void => {
    if (this.disposed || this.paused) return;

    // Explore Pointer-Lock free look
    if (this.mode === 'explore' && this.isPointerLocked) {
      const mx = clamp(e.movementX || 0, -140, 140);
      const my = clamp(e.movementY || 0, -140, 140);
      this.exploreYawT -= mx * 0.0028;
      this.explorePitchT = clamp(this.explorePitchT + my * 0.0024, EXPLORE_PITCH_MIN, EXPLORE_PITCH_MAX);
      return;
    }

    // Showcase subtle mouse parallax even when not dragging
    if (this.mode === 'showcase' && this.activePointerId === null) {
      const w = this.host.domElement.clientWidth || (typeof window !== 'undefined' ? window.innerWidth : 1920);
      const h =
        this.host.domElement.clientHeight || (typeof window !== 'undefined' ? window.innerHeight : 1080);
      this.mouseNormXT = clamp((e.clientX / Math.max(w, 1)) * 2 - 1, -1, 1);
      this.mouseNormYT = clamp((e.clientY / Math.max(h, 1)) * 2 - 1, -1, 1);
      return;
    }

    if (this.activePointerId !== e.pointerId) return;

    const dx = e.clientX - this.pointerLastX;
    const dy = e.clientY - this.pointerLastY;
    this.pointerLastX = e.clientX;
    this.pointerLastY = e.clientY;
    this.pointerDragDist += Math.hypot(dx, dy);

    if (this.mode === 'showcase') {
      const isAerial = this.cameraMode === 'aerial';
      const maxYaw = isAerial ? 0.55 : 0.78;
      const minPitch = isAerial ? -0.16 : -0.22;
      const maxPitch = isAerial ? 0.26 : 0.36;
      this.showcaseYawT = clamp(this.showcaseYawT - dx * 0.0034, -maxYaw, maxYaw);
      this.showcasePitchT = clamp(this.showcasePitchT - dy * 0.0028, minPitch, maxPitch);
    } else if (this.mode === 'explore') {
      this.exploreYawT -= dx * 0.0052;
      this.explorePitchT = clamp(this.explorePitchT + dy * 0.0042, EXPLORE_PITCH_MIN, EXPLORE_PITCH_MAX);
    } else if (this.mode === 'photo') {
      const panning = this.pointerShiftPan || e.shiftKey;
      if (panning) {
        const panFactor = this.photoDist * 0.0018;
        _vForward.copy(this.photoTarget).sub(this.liveCamPos).normalize();
        _vRight.crossVectors(_vForward, _worldUp).normalize();
        _vUp.crossVectors(_vRight, _vForward).normalize();
        this.photoTargetT.addScaledVector(_vRight, -dx * panFactor);
        this.photoTargetT.addScaledVector(_vUp, dy * panFactor);

        const radial = Math.hypot(this.photoTargetT.x, this.photoTargetT.z);
        if (radial > 48) {
          const s = 48 / radial;
          this.photoTargetT.x *= s;
          this.photoTargetT.z *= s;
        }
        this.photoTargetT.y = clamp(this.photoTargetT.y, -8, 36);
      } else {
        this.photoYawT -= dx * 0.0046;
        this.photoPitchT = clamp(this.photoPitchT + dy * 0.0042, PHOTO_PITCH_MIN, PHOTO_PITCH_MAX);
      }
    }
  };

  private readonly onPointerUp = (e: PointerEvent): void => {
    if (this.activePointerId !== e.pointerId) return;

    const wasLeftClick = this.pointerButton === 0 && this.pointerDragDist < CLICK_DRAG_THRESHOLD_PX;
    this.clearPointerDrag();

    if (this.disposed || this.paused) return;
    if (this.mode === 'explore' && wasLeftClick && !this.isPointerLocked) {
      this.tryEtherNova();
    }
  };

  private readonly onPointerCancel = (e: PointerEvent): void => {
    if (this.activePointerId === e.pointerId) {
      this.clearPointerDrag();
    }
  };

  private readonly onDoubleClick = (e: MouseEvent): void => {
    if (this.disposed || this.paused) return;
    if (this.mode === 'explore' && !this.isPointerLocked && e.button === 0) {
      this.requestPointerLock();
    }
  };

  private readonly onWheel = (e: WheelEvent): void => {
    if (this.disposed || this.paused) return;
    // Allow browser pinch-zoom accessibility gestures (Ctrl+wheel)
    if (e.ctrlKey) return;
    e.preventDefault();

    const delta = clamp(e.deltaY, -240, 240);
    if (this.mode === 'showcase') {
      this.showcaseDollyT = clamp(this.showcaseDollyT + delta * 0.00075, -0.22, 0.34);
    } else if (this.mode === 'explore') {
      const factor = Math.exp(delta * 0.0011);
      this.exploreDistT = clamp(this.exploreDistT * factor, EXPLORE_DIST_MIN, EXPLORE_DIST_MAX);
    } else if (this.mode === 'photo') {
      const factor = Math.exp(delta * 0.00125);
      this.photoDistT = clamp(this.photoDistT * factor, PHOTO_DIST_MIN, PHOTO_DIST_MAX);
    }
  };

  private readonly onContextMenu = (e: MouseEvent): void => {
    if (this.mode === 'photo') {
      e.preventDefault();
    }
  };

  private readonly onKeyDown = (e: KeyboardEvent): void => {
    if (this.disposed || this.paused) return;
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    if (this.isKeyboardBlocked(e.target)) return;

    const code = e.code;

    if (this.mode === 'explore') {
      if (
        code === 'Space' ||
        code === 'ArrowUp' ||
        code === 'ArrowDown' ||
        code === 'ArrowLeft' ||
        code === 'ArrowRight'
      ) {
        e.preventDefault();
      }

      this.heldKeys.add(code);

      if (code === 'Space') {
        if (!this.jumpKeyHeld) {
          this.jumpBufferTimer = JUMP_BUFFER_TIME;
        }
        this.jumpKeyHeld = true;
        return;
      }

      if ((code === 'ShiftLeft' || code === 'ShiftRight') && !e.repeat) {
        this.tryDash();
        return;
      }

      if (code === 'KeyF' && !e.repeat) {
        this.tryEtherNova();
        return;
      }

      if (code === 'KeyE' && !e.repeat) {
        this.tryActivateNearbyPortal();
        return;
      }

      if (code === 'KeyP' && !e.repeat) {
        this.host.onRequestTogglePhoto();
        return;
      }

      const animusKey = DIGIT_ANIMUS_MAP[code];
      if (animusKey && !e.repeat) {
        this.host.onRequestAnimus(animusKey);
        return;
      }

      if (code === 'Escape' && !e.repeat) {
        if (this.isPointerLocked) {
          // Browser releases Pointer Lock cleanly without leaving Explore Mode on first Escape
          this.releasePointerLockSafe();
        } else if (performance.now() - this.lastPointerLockReleaseAt > 250) {
          this.host.onRequestExitExplore();
        }
        return;
      }
      return;
    }

    if (this.mode === 'photo') {
      if (
        code === 'Space' ||
        code === 'ArrowUp' ||
        code === 'ArrowDown' ||
        code === 'ArrowLeft' ||
        code === 'ArrowRight'
      ) {
        e.preventDefault();
      }
      this.heldKeys.add(code);

      if ((code === 'KeyP' || code === 'Escape') && !e.repeat) {
        this.host.onRequestTogglePhoto();
      }
      return;
    }

    // Showcase mode shortcuts
    if (!e.repeat) {
      if (code === 'KeyP') {
        this.host.onRequestTogglePhoto();
        return;
      }
      const animusKey = DIGIT_ANIMUS_MAP[code];
      if (animusKey) {
        this.host.onRequestAnimus(animusKey);
      }
    }
  };

  private readonly onKeyUp = (e: KeyboardEvent): void => {
    this.heldKeys.delete(e.code);
    if (e.code === 'Space') {
      this.jumpKeyHeld = false;
    }
  };

  private readonly onWindowBlur = (): void => {
    this.heldKeys.clear();
    this.jumpKeyHeld = false;
    this.virtualMoveX = 0;
    this.virtualMoveZ = 0;
    this.virtualJumpHeld = false;
    this.clearPointerDrag();
  };

  private readonly onVisibilityChange = (): void => {
    if (typeof document !== 'undefined' && document.hidden) {
      this.onWindowBlur();
    }
  };

  private readonly onPointerLockChange = (): void => {
    if (typeof document === 'undefined') return;
    const locked = document.pointerLockElement === this.host.domElement;
    if (locked !== this.isPointerLocked) {
      if (!locked) {
        this.lastPointerLockReleaseAt = performance.now();
      }
      this.isPointerLocked = locked;
      this.hudDirty = true;
      if (this.mode === 'explore') {
        this.emitHudSnapshot(true);
      }
    }
  };

  private readonly onPointerLockError = (): void => {
    if (this.isPointerLocked) {
      this.isPointerLocked = false;
      this.hudDirty = true;
    }
  };

  private bindEvents(): void {
    const el = this.host.domElement;
    el.addEventListener('pointerdown', this.onPointerDown);
    el.addEventListener('pointermove', this.onPointerMove);
    el.addEventListener('pointerup', this.onPointerUp);
    el.addEventListener('pointercancel', this.onPointerCancel);
    el.addEventListener('dblclick', this.onDoubleClick);
    el.addEventListener('wheel', this.onWheel, { passive: false });
    el.addEventListener('contextmenu', this.onContextMenu);

    if (typeof window !== 'undefined') {
      window.addEventListener('keydown', this.onKeyDown);
      window.addEventListener('keyup', this.onKeyUp);
      window.addEventListener('blur', this.onWindowBlur);
    }
    if (typeof document !== 'undefined') {
      document.addEventListener('pointerlockchange', this.onPointerLockChange);
      document.addEventListener('pointerlockerror', this.onPointerLockError);
      document.addEventListener('visibilitychange', this.onVisibilityChange);
    }
  }

  private unbindEvents(): void {
    const el = this.host.domElement;
    el.removeEventListener('pointerdown', this.onPointerDown);
    el.removeEventListener('pointermove', this.onPointerMove);
    el.removeEventListener('pointerup', this.onPointerUp);
    el.removeEventListener('pointercancel', this.onPointerCancel);
    el.removeEventListener('dblclick', this.onDoubleClick);
    el.removeEventListener('wheel', this.onWheel);
    el.removeEventListener('contextmenu', this.onContextMenu);

    if (typeof window !== 'undefined') {
      window.removeEventListener('keydown', this.onKeyDown);
      window.removeEventListener('keyup', this.onKeyUp);
      window.removeEventListener('blur', this.onWindowBlur);
    }
    if (typeof document !== 'undefined') {
      document.removeEventListener('pointerlockchange', this.onPointerLockChange);
      document.removeEventListener('pointerlockerror', this.onPointerLockError);
      document.removeEventListener('visibilitychange', this.onVisibilityChange);
    }
  }
}
