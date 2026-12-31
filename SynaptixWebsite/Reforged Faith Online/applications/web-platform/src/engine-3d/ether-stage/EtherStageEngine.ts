import * as THREE from 'three';

import type { EtherAudioEngine } from '../audio-synthesizer/EtherAudioEngine';
import {
  clearWebGLMetrics,
  createConfiguredGLTFLoader,
  createProceduralIBL,
  disposeObject3D,
  publishWebGLMetrics,
} from '../shared/modelConditioning';
import {
  ANIMUS_REGISTRY,
  type AnimusKey,
  type CameraMode,
  type EtherStageEngineCallbacks,
  type PhotoModeSettings,
  type PhotoPresetId,
  type QualityMode,
  type StageMode,
  type StageThemeId,
} from './etherTypes';
import {
  SanctuaryController,
  type SanctuaryControllerHost,
} from './playable/sanctuaryController';
import {
  createSharedSanctuaryUniforms,
  type SharedSanctuaryUniforms,
} from './shaders/icebergShader';
import {
  createPostProcessing,
  type PostFxHandle,
  type PostFxTier,
} from './vfx/postProcessing';
import {
  createSanctuaryVfx,
  type SanctuaryVfxHandle,
} from './vfx/sanctuaryVfx';
import {
  loadHeroAndAnimus,
  prefetchHeroAndIsisGlbs,
  type HeroAndAnimusHandle,
} from './world/heroAndAnimus';
import {
  loadSanctuaryWorld,
  type SanctuaryWorldHandle,
} from './world/sanctuaryWorld';

// Canonical Sanctuary showcase coordinates matching SanctuaryController (+Z forward Absolut Zero Cora)
const SHOWCASE_HERO_X = -0.72;
const SHOWCASE_HERO_Z = 0.35;
const SHOWCASE_HERO_YAW = 0.24;

const SHOWCASE_ANIMUS_X = 1.42;
const SHOWCASE_ANIMUS_Z = -0.35;
const SHOWCASE_ANIMUS_YAW = Math.PI - 0.28;

const DEFAULT_BLOOM_INTENSITY = 0.44;
const DEFAULT_AURORA_INTENSITY = 1.0;

const NOVA_DURATION = 1.15;
const NOVA_RADIUS_START = 0.4;
const NOVA_RADIUS_END = 22.0;

const ADAPTIVE_DPR_STEPS_1080P: readonly number[] = [1.0, 0.85, 0.72, 0.6];
const ADAPTIVE_DPR_STEPS_4K: readonly number[] = [1.0, 0.82, 0.68, 0.6];
const ADAPTIVE_COOLDOWN_MS = 4000;
const ADAPTIVE_AO_DROP_MS = 1500;
const METRICS_PUBLISH_INTERVAL_MS = 250;

// Pre-allocated theme lighting & atmosphere palettes (high-contrast UE5 chiaroscuro for AgX + dual IBL)
const BG_V1 = new THREE.Color(0x04070d);
const BG_V2 = new THREE.Color(0x0a0605);
const FOG_V1 = new THREE.Color(0x081629);
const FOG_V2 = new THREE.Color(0x0f0805);

const KEY_POS_V1 = new THREE.Vector3(-14.5, 12.5, 11.5);
const KEY_POS_V2 = new THREE.Vector3(15.0, 11.5, 9.5);
const SUN_DIR_V1 = new THREE.Vector3(-0.18, 0.12, -0.97).normalize();
const SUN_DIR_V2 = new THREE.Vector3(0.58, 0.25, -0.77).normalize();
const KEY_COLOR_V1 = new THREE.Color(0xfff3de);
const KEY_COLOR_V2 = new THREE.Color(0xffb466);
const FILL_COLOR_V1 = new THREE.Color(0x9ec0e0);
const FILL_COLOR_V2 = new THREE.Color(0xc87442);
const HEMI_SKY_V1 = new THREE.Color(0x7aa8d4);
const HEMI_SKY_V2 = new THREE.Color(0x3a322c);
const HEMI_GND_V1 = new THREE.Color(0x101c2c);
const HEMI_GND_V2 = new THREE.Color(0x241008);
const RIM_COLOR_V1 = new THREE.Color(0x62c4ff);
const RIM_COLOR_V2 = new THREE.Color(0xff823c);
const HERO_LAMP_V1 = new THREE.Color(0xffe0a8);
const HERO_LAMP_V2 = new THREE.Color(0xffa65c);
const AURORA_TINT_V1 = new THREE.Color(0x5bb8f5);
const AURORA_TINT_V2 = new THREE.Color(0xe86a48);
const NOVA_COLOR_V1 = new THREE.Color(0x7ee6ff);
const NOVA_COLOR_V2 = new THREE.Color(0xff9a44);
const PORTAL_BEACON_V1_HEX = 0x7ae2ff;

// Module-level zero-GC scratch math objects
const _heroPos = new THREE.Vector3();
const _prevHeroPos = new THREE.Vector3();
const _heroVel = new THREE.Vector3();
const _summonPos = new THREE.Vector3();
const _summonLampPos = new THREE.Vector3();
const _summonLampColor = new THREE.Color();
const _beaconPos = new THREE.Vector3();
const _spiritTargetColor = new THREE.Color(0xb49bdf);

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  if (dt <= 0) return current;
  return target + (current - target) * Math.exp(-lambda * dt);
}

function normalizeQualityMode(mode: string | undefined): QualityMode {
  if (mode === 'performance' || mode === 'mobile') return 'performance';
  if (mode === 'high' || mode === 'balanced') return 'high';
  if (mode === 'ultra') return 'ultra';
  return 'auto';
}

function resolvePostFxTier(quality: QualityMode): PostFxTier {
  if (quality === 'performance') return 'performance';
  if (quality === 'ultra') return 'ultra';
  return 'high';
}

function getReflectorMaxDimForTier(tier: PostFxTier): number {
  if (tier === 'performance') return 256;
  if (tier === 'ultra') return 1024;
  return 512;
}

function getReflectorScaleForTier(tier: PostFxTier): number {
  if (tier === 'performance') return 0.35;
  if (tier === 'ultra') return 0.7;
  return 0.5;
}

function getShadowSizeForTier(tier: PostFxTier): number {
  return tier === 'performance' ? 1024 : 2048;
}

function getBaseDprCap(quality: QualityMode, viewportWidth: number): number {
  const is4kViewport = viewportWidth >= 2560;
  if (quality === 'performance') return is4kViewport ? 0.65 : 1.0;
  if (quality === 'ultra') return 2.0;
  // 'high' and 'auto'
  return is4kViewport ? 0.84 : 1.25;
}

/**
 * Modular WebGL orchestrator for the Floating Glacial Iceberg Sanctuary (*Ether of Heaven*
 * & *Cauldron of Ash*). Connects Sanctuary World, Hero & Animus Lookdev, GPU VFX, Playable
 * Explore & Photo Mode Controller, AgX + N8AO + SMAA Post-Processing, and Procedural Audio.
 */
export class EtherStageEngine {
  private readonly container: HTMLElement;
  private readonly callbacks: EtherStageEngineCallbacks;

  private readonly renderer: THREE.WebGLRenderer;
  private readonly scene: THREE.Scene;
  private readonly camera: THREE.PerspectiveCamera;
  private readonly bgColor = BG_V1.clone();
  private readonly fog: THREE.FogExp2;
  private readonly sharedUniforms: SharedSanctuaryUniforms;

  // Dual pre-baked procedural IBL environment targets (zero-stall theme transitions)
  private pmrem: THREE.PMREMGenerator | null = null;
  private etherEnvTarget: THREE.WebGLRenderTarget | null = null;
  private cauldronEnvTarget: THREE.WebGLRenderTarget | null = null;

