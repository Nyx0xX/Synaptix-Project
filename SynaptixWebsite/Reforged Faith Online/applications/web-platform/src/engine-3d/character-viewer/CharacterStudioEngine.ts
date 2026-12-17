import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { IdleRig } from '../shared/IdleRig';
import {
  clearWebGLMetrics,
  conditionModel,
  createProceduralIBL,
  disposeObject3D,
  fitToHeight,
  publishWebGLMetrics,
  standOnOrigin,
  SURFACE_PRESETS,
} from '../shared/modelConditioning';

const ARCHETYPE_ASSET_VERSION = '4k-v6';

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  return target + (current - target) * Math.exp(-lambda * dt);
}

// Pre-allocated scratch vector for zero-GC render loop
const _studioDesiredTarget = new THREE.Vector3();

export type ArchetypeCode = 'BELFEMALE' | 'BELMALE' | 'CORMALE' | 'CORFEMALE' | 'ACCRETIA';
export type StudioCameraPreset = 'stance' | 'armor' | 'weapon';

export interface BaseAppearance {
  faceIndex?: number;
  hairIndex?: number;
  upperIndex?: number;
  lowerIndex?: number;
  glovesIndex?: number;
  shoesIndex?: number;
}

export interface CharacterStudioCanvasProps {
  archetype: ArchetypeCode;
  baseAppearance?: BaseAppearance;
  weaponUpgradeTier?: number;
  armorUpgradeTier?: number;
  cameraPreset?: StudioCameraPreset;
  autoRotate?: boolean;
  animatePose?: boolean;
  className?: string;
  onReady?: () => void;
  onError?: (error: Error) => void;
}

interface FactionLightingProfile {
  keyColor: number;
  rimColor: number;
  fillSky: number;
  fillGround: number;
  pedestalAccent: number;
}

const FACTION_LIGHTING: Record<ArchetypeCode, FactionLightingProfile> = {
  BELMALE: {
    keyColor: 0xffe6c2,
    rimColor: 0x7cb7e8,
    fillSky: 0xa4c6e4,
    fillGround: 0x1a1e28,
    pedestalAccent: 0xd8b065,
  },
  BELFEMALE: {
    keyColor: 0xffe6c2,
    rimColor: 0x7cb7e8,
    fillSky: 0xa4c6e4,
    fillGround: 0x1a1e28,
    pedestalAccent: 0xd8b065,
  },
  CORMALE: {
    keyColor: 0xddeaf7,
    rimColor: 0xb49bdf,
    fillSky: 0xc0d6ec,
    fillGround: 0x161c2c,
    pedestalAccent: 0x8fc9ea,
  },
  CORFEMALE: {
    keyColor: 0xddeaf7,
    rimColor: 0xb49bdf,
    fillSky: 0xc0d6ec,
    fillGround: 0x161c2c,
    pedestalAccent: 0x8fc9ea,
  },
  ACCRETIA: {
    keyColor: 0xe6edf5,
    rimColor: 0xe66a54,
    fillSky: 0x93a7bc,
    fillGround: 0x1c1416,
    pedestalAccent: 0xe66a54,
  },
};

interface TalicAuraProfile {
  primary: number;
  secondary: number;
  veilOpacity: number;
  ringStrength: number;
  moteIntensity: number;
  lightIntensity: number;
  fresnelStrength: number;
  flowSpeed: number;
}

const TALIC_AURA_PROFILES: Record<number, TalicAuraProfile> = {
  4: {
    // +4 Ice Blue: crisp glacial resonance
    primary: 0x6ecbff,
    secondary: 0xc8f0ff,
    veilOpacity: 0.24,
    ringStrength: 0.72,
    moteIntensity: 0.68,
    lightIntensity: 1.45,
    fresnelStrength: 0.14,
    flowSpeed: 0.85,
  },
  5: {
    // +5 Sovereign Gold: regal warm solar threads
    primary: 0xf4c462,
    secondary: 0xfff0c2,
    veilOpacity: 0.28,
    ringStrength: 0.84,
    moteIntensity: 0.78,
    lightIntensity: 1.75,
    fresnelStrength: 0.18,
    flowSpeed: 1.0,
  },
  6: {
    // +6 Crimson Storm: high-energy scarlet plasma currents
    primary: 0xf54266,
    secondary: 0xffa678,
    veilOpacity: 0.32,
    ringStrength: 0.94,
    moteIntensity: 0.88,
    lightIntensity: 2.05,
    fresnelStrength: 0.22,
    flowSpeed: 1.28,
  },
  7: {
    // +7 Void Amethyst: sovereign astral violet with incandescent silver-lavender veins
    primary: 0xa65eff,
    secondary: 0xdfb8ff,
    veilOpacity: 0.36,
    ringStrength: 1.02,
    moteIntensity: 0.96,
    lightIntensity: 2.35,
    fresnelStrength: 0.26,
    flowSpeed: 1.42,
  },
};

const CAMERA_PRESETS: Record<
  StudioCameraPreset,
  { distance: number; height: number; targetY: number; targetX: number; fov: number }
> = {
  stance: { distance: 3.12, height: 1.14, targetY: 0.9, targetX: 0, fov: 35.5 },
  armor: { distance: 2.08, height: 1.28, targetY: 1.13, targetX: 0, fov: 33.0 },
  weapon: { distance: 1.84, height: 1.1, targetY: 0.96, targetX: 0.22, fov: 32.0 },
};