  // Cinematic 3-point + dynamic lighting rig
  private readonly keyLight: THREE.DirectionalLight;
  private readonly frontFill: THREE.DirectionalLight;
  private readonly hemisphereLight: THREE.HemisphereLight;
  private readonly rimLight: THREE.DirectionalLight;
  private readonly heroLamp: THREE.PointLight;
  private readonly spiritRim: THREE.DirectionalLight;
  private readonly summonLamp: THREE.PointLight;

  // Composed Wave 2 subsystems
  private postFx: PostFxHandle | null = null;
  private world: SanctuaryWorldHandle | null = null;
  private vfx: SanctuaryVfxHandle | null = null;
  private heroAndAnimus: HeroAndAnimusHandle | null = null;
  private controller: SanctuaryController | null = null;
  private audioEngine: EtherAudioEngine | null = null;

  // State & configuration
  private quality: QualityMode;
  private activeTier: PostFxTier;
  private stageMode: StageMode = 'showcase';
  private cameraMode: CameraMode = 'hero';
  private themeId: StageThemeId;
  private themeMix = 0;
  private targetThemeMix = 0;
  private activeAnimus: AnimusKey | null = 'isis';
  private photoSettings: PhotoModeSettings = {
    fov: 38,
    auroraIntensity: DEFAULT_AURORA_INTENSITY,
    bloomIntensity: DEFAULT_BLOOM_INTENSITY,
    frozen: false,
  };

  private backgroundMode = false;
  private reducedMotion = false;
  private ready = false;
  private disposed = false;
  private contextLost = false;
  private heroHovering = false;
  private heroVelPrimed = false;

  // Ether Nova & Chromatic Aberration impulse state
  private novaActive = false;
  private novaElapsed = 0;
  private chromaKick = 0;
  private spiritRimIntensity = 0;
  private spiritRimTargetIntensity = 1.15;

  // Viewport, adaptive DPR governor & telemetry
  private viewportWidth = 1;
  private viewportHeight = 1;
  private currentDpr = 1;
  private adaptiveStepIndex = 0;
  private autoAoEnabled = true;
  private autoAoHighMsSince = 0;
  private reflectionUpdateInterval = 1;
  private vfxVisibleBeforeReflect = true;
  private lastAdaptAt = 0;
  private emaFrameMs = 16.6;
  private lastMetricsAt = 0;
  private shadowFrameCounter = 0;

  // Loop, idle preload & event bindings
  private rafId: number | null = null;
  private animusPreloadTriggered = false;
  private animusPreloadIdleId: number | null = null;
  private animusPreloadTimerId: number | null = null;
  private lastFrameTs = 0;
  private simElapsed = 0;
  private resizeObserver: ResizeObserver | null = null;
  private motionMediaQuery: MediaQueryList | null = null;

  private readonly onMotionChange = (e: MediaQueryListEvent): void => {
    this.setReducedMotion(e.matches);
  };

  private readonly onVisibilityChange = (): void => {
    if (this.disposed) return;
    if (document.hidden) {
      this.stopLoop();
      this.cancelAnimusPreload();
      this.audioEngine?.suspend();
      if (this.ready) {
        this.publishTelemetry(false);
      }
    } else if (this.ready && !this.backgroundMode && !this.contextLost) {
      this.audioEngine?.resume();
      this.lastFrameTs = 0;
      this.renderer.shadowMap.needsUpdate = true;
      this.startLoop();
      this.scheduleAnimusPreload();
    }
  };

  private readonly onWindowPointerMove = (e: PointerEvent): void => {
    if (
      this.disposed ||
      this.backgroundMode ||
      this.reducedMotion ||
      this.stageMode !== 'showcase' ||
      !this.heroAndAnimus
    ) {
      return;
    }
    const w = window.innerWidth || 1;
    const h = window.innerHeight || 1;
    const nx = (e.clientX / w) * 2 - 1;
    const ny = (e.clientY / h) * 2 - 1;
    this.heroAndAnimus.setCursorLook(nx, ny);
  };

  private readonly onContextLost = (e: Event): void => {
    e.preventDefault();
    this.contextLost = true;
    this.stopLoop();
  };

  private readonly onContextRestored = (): void => {
    if (this.disposed) return;
    this.contextLost = false;
    this.buildProceduralIbls();
    this.applyThemeState(this.themeMix);
    this.applyResolution(true);
    this.renderer.shadowMap.needsUpdate = true;
    if (this.ready && !this.backgroundMode && !document.hidden) {
      this.lastFrameTs = 0;
      this.startLoop();
    } else if (this.ready) {
      this.renderFrame(0);
    }
  };

  constructor(
    container: HTMLElement,
    callbacks: EtherStageEngineCallbacks = {},
    initialQuality: QualityMode = 'auto',
    initialTheme: StageThemeId = 'ether-of-heaven',
  ) {
    this.container = container;
    this.callbacks = callbacks;
    this.quality = normalizeQualityMode(initialQuality);
    this.activeTier = resolvePostFxTier(this.quality);
    this.themeId = initialTheme;
    this.targetThemeMix = initialTheme === 'cauldron-of-ash' ? 1 : 0;
    this.themeMix = this.targetThemeMix;

    this.motionMediaQuery =
      typeof window !== 'undefined' && typeof window.matchMedia === 'function'
        ? window.matchMedia('(prefers-reduced-motion: reduce)')
        : null;
    this.reducedMotion = this.motionMediaQuery?.matches ?? false;

    const rect = this.container.getBoundingClientRect();
    this.viewportWidth = Math.max(1, Math.round(rect.width || window.innerWidth || 1280));
    this.viewportHeight = Math.max(1, Math.round(rect.height || window.innerHeight || 720));
    this.currentDpr = this.computeEffectiveDpr();

    // Renderer: AgX tone mapping runs exclusively in postProcessing.ts (EffectComposer)
    this.renderer = new THREE.WebGLRenderer({
      antialias: false,
      powerPreference: 'high-performance',
      alpha: false,
    });
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.NoToneMapping;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFShadowMap;
    this.renderer.shadowMap.autoUpdate = false;
    this.renderer.info.autoReset = false;
    this.renderer.setPixelRatio(this.currentDpr);
    this.renderer.setSize(this.viewportWidth, this.viewportHeight, false);

    const canvas = this.renderer.domElement;
    canvas.style.display = 'block';
    canvas.style.width = '100%';
    canvas.style.height = '100%';
    canvas.style.touchAction = 'none';
    this.container.appendChild(canvas);

    // Scene & Camera (far = 2800 cleanly encompasses 1400m Sky Dome & 860m Planet Novus limb)
    this.scene = new THREE.Scene();
    this.scene.background = this.bgColor;
    this.fog = new THREE.FogExp2(FOG_V1.getHex(), 0.0018);
    this.scene.fog = this.fog;

    this.camera = new THREE.PerspectiveCamera(
      40,
      this.viewportWidth / this.viewportHeight,
      0.25,
      2800,
    );
    this.camera.position.set(-0.34, 2.25, 10.35);
    this.camera.lookAt(0.32, 2.58, -0.1);

    this.sharedUniforms = createSharedSanctuaryUniforms();

    // Pre-build both Ether & Cauldron procedural IBL targets upfront
    this.buildProceduralIbls();

    // Cinematic 3-point + dynamic lighting rig calibrated for UE5 chiaroscuro AgX + IBL
    const shadowSize = getShadowSizeForTier(this.activeTier);
    this.keyLight = new THREE.DirectionalLight(KEY_COLOR_V1, 3.15);
    this.keyLight.position.copy(KEY_POS_V1);
    this.keyLight.target.position.set(0, 0.5, 0);
    this.keyLight.castShadow = true;
    this.keyLight.shadow.mapSize.set(shadowSize, shadowSize);
    this.keyLight.shadow.camera.left = -18;
    this.keyLight.shadow.camera.right = 18;
    this.keyLight.shadow.camera.top = 18;
    this.keyLight.shadow.camera.bottom = -18;
    this.keyLight.shadow.camera.near = 1;
    this.keyLight.shadow.camera.far = 62;
    this.keyLight.shadow.bias = -0.00035;
    this.keyLight.shadow.normalBias = 0.018;
    this.keyLight.shadow.radius = 2.2;
    this.scene.add(this.keyLight, this.keyLight.target);

    this.frontFill = new THREE.DirectionalLight(FILL_COLOR_V1, 0.34);
    this.frontFill.position.set(9.0, 5.5, 14.0);
    this.frontFill.target.position.set(0, 1.2, 0);
    this.scene.add(this.frontFill, this.frontFill.target);

    this.hemisphereLight = new THREE.HemisphereLight(HEMI_SKY_V1, HEMI_GND_V1, 0.28);
    this.scene.add(this.hemisphereLight);

    this.rimLight = new THREE.DirectionalLight(RIM_COLOR_V1, 1.85);
    this.rimLight.position.set(-14.0, 10.0, -24.0);
    this.rimLight.target.position.set(0, 1.8, 0);
    this.scene.add(this.rimLight, this.rimLight.target);

    this.heroLamp = new THREE.PointLight(HERO_LAMP_V1, 1.45, 8.5, 2);
    this.heroLamp.position.set(SHOWCASE_HERO_X, 2.0, SHOWCASE_HERO_Z + 0.35);
    this.scene.add(this.heroLamp);

    this.spiritRim = new THREE.DirectionalLight(0xb49bdf, 0);
    this.spiritRim.position.set(8.0, 6.0, -10.0);
    this.spiritRim.target.position.set(SHOWCASE_ANIMUS_X, 1.8, SHOWCASE_ANIMUS_Z);
    this.scene.add(this.spiritRim, this.spiritRim.target);

    this.summonLamp = new THREE.PointLight(0x9bd6f8, 0, 14, 2);
    this.summonLamp.position.set(SHOWCASE_ANIMUS_X, 2.2, SHOWCASE_ANIMUS_Z);
    this.scene.add(this.summonLamp);

    // Post-processing pipeline (HalfFloat HDR -> N8AO -> Bloom+Chroma+Vignette+AgX -> SMAA+Noise)
    this.postFx = createPostProcessing(this.renderer, this.scene, this.camera, {
      tier: this.activeTier,
      width: this.viewportWidth,
      height: this.viewportHeight,
      dpr: this.currentDpr,
    });
    // On auto initial boot at >=2560px, start with N8AO off until frames prove <18ms so iGPUs never stall on frame 1
    if (this.quality === 'auto' && this.viewportWidth >= 2560) {
      this.autoAoEnabled = false;
      this.postFx.setAoEnabled(false);
    }

    this.applyThemeState(this.themeMix);
    this.bindLifecycleListeners();
  }

  // ---------------------------------------------------------------------------
  // Initialization & Disposal
  // ---------------------------------------------------------------------------

  public async init(): Promise<void> {
    if (this.disposed) return;

    try {
      this.callbacks.onProgress?.(4, 'Initializing Sanctuary shaders');

      const maxAniso = Math.min(8, this.renderer.capabilities.getMaxAnisotropy() || 1);
      const gltfLoader = createConfiguredGLTFLoader();
      const textureLoader = new THREE.TextureLoader();
      const bootTheme = this.themeId;

      // Track monotonic combined download progress so World + Hero GLBs stream in parallel
      // without stalling at 56% during the 4.8 MB Hero/Isis download.
      let worldFraction = 0;
      let heroDownloadFraction = 0;
      let maxProgress = 4;
      let currentStageLabel = 'Streaming Sanctuary glacier & atmosphere';
      const emitCombinedProgress = (pct: number, label?: string): void => {
        if (this.disposed) return;
        const clamped = Math.max(maxProgress, Math.min(100, Math.round(pct)));
        if (label) currentStageLabel = label;
        maxProgress = clamped;
        this.callbacks.onProgress?.(clamped, currentStageLabel);
      };

      // Prefetch Hero + Wings + Staff + Isis GLBs in parallel with Sanctuary World
      const prefetchedHero = prefetchHeroAndIsisGlbs(gltfLoader, bootTheme, (fraction) => {
        heroDownloadFraction = Math.max(heroDownloadFraction, fraction);
        const combined = 5 + worldFraction * 30 + heroDownloadFraction * 45;
        emitCombinedProgress(combined);
      });
      // Prevent unhandled rejection if world loading fails first
      prefetchedHero.glbs.catch(() => {});

      // 1. Load Floating Glacial Iceberg Sanctuary world (glacier, dais, mirror pool, atmosphere, portals, shards)
      const world = await loadSanctuaryWorld(
        gltfLoader,
        textureLoader,
        maxAniso,
        this.sharedUniforms,
        (fraction, label) => {
          worldFraction = Math.max(worldFraction, fraction);
          const combined = 5 + worldFraction * 30 + heroDownloadFraction * 45;
          emitCombinedProgress(combined, label);
        },
      );
      if (this.disposed) {
        world.dispose();
        return;
      }

      this.world = world;
      this.scene.add(world.group);
      this.sharedUniforms.uWalkableRadius.value = world.heightmap.walkableRadius;
      this.applyReflectionProfile();

      // 2. Build GPU VFX & Weather system (passing seamless cloudNoiseFbm for low spindrift mist)
      emitCombinedProgress(Math.max(maxProgress, 47), 'Conjuring stratospheric weather & runes');
      const vfx = createSanctuaryVfx(
        maxAniso,
        this.currentDpr,
        world.textures.cloudNoiseFbm,
      );
      this.vfx = vfx;
      this.scene.add(vfx.group);
      vfx.setQualityTier(this.activeTier, this.currentDpr);

      // Cull heavy VFX & auxiliary emitters during planar Reflector pass (~120-150 DC/frame saved)
      world.mirrorPool.setReflectionCallbacks(
        () => {
          if (this.vfx) {
            this.vfxVisibleBeforeReflect = this.vfx.group.visible;
            this.vfx.group.visible = false;
          }
          this.heroAndAnimus?.setReflectionPass(true);
        },
        () => {
          if (this.vfx) {
            this.vfx.group.visible = this.vfxVisibleBeforeReflect;
          }
          this.heroAndAnimus?.setReflectionPass(false);
        },
      );

      // Register all 4 Runestone Obelisk portal beacons
      for (let i = 0; i < world.portals.length; i++) {
        const portal = world.portals[i]!;
        _beaconPos.set(portal.x, portal.y, portal.z);
        vfx.registerPortalBeacon(_beaconPos, PORTAL_BEACON_V1_HEX);
      }

      // 3. Attach prefetched Cora Grazier hero set (Absolute Zero or Infernal Dragonborn) & Isis
      const heroSpawnY = world.sampleHeight(SHOWCASE_HERO_X, SHOWCASE_HERO_Z);
      const animusSpawnY = world.sampleHeight(SHOWCASE_ANIMUS_X, SHOWCASE_ANIMUS_Z);
      const heroSpawn = new THREE.Vector3(SHOWCASE_HERO_X, heroSpawnY, SHOWCASE_HERO_Z);
      const animusSpawn = new THREE.Vector3(SHOWCASE_ANIMUS_X, animusSpawnY, SHOWCASE_ANIMUS_Z);

      const heroAndAnimus = await loadHeroAndAnimus({
        scene: this.scene,
        gltfLoader,
        textureLoader,
        maxAniso,
        runeTexture: vfx.runeTexture,
        initialTheme: bootTheme,
        prefetchedGlbs: prefetchedHero,
        heroSpawn,
        heroYaw: SHOWCASE_HERO_YAW,
        animusSpawn,
        animusYaw: SHOWCASE_ANIMUS_YAW,
        onProgress: (fraction, label) => {
          emitCombinedProgress(50 + fraction * 40, label);
        },
      });
      if (this.disposed) {
        heroAndAnimus.dispose();
        return;
      }
      this.heroAndAnimus = heroAndAnimus;
      if (this.themeId !== bootTheme) {
        void heroAndAnimus.setHeroTheme(this.themeId).then(() => {
          if (this.disposed) return;
          this.renderer.shadowMap.needsUpdate = true;
          if (this.backgroundMode && this.ready && !this.contextLost) {
            this.renderFrame(0);
          }
        });
      }
      _prevHeroPos.copy(heroAndAnimus.coraGroup.position);
      this.heroVelPrimed = true;

      // 4. Wire Playable Explore & Photo Mode Controller
      this.controller = new SanctuaryController(this.createControllerHost());
      this.controller.setReducedMotion(this.reducedMotion);
      this.controller.setPaused(this.backgroundMode);

      // Restore persisted collected Ether Shards from controller session state
      const collectedIds = this.controller.getCollectedShardIds();
      for (let i = 0; i < collectedIds.length; i++) {
        const shardId = collectedIds[i];
        if (shardId === undefined) continue;
        const idx = world.shards.findIndex((s) => s.id === shardId);
        if (idx >= 0) {
          world.setShardLit(idx, true);
        }
      }
      if (collectedIds.length >= 5) {
        vfx.setSanctuaryAwakened(true);
      }

      // Apply initial mode, camera, theme, and photo settings
      this.themeMix = this.targetThemeMix;
      this.applyThemeState(this.themeMix);
      this.applyPhotoOpticalSettings();
      this.controller.setCameraMode(this.cameraMode, true);
      if (this.stageMode !== 'showcase') {
        this.controller.setMode(this.stageMode, true);
      }
      this.controller.update(0, 0);

      // 5. Async shader pre-compilation & single warm frame before firing onReady()
      this.callbacks.onProgress?.(93, 'Compiling AgX sanctuary pipelines');
      heroAndAnimus.warmForCompile(true);
      try {
        await this.renderer.compileAsync(this.scene, this.camera);
      } catch {
        // Fallback cleanly if compileAsync is unavailable on an older driver
        this.renderer.compile(this.scene, this.camera);
      }
      heroAndAnimus.warmForCompile(false);

      if (this.disposed) return;

      this.renderer.shadowMap.needsUpdate = true;
      this.renderFrame(0);

      this.ready = true;
      this.callbacks.onProgress?.(100, 'Sanctuary ready');
      this.callbacks.onReady?.();

      // Progressive background preload for Paimon, Hecate & Inanna (strictly gated on active foreground idle)
      if (!this.backgroundMode && !document.hidden && !this.contextLost) {
        this.lastFrameTs = 0;
        this.startLoop();
        this.scheduleAnimusPreload();
      } else {
        this.audioEngine?.suspend();
        this.publishTelemetry(false);
      }
    } catch (err) {
      if (this.disposed) return;
      const error = err instanceof Error ? err : new Error(String(err));
      this.callbacks.onError?.(error);
    }
  }

  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.ready = false;