function createStudioAuraSprite(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 128;
  const g = c.getContext('2d');
  if (g) {
    g.clearRect(0, 0, 128, 128);
    const grd = g.createRadialGradient(64, 64, 0, 64, 64, 54);
    grd.addColorStop(0.0, 'rgba(255,255,255,1)');
    grd.addColorStop(0.18, 'rgba(255,250,242,0.88)');
    grd.addColorStop(0.45, 'rgba(220,236,255,0.26)');
    grd.addColorStop(1.0, 'rgba(200,220,255,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 128, 128);

    // Subtle 4-point crystalline sparkle core
    g.save();
    g.translate(64, 64);
    g.fillStyle = 'rgba(255,255,255,0.84)';
    for (let k = 0; k < 2; k++) {
      g.beginPath();
      g.ellipse(0, 0, k === 0 ? 40 : 24, k === 0 ? 2.2 : 1.6, (k * Math.PI) / 2, 0, Math.PI * 2);
      g.fill();
    }
    g.restore();
  }
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function createRadialMaskTexture(innerStop: number, outerAlpha = 0): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 256;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(128, 128, 128 * innerStop, 128, 128, 126);
    grd.addColorStop(0.0, 'rgba(255,255,255,1)');
    grd.addColorStop(0.72, 'rgba(255,255,255,0.78)');
    grd.addColorStop(1.0, `rgba(255,255,255,${outerAlpha})`);
    g.fillStyle = grd;
    g.fillRect(0, 0, 256, 256);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.needsUpdate = true;
  return tex;
}

function createStudioContactShadow(): THREE.Mesh {
  const c = document.createElement('canvas');
  c.width = c.height = 256;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(128, 128, 6, 128, 128, 124);
    grd.addColorStop(0.0, 'rgba(0,0,0,0.68)');
    grd.addColorStop(0.42, 'rgba(0,0,0,0.34)');
    grd.addColorStop(0.75, 'rgba(0,0,0,0.10)');
    grd.addColorStop(1.0, 'rgba(0,0,0,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 256, 256);
  }
  const tex = new THREE.CanvasTexture(c);
  const mesh = new THREE.Mesh(
    new THREE.PlaneGeometry(1.36, 1.36),
    new THREE.MeshBasicMaterial({
      map: tex,
      transparent: true,
      depthWrite: false,
      opacity: 0.9,
    }),
  );
  mesh.rotation.x = -Math.PI / 2;
  mesh.position.y = 0.002;
  mesh.renderOrder = 1;
  return mesh;
}

/**
 * Interactive 4K 3D Character Studio engine for RF Online archetypes with
 * procedural HDR Studio IBL (PMREMGenerator), automatic ~1.74m framing,
 * RF LOBBYSTAND rig preservation, faction lighting, and shader-driven Talic Resonance Aura.
 */
export class CharacterStudioEngine {
  private readonly container: HTMLElement;
  private readonly onReady?: () => void;
  private readonly onError?: (error: Error) => void;

  private readonly renderer: THREE.WebGLRenderer;
  private readonly scene: THREE.Scene;
  private readonly camera: THREE.PerspectiveCamera;
  private readonly loader = new GLTFLoader();
  private readonly pmrem: THREE.PMREMGenerator;
  private envTarget: THREE.WebGLRenderTarget | null = null;
  private envAccentHex = 0x8fc9ea;

  private readonly keyLight: THREE.DirectionalLight;
  private readonly rimLight: THREE.DirectionalLight;
  private readonly fillLight: THREE.HemisphereLight;
  private readonly talicLight: THREE.PointLight;

  private readonly pedestalRing: THREE.Mesh<THREE.RingGeometry, THREE.MeshBasicMaterial>;
  private readonly pedestalInnerRing: THREE.Mesh<THREE.RingGeometry, THREE.MeshBasicMaterial>;
  private readonly talicRing: THREE.Mesh<THREE.TorusGeometry, THREE.ShaderMaterial>;
  private readonly talicVeil: THREE.Mesh<THREE.CylinderGeometry, THREE.ShaderMaterial>;
  private readonly talicMotes: THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial>;
  private readonly auraSprite: THREE.CanvasTexture;

  private readonly characterSlot = new THREE.Group();
  private currentModel: THREE.Object3D | null = null;
  private currentRig: IdleRig | null = null;
  private currentArchetype: ArchetypeCode | null = null;
  private loadGeneration = 0;

  // AnimationMixer & clips
  private mixer: THREE.AnimationMixer | null = null;
  private peaceAction: THREE.AnimationAction | null = null;
  private readyAction: THREE.AnimationAction | null = null;
  private activeAction: THREE.AnimationAction | null = null;
  private hasClipAnimations = false;

  // Faction & Talic Fresnel Rim-Light shared uniforms
  private readonly fresnelRimColor = new THREE.Color(0x8fc9ea);
  private readonly talicFresnelColor = new THREE.Color(0x6ecbff);
  private readonly talicFresnelStrength = { value: 0 };

  private baseAppearance: Required<BaseAppearance> = {
    faceIndex: 0,
    hairIndex: 0,
    upperIndex: 0,
    lowerIndex: 0,
    glovesIndex: 0,
    shoesIndex: 0,
  };

  private weaponTier = 0;
  private armorTier = 0;
  private talicFlowSpeed = 1.0;
  private cameraPreset: StudioCameraPreset = 'stance';
  private autoRotate = true;
  private animationEnabled = true;
  private reducedMotion = false;
  private readonly motionQuery: MediaQueryList;

  // Orbit controls state (gentle 3/4 front view facing +Z character forward)
  private yaw = 0.16;
  private pitch = 0.12;
  private zoom = 1.0;
  private targetYaw = 0.16;
  private targetPitch = 0.12;
  private targetZoom = 1.0;
  private readonly currentTarget = new THREE.Vector3(0, 0.9, 0);
  private dragging = false;
  private lastX = 0;
  private lastY = 0;

  private readonly resizeObserver: ResizeObserver;
  private lastDeltaTimestamp = 0;
  private elapsed = 0;
  private shadowUpdatedAt = -1;
  private rafId = 0;
  private disposed = false;
  private contextLost = false;
  private inView = true;
  private dirtyFrames = 3;
  private lastRenderAt = 0;
  private lastFrameTimestamp = 0;
  private emaFrameMs = 16.67;
  private lastMetricsPublishAt = 0;
  private readonly intersectionObserver: IntersectionObserver | null;

  constructor(
    container: HTMLElement,
    options: {
      onReady?: () => void;
      onError?: (error: Error) => void;
    } = {},
  ) {
    this.container = container;
    this.onReady = options.onReady;
    this.onError = options.onError;

    this.motionQuery = window.matchMedia('(prefers-reduced-motion: reduce)');
    this.reducedMotion = this.motionQuery.matches;

    const width = Math.max(container.clientWidth || 480, 1);
    const height = Math.max(container.clientHeight || 640, 1);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);

    this.renderer = new THREE.WebGLRenderer({
      antialias: true,
      alpha: true,
      powerPreference: 'high-performance',
    });
    this.renderer.setPixelRatio(dpr);
    this.renderer.setSize(width, height);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 0.94;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFShadowMap;
    this.renderer.shadowMap.autoUpdate = false;
    this.renderer.shadowMap.needsUpdate = true;
    this.renderer.info.autoReset = false;
    this.container.appendChild(this.renderer.domElement);

    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(35.5, width / height, 0.1, 50);

    // Procedural HDR Studio IBL via PMREMGenerator
    this.pmrem = new THREE.PMREMGenerator(this.renderer);
    this.rebuildStudioEnvironment(this.envAccentHex);

    // Calibrated 4K Studio 3-Point Lighting Rig
    this.fillLight = new THREE.HemisphereLight(0xc0d6ec, 0x161c2c, 0.72);
    this.scene.add(this.fillLight);

    this.keyLight = new THREE.DirectionalLight(0xddeaf7, 2.05);
    this.keyLight.position.set(2.7, 4.1, 3.4);
    this.keyLight.castShadow = true;
    this.keyLight.shadow.mapSize.set(2048, 2048);
    this.keyLight.shadow.camera.near = 0.5;
    this.keyLight.shadow.camera.far = 14;
    this.keyLight.shadow.camera.left = -1.65;
    this.keyLight.shadow.camera.right = 1.65;
    this.keyLight.shadow.camera.top = 2.35;
    this.keyLight.shadow.camera.bottom = -0.35;
    this.keyLight.shadow.bias = -0.0004;
    this.keyLight.shadow.normalBias = 0.012;
    this.keyLight.shadow.radius = 2.0;
    this.scene.add(this.keyLight);

    this.rimLight = new THREE.DirectionalLight(0x8fc9ea, 1.55);
    this.rimLight.position.set(-2.6, 2.5, -3.1);
    this.scene.add(this.rimLight);

    this.talicLight = new THREE.PointLight(0xffffff, 0, 4.8, 2);
    this.talicLight.position.set(0, 1.05, 0.45);
    this.scene.add(this.talicLight);

    // Obsidian Studio Pedestal with soft alpha edge + grounding contact shadow
    const floorAlpha = createRadialMaskTexture(0.55, 0);
    const floor = new THREE.Mesh(
      new THREE.CircleGeometry(1.48, 64),
      new THREE.MeshStandardMaterial({
        color: 0x0a101b,
        roughness: 0.52,
        metalness: 0.42,
        envMapIntensity: 0.85,
        alphaMap: floorAlpha,
        transparent: true,
        opacity: 0.88,
      }),
    );
    floor.rotation.x = -Math.PI / 2;
    floor.receiveShadow = true;
    this.scene.add(floor);

    this.scene.add(createStudioContactShadow());

    this.pedestalRing = new THREE.Mesh(
      new THREE.RingGeometry(0.88, 0.905, 96),
      new THREE.MeshBasicMaterial({
        color: 0x8fc9ea,
        transparent: true,
        opacity: 0.44,
        side: THREE.DoubleSide,
        depthWrite: false,
      }),
    );
    this.pedestalRing.rotation.x = -Math.PI / 2;
    this.pedestalRing.position.y = 0.004;
    this.scene.add(this.pedestalRing);

    this.pedestalInnerRing = new THREE.Mesh(
      new THREE.RingGeometry(0.66, 0.672, 72),
      new THREE.MeshBasicMaterial({
        color: 0xd8b065,
        transparent: true,
        opacity: 0.22,
        side: THREE.DoubleSide,
        depthWrite: false,
      }),
    );
    this.pedestalInnerRing.rotation.x = -Math.PI / 2;
    this.pedestalInnerRing.position.y = 0.0045;
    this.scene.add(this.pedestalInnerRing);

    // Layer 1: Shader-driven Talic Resonance Ring (flowing plasma harmonics, controlled tone mapping)
    this.talicRing = new THREE.Mesh(
      new THREE.TorusGeometry(0.73, 0.015, 16, 96),
      new THREE.ShaderMaterial({
        uniforms: {
          uTime: { value: 0 },
          uColor: { value: new THREE.Color(0x6ecbff) },
          uSecondary: { value: new THREE.Color(0xc8f0ff) },
          uStrength: { value: 0 },
        },
        vertexShader: `
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            vUv = uv;
            vec4 mv = modelViewMatrix * vec4(position, 1.0);
            vNormalV = normalize(normalMatrix * normal);
            vViewDir = normalize(-mv.xyz);
            gl_Position = projectionMatrix * mv;
          }
        `,
        fragmentShader: `
          uniform float uTime, uStrength;
          uniform vec3 uColor, uSecondary;
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            float wave1 = 0.55 + 0.45 * sin(vUv.x * 25.1327 - uTime * 3.4);
            float wave2 = 0.5 + 0.5 * sin(vUv.x * 50.2655 + uTime * 5.2);
            float core = pow(clamp(abs(dot(normalize(vNormalV), normalize(vViewDir))), 0.0, 1.0), 0.7);
            float energy = mix(0.45, 1.0, wave1 * 0.7 + wave2 * 0.3);
            vec3 col = mix(uColor, uSecondary, wave2 * 0.42) * (0.95 + energy * 0.65);
            float alpha = clamp(core * energy * uStrength * 0.85, 0.0, 0.92);
            if (alpha < 0.004) discard;
            gl_FragColor = vec4(clamp(col, 0.0, 1.85), alpha);
          }
        `,
        transparent: true,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        toneMapped: true,
      }),
    );
    this.talicRing.rotation.x = Math.PI / 2;
    this.talicRing.position.y = 0.028;
    this.talicRing.visible = false;
    this.scene.add(this.talicRing);

    // Layer 2: Shader-driven Fresnel Volumetric Aura Veil (edge-only energy flow, keeps character crystal clear)
    this.talicVeil = new THREE.Mesh(
      new THREE.CylinderGeometry(0.58, 0.76, 1.86, 64, 1, true),
      new THREE.ShaderMaterial({
        uniforms: {
          uTime: { value: 0 },
          uColor: { value: new THREE.Color(0x6ecbff) },
          uSecondary: { value: new THREE.Color(0xc8f0ff) },
          uOpacity: { value: 0 },
        },
        vertexShader: `
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            vUv = uv;
            vec4 mv = modelViewMatrix * vec4(position, 1.0);
            vNormalV = normalize(normalMatrix * normal);
            vViewDir = normalize(-mv.xyz);
            gl_Position = projectionMatrix * mv;
          }
        `,
        fragmentShader: `
          uniform float uTime, uOpacity;
          uniform vec3 uColor, uSecondary;
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
            float fresnel = pow(clamp(1.0 - ndv, 0.0, 1.0), 2.35);
            float vFade = smoothstep(0.0, 0.18, vUv.y) * (1.0 - smoothstep(0.62, 1.0, vUv.y));
            float helix1 = sin(vUv.x * 18.8495 + vUv.y * 8.5 - uTime * 2.2) * 0.5 + 0.5;
            float helix2 = sin(vUv.x * 31.4159 - vUv.y * 12.0 - uTime * 3.1) * 0.5 + 0.5;
            float ribbons = 0.38 + 0.62 * smoothstep(0.22, 0.92, helix1 * 0.65 + helix2 * 0.35);
            float alpha = fresnel * vFade * ribbons * uOpacity;
            if (alpha < 0.003) discard;
            vec3 col = mix(uColor, uSecondary, pow(helix2, 2.0) * 0.5) * 1.15;
            gl_FragColor = vec4(clamp(col, 0.0, 1.75), clamp(alpha, 0.0, 0.55));
          }
        `,
        transparent: true,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        side: THREE.DoubleSide,
        toneMapped: true,
      }),
    );
    this.talicVeil.position.y = 0.94;
    this.talicVeil.visible = false;
    this.talicVeil.renderOrder = 3;
    this.scene.add(this.talicVeil);

    // Layer 3: Rising crystalline Talic embers/motes (DPR-scaled, controlled tone mapping)
    this.auraSprite = createStudioAuraSprite();
    const moteCount = 128;
    const pos = new Float32Array(moteCount * 3);
    const seed = new Float32Array(moteCount * 3);
    for (let i = 0; i < moteCount; i++) {
      const a = Math.random() * Math.PI * 2;
      const r = 0.36 + Math.random() * 0.44;
      pos[i * 3] = Math.cos(a) * r;
      pos[i * 3 + 1] = Math.random() * 0.18;
      pos[i * 3 + 2] = Math.sin(a) * r;
      seed[i * 3] = Math.random();
      seed[i * 3 + 1] = Math.random();
      seed[i * 3 + 2] = Math.random();
    }
    const moteGeo = new THREE.BufferGeometry();
    moteGeo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    moteGeo.setAttribute('aSeed', new THREE.BufferAttribute(seed, 3));

    const moteMat = new THREE.ShaderMaterial({
      uniforms: {
        uTime: { value: 0 },
        uDpr: { value: dpr },
        uColor: { value: new THREE.Color(0x6ecbff) },
        uSecondary: { value: new THREE.Color(0xc8f0ff) },
        uIntensity: { value: 0 },
        uMap: { value: this.auraSprite },
      },
      vertexShader: `
        uniform float uTime, uDpr;
        attribute vec3 aSeed;
        varying float vAlpha;
        varying float vMix;
        void main() {
          float life = fract(uTime * (0.24 + aSeed.x * 0.22) + aSeed.y);
          vec3 p = position;
          float spin = life * (1.7 + aSeed.z * 1.45);
          float c = cos(spin), s = sin(spin);
          float pinch = 1.0 - life * 0.24 + sin(life * 6.28318) * 0.05;
          p.xz = mat2(c, -s, s, c) * p.xz * pinch;
          p.y += life * 1.92;
          float twinkle = 0.72 + 0.28 * sin(uTime * (4.0 + aSeed.z * 5.0) + aSeed.x * 12.0);
          vAlpha = sin(life * 3.14159) * (0.42 + aSeed.z * 0.58) * twinkle;
          vMix = aSeed.x;
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((13.0 + aSeed.y * 12.0) * uDpr / max(-mv.z, 0.35), 2.0, 26.0);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: `
        uniform sampler2D uMap;
        uniform vec3 uColor, uSecondary;
        uniform float uIntensity;
        varying float vAlpha;
        varying float vMix;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vAlpha * uIntensity * 0.78;
          if (a < 0.005) discard;
          vec3 col = mix(uColor, uSecondary, vMix * 0.55) * 1.35;
          gl_FragColor = vec4(clamp(col, 0.0, 1.8), clamp(a, 0.0, 0.88));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
    });
    this.talicMotes = new THREE.Points(moteGeo, moteMat);
    this.talicMotes.visible = false;
    this.talicMotes.renderOrder = 4;
    this.scene.add(this.talicMotes);

    this.scene.add(this.characterSlot);

    this.resizeObserver = new ResizeObserver(() => this.handleResize());
    this.resizeObserver.observe(this.container);
    this.motionQuery.addEventListener('change', this.onMotionChange);
    this.renderer.domElement.addEventListener('pointerdown', this.onPointerDown);
    window.addEventListener('pointerup', this.onPointerUp);
    window.addEventListener('pointermove', this.onPointerMove);
    this.renderer.domElement.addEventListener('wheel', this.onWheel, { passive: false });
    this.renderer.domElement.addEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.addEventListener('webglcontextrestored', this.onContextRestored);

    this.intersectionObserver =
      typeof IntersectionObserver === 'undefined'
        ? null
        : new IntersectionObserver(
            (entries) => {
              const latest = entries[entries.length - 1];
              if (latest) this.setInView(latest.isIntersecting);
            },
            { threshold: 0 },
          );
    this.intersectionObserver?.observe(this.container);

    this.lastDeltaTimestamp = performance.now();
    this.tick();
  }

  private rebuildStudioEnvironment(accentHex: number): void {
    this.envAccentHex = accentHex;
    this.envTarget?.dispose();
    this.envTarget = createProceduralIBL(this.pmrem, 'studio', accentHex);
    this.scene.environment = this.envTarget.texture;
    this.scene.environmentIntensity = 0.92;
  }

  private onMotionChange = (ev: MediaQueryListEvent): void => {
    this.reducedMotion = ev.matches;
    if (this.reducedMotion && !this.hasClipAnimations) {
      this.currentRig?.reset();
    }
    this.invalidate();
  };

  private invalidate(): void {
    this.dirtyFrames = 3;
  }

  private startLoop(): void {
    if (this.rafId === 0 && this.inView && !this.contextLost && !this.disposed) {
      this.rafId = requestAnimationFrame(this.tick);
    }
  }

  private setInView(next: boolean): void {
    if (this.inView === next) return;
    this.inView = next;
    if (!next) {
      if (this.rafId) {
        cancelAnimationFrame(this.rafId);
        this.rafId = 0;
      }
      return;
    }
    if (this.disposed || this.contextLost) return;
    this.lastDeltaTimestamp = performance.now();
    this.lastFrameTimestamp = 0;
    this.invalidate();
    this.startLoop();
  }

  private onContextLost = (event: Event): void => {
    if (this.disposed) return;
    event.preventDefault();
    this.contextLost = true;
    if (this.rafId) {
      cancelAnimationFrame(this.rafId);
      this.rafId = 0;
    }
  };

  private onContextRestored = (): void => {
    if (this.disposed) return;
    this.contextLost = false;
    this.lastDeltaTimestamp = performance.now();
    this.lastFrameTimestamp = 0;
    this.rebuildStudioEnvironment(this.envAccentHex);
    this.renderer.shadowMap.needsUpdate = true;
    this.invalidate();
    this.startLoop();
  };

  private handleResize(): void {
    if (this.disposed) return;
    this.invalidate();
    const w = Math.max(this.container.clientWidth || 1, 1);
    const h = Math.max(this.container.clientHeight || 1, 1);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setPixelRatio(dpr);
    this.renderer.setSize(w, h);
    if (this.talicMotes.material.uniforms.uDpr) {
      this.talicMotes.material.uniforms.uDpr.value = dpr;
    }
  }

  private onPointerDown = (e: PointerEvent): void => {
    this.invalidate();
    this.dragging = true;
    this.lastX = e.clientX;
    this.lastY = e.clientY;
  };

  private onPointerUp = (): void => {
    this.invalidate();
    this.dragging = false;
  };

  private onPointerMove = (e: PointerEvent): void => {
    if (!this.dragging) return;
    this.invalidate();
    this.targetYaw -= (e.clientX - this.lastX) * 0.008;
    this.targetPitch = THREE.MathUtils.clamp(
      this.targetPitch + (e.clientY - this.lastY) * 0.006,
      -0.25,
      0.55,
    );
    this.lastX = e.clientX;
    this.lastY = e.clientY;
  };

  private onWheel = (e: WheelEvent): void => {
    e.preventDefault();
    this.invalidate();
    this.targetZoom = THREE.MathUtils.clamp(this.targetZoom + e.deltaY * 0.001, 0.65, 1.55);
  };

  public async setArchetype(archetype: ArchetypeCode): Promise<void> {
    if (this.disposed || this.currentArchetype === archetype) return;
    this.currentArchetype = archetype;
    const gen = ++this.loadGeneration;
    this.invalidate();

    const lighting = FACTION_LIGHTING[archetype];
    this.keyLight.color.setHex(lighting.keyColor);
    this.rimLight.color.setHex(lighting.rimColor);
    this.fresnelRimColor.setHex(lighting.rimColor);
    this.fillLight.color.setHex(lighting.fillSky);
    this.fillLight.groundColor.setHex(lighting.fillGround);
    this.pedestalRing.material.color.setHex(lighting.pedestalAccent);
    this.rebuildStudioEnvironment(lighting.rimColor);

    try {
      const gltf = await this.loader.loadAsync(
        `/models/archetypes/${archetype}.glb?v=${ARCHETYPE_ASSET_VERSION}`,
      );
      if (this.disposed || gen !== this.loadGeneration) {
        disposeObject3D(gltf.scene);
        return;
      }

      // Dispose previous character cleanly before mounting new one
      this.clearCurrentCharacter();

      const maxAniso = Math.min(16, this.renderer.capabilities.getMaxAnisotropy());
      const model = gltf.scene;
      conditionModel(model, SURFACE_PRESETS.armour, {
        cast: true,
        receive: true,
        cull: false,
        maxAnisotropy: maxAniso,
      });
      this.applyFactionFresnel(model);
      fitToHeight(model, 1.74);
      standOnOrigin(model);

      this.characterSlot.rotation.y = 0;
      this.characterSlot.add(model);
      this.currentModel = model;
      this.applyBaseAppearance();

      // Setup AnimationMixer if gltf.animations ships PeaceIdle / ReadyStance
      if (gltf.animations && gltf.animations.length > 0) {
        this.mixer = new THREE.AnimationMixer(model);
        const peaceClip =
          gltf.animations.find((c) => /peace/i.test(c.name)) ?? gltf.animations[0] ?? null;
        const readyClip = gltf.animations.find((c) => /ready/i.test(c.name)) ?? null;

        this.peaceAction = peaceClip ? this.mixer.clipAction(peaceClip) : null;
        this.readyAction = readyClip ? this.mixer.clipAction(readyClip) : null;
        this.hasClipAnimations = Boolean(this.peaceAction || this.readyAction);

        const initialAction =
          this.animationEnabled && !this.reducedMotion && this.cameraPreset === 'weapon'
            ? (this.readyAction ?? this.peaceAction)
            : (this.peaceAction ?? this.readyAction);
        if (initialAction) {
          initialAction.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
          initialAction.time = 0;
          this.activeAction = initialAction;
        }
        // Immediately evaluate frame 0 so the character starts in a clean posed stance on load
        this.mixer.update(0);
      }

      // Keep IdleRig as fallback when no glTF animation clip is present, preserving RF LOBBYSTAND Biped arms 100% untouched
      this.currentRig = new IdleRig(model, {
        breath: 0.9,
        sway: 0.6,
        wind: 0.5,
        flap: 0.35,
        armLife: 0,
        preserveArms: true,
      });

      // Pre-compile character & aura shaders asynchronously to avoid first-frame hitch
      await this.renderer.compileAsync(this.scene, this.camera);
      if (this.disposed || gen !== this.loadGeneration) return;

      this.renderer.shadowMap.needsUpdate = true;
      this.shadowUpdatedAt = this.elapsed;
      this.invalidate();

      this.onReady?.();
    } catch (err) {
      if (this.disposed || gen !== this.loadGeneration) return;
      this.invalidate();
      this.onError?.(err instanceof Error ? err : new Error(`Failed to load ${archetype}.glb`));
    }
  }

  private applyFactionFresnel(root: THREE.Object3D): void {
    const rimColorUniform = { value: this.fresnelRimColor };
    const talicColorUniform = { value: this.talicFresnelColor };
    const talicStrengthUniform = this.talicFresnelStrength;

    root.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh && !(obj as THREE.SkinnedMesh).isSkinnedMesh) return;
      const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
      mats.forEach((mat) => {
        if (!mat || mat.userData.__rfFresnel || mat.blending === THREE.AdditiveBlending) return;
        if (!(mat instanceof THREE.MeshStandardMaterial || mat instanceof THREE.MeshPhysicalMaterial)) {
          return;
        }
        mat.userData.__rfFresnel = true;
        mat.customProgramCacheKey = () => 'rf-faction-fresnel-v2';
        mat.onBeforeCompile = (shader) => {
          shader.uniforms.uRimColor = rimColorUniform;
          shader.uniforms.uRimPower = { value: 3.2 };
          shader.uniforms.uRimStrength = { value: 0.32 };
          shader.uniforms.uTalicColor = talicColorUniform;
          shader.uniforms.uTalicStrength = talicStrengthUniform;
          shader.fragmentShader = shader.fragmentShader
            .replace(
              '#include <common>',
              '#include <common>\nuniform vec3 uRimColor;\nuniform float uRimPower;\nuniform float uRimStrength;\nuniform vec3 uTalicColor;\nuniform float uTalicStrength;',
            )
            .replace(
              '#include <dithering_fragment>',
              `
              vec3 _rfN = normalize( vNormal );
              vec3 _rfV = normalize( vViewPosition );
              float _rfNdv = clamp( 1.0 - abs( dot( _rfN, _rfV ) ), 0.0, 1.0 );
              float _rfFres = pow( _rfNdv, uRimPower );
              float _rfTalicFres = pow( _rfNdv, 2.5 );
              gl_FragColor.rgb += uRimColor * _rfFres * uRimStrength + uTalicColor * _rfTalicFres * uTalicStrength;
              #include <dithering_fragment>
              `,
            );
        };
        mat.needsUpdate = true;
      });
    });
  }

  public setBaseAppearance(appearance?: BaseAppearance): void {
    this.invalidate();
    const clampIdx = (val: number | undefined): number => {
      if (typeof val !== 'number' || !Number.isFinite(val)) return 0;
      return Math.max(0, Math.min(4, Math.round(val)));
    };
    this.baseAppearance = {
      faceIndex: clampIdx(appearance?.faceIndex),
      hairIndex: clampIdx(appearance?.hairIndex),
      upperIndex: clampIdx(appearance?.upperIndex),
      lowerIndex: clampIdx(appearance?.lowerIndex),
      glovesIndex: clampIdx(appearance?.glovesIndex),
      shoesIndex: clampIdx(appearance?.shoesIndex),
    };
    this.applyBaseAppearance();
  }

  private applyBaseAppearance(): void {
    if (!this.currentModel) return;
    this.invalidate();

    const toggleCategory = (regex: RegExp, targetIdx: number) => {
      const matches: Array<{ obj: THREE.Object3D; idx: number }> = [];
      this.currentModel!.traverse((obj) => {
        const m = obj.name.match(regex);
        if (m) {
          matches.push({ obj, idx: Number(m[1]) });
        }
      });
      if (matches.length === 0) return;
      const hasTarget = matches.some((entry) => entry.idx === targetIdx);
      const effectiveIdx = hasTarget ? targetIdx : 0;
      for (const entry of matches) {
        entry.obj.visible = entry.idx === effectiveIdx;
      }
    };

    toggleCategory(/^FACE_(\d+)$/i, this.baseAppearance.faceIndex);
    toggleCategory(/^(?:HAIR|HELMET)_(\d+)$/i, this.baseAppearance.hairIndex);
    toggleCategory(/^UPPER_(\d+)$/i, this.baseAppearance.upperIndex);
    toggleCategory(/^LOWER_(\d+)$/i, this.baseAppearance.lowerIndex);
    toggleCategory(/^GLOVES_(\d+)$/i, this.baseAppearance.glovesIndex);
    toggleCategory(/^SHOES_(\d+)$/i, this.baseAppearance.shoesIndex);
    this.renderer.shadowMap.needsUpdate = true;
  }

  private clearCurrentCharacter(): void {
    this.invalidate();
    this.mixer?.stopAllAction();
    this.mixer = null;
    this.peaceAction = null;
    this.readyAction = null;
    this.activeAction = null;
    this.hasClipAnimations = false;
    this.currentModel = null;
    this.currentRig = null;
    while (this.characterSlot.children.length > 0) {
      const child = this.characterSlot.children[0];
      if (!child) break;
      this.characterSlot.remove(child);
      disposeObject3D(child);
    }
  }

  public setUpgradeTiers(weaponTier: number, armorTier: number): void {
    this.invalidate();
    this.weaponTier = weaponTier;
    this.armorTier = armorTier;
    const peakTier = Math.max(weaponTier, armorTier);
    const clampedTier = peakTier >= 7 ? 7 : peakTier >= 6 ? 6 : peakTier >= 5 ? 5 : peakTier >= 4 ? 4 : 0;
    const profile = TALIC_AURA_PROFILES[clampedTier];

    if (!profile) {
      this.talicRing.visible = false;
      this.talicVeil.visible = false;
      this.talicMotes.visible = false;
      this.talicLight.intensity = 0;
      this.talicFresnelStrength.value = 0;
      return;
    }

    this.talicFlowSpeed = profile.flowSpeed;

    this.talicRing.visible = true;
    (this.talicRing.material.uniforms.uColor!.value as THREE.Color).setHex(profile.primary);
    (this.talicRing.material.uniforms.uSecondary!.value as THREE.Color).setHex(profile.secondary);
    this.talicRing.material.uniforms.uStrength!.value = profile.ringStrength;

    this.talicVeil.visible = true;
    (this.talicVeil.material.uniforms.uColor!.value as THREE.Color).setHex(profile.primary);
    (this.talicVeil.material.uniforms.uSecondary!.value as THREE.Color).setHex(profile.secondary);
    this.talicVeil.material.uniforms.uOpacity!.value = profile.veilOpacity;

    this.talicMotes.visible = true;
    (this.talicMotes.material.uniforms.uColor!.value as THREE.Color).setHex(profile.primary);
    (this.talicMotes.material.uniforms.uSecondary!.value as THREE.Color).setHex(profile.secondary);
    this.talicMotes.material.uniforms.uIntensity!.value = profile.moteIntensity;

    this.talicFresnelColor.setHex(profile.primary);
    this.talicFresnelStrength.value = profile.fresnelStrength;

    this.talicLight.color.setHex(profile.primary);
    this.talicLight.intensity = profile.lightIntensity;
  }

  public setCameraPreset(preset: StudioCameraPreset): void {
    this.invalidate();
    this.cameraPreset = preset;
    if (preset === 'weapon') {
      this.targetYaw = 0.62;
      this.targetPitch = 0.08;
      this.targetZoom = 1.0;
    } else if (preset === 'armor') {
      this.targetYaw = 0.2;
      this.targetPitch = 0.14;
      this.targetZoom = 1.0;
    } else {
      this.targetYaw = 0.16;
      this.targetPitch = 0.12;
      this.targetZoom = 1.0;
    }

    if (this.reducedMotion) {
      this.yaw = this.targetYaw;
      this.pitch = this.targetPitch;
      this.zoom = this.targetZoom;
    }

    if (this.mixer && this.hasClipAnimations) {
      const desired =
        preset === 'weapon'
          ? (this.readyAction ?? this.peaceAction)
          : (this.peaceAction ?? this.readyAction);
      if (desired && desired !== this.activeAction) {
        desired.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
        if (this.activeAction && this.animationEnabled && !this.reducedMotion) {
          this.activeAction.crossFadeTo(desired, 0.4, true);
        } else {
          this.activeAction?.stop();
          desired.time = 0;
          this.mixer.update(0);
        }
        this.activeAction = desired;
      }
    }
  }

  public setAutoRotate(enabled: boolean): void {
    this.invalidate();
    this.autoRotate = enabled;
  }

  public setAnimationEnabled(enabled: boolean): void {
    if (this.animationEnabled === enabled) return;
    this.invalidate();
    this.animationEnabled = enabled;
    if (!enabled) {
      if (this.mixer && this.hasClipAnimations) {
        const staticAction = this.peaceAction ?? this.activeAction ?? this.readyAction;
        if (staticAction) {
          this.mixer.stopAllAction();
          staticAction.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
          staticAction.time = 0;
          this.activeAction = staticAction;
          this.mixer.update(0);
        }
      } else {
        this.currentRig?.reset();
      }
      this.renderer.shadowMap.needsUpdate = true;
    } else if (this.mixer && this.hasClipAnimations) {
      const desired =
        this.cameraPreset === 'weapon'
          ? (this.readyAction ?? this.peaceAction)
          : (this.peaceAction ?? this.readyAction);
      if (desired && desired !== this.activeAction) {
        desired.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
        if (this.activeAction && !this.reducedMotion) {
          this.activeAction.crossFadeTo(desired, 0.35, true);
        }
        this.activeAction = desired;
      }
    }
  }

  private tick = (): void => {
    this.rafId = 0;
    if (this.disposed || this.contextLost || !this.inView) return;
    this.rafId = requestAnimationFrame(this.tick);
    if (document.hidden) {
      this.lastDeltaTimestamp = 0;
      this.lastFrameTimestamp = 0;
      return;
    }

    const nowMs = performance.now();
    if (this.lastFrameTimestamp > 0) {
      const frameMs = THREE.MathUtils.clamp(nowMs - this.lastFrameTimestamp, 4, 120);
      this.emaFrameMs = this.emaFrameMs * 0.88 + frameMs * 0.12;
    }
    this.lastFrameTimestamp = nowMs;

    const dt =
      this.lastDeltaTimestamp > 0
        ? Math.min(Math.max((nowMs - this.lastDeltaTimestamp) / 1000, 0), 0.05)
        : 0;
    this.lastDeltaTimestamp = nowMs;
    this.elapsed += dt;
    const t = this.elapsed;
    const motionActive = this.animationEnabled && !this.reducedMotion;

    if (motionActive) {
      if (this.mixer && this.hasClipAnimations) {
        this.mixer.update(dt);
      } else {
        this.currentRig?.update(t);
      }
    }

    if (this.autoRotate && !this.dragging && !this.reducedMotion) {
      this.targetYaw += dt * 0.22;
    }

    const damping = this.reducedMotion ? 24.0 : 6.8;
    this.yaw = expDecay(this.yaw, this.targetYaw, damping, dt);
    this.pitch = expDecay(this.pitch, this.targetPitch, damping, dt);
    this.zoom = expDecay(this.zoom, this.targetZoom, damping, dt);

    const preset = CAMERA_PRESETS[this.cameraPreset];
    _studioDesiredTarget.set(preset.targetX, preset.targetY, 0);
    this.currentTarget.lerp(_studioDesiredTarget, 1 - Math.exp(-damping * dt));

    const nextFov = expDecay(this.camera.fov, preset.fov, 6.2, dt);
    if (Math.abs(this.camera.fov - nextFov) > 0.004) {
      this.camera.fov = nextFov;
      this.camera.updateProjectionMatrix();
    }

    const dist = preset.distance * this.zoom;
    const cosP = Math.cos(this.pitch);
    this.camera.position.set(
      this.currentTarget.x + Math.sin(this.yaw) * cosP * dist,
      this.currentTarget.y + Math.sin(this.pitch) * dist + (preset.height - preset.targetY),
      this.currentTarget.z + Math.cos(this.yaw) * cosP * dist,
    );
    this.camera.lookAt(this.currentTarget);

    if (this.talicMotes.visible) {
      const auraTime = this.reducedMotion ? 0.5 : t * this.talicFlowSpeed;
      this.talicRing.material.uniforms.uTime!.value = auraTime;
      this.talicVeil.material.uniforms.uTime!.value = auraTime;
      this.talicMotes.material.uniforms.uTime!.value = auraTime;
      if (!this.reducedMotion) {
        this.talicRing.rotation.z = t * 0.45 * this.talicFlowSpeed;
      }
      const peak = Math.max(this.weaponTier, this.armorTier);
      const clampedTier = peak >= 7 ? 7 : peak >= 6 ? 6 : peak >= 5 ? 5 : peak >= 4 ? 4 : 0;
      const profile = TALIC_AURA_PROFILES[clampedTier];
      if (profile) {
        const pulse = this.reducedMotion ? 0 : Math.sin(t * 2.4) * 0.24;
        this.talicLight.intensity = profile.lightIntensity + pulse;
      }
    }

    const converged =
      Math.abs(this.yaw - this.targetYaw) < 1e-4 &&
      Math.abs(this.pitch - this.targetPitch) < 1e-4 &&
      Math.abs(this.zoom - this.targetZoom) < 1e-4 &&
      Math.abs(this.camera.fov - preset.fov) < 1e-2 &&
      this.currentTarget.distanceTo(_studioDesiredTarget) < 1e-4;
    const animating =
      motionActive ||
      (this.autoRotate && !this.dragging && !this.reducedMotion) ||
      this.dragging ||
      (this.talicMotes.visible && !this.reducedMotion) ||
      !converged;
    if (!animating && this.dirtyFrames <= 0 && nowMs - this.lastRenderAt < 500) {
      return;
    }

    // 20 FPS throttled shadow map updates for smooth GPU headroom on 60-144Hz monitors
    if (this.renderer.shadowMap.enabled && (this.shadowUpdatedAt < 0 || t - this.shadowUpdatedAt >= 0.05)) {
      this.renderer.shadowMap.needsUpdate = true;
      this.shadowUpdatedAt = t;
    }

    this.renderer.info.reset();
    this.renderer.render(this.scene, this.camera);
    this.lastRenderAt = nowMs;
    this.dirtyFrames = Math.max(0, this.dirtyFrames - 1);

    if (nowMs - this.lastMetricsPublishAt >= 250) {
      this.lastMetricsPublishAt = nowMs;
      const avgMs = Math.max(1, this.emaFrameMs);
      publishWebGLMetrics({
        engine: 'character-studio',
        drawCalls: this.renderer.info.render.calls,
        triangles: this.renderer.info.render.triangles,
        geometries: this.renderer.info.memory.geometries,
        textures: this.renderer.info.memory.textures,
        fps: Math.round((1000 / avgMs) * 10) / 10,
        avgFrameMs: Math.round(avgMs * 100) / 100,
        quality: 'studio-4k',
        dpr: Math.round(this.renderer.getPixelRatio() * 100) / 100,
        active: this.inView && !this.contextLost,
        updatedAt: nowMs,
      });
    }
  };

  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.loadGeneration++;

    if (this.rafId) {
      cancelAnimationFrame(this.rafId);
      this.rafId = 0;
    }

    this.resizeObserver.disconnect();
    this.motionQuery.removeEventListener('change', this.onMotionChange);
    this.renderer.domElement.removeEventListener('pointerdown', this.onPointerDown);
    window.removeEventListener('pointerup', this.onPointerUp);
    window.removeEventListener('pointermove', this.onPointerMove);
    this.renderer.domElement.removeEventListener('wheel', this.onWheel);
    this.renderer.domElement.removeEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.removeEventListener('webglcontextrestored', this.onContextRestored);
    this.intersectionObserver?.disconnect();

    this.clearCurrentCharacter();
    this.scene.environment = null;
    this.envTarget?.dispose();
    this.envTarget = null;
    this.pmrem.dispose();

    disposeObject3D(this.scene);
    this.auraSprite.dispose();
    this.renderer.renderLists.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();

    clearWebGLMetrics('character-studio');

    if (this.renderer.domElement.parentNode === this.container) {
      this.container.removeChild(this.renderer.domElement);
    }
  }
}