    this.cancelAnimusPreload();
    this.stopLoop();
    this.unbindLifecycleListeners();
    this.audioEngine?.suspend();
    this.audioEngine = null;
    clearWebGLMetrics('ether-stage');

    this.controller?.dispose();
    this.controller = null;

    this.heroAndAnimus?.dispose();
    this.heroAndAnimus = null;

    this.vfx?.dispose();
    this.vfx = null;

    this.world?.mirrorPool.setReflectionCallbacks(null, null);
    this.world?.dispose();
    this.world = null;

    this.postFx?.dispose();
    this.postFx = null;

    this.disposeProceduralIbls();
    this.scene.environment = null;
    disposeObject3D(this.scene);

    this.renderer.renderLists.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();

    if (this.renderer.domElement.parentNode === this.container) {
      this.container.removeChild(this.renderer.domElement);
    }

    clearWebGLMetrics('ether-stage');
  }

  // ---------------------------------------------------------------------------
  // Public Control API (Synced by EtherStageCanvas & EtherStageHandle)
  // ---------------------------------------------------------------------------

  public summon(key: AnimusKey | null): void {
    if (this.disposed) return;
    this.activeAnimus = key;

    if (!this.heroAndAnimus || !this.world) return;

    if (!key) {
      this.spiritRimTargetIntensity = 0;
      this.heroAndAnimus.summonAnimus(null, _summonPos);
      return;
    }

    const def = ANIMUS_REGISTRY[key];
    _spiritTargetColor.setHex(def.light);
    this.spiritRimTargetIntensity = 1.15;

    if (this.stageMode === 'explore') {
      const heroPos = this.heroAndAnimus.coraGroup.position;
      const side = key === 'paimon' ? -2.6 : 2.1;
      const sx = heroPos.x + side;
      const sz = heroPos.z - 1.4;
      _summonPos.set(sx, this.world.sampleHeight(sx, sz), sz);
    } else {
      const sy = this.world.sampleHeight(SHOWCASE_ANIMUS_X, SHOWCASE_ANIMUS_Z);
      _summonPos.set(SHOWCASE_ANIMUS_X, sy, SHOWCASE_ANIMUS_Z);
    }

    if (!this.reducedMotion) {
      this.heroAndAnimus.playCoraCast();
    }
    this.audioEngine?.playRiser(0.62);

    this.heroAndAnimus.summonAnimus(key, _summonPos, (entry) => {
      if (this.disposed) return;
      _summonPos.set(entry.targetX, entry.targetGroundY, entry.targetZ);
      this.vfx?.triggerSummon(_summonPos, def.light);
      this.audioEngine?.playAnimusChord(key);
      this.controller?.addShake(0.15);
      this.chromaKick = Math.max(this.chromaKick, 0.0022);
      this.controller?.reframeForAnimus(key);
      this.renderer.shadowMap.needsUpdate = true;
    });
  }

  public setStageMode(mode: StageMode, instant = false): void {
    if (this.disposed) return;
    const changed = this.stageMode !== mode;
    this.stageMode = mode;

    if (mode !== 'showcase') {
      this.heroAndAnimus?.setCursorLook(0, 0);
    }
    if (mode !== 'explore') {
      this.heroHovering = false;
      this.vfx?.setHeroTrailState(false, _heroPos, _heroVel.set(0, 0, 0), false);
    }

    this.controller?.setMode(mode, instant);
    this.applyPhotoOpticalSettings();

    if (changed) {
      this.renderer.shadowMap.needsUpdate = true;
      if (this.backgroundMode && this.ready && !this.contextLost) {
        this.renderFrame(0);
      }
    }
  }

  public setCameraMode(mode: CameraMode, instant = false): void {
    if (this.disposed) return;
    this.cameraMode = mode;
    this.controller?.setCameraMode(mode, instant);
    this.audioEngine?.setCameraMode(mode, instant);
  }

  public setTheme(theme: StageThemeId, instant = false): void {
    if (this.disposed) return;
    this.themeId = theme;
    this.targetThemeMix = theme === 'cauldron-of-ash' ? 1 : 0;
    this.audioEngine?.setTheme(theme, instant);

    if (this.heroAndAnimus) {
      void this.heroAndAnimus.setHeroTheme(theme).then(() => {
        if (this.disposed || this.themeId !== theme) return;
        this.renderer.shadowMap.needsUpdate = true;
        if (this.backgroundMode && this.ready && !this.contextLost) {
          this.renderFrame(0);
        }
      });
    }

    if (instant || this.reducedMotion || this.backgroundMode) {
      this.themeMix = this.targetThemeMix;
      this.applyThemeState(this.themeMix);
      if (this.backgroundMode && this.ready && !this.contextLost) {
        this.renderer.shadowMap.needsUpdate = true;
        this.renderFrame(0);
      }
    }
  }

  public setQuality(quality: QualityMode): void {
    if (this.disposed) return;
    const normalized = normalizeQualityMode(quality);
    if (normalized === this.quality) return;

    this.quality = normalized;
    this.activeTier = resolvePostFxTier(normalized);
    this.adaptiveStepIndex = 0;
    this.autoAoHighMsSince = 0;
    this.autoAoEnabled = !(normalized === 'auto' && this.viewportWidth >= 2560);
    this.lastAdaptAt = performance.now();

    this.postFx?.setTier(this.activeTier);
    if (this.activeTier !== 'performance') {
      this.postFx?.setAoEnabled(this.autoAoEnabled);
    }
    this.applyShadowMapSize(getShadowSizeForTier(this.activeTier));
    this.applyResolution(true);
  }

  public setPhotoSettings(settings: Partial<PhotoModeSettings>): void {
    if (this.disposed) return;
    this.photoSettings = { ...this.photoSettings, ...settings };
    this.applyPhotoOpticalSettings();
  }

  public setPhotoPreset(preset: PhotoPresetId): void {
    if (this.disposed) return;
    this.controller?.setPhotoPreset(preset);
  }

  public resetToShowcase(): void {
    if (this.disposed) return;
    this.stageMode = 'showcase';
    this.controller?.setMode('showcase');
    this.applyPhotoOpticalSettings();
  }

  public requestPointerLock(): void {
    if (this.disposed) return;
    this.controller?.requestPointerLock();
  }

  public setVirtualMove(dx: number, dz: number): void {
    if (this.disposed) return;
    this.controller?.setVirtualMove(dx, dz);
  }

  public triggerVirtualJump(held: boolean): void {
    if (this.disposed) return;
    this.controller?.setVirtualJump(held);
  }

  public triggerVirtualDash(): void {
    if (this.disposed) return;
    this.controller?.triggerVirtualDash();
  }

  public triggerVirtualNova(): void {
    if (this.disposed) return;
    this.controller?.triggerVirtualNova();
  }

  public triggerVirtualInteract(): void {
    if (this.disposed) return;
    this.controller?.triggerVirtualInteract();
  }

  public async captureSnapshot(width?: number, height?: number): Promise<Blob | null> {
    if (this.disposed || !this.postFx || !this.ready || this.contextLost) return null;
    this.renderer.shadowMap.needsUpdate = true;
    const prevInterval = this.reflectionUpdateInterval;
    if (this.activeTier !== 'performance') {
      this.world?.mirrorPool.setUpdateInterval(1);
    }
    try {
      return await this.postFx.captureSnapshot(width, height);
    } finally {
      if (!this.disposed && this.activeTier !== 'performance') {
        this.world?.mirrorPool.setUpdateInterval(prevInterval);
      }
    }
  }

  public setBackgroundMode(background: boolean): void {
    if (this.disposed) return;
    const prev = this.backgroundMode;
    this.backgroundMode = background;
    this.controller?.setPaused(background);

    if (background) {
      this.cancelAnimusPreload();
      this.stopLoop();
      this.audioEngine?.suspend();
      if (!this.ready) return;
      if (!prev && !this.contextLost) {
        // Render 1 clean static frame behind content pages, then hibernate completely at 0 Hz
        this.renderer.shadowMap.needsUpdate = true;
        this.renderFrame(0);
      }
      this.publishTelemetry(false);
    } else {
      if (!this.ready) return;
      if (!document.hidden && !this.contextLost) {
        this.audioEngine?.resume();
        this.lastFrameTs = 0;
        this.renderer.shadowMap.needsUpdate = true;
        this.startLoop();
        this.scheduleAnimusPreload();
      }
    }
  }

  public setAudioEngine(audio: EtherAudioEngine | null): void {
    this.audioEngine = audio;
    if (audio) {
      audio.setTheme(this.themeId, true);
      audio.setCameraMode(this.cameraMode, true);
      if (this.backgroundMode || document.hidden) {
        audio.suspend();
      }
    }
  }

  // ---------------------------------------------------------------------------
  // Private Host Wiring, Lighting, Adaptive Resolution & Render Loop
  // ---------------------------------------------------------------------------

  private createControllerHost(): SanctuaryControllerHost {
    return {
      camera: this.camera,
      domElement: this.renderer.domElement,
      sampleHeight: (x, z) => this.world?.sampleHeight(x, z) ?? 0.45,
      isWalkable: (x, z) => this.world?.isWalkable(x, z) ?? true,
      getWalkableRadius: () => this.world?.heightmap.walkableRadius ?? 15.8,
      getObstacles: () => this.world?.obstacles ?? [],
      getPortals: () => this.world?.portals ?? [],
      getShards: () => this.world?.shards ?? [],
      getHeroPosition: () => {
        if (this.heroAndAnimus) {
          return _heroPos.copy(this.heroAndAnimus.coraGroup.position);
        }
        return _heroPos.set(SHOWCASE_HERO_X, 0.45, SHOWCASE_HERO_Z);
      },
      setHeroTransform: (x, y, z, yaw) => {
        if (!this.heroAndAnimus) return;
        this.heroAndAnimus.coraGroup.position.set(x, y, z);
        this.heroAndAnimus.coraGroup.rotation.y = yaw;
      },
      setHeroLocomotion: (input) => {
        this.heroHovering = input.hovering;
        this.heroAndAnimus?.setCoraLocomotion(input);
      },
      playHeroCast: () => {
        if (!this.reducedMotion) {
          this.heroAndAnimus?.playCoraCast();
        }
      },
      onNovaCast: () => {
        if (!this.reducedMotion) {
          this.heroAndAnimus?.playCoraNovaCast();
        }
      },
      getActiveAnimus: () => this.activeAnimus,
      getAnimusHeight: (key) => this.heroAndAnimus?.getAnimusHeight(key) ?? 2.3,
      setAnimusFollowTransform: (key, x, groundY, z, yaw, instant) => {
        this.heroAndAnimus?.setAnimusTargetTransform(key, x, groundY, z, yaw, instant);
      },
      onDash: (pos, forward) => {
        const accentHex = this.activeAnimus
          ? ANIMUS_REGISTRY[this.activeAnimus].light
          : 0x9bd6f8;
        this.vfx?.triggerDash(pos, forward, accentHex);
        this.audioEngine?.playDash();
      },
      onJumpHover: () => {
        this.audioEngine?.playJumpHover();
      },
      onEtherNova: (pos) => {
        this.triggerEtherNova(pos);
      },
      onPortalPromptUpdate: (prompt) => {
        this.world?.setNearestPortal(prompt && prompt.visible ? prompt.id : null);
        this.callbacks.onPortalPromptUpdate?.(prompt);
      },
      onPortalActivate: (portal) => {
        _beaconPos.set(portal.x, portal.y, portal.z);
        this.vfx?.triggerPortalFlash(_beaconPos);
        this.audioEngine?.playPortalEnter();
        this.chromaKick = Math.max(this.chromaKick, 0.003);
        this.callbacks.onPortalNavigate?.({
          id: portal.id,
          label: portal.label,
          route: portal.route,
        });
      },
      onShardCollect: (shard, totalCollected) => {
        const shards = this.world?.shards ?? [];
        const idx = shards.findIndex((s) => s.id === shard.id);
        if (idx >= 0) {
          this.world?.setShardLit(idx, true);
        }
        _beaconPos.set(shard.x, shard.y, shard.z);
        this.vfx?.triggerShardCollect(_beaconPos, totalCollected);
        this.audioEngine?.playShardCollect(totalCollected);
        if (totalCollected >= 5) {
          this.vfx?.setSanctuaryAwakened(true);
          this.audioEngine?.playSanctuaryAwaken();
        }
        this.callbacks.onShardCollected?.({
          id: shard.id,
          title: shard.title,
          lore: shard.lore,
          totalCollected,
          totalShards: shards.length || 5,
        });
      },
      onHudSnapshot: (snapshot) => {
        this.callbacks.onExploreSnapshot?.(snapshot);
      },
      onRequestExitExplore: () => {
        this.callbacks.onRequestExitExplore?.();
      },
      onRequestAnimus: (key) => {
        this.callbacks.onSelectAnimus?.(key);
        this.summon(key);
      },
      onRequestTogglePhoto: () => {
        this.callbacks.onRequestTogglePhoto?.();
      },
      onMovementAudio: (speedNorm, hovering, daisProximity) => {
        this.audioEngine?.setMovementSpeed(speedNorm, hovering, daisProximity);
      },
      onChromaticKick: (amount) => {
        this.chromaKick = Math.min(0.0045, Math.max(this.chromaKick, amount));
      },
      onCameraShake: (amount) => {
        this.controller?.addShake(amount);
      },
    };
  }

  private triggerEtherNova(origin: THREE.Vector3): void {
    this.novaActive = true;
    this.novaElapsed = 0;

    this.sharedUniforms.uNovaOrigin.value.copy(origin);
    this.sharedUniforms.uNovaRadius.value = NOVA_RADIUS_START;
    this.sharedUniforms.uNovaIntensity.value = 1.0;
    this.sharedUniforms.uNovaColor.value.lerpColors(
      NOVA_COLOR_V1,
      NOVA_COLOR_V2,
      this.themeMix,
    );

    const novaHex = this.sharedUniforms.uNovaColor.value.getHex();
    this.vfx?.triggerEtherNova(origin, novaHex);
    this.audioEngine?.playEtherNova();
    this.chromaKick = Math.max(this.chromaKick, 0.0028);
  }

  private buildProceduralIbls(): void {
    this.disposeProceduralIbls();
    this.pmrem = new THREE.PMREMGenerator(this.renderer);
    this.pmrem.compileEquirectangularShader();
    this.etherEnvTarget = createProceduralIBL(this.pmrem, 'ether');
    this.cauldronEnvTarget = createProceduralIBL(this.pmrem, 'cauldron');
  }

  private disposeProceduralIbls(): void {
    this.etherEnvTarget?.dispose();
    this.etherEnvTarget = null;
    this.cauldronEnvTarget?.dispose();
    this.cauldronEnvTarget = null;
    this.pmrem?.dispose();
    this.pmrem = null;
  }

  private applyThemeState(mix: number): void {
    const t = THREE.MathUtils.clamp(mix, 0, 1);

    // Cross scene.environment cleanly at 0.5 with a gentle environmentIntensity dip (0.62/0.54 -> 0.34 -> 0.62/0.54)
    const targetEnv =
      t < 0.5 ? this.etherEnvTarget?.texture : this.cauldronEnvTarget?.texture;
    if (targetEnv && this.scene.environment !== targetEnv) {
      this.scene.environment = targetEnv;
    }
    const distFromMid = Math.min(1, Math.abs(t - 0.5) * 2);
    const smoothDip = distFromMid * distFromMid * (3 - 2 * distFromMid);
    const peakEnvIntensity = THREE.MathUtils.lerp(0.62, 0.54, t);
    this.scene.environmentIntensity = THREE.MathUtils.lerp(0.34, peakEnvIntensity, smoothDip);

    // Background & restrained twilight/charcoal distance fog (sky/aurora/VFX/mirror pool all use fog: false)
    this.bgColor.lerpColors(BG_V1, BG_V2, t);
    this.fog.color.lerpColors(FOG_V1, FOG_V2, t);
    this.fog.density = THREE.MathUtils.lerp(0.0018, 0.0016, t);

    // Cinematic 3-point chiaroscuro lighting rig (raking key shadows + deep obsidian contrast)
    this.keyLight.position.lerpVectors(KEY_POS_V1, KEY_POS_V2, t);
    this.keyLight.color.lerpColors(KEY_COLOR_V1, KEY_COLOR_V2, t);
    this.keyLight.intensity = THREE.MathUtils.lerp(3.15, 3.4, t);

    this.frontFill.color.lerpColors(FILL_COLOR_V1, FILL_COLOR_V2, t);
    this.frontFill.intensity = THREE.MathUtils.lerp(0.34, 0.28, t);

    this.hemisphereLight.color.lerpColors(HEMI_SKY_V1, HEMI_SKY_V2, t);
    this.hemisphereLight.groundColor.lerpColors(HEMI_GND_V1, HEMI_GND_V2, t);
    this.hemisphereLight.intensity = THREE.MathUtils.lerp(0.28, 0.22, t);

    this.rimLight.color.lerpColors(RIM_COLOR_V1, RIM_COLOR_V2, t);
    this.rimLight.intensity = THREE.MathUtils.lerp(1.85, 2.15, t);

    this.heroLamp.color.lerpColors(HERO_LAMP_V1, HERO_LAMP_V2, t);
    this.heroLamp.intensity = THREE.MathUtils.lerp(1.45, 1.75, t);

    // Sync shared uniforms (including v1/v2 sun direction for god rays & storm break) and all subsystems
    this.sharedUniforms.uThemeMix.value = t;
    this.sharedUniforms.uSunDir.value.lerpVectors(SUN_DIR_V1, SUN_DIR_V2, t).normalize();
    this.sharedUniforms.uAuroraTint.value.lerpColors(AURORA_TINT_V1, AURORA_TINT_V2, t);
    this.world?.setThemeMix(t);
    this.vfx?.setThemeMix(t);
    this.postFx?.setThemeMix(t);
  }

  private applyPhotoOpticalSettings(): void {
    const isPhoto = this.stageMode === 'photo';
    const aurora = isPhoto ? this.photoSettings.auroraIntensity : DEFAULT_AURORA_INTENSITY;
    const bloom = isPhoto ? this.photoSettings.bloomIntensity : DEFAULT_BLOOM_INTENSITY;

    this.world?.setAuroraIntensity(aurora);
    this.postFx?.setBloomIntensity(bloom);
    this.vfx?.setBloomIntensity(bloom / DEFAULT_BLOOM_INTENSITY);

    if (isPhoto) {
      this.controller?.setPhotoFov(this.photoSettings.fov);
    }
  }

  private applyShadowMapSize(size: number): void {
    if (
      this.keyLight.shadow.mapSize.width === size &&
      this.keyLight.shadow.mapSize.height === size
    ) {
      return;
    }
    this.keyLight.shadow.map?.dispose();
    this.keyLight.shadow.map = null;
    this.keyLight.shadow.mapSize.set(size, size);
    this.renderer.shadowMap.needsUpdate = true;
  }

  private computeEffectiveDpr(): number {
    const nativeDpr =
      typeof window !== 'undefined' ? Math.max(1, window.devicePixelRatio || 1) : 1;
    const is4k = this.viewportWidth >= 2560;
    const cap = getBaseDprCap(this.quality, this.viewportWidth);
    const steps = is4k ? ADAPTIVE_DPR_STEPS_4K : ADAPTIVE_DPR_STEPS_1080P;
    const adaptiveMul =
      this.quality === 'auto' ? (steps[this.adaptiveStepIndex] ?? 1.0) : 1.0;
    const floor = this.quality === 'auto' && is4k ? 0.5 : 0.6;
    return THREE.MathUtils.clamp(Math.min(nativeDpr, cap) * adaptiveMul, floor, 2.0);
  }

  private applyReflectionProfile(): void {
    if (!this.world) return;
    const pool = this.world.mirrorPool;
    if (this.activeTier === 'performance') {
      this.reflectionUpdateInterval = 1;
      pool.setReflectionEnabled(false);
      return;
    }

    pool.setReflectionEnabled(true);
    pool.setResolutionScale(
      getReflectorScaleForTier(this.activeTier),
      this.viewportWidth,
      this.viewportHeight,
      this.currentDpr,
      getReflectorMaxDimForTier(this.activeTier),
    );
    const nextInterval =
      this.activeTier === 'high' && this.emaFrameMs > 24.0 ? 2 : 1;
    this.reflectionUpdateInterval = nextInterval;
    pool.setUpdateInterval(nextInterval);
  }

  private applyResolution(force = false): void {
    if (this.disposed) return;

    const rect = this.container.getBoundingClientRect();
    const nextW = Math.max(1, Math.round(rect.width || this.viewportWidth));
    const nextH = Math.max(1, Math.round(rect.height || this.viewportHeight));
    const sizeChanged = nextW !== this.viewportWidth || nextH !== this.viewportHeight;

    this.viewportWidth = nextW;
    this.viewportHeight = nextH;

    const nextDpr = this.computeEffectiveDpr();
    const dprChanged = Math.abs(nextDpr - this.currentDpr) > 0.005;

    if (!force && !sizeChanged && !dprChanged) return;

    this.currentDpr = nextDpr;
    this.camera.aspect = this.viewportWidth / this.viewportHeight;
    this.camera.updateProjectionMatrix();

    this.postFx?.setSize(this.viewportWidth, this.viewportHeight, this.currentDpr);
    this.applyReflectionProfile();
    this.vfx?.setQualityTier(this.activeTier, this.currentDpr);

    if (this.backgroundMode && this.ready && !this.contextLost) {
      this.renderFrame(0);
    }
  }

  private setReducedMotion(reduced: boolean): void {
    this.reducedMotion = reduced;
    this.controller?.setReducedMotion(reduced);
    if (reduced) {
      this.heroAndAnimus?.setCursorLook(0, 0);
      this.chromaKick = 0;
      this.postFx?.setChromaticAberration(0);
    }
  }

  private bindLifecycleListeners(): void {
    this.motionMediaQuery?.addEventListener?.('change', this.onMotionChange);
    document.addEventListener('visibilitychange', this.onVisibilityChange);
    window.addEventListener('pointermove', this.onWindowPointerMove, { passive: true });
    this.renderer.domElement.addEventListener('webglcontextlost', this.onContextLost, false);
    this.renderer.domElement.addEventListener(
      'webglcontextrestored',
      this.onContextRestored,
      false,
    );

    if (typeof ResizeObserver !== 'undefined') {
      this.resizeObserver = new ResizeObserver(() => {
        this.applyResolution(false);
      });
      this.resizeObserver.observe(this.container);
    }
  }

  private unbindLifecycleListeners(): void {
    this.motionMediaQuery?.removeEventListener?.('change', this.onMotionChange);
    document.removeEventListener('visibilitychange', this.onVisibilityChange);
    window.removeEventListener('pointermove', this.onWindowPointerMove);
    this.renderer.domElement.removeEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.removeEventListener('webglcontextrestored', this.onContextRestored);
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
  }

  private scheduleAnimusPreload(): void {
    if (
      this.disposed ||
      this.backgroundMode ||
      document.hidden ||
      !this.ready ||
      !this.heroAndAnimus ||
      this.animusPreloadTriggered ||
      this.animusPreloadIdleId !== null ||
      this.animusPreloadTimerId !== null
    ) {
      return;
    }

    const runPreload = (): void => {
      this.animusPreloadIdleId = null;
      this.animusPreloadTimerId = null;
      if (this.disposed || this.backgroundMode || document.hidden || !this.heroAndAnimus) {
        return;
      }
      this.animusPreloadTriggered = true;
      this.heroAndAnimus.preloadRemainingAnimus();
    };

    const idleWin = window as Window & {
      requestIdleCallback?: (cb: () => void, opts?: { timeout: number }) => number;
      cancelIdleCallback?: (id: number) => void;
    };
    if (typeof idleWin.requestIdleCallback === 'function') {
      this.animusPreloadIdleId = idleWin.requestIdleCallback(runPreload, { timeout: 2500 });
    } else {
      this.animusPreloadTimerId = window.setTimeout(runPreload, 1800);
    }
  }

  private cancelAnimusPreload(): void {
    if (this.animusPreloadIdleId !== null) {
      const idleWin = window as Window & { cancelIdleCallback?: (id: number) => void };
      idleWin.cancelIdleCallback?.(this.animusPreloadIdleId);
      this.animusPreloadIdleId = null;
    }
    if (this.animusPreloadTimerId !== null) {
      window.clearTimeout(this.animusPreloadTimerId);
      this.animusPreloadTimerId = null;
    }
  }

  private startLoop(): void {
    if (this.rafId !== null || this.disposed) return;
    this.rafId = window.requestAnimationFrame(this.tick);
  }

  private stopLoop(): void {
    if (this.rafId !== null) {
      window.cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
  }

  private readonly tick = (now: number): void => {
    this.rafId = null;
    if (this.disposed || this.backgroundMode || this.contextLost || document.hidden) return;

    const rawMs = this.lastFrameTs > 0 ? now - this.lastFrameTs : 16.6;
    this.lastFrameTs = now;
    const clampedMs = Math.max(0.5, Math.min(rawMs, 100));
    const dt = Math.min(clampedMs / 1000, 0.05);

    this.emaFrameMs = this.emaFrameMs * 0.92 + clampedMs * 0.08;
    this.stepAdaptiveGovernor(now);

    this.renderFrame(dt);

    if (now - this.lastMetricsAt >= METRICS_PUBLISH_INTERVAL_MS) {
      this.lastMetricsAt = now;
      this.publishTelemetry(true);
    }

    this.rafId = window.requestAnimationFrame(this.tick);
  };

  private stepAdaptiveGovernor(now: number): void {
    // Dynamically throttle Reflector to every 2nd frame on high/auto when EMA > 24ms (hysteresis < 18ms)
    if (this.activeTier === 'high' && this.world) {
      const desiredInterval =
        this.emaFrameMs > 24.0 ? 2 : this.emaFrameMs < 18.0 ? 1 : this.reflectionUpdateInterval;
      if (desiredInterval !== this.reflectionUpdateInterval) {
        this.reflectionUpdateInterval = desiredInterval;
        this.world.mirrorPool.setUpdateInterval(desiredInterval);
      }
    }

    if (this.quality !== 'auto') return;
    if (this.lastAdaptAt === 0) {
      this.lastAdaptAt = now;
      return;
    }

    // Fast 1.5s N8AO drop if frame time stays > 36ms so iGPUs recover quickly
    if (this.autoAoEnabled && this.emaFrameMs > 36.0) {
      if (this.autoAoHighMsSince === 0) {
        this.autoAoHighMsSince = now;
      } else if (now - this.autoAoHighMsSince >= ADAPTIVE_AO_DROP_MS) {
        this.autoAoEnabled = false;
        this.autoAoHighMsSince = 0;
        this.postFx?.setAoEnabled(false);
        this.lastAdaptAt = now;
        return;
      }
    } else {
      this.autoAoHighMsSince = 0;
    }

    if (now - this.lastAdaptAt < ADAPTIVE_COOLDOWN_MS) return;

    const steps = this.viewportWidth >= 2560 ? ADAPTIVE_DPR_STEPS_4K : ADAPTIVE_DPR_STEPS_1080P;
    if (this.emaFrameMs > 24.0) {
      if (this.autoAoEnabled) {
        this.autoAoEnabled = false;
        this.postFx?.setAoEnabled(false);
        this.lastAdaptAt = now;
      } else if (this.adaptiveStepIndex < steps.length - 1) {
        this.adaptiveStepIndex += 1;
        this.lastAdaptAt = now;
        this.applyResolution(true);
      }
    } else if (this.emaFrameMs < 15.5) {
      if (this.adaptiveStepIndex > 0) {
        this.adaptiveStepIndex -= 1;
        this.lastAdaptAt = now;
        this.applyResolution(true);
      } else if (!this.autoAoEnabled && this.emaFrameMs < 14.0) {
        this.autoAoEnabled = true;
        this.postFx?.setAoEnabled(true);
        this.lastAdaptAt = now;
      }
    }
  }

  private renderFrame(realDt: number): void {
    if (this.disposed || this.contextLost || !this.postFx) return;

    const frozen = this.stageMode === 'photo' && this.photoSettings.frozen;
    const simDt = frozen ? 0 : realDt;
    if (!frozen) {
      this.simElapsed += simDt;
    }

    // 1. Smooth dual-realm theme morph (~1.4s damped crossfade)
    let themeMorphing = false;
    if (Math.abs(this.themeMix - this.targetThemeMix) > 0.0005) {
      themeMorphing = true;
      this.themeMix =
        this.reducedMotion || realDt <= 0
          ? this.targetThemeMix
          : expDecay(this.themeMix, this.targetThemeMix, 2.6, realDt);
      if (Math.abs(this.themeMix - this.targetThemeMix) < 0.001) {
        this.themeMix = this.targetThemeMix;
      }
      this.applyThemeState(this.themeMix);
    }

    // 2. Update camera, Playable Explore physics, or Photo Mode free-cam (responsive even when frozen!)
    this.controller?.update(realDt, this.simElapsed);

    // 3. Track hero position & velocity for dynamic staff lamp & slipstream trail
    if (this.heroAndAnimus) {
      _heroPos.copy(this.heroAndAnimus.coraGroup.position);
      if (this.heroVelPrimed && simDt > 0.0001) {
        _heroVel.copy(_heroPos).sub(_prevHeroPos).divideScalar(simDt);
      } else {
        _heroVel.set(0, 0, 0);
      }
      _prevHeroPos.copy(_heroPos);
      this.heroVelPrimed = true;
      this.heroLamp.position.set(_heroPos.x, _heroPos.y + 1.55, _heroPos.z + 0.35);
      this.vfx?.setHeroTrailState(
        this.stageMode === 'explore' && !frozen,
        _heroPos,
        _heroVel,
        this.heroHovering,
      );
    }

    // 4. Update Ether Nova expanding wave uniform (0.4m -> 22m over 1.15s with quadratic fade)
    if (this.novaActive && !frozen) {
      this.novaElapsed += simDt;
      const p = Math.min(1, this.novaElapsed / NOVA_DURATION);
      const easeOut = 1 - Math.pow(1 - p, 2.2);
      this.sharedUniforms.uNovaRadius.value =
        NOVA_RADIUS_START + (NOVA_RADIUS_END - NOVA_RADIUS_START) * easeOut;
      this.sharedUniforms.uNovaIntensity.value = (1 - p) * (1 - p);
      if (p >= 1) {
        this.novaActive = false;
        this.sharedUniforms.uNovaIntensity.value = 0;
        this.sharedUniforms.uNovaRadius.value = 0;
      }
    }

    // 5. Smoothly decay chromatic aberration impulse back to 0
    if (this.chromaKick > 0) {
      this.chromaKick = realDt > 0 ? expDecay(this.chromaKick, 0, 7.5, realDt) : this.chromaKick;
      if (this.chromaKick < 0.00005) this.chromaKick = 0;
    }
    this.postFx.setChromaticAberration(this.reducedMotion ? 0 : this.chromaKick);

    // 6. Update World, Hero/Animus & VFX (skip time advance when frozen in Photo Mode)
    this.world?.update(simDt, this.simElapsed, this.camera.position, _heroPos, this.reducedMotion);
    this.heroAndAnimus?.update(
      simDt,
      this.simElapsed,
      this.camera.position,
      this.activeAnimus,
      this.themeMix,
      this.reducedMotion,
    );
    this.vfx?.update(simDt, this.simElapsed, this.camera.position, _heroPos, this.reducedMotion);

    // 7. Update dynamic spirit rim & summon/nova/portal point lamp
    this.spiritRim.color.lerp(_spiritTargetColor, Math.min(1, realDt * 4.5));
    this.spiritRimIntensity = expDecay(
      this.spiritRimIntensity,
      this.spiritRimTargetIntensity,
      5.0,
      realDt,
    );
    this.spiritRim.intensity = this.spiritRimIntensity;

    if (this.activeAnimus && this.heroAndAnimus) {
      const entry = this.heroAndAnimus.getAnimusEntry(this.activeAnimus);
      if (entry && entry.group.visible) {
        this.spiritRim.target.position.set(
          entry.group.position.x,
          entry.group.position.y + entry.height * 0.5,
          entry.group.position.z,
        );
      }
    }

    if (this.vfx) {
      const lampIntensity = this.vfx.getSummonLampState(_summonLampPos, _summonLampColor);
      this.summonLamp.position.copy(_summonLampPos);
      this.summonLamp.color.copy(_summonLampColor);
      this.summonLamp.intensity = lampIntensity;
    }

    // 8. Paced directional shadow updates (every 3rd frame in steady state; immediately during theme morph or active movement)
    this.shadowFrameCounter = (this.shadowFrameCounter + 1) % 3;
    const heroMoving = this.stageMode === 'explore' && _heroVel.lengthSq() > 0.04;
    if (!frozen && (themeMorphing || heroMoving || this.shadowFrameCounter === 0)) {
      this.renderer.shadowMap.needsUpdate = true;
    }

    // 9. Reset per-frame render stats & composite full AgX HDR frame
    this.renderer.info.reset();
    this.postFx.render(realDt);
  }

  private publishTelemetry(active: boolean): void {
    if (this.disposed) return;
    const info = this.renderer.info;
    const avgMs = Math.max(0.1, this.emaFrameMs);
    publishWebGLMetrics({
      engine: 'ether-stage',
      drawCalls: info.render.calls,
      triangles: info.render.triangles,
      geometries: info.memory.geometries,
      textures: info.memory.textures,
      fps: active ? Math.min(240, Math.round(1000 / avgMs)) : 0,
      avgFrameMs: Number(avgMs.toFixed(2)),
      quality: this.quality,
      dpr: Number(this.currentDpr.toFixed(2)),
      active,
      updatedAt: performance.now(),
    });
  }
}
