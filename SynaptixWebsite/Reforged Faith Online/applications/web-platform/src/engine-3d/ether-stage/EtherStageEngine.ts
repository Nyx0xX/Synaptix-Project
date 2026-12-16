import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { EffectComposer } from 'three/examples/jsm/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/examples/jsm/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/examples/jsm/postprocessing/UnrealBloomPass.js';
import { ShaderPass } from 'three/examples/jsm/postprocessing/ShaderPass.js';
import { OutputPass } from 'three/examples/jsm/postprocessing/OutputPass.js';
import { FXAAShader } from 'three/examples/jsm/shaders/FXAAShader.js';
import { mergeGeometries } from 'three/examples/jsm/utils/BufferGeometryUtils.js';

import type { EtherAudioEngine } from '../audio-synthesizer/EtherAudioEngine';
import { IdleRig } from '../shared/IdleRig';
import {
  clearWebGLMetrics,
  conditionModel,
  createProceduralIBL,
  disposeObject3D,
  findBone,
  fitToHeight,
  JUNK_NODE_PATTERN,
  localBox,
  measureObject,
  publishWebGLMetrics,
  standOnOrigin,
  SURFACE_PRESETS,
} from '../shared/modelConditioning';
import {
  ANIMUS_KEYS,
  ANIMUS_REGISTRY,
  type AnimusDefinition,
  type AnimusKey,
  type CameraMode,
  type EtherStageEngineCallbacks,
  type GradeAniManifest,
  type QualityMode,
} from './etherTypes';

const STAGE_CONFIG = {
  worldScale: 0.01,
  heroSpot: { x: -62.614, z: -65.383 },
  coraPadOffset: new THREE.Vector3(-0.72, 0, -0.52),
  heroFacing: 0.34,
  wingMount: new THREE.Vector3(0, 1.27, 0.19),
  fogColor: 0x7b95b0,
  fogDensity: 0.0052,
  cloudDeckY: -34,
  bloom: { strength: 0.17, radius: 0.38, threshold: 1.18 },
  exposure: 0.88,
};

const ASSET_VERSION = '4k-v4';

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  return target + (current - target) * Math.exp(-lambda * dt);
}

function quinticSmoothstep(t: number): number {
  const k = t <= 0 ? 0 : t >= 1 ? 1 : t;
  return k * k * k * (k * (k * 6 - 15) + 10);
}

// Pre-allocated module-level scratch math pool for zero-GC 60-144Hz render loop
const _WHITE_COLOR = new THREE.Color(0xffffff);
const _KEY_LIGHT_OFFSET = new THREE.Vector3(-13, 16, -12);
const _FRONT_FILL_TARGET_OFFSET = new THREE.Vector3(0.4, 1.2, 0.2);
const _FRONT_FILL_POS_OFFSET = new THREE.Vector3(-4.5, 4.2, -9.5);
const _SPIRIT_RIM_OFFSET = new THREE.Vector3(-3.2, 4.0, -5.5);
const _STAFF_FWD_LOCAL = new THREE.Vector3(0, 0, -1);

const _staffRight = new THREE.Vector3();
const _staffLeft = new THREE.Vector3();
const _staffFinger = new THREE.Vector3();
const _staffYAxis = new THREE.Vector3();
const _staffXAxis = new THREE.Vector3();
const _staffZAxis = new THREE.Vector3();
const _staffBasis = new THREE.Matrix4();
const _staffTargetQuat = new THREE.Quaternion();

const _shotOffset = new THREE.Vector3();
const _shotDir = new THREE.Vector3();
const _shotRight = new THREE.Vector3();

const _camPos = new THREE.Vector3();
const _camLook = new THREE.Vector3();
const _camRel = new THREE.Vector3();
const _camFinalPos = new THREE.Vector3();
const _camSph = new THREE.Spherical();

const _glanceEuler = new THREE.Euler(0, 0, 0, 'XYZ');
const _glanceQuat = new THREE.Quaternion();
const _gustFwd = new THREE.Vector3();
const _gustRight = new THREE.Vector3();
const _summonSpot = new THREE.Vector3();

const ASSET_MANIFEST = {
  platform: { url: `/models/ether_platform_real.glb?v=${ASSET_VERSION}`, bytes: 44_385_000 },
  cora: { url: `/models/cora_character_dimensional.glb?v=${ASSET_VERSION}`, bytes: 6_535_000 },
  wings: { url: `/models/cora_wings.glb?v=${ASSET_VERSION}`, bytes: 1_845_000 },
  staff: { url: `/models/cora_staff.glb?v=${ASSET_VERSION}`, bytes: 923_000 },
  isis: { url: `/models/isis_75.glb?v=${ASSET_VERSION}`, bytes: 1_890_000 },
  paimon: { url: `/models/paimon_75.glb?v=${ASSET_VERSION}`, bytes: 2_800_000 },
  hecate: { url: `/models/hecate_75.glb?v=${ASSET_VERSION}`, bytes: 2_390_000 },
  inanna: { url: `/models/inanna_75.glb?v=${ASSET_VERSION}`, bytes: 840_000 },
} as const;

type AssetKey = keyof typeof ASSET_MANIFEST;

const CAMERA_SHOTS: Record<
  CameraMode,
  {
    offset: THREE.Vector3;
    look: THREE.Vector3;
    fov: number;
    parallax: number;
    orbit: { yaw: number; pitch: number };
  }
> = {
  hero: {
    offset: new THREE.Vector3(-4.65, 2.55, -10.6),
    look: new THREE.Vector3(0.24, 1.46, 0.1),
    fov: 38,
    parallax: 0.14,
    orbit: { yaw: 0.82, pitch: 0.28 },
  },
  aerial: {
    offset: new THREE.Vector3(156.614, 74.7, 75.383),
    look: new THREE.Vector3(66.614, 4.7, 119.383),
    fov: 48,
    parallax: 0.65,
    orbit: { yaw: 0.34, pitch: 0.14 },
  },
};

interface DissolveUniforms {
  uReveal: { value: number };
  uDisLo: { value: number };
  uDisHi: { value: number };
  uDisColor: { value: THREE.Color };
  uDisGlow: { value: number };
}

interface SpiritEntry {
  group: THREE.Group;
  model: THREE.Object3D;
  groundY: number;
  shadow: THREE.Mesh;
  rig: IdleRig;
  mixer: THREE.AnimationMixer | null;
  actions: {
    stand: THREE.AnimationAction | null;
    idle: THREE.AnimationAction | null;
    recall: THREE.AnimationAction | null;
  };
  activeAction: THREE.AnimationAction | null;
  recallFadeAt: number;
  nextIdleAt: number;
  idleEndAt: number;
  dissolve: DissolveUniforms;
  extras: {
    group: THREE.Group;
    emitterCount: number;
    update: (t: number, spirit: SpiritEntry) => void;
  };
  def: AnimusDefinition;
  state: 'out' | 'arriving' | 'in' | 'leaving';
  tOut: number;
  startReveal: number;
}

function normalizeAssetPath(path: string): string {
  if (path.startsWith('./')) return `/${path.slice(2)}`;
  if (path.startsWith('/')) return path;
  return `/${path}`;
}

const ADAPTIVE_DPR_LEVELS: readonly number[] = [1.0, 0.84, 0.72, 0.62];

function paintStratosphere(): THREE.CanvasTexture {
  const W = 4096;
  const H = 2048;
  const c = document.createElement('canvas');
  c.width = W / 2;
  c.height = H / 2;
  const g = c.getContext('2d');
  if (g) {
    g.scale(0.5, 0.5);
    g.fillStyle = '#070e1d';
    g.fillRect(0, 0, W, H);

    const sky = g.createLinearGradient(0, 0, 0, H);
    sky.addColorStop(0.0, '#060c1a');
    sky.addColorStop(0.2, '#0e2038');
    sky.addColorStop(0.38, '#23456b');
    sky.addColorStop(0.47, '#789dbe');
    sky.addColorStop(0.505, '#cfdcea');
    sky.addColorStop(0.545, '#aab9c9');
    sky.addColorStop(0.7, '#8a9cad');
    sky.addColorStop(1.0, '#5d6c7c');
    g.fillStyle = sky;
    g.fillRect(0, 0, W, H);

    const sunX = W * 0.17;
    const sunY = H * 0.465;
    const sun = g.createRadialGradient(sunX, sunY, 0, sunX, sunY, H * 0.42);
    sun.addColorStop(0.0, 'rgba(255,245,222,0.95)');
    sun.addColorStop(0.06, 'rgba(255,226,180,0.55)');
    sun.addColorStop(0.22, 'rgba(206,214,226,0.22)');
    sun.addColorStop(1.0, 'rgba(206,214,226,0)');
    g.fillStyle = sun;
    g.fillRect(0, 0, W, H);

    for (let i = 0; i < 220; i++) {
      const y = H * (0.5 + Math.pow(Math.random(), 1.6) * 0.5);
      const x = Math.random() * W;
      const w = 120 + Math.random() * 520;
      const h = 6 + Math.random() * 26;
      g.save();
      g.globalAlpha = 0.035 + Math.random() * 0.075;
      g.fillStyle = y < H * 0.62 ? '#e9f1f8' : '#c3cfdb';
      g.beginPath();
      g.ellipse(x, y, w, h, 0, 0, Math.PI * 2);
      g.fill();
      g.restore();
    }

    for (let i = 0; i < 60; i++) {
      const y = H * (0.3 + Math.random() * 0.17);
      const x = Math.random() * W;
      g.save();
      g.globalAlpha = 0.03 + Math.random() * 0.05;
      g.fillStyle = '#dce8f4';
      g.beginPath();
      g.ellipse(x, y, 200 + Math.random() * 600, 3 + Math.random() * 9, 0, 0, Math.PI * 2);
      g.fill();
      g.restore();
    }
  }

  const tex = new THREE.CanvasTexture(c);
  tex.mapping = THREE.EquirectangularReflectionMapping;
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function createSnowSprite(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 64;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    grd.addColorStop(0.0, 'rgba(255,255,255,1)');
    grd.addColorStop(0.3, 'rgba(236,246,255,0.75)');
    grd.addColorStop(1.0, 'rgba(210,230,250,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 64, 64);
  }
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  return t;
}

function createSparkSprite(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 128;
  const g = c.getContext('2d');
  if (g) {
    g.clearRect(0, 0, 128, 128);
    const grd = g.createRadialGradient(64, 64, 0, 64, 64, 52);
    grd.addColorStop(0.0, 'rgba(255,255,255,1)');
    grd.addColorStop(0.14, 'rgba(255,248,236,0.92)');
    grd.addColorStop(0.38, 'rgba(214,234,255,0.28)');
    grd.addColorStop(1.0, 'rgba(180,210,255,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 128, 128);

    // Crisp 4-point celestial star core
    g.save();
    g.translate(64, 64);
    g.fillStyle = 'rgba(255,255,255,0.88)';
    for (let k = 0; k < 2; k++) {
      g.beginPath();
      g.ellipse(0, 0, k === 0 ? 44 : 28, k === 0 ? 2.4 : 1.8, (k * Math.PI) / 2, 0, Math.PI * 2);
      g.fill();
    }
    g.restore();
  }
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  return t;
}

function createRuneTexture(maxAnisotropy: number, size = 2048): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = size;
  const g = c.getContext('2d');
  if (g) {
    const C = size / 2;
    g.clearRect(0, 0, size, size);
    g.strokeStyle = '#ffffff';
    g.lineCap = 'butt';

    const ring = (r: number, w: number, a: number) => {
      g.globalAlpha = a;
      g.lineWidth = w;
      g.beginPath();
      g.arc(C, C, r, 0, Math.PI * 2);
      g.stroke();
    };

    ring(C * 0.98, 2.5, 0.85);
    ring(C * 0.93, 1.0, 0.45);
    ring(C * 0.74, 1.6, 0.6);
    ring(C * 0.4, 1.2, 0.5);
    ring(C * 0.34, 3.0, 0.75);

    g.globalAlpha = 0.8;
    for (let i = 0; i < 96; i++) {
      const a = (i / 96) * Math.PI * 2;
      const long = i % 8 === 0;
      const r0 = C * 0.93;
      const r1 = C * (long ? 0.8 : 0.88);
      g.lineWidth = long ? 3 : 1.2;
      g.beginPath();
      g.moveTo(C + Math.cos(a) * r0, C + Math.sin(a) * r0);
      g.lineTo(C + Math.cos(a) * r1, C + Math.sin(a) * r1);
      g.stroke();
    }

    g.globalAlpha = 0.62;
    g.lineWidth = 2;
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * Math.PI * 2 + 0.2;
      const r0 = C * 0.42;
      const r1 = C * 0.72;
      const spread = 0.085;
      g.beginPath();
      g.moveTo(C + Math.cos(a - spread) * r0, C + Math.sin(a - spread) * r0);
      g.lineTo(C + Math.cos(a) * r1, C + Math.sin(a) * r1);
      g.lineTo(C + Math.cos(a + spread) * r0, C + Math.sin(a + spread) * r0);
      g.stroke();
      g.beginPath();
      g.arc(C + Math.cos(a) * r1, C + Math.sin(a) * r1, 5, 0, Math.PI * 2);
      g.stroke();
    }

    g.globalAlpha = 0.9;
    g.lineWidth = 2.2;
    g.beginPath();
    for (let i = 0; i < 16; i++) {
      const a = (i / 16) * Math.PI * 2 - Math.PI / 2;
      const r = i % 2 === 0 ? C * 0.33 : C * 0.14;
      const x = C + Math.cos(a) * r;
      const y = C + Math.sin(a) * r;
      if (i === 0) g.moveTo(x, y);
      else g.lineTo(x, y);
    }
    g.closePath();
    g.stroke();
  }

  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  t.anisotropy = maxAnisotropy;
  return t;
}

function createContactShadow(radius = 0.75): THREE.Mesh {
  const c = document.createElement('canvas');
  c.width = c.height = 256;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(128, 128, 4, 128, 128, 126);
    grd.addColorStop(0.0, 'rgba(0,0,0,0.58)');
    grd.addColorStop(0.45, 'rgba(0,0,0,0.26)');
    grd.addColorStop(1.0, 'rgba(0,0,0,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 256, 256);
  }
  const tex = new THREE.CanvasTexture(c);
  const m = new THREE.Mesh(
    new THREE.PlaneGeometry(radius * 2, radius * 2),
    new THREE.MeshBasicMaterial({
      map: tex,
      transparent: true,
      depthWrite: false,
      opacity: 0.85,
      fog: true,
    }),
  );
  m.rotation.x = -Math.PI / 2;
  m.position.y = 0.015;
  m.renderOrder = 2;
  return m;
}

function makeDissolve(root: THREE.Object3D, colorHex: number): DissolveUniforms {
  const box = measureObject(root);
  const uni: DissolveUniforms = {
    uReveal: { value: 1 },
    uDisLo: { value: box.min.y },
    uDisHi: { value: box.max.y },
    uDisColor: { value: new THREE.Color(colorHex) },
    uDisGlow: { value: 1 },
  };

  root.traverse((o) => {
    const mesh = o as THREE.Mesh;
    if (!mesh.isMesh && !(o as THREE.SkinnedMesh).isSkinnedMesh) return;
    const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
    mats.forEach((m) => {
      if (!m || m.userData.__dissolve) return;
      m.userData.__dissolve = true;
      m.customProgramCacheKey = () => 'rf-dissolve';
      m.onBeforeCompile = (shader) => {
        Object.assign(shader.uniforms, uni);
        shader.vertexShader = shader.vertexShader
          .replace('#include <common>', '#include <common>\nvarying float vDisY;')
          .replace(
            '#include <skinning_vertex>',
            '#include <skinning_vertex>\nvDisY = ( modelMatrix * vec4( transformed, 1.0 ) ).y;',
          );

        shader.fragmentShader = shader.fragmentShader
          .replace(
            '#include <common>',
            '#include <common>\nvarying float vDisY;\nuniform float uReveal;\nuniform float uDisLo;\nuniform float uDisHi;\nuniform vec3 uDisColor;\nuniform float uDisGlow;',
          )
          .replace(
            '#include <dithering_fragment>',
            `
            float _span = max( uDisHi - uDisLo, 0.001 );
            float _h = clamp( ( vDisY - uDisLo ) / _span, 0.0, 1.0 );
            float _n = fract( sin( dot( gl_FragCoord.xy, vec2(12.9898, 78.233) ) ) * 43758.5453 );
            float _edge = uReveal * 1.22 - 0.11;
            if ( _h > _edge + _n * 0.11 ) discard;
            float _burn = smoothstep( _edge - 0.13, _edge, _h );
            gl_FragColor.rgb += uDisColor * _burn * 2.6 * uDisGlow;
            #include <dithering_fragment>
          `,
          );
      };
      m.needsUpdate = true;
    });
  });

  return uni;
}

function reseatRig(model: THREE.Object3D, key: AnimusKey): void {
  if (key === 'isis') {
    model.updateWorldMatrix(true, true);
    const bindings: Array<{ mesh: THREE.Mesh; joint: THREE.Object3D }> = [];
    model.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh || (obj as THREE.SkinnedMesh).isSkinnedMesh) return;
      if (!/^Object2[0-7]$/.test(mesh.name)) return;
      const jointName = Number(mesh.name.slice(6)) < 24 ? 'Bip01 Bb01' : 'Bip01 SHIELD01';
      const joint = findBone(model, jointName);
      if (!joint) throw new Error('The Isis blade attachment is missing.');
      bindings.push({ mesh, joint });
    });
    const replacedGeos = new Set<THREE.BufferGeometry>();
    for (const { mesh, joint } of bindings) {
      replacedGeos.add(mesh.geometry);
      mesh.geometry = mesh.geometry.clone();
      const toJoint = new THREE.Matrix4()
        .copy(joint.matrixWorld)
        .invert()
        .multiply(model.matrixWorld);
      mesh.geometry.applyMatrix4(toJoint);
      joint.add(mesh);
      mesh.position.set(0, 0, 0);
      mesh.quaternion.identity();
      mesh.scale.setScalar(1);
      mesh.geometry.computeBoundingBox();
      mesh.geometry.computeBoundingSphere();
    }
    const stillUsedGeos = new Set<THREE.BufferGeometry>();
    model.traverse((obj) => {
      const m = obj as THREE.Mesh;
      if (m.geometry) stillUsedGeos.add(m.geometry);
    });
    for (const geo of replacedGeos) {
      if (!stillUsedGeos.has(geo)) geo.dispose();
    }
    model.updateWorldMatrix(true, true);
    return;
  }

  if (key === 'paimon') {
    model.updateWorldMatrix(true, true);
    const attachPairs: Array<[string, string]> = [
      ['effect1', 'Bip01 R Hand'],
      ['effect2', 'Bip01 R Hand'],
      ['p09', 'Bip01 LWing02'],
      ['p10', 'Bip01 RWing02'],
    ];
    for (const [nodeName, boneName] of attachPairs) {
      const targetNode = findBone(model, nodeName);
      const bone = findBone(model, boneName);
      if (targetNode && bone && targetNode.parent !== bone) {
        bone.attach(targetNode);
      }
    }
    model.updateWorldMatrix(true, true);
    return;
  }

  if (key === 'hecate') {
    model.updateWorldMatrix(true, true);
    model.traverse((o) => {
      const mesh = o as THREE.Mesh;
      if (!mesh.isMesh && !(o as THREE.SkinnedMesh).isSkinnedMesh) return;
      if (!/^Rakshasi_Wing/.test(mesh.name) || !mesh.parent) return;
      mesh.parent.updateWorldMatrix(true, false);
      const toParent = new THREE.Matrix4()
        .copy(mesh.parent.matrixWorld)
        .invert()
        .multiply(model.matrixWorld);
      const a = new THREE.Vector3(0, 0, 0).applyMatrix4(toParent);
      const b = new THREE.Vector3(0, -15.4, -0.6).applyMatrix4(toParent);
      mesh.position.add(b.sub(a));
    });
    const rHand = findBone(model, 'Bip01 R Hand');
    if (rHand) {
      for (const fanName of ['P_fan', 'P_fan.001']) {
        const fanNode = findBone(model, fanName);
        if (fanNode && fanNode.parent !== rHand) {
          rHand.attach(fanNode);
        }
      }
    }
    model.updateWorldMatrix(true, true);
  }
}

/**
 * Full-featured Episode I *Ether of Heaven* WebGL stage engine.
 */
export class EtherStageEngine {
  private readonly container: HTMLElement;
  private readonly callbacks: EtherStageEngineCallbacks;
  private quality: QualityMode;
  private audio: EtherAudioEngine | null = null;

  private readonly renderer: THREE.WebGLRenderer;
  private readonly msaaSamples: number;
  private readonly scene: THREE.Scene;
  private readonly camera: THREE.PerspectiveCamera;
  private readonly composer: EffectComposer;
  private readonly renderPass: RenderPass;
  private readonly bloomPass: UnrealBloomPass;
  private readonly outputPass: OutputPass;
  private readonly gradePass: ShaderPass;
  private readonly fxaaPass: ShaderPass;
  private readonly pmrem: THREE.PMREMGenerator;
  private envTarget: THREE.WebGLRenderTarget | null = null;
  private readonly skyTexture: THREE.CanvasTexture;
  private readonly snowSprite: THREE.CanvasTexture;
  private readonly sparkSprite: THREE.CanvasTexture;
  private readonly runeTexture: THREE.CanvasTexture;

  private readonly keyLight: THREE.DirectionalLight;
  private readonly frontFill: THREE.DirectionalLight;
  private readonly spiritRim: THREE.DirectionalLight;
  private readonly heroLamp: THREE.PointLight;
  private readonly summonLamp: THREE.PointLight;

  private readonly snowNear: THREE.Points;
  private readonly snowFar: THREE.Points;
  private readonly snowLayers: readonly [THREE.Points, THREE.Points];
  private readonly gusts: { group: THREE.Group; sheets: THREE.Sprite[] };
  private readonly cloudDeck: { group: THREE.Group; tex: THREE.CanvasTexture };
  private readonly haze: { group: THREE.Group; planes: THREE.Mesh[] };
  private readonly lightShafts: { group: THREE.Group; materials: THREE.ShaderMaterial[] };
  private readonly embers: THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial>;

  private readonly effectTextures = new Map<string, THREE.Texture>();
  private readonly flowingTextures = new Set<THREE.Texture>();
  private readonly heights: Record<'cora' | AnimusKey, number> = {
    cora: 1.74,
    isis: 0,
    paimon: 0,
    hecate: 0,
    inanna: 1.95,
  };

  private platform: THREE.Object3D | null = null;
  private mixer: THREE.AnimationMixer | null = null;
  private coraGroup: THREE.Group | null = null;
  private coraRig: IdleRig | null = null;
  private coraMixer: THREE.AnimationMixer | null = null;
  private coraActions: {
    stand: THREE.AnimationAction | null;
    cast: THREE.AnimationAction | null;
  } = { stand: null, cast: null };
  private coraCastTimer: ReturnType<typeof setTimeout> | null = null;
  private coraSeal: THREE.Mesh | null = null;
  private coraHands: {
    right: THREE.Object3D;
    left: THREE.Object3D;
    rightFinger: THREE.Object3D | null;
    leftFinger: THREE.Object3D | null;
  } | null = null;
  private coraHeadBones: { neck: THREE.Object3D | null; head: THREE.Object3D | null } = {
    neck: null,
    head: null,
  };
  private coraLookYaw = 0;
  private coraLookPitch = 0;
  private wingsHolder: THREE.Group | null = null;
  private wingsMixer: THREE.AnimationMixer | null = null;
  private staffState: { holder: THREE.Group; model: THREE.Object3D; baseY: number } | null = null;
  private readonly staffSmoothedPos = new THREE.Vector3();
  private readonly staffSmoothedQuat = new THREE.Quaternion();
  private staffGripBound = false;
  private staffAura: { group: THREE.Group; light: THREE.PointLight } | null = null;
  private relicUpdater: ((time: number) => void) | null = null;
  private readonly spirits: Partial<Record<AnimusKey, SpiritEntry>> = {};
  private activeAnimus: AnimusKey | null = null;
  private animusUnit = 0.01;
  private heroY = 0;
  private coraPadY = 0;

  // Summoning FX
  private readonly summonGroup = new THREE.Group();
  private readonly beamMat: THREE.ShaderMaterial;
  private readonly beamMesh: THREE.Mesh;
  private readonly summonRibbonMat: THREE.ShaderMaterial;
  private readonly summonRibbonMesh: THREE.Mesh;
  private readonly summonRings: THREE.Mesh[] = [];
  private readonly waveMat: THREE.ShaderMaterial;
  private readonly moteMat: THREE.ShaderMaterial;
  private summonColor = new THREE.Color(0xffffff);
  private summonTime = 0;
  private readonly summonDur = 2.05;
  private summonActive = false;

  // Camera director
  private cameraMode: CameraMode = 'hero';
  private readonly anchor = new THREE.Vector3();
  private readonly camFrom = { pos: new THREE.Vector3(), look: new THREE.Vector3(), fov: 34 };
  private readonly camTo = { pos: new THREE.Vector3(), look: new THREE.Vector3(), fov: 34 };
  private camBlend = 1;
  private camDur = 3.4;
  private travelLift = 18;
  private travelSweep = 0;
  private readonly liveLook = new THREE.Vector3();
  private readonly liveBasePos = new THREE.Vector3();
  private readonly liveBaseLook = new THREE.Vector3();
  private yaw = 0;
  private pitch = 0;
  private yawT = 0;
  private pitchT = 0;
  private dolly = 0;
  private dollyT = 0;
  private shake = 0;
  private readonly mouse = new THREE.Vector2();
  private readonly mouseT = new THREE.Vector2();

  // Runtime state
  private ready = false;
  private disposed = false;
  private backgroundMode = false;
  private bgStaticRendered = false;
  private rafId = 0;
  private readonly clock = new THREE.Clock();
  private elapsed = 0;
  private shadowUpdatedAt = -1;
  private summonAudioTimer: ReturnType<typeof setTimeout> | null = null;
  private lastSummonAudioKey: AnimusKey | null = null;
  private lastSummonAudioAt = 0;
  private shaderFailure: Error | null = null;
  private reducedMotion = false;

  // Background Mode GPU Throttling & Adaptive FPS Governor (EMA frame-time monitor)
  private lastRenderTime = 0;
  private lastTickTime = 0;
  private emaFrameMs = 16.67;
  private adaptiveDprScale = 1.0;
  private lastGovernorAdjust = 0;
  private lastDprChangeAt = 0;
  private lastMetricsPublishAt = 0;
  private contextLost = false;
  private contextLostTimer: ReturnType<typeof setTimeout> | null = null;

  private readonly motionQuery: MediaQueryList;
  private readonly resizeObserver: ResizeObserver;
  private dragging = false;
  private lastX = 0;
  private lastY = 0;

  constructor(
    container: HTMLElement,
    callbacks: EtherStageEngineCallbacks = {},
    initialQuality: QualityMode = 'auto',
  ) {
    this.container = container;
    this.callbacks = callbacks;
    this.quality = initialQuality;

    this.motionQuery = window.matchMedia('(prefers-reduced-motion: reduce)');
    this.reducedMotion = this.motionQuery.matches;

    const width = Math.max(container.clientWidth || window.innerWidth, 1);
    const height = Math.max(container.clientHeight || window.innerHeight, 1);

    this.renderer = new THREE.WebGLRenderer({
      antialias: false,
      powerPreference: 'high-performance',
    });
    this.renderer.setPixelRatio(this.computeResolutionRatio(width, height));
    this.renderer.setSize(width, height);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = STAGE_CONFIG.exposure;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.renderer.shadowMap.autoUpdate = false;
    this.renderer.info.autoReset = false;
    this.renderer.debug.onShaderError = (_gl, program) => {
      this.shaderFailure = new Error(
        'A graphics shader could not compile. Please retry with hardware acceleration enabled.',
      );
      if (program) {
        console.error('WebGL shader error');
      }
    };
    this.container.appendChild(this.renderer.domElement);

    const maxAniso = Math.min(16, this.renderer.capabilities.getMaxAnisotropy());
    const maxSamples = this.renderer.capabilities.maxSamples || 0;
    const isHighRes4K = width * (window.devicePixelRatio || 1) >= 2400;
    this.msaaSamples =
      this.quality === 'ultra'
        ? Math.min(isHighRes4K ? 2 : 4, maxSamples)
        : this.quality === 'mobile' || isHighRes4K
          ? 0
          : Math.min(2, maxSamples);

    this.scene = new THREE.Scene();
    this.scene.fog = new THREE.FogExp2(STAGE_CONFIG.fogColor, STAGE_CONFIG.fogDensity);

    this.camera = new THREE.PerspectiveCamera(34, width / height, 0.1, 3000);
    this.camera.position.set(0, 10, 20);

    this.skyTexture = paintStratosphere();
    this.scene.background = this.skyTexture;
    this.scene.backgroundIntensity = 1.02;
    this.scene.backgroundBlurriness = 0.0;

    this.pmrem = new THREE.PMREMGenerator(this.renderer);
    this.buildEnvironment();

    // 4K Studio & Stratosphere Lighting Rig (calibrated for HDR Procedural IBL)
    this.keyLight = new THREE.DirectionalLight(0xeef5fc, 2.05);
    this.keyLight.position.set(-34, 19, 26);
    this.keyLight.castShadow = true;
    const shadowRes = this.quality === 'ultra' ? 2048 : 1024;
    this.keyLight.shadow.mapSize.set(shadowRes, shadowRes);
    this.keyLight.shadow.camera.near = 1;
    this.keyLight.shadow.camera.far = 76;
    this.keyLight.shadow.camera.left = -7.5;
    this.keyLight.shadow.camera.right = 7.5;
    this.keyLight.shadow.camera.top = 7.5;
    this.keyLight.shadow.camera.bottom = -7.5;
    this.keyLight.shadow.bias = -0.0004;
    this.keyLight.shadow.normalBias = 0.012;
    this.keyLight.shadow.radius = 1.8;
    this.scene.add(this.keyLight);
    this.scene.add(this.keyLight.target);

    this.frontFill = new THREE.DirectionalLight(0xf6efe6, 0.68);
    this.frontFill.position.set(-8, 6, -16);
    this.scene.add(this.frontFill);
    this.scene.add(this.frontFill.target);

    const bounce = new THREE.HemisphereLight(0xc6dcf0, 0x1e2c3d, 0.58);
    this.scene.add(bounce);

    const rimLight = new THREE.DirectionalLight(0xaadcf8, 1.32);
    rimLight.position.set(18, 8, 22);
    this.scene.add(rimLight);

    this.heroLamp = new THREE.PointLight(0xffe0ac, 2.6, 8.5, 2);
    this.scene.add(this.heroLamp);

    this.spiritRim = new THREE.DirectionalLight(0xffffff, 0);
    this.scene.add(this.spiritRim);
    this.scene.add(this.spiritRim.target);

    this.summonLamp = new THREE.PointLight(0xffffff, 0, 20, 2);
    this.scene.add(this.summonLamp);

    // Post-processing with Hardware MSAA Half-Float Target
    const initialDpr = this.computeResolutionRatio(width, height);
    this.composer = new EffectComposer(
      this.renderer,
      new THREE.WebGLRenderTarget(
        Math.max(1, Math.round(width * initialDpr)),
        Math.max(1, Math.round(height * initialDpr)),
        {
          type: THREE.HalfFloatType,
          samples: this.msaaSamples,
        },
      ),
    );
    this.renderPass = new RenderPass(this.scene, this.camera);
    this.composer.addPass(this.renderPass);

    this.bloomPass = new UnrealBloomPass(
      new THREE.Vector2(width, height),
      STAGE_CONFIG.bloom.strength,
      STAGE_CONFIG.bloom.radius,
      STAGE_CONFIG.bloom.threshold,
    );
    this.composer.addPass(this.bloomPass);
    this.outputPass = new OutputPass();
    this.composer.addPass(this.outputPass);

    this.gradePass = new ShaderPass({
      uniforms: {
        tDiffuse: { value: null },
        uTime: { value: 0 },
        uVignette: { value: 0.34 },
        uAberr: { value: 0.0 },
        uGrain: { value: 0.0 },
        uContrast: { value: 1.07 },
        uSat: { value: 1.08 },
        uShake: { value: 0.0 },
      },
      vertexShader: `
        varying vec2 vUv;
        void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }
      `,
      fragmentShader: `
        uniform sampler2D tDiffuse;
        uniform float uTime, uVignette, uAberr, uGrain, uShake, uContrast, uSat;
        varying vec2 vUv;
        void main(){
          vec2 uv = vUv;
          vec2 fromCentre = uv - 0.5;
          float r2 = dot(fromCentre, fromCentre);
          float amt = (uAberr + uShake * 0.0008) * r2 * 2.4;
          vec3 col;
          if (amt > 0.00001) {
            col.r = texture2D(tDiffuse, uv + fromCentre * amt).r;
            col.g = texture2D(tDiffuse, uv).g;
            col.b = texture2D(tDiffuse, uv - fromCentre * amt).b;
          } else {
            col = texture2D(tDiffuse, uv).rgb;
          }
          if (!(col.r >= 0.0)) col.r = 0.0;
          if (!(col.g >= 0.0)) col.g = 0.0;
          if (!(col.b >= 0.0)) col.b = 0.0;
          col = clamp(col, 0.0, 1.0);
          float vig = clamp(1.0 - uVignette * r2 * 1.15, 0.0, 1.0);
          col *= mix(vec3(0.82, 0.87, 0.94), vec3(1.0), vig);
          float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
          col += vec3(0.008, 0.014, 0.024) * (1.0 - smoothstep(0.0, 0.32, luma));
          col = (col - 0.5) * uContrast + 0.5;
          col = clamp(mix(vec3(luma), col, uSat), 0.0, 1.0);
          gl_FragColor = vec4(col, 1.0);
        }
      `,
    });
    this.composer.addPass(this.gradePass);

    this.fxaaPass = new ShaderPass({
      ...FXAAShader,
      fragmentShader: FXAAShader.fragmentShader.replaceAll('-100.0', '-16.0'),
    });
    this.fxaaPass.enabled = this.msaaSamples === 0;
    this.composer.addPass(this.fxaaPass);

    // Weather layers
    this.snowSprite = createSnowSprite();
    this.sparkSprite = createSparkSprite();
    this.snowNear = this.buildSnowLayer({
      count: 1400,
      box: 44,
      size: 0.48,
      fall: 0.85,
      wind: 1.4,
      opacity: 0.46,
      sizeMax: 8,
    });
    this.snowFar = this.buildSnowLayer({
      count: 2000,
      box: 150,
      size: 0.8,
      fall: 1.8,
      wind: 3.2,
      opacity: 0.22,
      sizeMax: 4.5,
    });
    this.snowLayers = [this.snowNear, this.snowFar];
    this.scene.add(this.snowNear, this.snowFar);

    this.gusts = this.buildGusts();
    this.scene.add(this.gusts.group);

    this.cloudDeck = this.buildCloudDeck();
    this.scene.add(this.cloudDeck.group);

    this.haze = this.buildGroundHaze();
    this.scene.add(this.haze.group);

    this.lightShafts = this.buildLightShafts();
    this.scene.add(this.lightShafts.group);

    this.embers = this.buildEtherealEmbers(initialDpr);
    this.scene.add(this.embers);

    // Summoning FX
    this.runeTexture = createRuneTexture(maxAniso);
    this.summonGroup.visible = false;

    this.beamMat = new THREE.ShaderMaterial({
      uniforms: {
        uTime: { value: 0 },
        uPower: { value: 0 },
        uColor: { value: new THREE.Color(0xffffff) },
      },
      vertexShader: `
        varying vec2 vUv; varying vec3 vWorld; varying vec3 vNormalW;
        void main(){
          vUv = uv;
          vec4 w = modelMatrix * vec4(position, 1.0);
          vWorld = w.xyz;
          vNormalW = normalize(mat3(modelMatrix) * normal);
          gl_Position = projectionMatrix * viewMatrix * w;
        }
      `,
      fragmentShader: `
        uniform float uTime, uPower; uniform vec3 uColor;
        varying vec2 vUv; varying vec3 vWorld; varying vec3 vNormalW;
        void main(){
          float column = pow(clamp(1.0 - vUv.y, 0.0, 1.0), 2.15);
          float striate = 0.62 + 0.38 * sin(vUv.y * 54.0 - uTime * 11.0 + sin(vUv.x * 16.0) * 1.6);
          vec3 V = normalize(cameraPosition - vWorld);
          float fres = pow(clamp(1.0 - abs(dot(normalize(vNormalW), V)), 0.0, 1.0), 2.4);
          float core = pow(clamp(abs(dot(normalize(vNormalW), V)), 0.0, 1.0), 4.0);
          float a = column * (0.28 + 0.72 * striate) * (0.18 * core + 0.82 * fres) * uPower;
          vec3 col = mix(uColor, vec3(1.0), 0.32 + 0.35 * column);
          gl_FragColor = vec4(clamp(col * (1.25 + column * 1.25), 0.0, 4.0), clamp(a, 0.0, 0.85));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    });
    this.beamMesh = new THREE.Mesh(
      new THREE.CylinderGeometry(0.46, 1.08, 12, 64, 1, true),
      this.beamMat,
    );
    this.beamMesh.position.y = 6.0;
    this.summonGroup.add(this.beamMesh);

    this.summonRibbonMat = new THREE.ShaderMaterial({
      uniforms: {
        uTime: { value: 0 },
        uPower: { value: 0 },
        uColor: { value: new THREE.Color(0xffffff) },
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
        uniform float uTime, uPower;
        uniform vec3 uColor;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.65);
          float hFade = smoothstep(0.0, 0.14, vUv.y) * (1.0 - smoothstep(0.55, 1.0, vUv.y));
          float spiralA = sin(vUv.x * 12.56637 + vUv.y * 14.0 - uTime * 8.5);
          float spiralB = sin(vUv.x * 18.84955 - vUv.y * 10.5 - uTime * 6.2);
          float strand = smoothstep(0.52, 0.96, spiralA * 0.6 + spiralB * 0.4);
          float a = strand * fres * hFade * uPower * 0.72;
          if (a < 0.004) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.35 * strand) * 1.45;
          gl_FragColor = vec4(clamp(col, 0.0, 2.2), clamp(a, 0.0, 0.78));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    });
    this.summonRibbonMesh = new THREE.Mesh(
      new THREE.CylinderGeometry(1.15, 1.85, 6.4, 48, 1, true),
      this.summonRibbonMat,
    );
    this.summonRibbonMesh.position.y = 3.2;
    this.summonGroup.add(this.summonRibbonMesh);

    const ringSpecs: Array<[number, number, number]> = [
      [2.85, 0.022, 1],
      [1.92, 0.048, -1.7],
    ];
    ringSpecs.forEach(([r, y, dir]) => {
      const mat = new THREE.MeshBasicMaterial({
        map: this.runeTexture,
        transparent: true,
        depthWrite: false,
        opacity: 0,
        blending: THREE.AdditiveBlending,
        side: THREE.DoubleSide,
        toneMapped: false,
        fog: false,
      });
      const m = new THREE.Mesh(new THREE.PlaneGeometry(r * 2, r * 2), mat);
      m.rotation.x = -Math.PI / 2;
      m.position.y = y;
      m.userData.dir = dir;
      this.summonRings.push(m);
      this.summonGroup.add(m);
    });

    this.waveMat = new THREE.ShaderMaterial({
      uniforms: {
        uR: { value: 0 },
        uA: { value: 0 },
        uColor: { value: new THREE.Color(0xffffff) },
      },
      vertexShader:
        'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }',
      fragmentShader: `
        uniform float uR, uA; uniform vec3 uColor; varying vec2 vUv;
        void main(){
          float r = length(vUv - 0.5) * 2.0;
          float band = smoothstep(uR - 0.10, uR - 0.012, r) * (1.0 - smoothstep(uR, uR + 0.07, r));
          float a = band * uA;
          if (a < 0.003) discard;
          gl_FragColor = vec4(mix(uColor, vec3(1.0), 0.6) * 2.0, a);
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      side: THREE.DoubleSide,
      toneMapped: false,
      fog: false,
    });
    const wave = new THREE.Mesh(new THREE.PlaneGeometry(22, 22), this.waveMat);
    wave.rotation.x = -Math.PI / 2;
    wave.position.y = 0.07;
    this.summonGroup.add(wave);

    const moteCount = 220;
    const motePos = new Float32Array(moteCount * 3);
    const moteSeed = new Float32Array(moteCount * 3);
    for (let i = 0; i < moteCount; i++) {
      const a = Math.random() * Math.PI * 2;
      const r = 0.35 + Math.sqrt(Math.random()) * 2.05;
      motePos[i * 3] = Math.cos(a) * r;
      motePos[i * 3 + 1] = Math.random() * 0.25;
      motePos[i * 3 + 2] = Math.sin(a) * r;
      moteSeed[i * 3] = Math.random();
      moteSeed[i * 3 + 1] = Math.random();
      moteSeed[i * 3 + 2] = Math.random();
    }
    const moteGeo = new THREE.BufferGeometry();
    moteGeo.setAttribute('position', new THREE.BufferAttribute(motePos, 3));
    moteGeo.setAttribute('aSeed', new THREE.BufferAttribute(moteSeed, 3));
    this.moteMat = new THREE.ShaderMaterial({
      uniforms: {
        uT: { value: 0 },
        uDpr: { value: initialDpr },
        uColor: { value: new THREE.Color(0xffffff) },
        uMap: { value: this.sparkSprite },
      },
      vertexShader: `
        uniform float uT, uDpr; attribute vec3 aSeed; varying float vA;
        void main(){
          float life = clamp((uT - aSeed.x * 0.25) / 0.75, 0.0, 1.0);
          vec3 p = position;
          float rise = life * (3.0 + aSeed.y * 4.6);
          float spin = life * (1.8 + aSeed.z * 2.6);
          float cs = cos(spin), sn = sin(spin);
          p.xz = mat2(cs, -sn, sn, cs) * p.xz * (1.0 - life * 0.38);
          p.y += rise;
          vA = sin(life * 3.14159) * (0.45 + aSeed.z * 0.55);
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((4.5 + aSeed.y * 8.5) * uDpr * (10.5 / max(-mv.z, 1.2)), 1.5, 18.0);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: `
        uniform sampler2D uMap; uniform vec3 uColor; varying float vA;
        void main(){
          vec4 tex = texture2D(uMap, gl_PointCoord);
          float a = tex.a * vA;
          if (a < 0.004) discard;
          gl_FragColor = vec4(mix(uColor, vec3(1.0), 0.38) * 1.55, a);
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    });
    const motes = new THREE.Points(moteGeo, this.moteMat);
    motes.frustumCulled = false;
    this.summonGroup.add(motes);
    this.scene.add(this.summonGroup);

    // Quality + Sizing + Event Listeners
    this.applyQualitySettings();
    this.sizeRenderPipeline();

    this.resizeObserver = new ResizeObserver(() => this.sizeRenderPipeline());
    this.resizeObserver.observe(this.container);
    this.motionQuery.addEventListener('change', this.onMotionChange);
    window.addEventListener('pointermove', this.onWindowPointerMove);
    this.renderer.domElement.addEventListener('pointerdown', this.onPointerDown);
    this.renderer.domElement.addEventListener('pointerup', this.onPointerUp);
    this.renderer.domElement.addEventListener('pointermove', this.onPointerMove);
    this.renderer.domElement.addEventListener('wheel', this.onWheel, { passive: false });
    this.renderer.domElement.addEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.addEventListener('webglcontextrestored', this.onContextRestored);
  }

  private buildEnvironment(): void {
    this.envTarget?.dispose();
    this.envTarget = createProceduralIBL(this.pmrem, 'ether');
    this.scene.environment = this.envTarget.texture;
    this.scene.environmentIntensity = 0.94;
  }

  private onContextLost = (event: Event): void => {
    if (this.disposed) return;
    event.preventDefault();
    this.contextLost = true;
    if (this.rafId) {
      cancelAnimationFrame(this.rafId);
      this.rafId = 0;
    }
    if (this.contextLostTimer) clearTimeout(this.contextLostTimer);
    this.contextLostTimer = setTimeout(() => {
      this.contextLostTimer = null;
      if (this.contextLost && !this.disposed) {
        this.callbacks.onError?.(new Error('WebGL context lost'));
      }
    }, 4000);
  };

  private onContextRestored = (): void => {
    if (this.disposed) return;
    if (this.contextLostTimer) {
      clearTimeout(this.contextLostTimer);
      this.contextLostTimer = null;
    }
    this.contextLost = false;
    this.clock.getDelta();
    this.renderer.shadowMap.needsUpdate = true;
    this.buildEnvironment();
    this.bgStaticRendered = false;
    this.sizeRenderPipeline();
    if (this.ready && !this.disposed && this.rafId === 0) {
      this.rafId = requestAnimationFrame(this.tick);
    }
  };
  private computeResolutionRatio(w: number, h: number): number {
    const dpr = window.devicePixelRatio || 1;
    const maxDimCap = this.renderer
      ? Math.min(4096, this.renderer.capabilities.maxTextureSize || 4096) / Math.max(w, h, 1)
      : 2.5;
    const cap4K = Math.min(maxDimCap, 3840 / Math.max(w, h, 1));
    if (this.backgroundMode) {
      // Single clean static header frame rendered before GPU hibernation (0% ongoing bg GPU load)
      return Math.min(Math.max(dpr, 1.0), 1.25, cap4K);
    }
    const isDesktop = w >= 1024;
    const superSample4K = isDesktop ? Math.min(2.0, 3840 / Math.max(w, 1)) : dpr;
    let base: number;
    switch (this.quality) {
      case 'ultra':
        // Crisp 4K/HiDPI up to 2.0x DPR; never stepped down by adaptive governor
        return Math.min(Math.max(dpr, superSample4K), 2.0, maxDimCap);
      case 'balanced':
        base = w >= 2560 ? Math.min(dpr, 0.8, maxDimCap) : Math.min(Math.max(dpr, 1.0), 1.15, maxDimCap);
        break;
      case 'mobile':
        base = Math.min(dpr, 0.9, maxDimCap);
        break;
      case 'auto':
      default:
        // On native 4K viewports (>=2560px), start at 0.84x (~3225x1814, >1800p crisp) so mid/iGPUs maintain smooth FPS;
        // on 1080p/HiDPI desktops, render up to 1.25x with smooth adaptive step-down when needed.
        base =
          w >= 2560
            ? Math.min(dpr, 0.84, maxDimCap)
            : isDesktop
              ? Math.min(dpr, 1.25, cap4K)
              : Math.min(dpr, 1.1, maxDimCap);
        break;
    }
    return Math.max(0.55, base * this.adaptiveDprScale);
  }

  private applyQualitySettings(): void {
    const isMobile =
      this.quality === 'mobile' ||
      (this.quality === 'auto' && window.innerWidth < 768);
    this.bloomPass.enabled = !isMobile && (this.quality === 'ultra' || this.emaFrameMs <= 24);
    this.renderer.shadowMap.enabled = this.quality !== 'mobile';
    this.snowNear.visible = this.quality !== 'mobile';
    this.gusts.group.visible = this.quality !== 'mobile';
    this.lightShafts.group.visible = !isMobile;
    this.embers.visible = !isMobile;
    this.fxaaPass.enabled = this.msaaSamples === 0;
  }

  public setQuality(quality: QualityMode): void {
    if (this.disposed || this.quality === quality) return;
    this.quality = quality;
    this.adaptiveDprScale = 1.0;
    this.lastDprChangeAt = performance.now();
    this.emaFrameMs = 16.67;
    this.applyQualitySettings();
    this.sizeRenderPipeline();
  }

  public setAudioEngine(audio: EtherAudioEngine | null): void {
    this.audio = audio;
    this.audio?.setMode(this.cameraMode, true);
  }

  public setBackgroundMode(enabled: boolean): void {
    if (this.backgroundMode === enabled) return;
    this.backgroundMode = enabled;
    this.lastRenderTime = 0;
    this.lastTickTime = 0;
    this.bgStaticRendered = false;
    if (enabled) {
      this.dragging = false;
      this.mouseT.set(0, 0);
      this.sizeRenderPipeline();
      if (this.ready && !this.disposed && this.rafId === 0) {
        this.rafId = requestAnimationFrame(this.tick);
      }
    } else {
      // Wake from GPU hibernation instantaneously with zero dt jump and full visual quality
      this.clock.getDelta();
      this.adaptiveDprScale = 1.0;
      this.lastDprChangeAt = performance.now();
      this.emaFrameMs = 16.67;
      this.lastGovernorAdjust = performance.now();
      this.applyQualitySettings();
      this.sizeRenderPipeline();
      this.renderer.shadowMap.needsUpdate = true;
      if (this.ready && !this.disposed && this.rafId === 0) {
        this.rafId = requestAnimationFrame(this.tick);
      }
    }
  }

  private sizeRenderPipeline(): void {
    if (this.disposed) return;
    const w = Math.max(this.container.clientWidth || window.innerWidth, 1);
    const h = Math.max(this.container.clientHeight || window.innerHeight, 1);
    const dpr = this.computeResolutionRatio(w, h);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setPixelRatio(dpr);
    this.renderer.setSize(w, h);
    this.composer.setPixelRatio(dpr);
    this.composer.setSize(w, h);
    this.bloomPass.setSize(
      Math.max(1, Math.round(w * dpr * 0.25)),
      Math.max(1, Math.round(h * dpr * 0.25)),
    );
    if (this.moteMat.uniforms.uDpr) {
      this.moteMat.uniforms.uDpr.value = dpr;
    }
    if (this.embers.material.uniforms.uDpr) {
      this.embers.material.uniforms.uDpr.value = dpr;
    }
    (this.fxaaPass.uniforms.resolution?.value as THREE.Vector2 | undefined)?.set(
      1 / (w * dpr),
      1 / (h * dpr),
    );
    if (this.backgroundMode && this.ready) {
      this.bgStaticRendered = false;
      if (this.rafId === 0) {
        this.rafId = requestAnimationFrame(this.tick);
      }
    }
  }

  private onMotionChange = (ev: MediaQueryListEvent): void => {
    this.reducedMotion = ev.matches;
  };

  private onWindowPointerMove = (e: PointerEvent): void => {
    if (this.backgroundMode) return;
    const w = Math.max(window.innerWidth, 1);
    const h = Math.max(window.innerHeight, 1);
    this.mouseT.set((e.clientX / w) * 2 - 1, (e.clientY / h) * 2 - 1);
  };

  private onPointerDown = (e: PointerEvent): void => {
    if (this.backgroundMode) return;
    this.dragging = true;
    this.lastX = e.clientX;
    this.lastY = e.clientY;
    this.renderer.domElement.setPointerCapture(e.pointerId);
  };

  private onPointerUp = (e: PointerEvent): void => {
    this.dragging = false;
    try {
      this.renderer.domElement.releasePointerCapture(e.pointerId);
    } catch {
      // Ignore if pointer capture was already released.
    }
  };

  private onPointerMove = (e: PointerEvent): void => {
    if (this.backgroundMode || !this.dragging) return;
    const orbit = CAMERA_SHOTS[this.cameraMode].orbit;
    this.yawT = THREE.MathUtils.clamp(
      this.yawT - (e.clientX - this.lastX) * 0.0036,
      -orbit.yaw,
      orbit.yaw,
    );
    this.pitchT = THREE.MathUtils.clamp(
      this.pitchT - (e.clientY - this.lastY) * 0.0026,
      -orbit.pitch,
      orbit.pitch,
    );
    this.lastX = e.clientX;
    this.lastY = e.clientY;
  };

  private onWheel = (e: WheelEvent): void => {
    if (this.backgroundMode) return;
    e.preventDefault();
    this.dollyT = THREE.MathUtils.clamp(this.dollyT + e.deltaY * 0.00046, -0.58, 0.55);
  };

  private buildSnowLayer(opts: {
    count: number;
    box: number;
    size: number;
    fall: number;
    wind: number;
    opacity: number;
    sizeMax: number;
  }): THREE.Points {
    const pos = new Float32Array(opts.count * 3);
    const seed = new Float32Array(opts.count * 3);
    for (let i = 0; i < opts.count; i++) {
      pos[i * 3] = Math.random() * opts.box;
      pos[i * 3 + 1] = Math.random() * opts.box;
      pos[i * 3 + 2] = Math.random() * opts.box;
      seed[i * 3] = Math.random();
      seed[i * 3 + 1] = Math.random();
      seed[i * 3 + 2] = Math.random();
    }
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    geo.setAttribute('aSeed', new THREE.BufferAttribute(seed, 3));

    const mat = new THREE.ShaderMaterial({
      uniforms: {
        uTime: { value: 0 },
        uCam: { value: new THREE.Vector3() },
        uBox: { value: opts.box },
        uSize: { value: opts.size },
        uFall: { value: opts.fall },
        uWind: { value: opts.wind },
        uOpacity: { value: opts.opacity },
        uSizeMax: { value: opts.sizeMax },
        uMap: { value: this.snowSprite },
        uGust: { value: 0 },
        uVortex: { value: 0 },
        uVortexCenter: { value: new THREE.Vector3() },
      },
      vertexShader: `
        uniform float uTime, uBox, uSize, uFall, uWind, uGust, uSizeMax, uVortex;
        uniform vec3 uCam, uVortexCenter;
        attribute vec3 aSeed;
        varying float vFade;
        varying float vSeed;
        void main(){
          vec3 p = position;
          float t = uTime;
          float gust = 1.0 + uGust * 0.8;
          p.y -= t * uFall * (0.55 + aSeed.y * 0.9);
          p.x += t * uWind * gust * (0.72 + aSeed.x * 0.6) + sin(t * 0.9 + aSeed.z * 6.2831) * 0.75;
          p.z += t * uWind * gust * 0.32 + sin(t * 0.62 + aSeed.x * 6.2831) * 0.6;
          vec3 rel = mod(p - uCam + uBox * 0.5, uBox) - uBox * 0.5;
          vec3 world = uCam + rel;
          if (uVortex > 0.001) {
            vec2 vd = world.xz - uVortexCenter.xz;
            float vDist = length(vd);
            float influence = exp(-vDist * 0.085) * uVortex;
            float ang = influence * 1.45;
            float cs = cos(ang), sn = sin(ang);
            world.xz = uVortexCenter.xz + mat2(cs, -sn, sn, cs) * vd * (1.0 + influence * 0.12);
            world.y += influence * 0.95;
          }
          vec4 mv = viewMatrix * vec4(world, 1.0);
          float d = max(-mv.z, 0.05);
          vFade = (1.0 - smoothstep(uBox * 0.16, uBox * 0.52, d)) * smoothstep(0.6, 3.4, d);
          vSeed = aSeed.z;
          gl_PointSize = clamp(uSize * (0.45 + aSeed.z) * (340.0 / d), 1.0, uSizeMax);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: `
        uniform sampler2D uMap;
        uniform float uOpacity;
        varying float vFade;
        varying float vSeed;
        void main(){
          vec4 tex = texture2D(uMap, gl_PointCoord);
          float a = tex.a * vFade * uOpacity * (0.45 + vSeed * 0.55);
          if (a < 0.004) discard;
          vec3 tint = mix(vec3(0.80, 0.88, 0.99), vec3(1.0), vSeed);
          gl_FragColor = vec4(tint, a);
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.NormalBlending,
    });

    const pts = new THREE.Points(geo, mat);
    pts.frustumCulled = false;
    pts.renderOrder = 6;
    return pts;
  }

  private buildGusts(): { group: THREE.Group; sheets: THREE.Sprite[] } {
    const c = document.createElement('canvas');
    c.width = c.height = 256;
    const g = c.getContext('2d');
    if (g) {
      const grd = g.createRadialGradient(128, 128, 10, 128, 128, 128);
      grd.addColorStop(0, 'rgba(226,238,250,0.5)');
      grd.addColorStop(1, 'rgba(226,238,250,0)');
      g.fillStyle = grd;
      g.fillRect(0, 0, 256, 256);
    }
    const tex = new THREE.CanvasTexture(c);
    tex.colorSpace = THREE.SRGBColorSpace;

    const group = new THREE.Group();
    const sheets: THREE.Sprite[] = [];
    for (let i = 0; i < 4; i++) {
      const m = new THREE.Sprite(
        new THREE.SpriteMaterial({
          map: tex,
          transparent: true,
          depthWrite: false,
          opacity: 0,
          blending: THREE.NormalBlending,
          fog: false,
        }),
      );
      const s = 12 + Math.random() * 26;
      m.scale.set(s * 2.1, s, 1);
      m.userData = { t: Math.random() * 10, speed: 0.1 + Math.random() * 0.12, lane: Math.random() };
      group.add(m);
      sheets.push(m);
    }
    group.renderOrder = 7;
    return { group, sheets };
  }

  private buildCloudDeck(): { group: THREE.Group; tex: THREE.CanvasTexture } {
    const c = document.createElement('canvas');
    c.width = c.height = 1024;
    const g = c.getContext('2d');
    if (g) {
      g.fillStyle = '#000';
      g.fillRect(0, 0, 1024, 1024);
      for (let i = 0; i < 900; i++) {
        const x = Math.random() * 1024;
        const y = Math.random() * 1024;
        const r = 20 + Math.random() * 150;
        const grd = g.createRadialGradient(x, y, 0, x, y, r);
        const a = 0.04 + Math.random() * 0.1;
        grd.addColorStop(0, `rgba(255,255,255,${a})`);
        grd.addColorStop(1, 'rgba(255,255,255,0)');
        g.fillStyle = grd;
        g.fillRect(x - r, y - r, r * 2, r * 2);
      }
    }
    const tex = new THREE.CanvasTexture(c);
    tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
    tex.repeat.set(5, 5);
    tex.colorSpace = THREE.SRGBColorSpace;

    const mesh = new THREE.Mesh(
      new THREE.PlaneGeometry(1800, 1800),
      new THREE.MeshBasicMaterial({
        map: tex,
        transparent: true,
        opacity: 0.6,
        depthWrite: false,
        blending: THREE.AdditiveBlending,
        fog: false,
        side: THREE.DoubleSide,
      }),
    );
    mesh.rotation.x = -Math.PI / 2;
    mesh.position.y = STAGE_CONFIG.cloudDeckY;
    mesh.renderOrder = -1;

    const base = new THREE.Mesh(
      new THREE.PlaneGeometry(2600, 2600),
      new THREE.MeshBasicMaterial({
        color: 0xaebfd0,
        transparent: true,
        opacity: 0.85,
        fog: false,
        side: THREE.DoubleSide,
      }),
    );
    base.rotation.x = -Math.PI / 2;
    base.position.y = STAGE_CONFIG.cloudDeckY - 26;
    base.renderOrder = -2;

    const group = new THREE.Group();
    group.add(base, mesh);
    return { group, tex };
  }

  private buildGroundHaze(): { group: THREE.Group; planes: THREE.Mesh[] } {
    const c = document.createElement('canvas');
    c.width = c.height = 512;
    const g = c.getContext('2d');
    if (g) {
      const grd = g.createRadialGradient(256, 256, 20, 256, 256, 256);
      grd.addColorStop(0.0, 'rgba(206,226,244,0.34)');
      grd.addColorStop(0.5, 'rgba(188,210,232,0.15)');
      grd.addColorStop(1.0, 'rgba(188,210,232,0)');
      g.fillStyle = grd;
      g.fillRect(0, 0, 512, 512);
    }
    const tex = new THREE.CanvasTexture(c);
    tex.colorSpace = THREE.SRGBColorSpace;

    const group = new THREE.Group();
    const planes: THREE.Mesh[] = [];
    for (let i = 0; i < 3; i++) {
      const m = new THREE.Mesh(
        new THREE.PlaneGeometry(1, 1),
        new THREE.MeshBasicMaterial({
          map: tex,
          transparent: true,
          depthWrite: false,
          opacity: 0.5,
          fog: true,
        }),
      );
      m.rotation.x = -Math.PI / 2;
      const s = 16 + i * 7;
      m.scale.set(s, s, 1);
      m.position.set((Math.random() - 0.5) * 12, 0.12 + i * 0.07, (Math.random() - 0.5) * 12);
      m.userData.spin = (Math.random() - 0.5) * 0.045;
      m.userData.phase = Math.random() * 6.28;
      group.add(m);
      planes.push(m);
    }
    return { group, planes };
  }

  private buildLightShafts(): { group: THREE.Group; materials: THREE.ShaderMaterial[] } {
    const group = new THREE.Group();
    const materials: THREE.ShaderMaterial[] = [];

    const shaftSpecs: Array<{
      offset: [number, number, number];
      topR: number;
      botR: number;
      height: number;
      tiltX: number;
      tiltZ: number;
      color: number;
      opacity: number;
      phase: number;
    }> = [
      {
        offset: [-3.4, 9.2, -2.6],
        topR: 1.4,
        botR: 4.8,
        height: 22,
        tiltX: 0.24,
        tiltZ: -0.34,
        color: 0xdbeeff,
        opacity: 0.055,
        phase: 0.0,
      },
      {
        offset: [0.8, 10.6, -1.2],
        topR: 1.1,
        botR: 3.9,
        height: 24,
        tiltX: 0.22,
        tiltZ: -0.32,
        color: 0xffe8c2,
        opacity: 0.048,
        phase: 2.1,
      },
      {
        offset: [4.2, 8.8, 1.4],
        topR: 1.3,
        botR: 4.4,
        height: 21,
        tiltX: 0.26,
        tiltZ: -0.36,
        color: 0xaad8f8,
        opacity: 0.044,
        phase: 4.3,
      },
    ];

    for (const spec of shaftSpecs) {
      const geo = new THREE.CylinderGeometry(spec.topR, spec.botR, spec.height, 28, 1, true);
      const mat = new THREE.ShaderMaterial({
        uniforms: {
          uTime: { value: 0 },
          uColor: { value: new THREE.Color(spec.color) },
          uOpacity: { value: spec.opacity },
          uPhase: { value: spec.phase },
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
          uniform float uTime, uOpacity, uPhase;
          uniform vec3 uColor;
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
            float edge = pow(clamp(ndv, 0.0, 1.0), 1.85);
            float vFade = smoothstep(0.0, 0.26, vUv.y) * (1.0 - smoothstep(0.55, 1.0, vUv.y));
            float shimmer = 0.78 + 0.22 * sin(vUv.x * 12.56637 + uTime * 0.28 + uPhase);
            float alpha = edge * vFade * shimmer * uOpacity;
            if (alpha < 0.0015) discard;
            gl_FragColor = vec4(uColor, alpha);
          }
        `,
        transparent: true,
        depthWrite: false,
        blending: THREE.AdditiveBlending,
        side: THREE.DoubleSide,
        toneMapped: true,
        fog: false,
      });
      const mesh = new THREE.Mesh(geo, mat);
      mesh.position.set(spec.offset[0], spec.offset[1], spec.offset[2]);
      mesh.rotation.set(spec.tiltX, 0, spec.tiltZ);
      mesh.renderOrder = 4;
      group.add(mesh);
      materials.push(mat);
    }

    return { group, materials };
  }

  private buildEtherealEmbers(initialDpr: number): THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial> {
    const count = 160;
    const pos = new Float32Array(count * 3);
    const seed = new Float32Array(count * 3);
    for (let i = 0; i < count; i++) {
      const a = Math.random() * Math.PI * 2;
      const r = 0.65 + Math.sqrt(Math.random()) * 4.4;
      pos[i * 3] = Math.cos(a) * r;
      pos[i * 3 + 1] = Math.random() * 0.6;
      pos[i * 3 + 2] = Math.sin(a) * r;
      seed[i * 3] = Math.random();
      seed[i * 3 + 1] = Math.random();
      seed[i * 3 + 2] = Math.random();
    }
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    geo.setAttribute('aSeed', new THREE.BufferAttribute(seed, 3));

    const mat = new THREE.ShaderMaterial({
      uniforms: {
        uTime: { value: 0 },
        uDpr: { value: initialDpr },
        uMap: { value: this.sparkSprite },
        uAccent: { value: new THREE.Color(0xd8b065) },
        uBoost: { value: 0 },
      },
      vertexShader: `
        uniform float uTime, uDpr, uBoost;
        attribute vec3 aSeed;
        varying float vAlpha;
        varying float vWarmth;
        void main() {
          float speed = 0.085 + aSeed.x * 0.095 + uBoost * 0.05;
          float life = fract(uTime * speed + aSeed.y);
          vec3 p = position;
          float drift = uTime * (0.28 + aSeed.z * 0.35) + aSeed.x * 6.28318;
          float swirl = life * (0.85 + aSeed.z * 0.9);
          float cs = cos(swirl), sn = sin(swirl);
          p.xz = mat2(cs, -sn, sn, cs) * p.xz;
          p.x += sin(drift) * 0.24;
          p.z += cos(drift * 0.85) * 0.24;
          p.y += life * (4.6 + aSeed.y * 2.8);
          float twinkle = 0.65 + 0.35 * sin(uTime * (2.6 + aSeed.z * 3.8) + aSeed.y * 14.0);
          vAlpha = sin(life * 3.14159) * (0.28 + aSeed.z * 0.42 + uBoost * 0.25) * twinkle;
          vWarmth = aSeed.x;
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          float d = max(-mv.z, 1.0);
          gl_PointSize = clamp((3.2 + aSeed.y * 5.2) * uDpr * (11.0 / d), 1.4, 14.0);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: `
        uniform sampler2D uMap;
        uniform vec3 uAccent;
        varying float vAlpha;
        varying float vWarmth;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vAlpha;
          if (a < 0.004) discard;
          vec3 cool = vec3(0.68, 0.88, 1.0);
          vec3 col = mix(cool, uAccent, smoothstep(0.25, 0.85, vWarmth)) * 1.32;
          gl_FragColor = vec4(clamp(col, 0.0, 1.85), clamp(a, 0.0, 0.82));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    });

    const pts = new THREE.Points(geo, mat);
    pts.frustumCulled = false;
    pts.renderOrder = 5;
    return pts;
  }

  private resolveDeckHeight(x: number, z: number): number {
    if (!this.platform) return 0;
    const ray = new THREE.Raycaster(
      new THREE.Vector3(x, 400, z),
      new THREE.Vector3(0, -1, 0),
      0.1,
      900,
    );
    const hits = ray.intersectObject(this.platform, true);
    for (const h of hits) {
      if (JUNK_NODE_PATTERN.test(h.object.name || '')) continue;
      return h.point.y;
    }
    return 0;
  }

  private batchEtherTerrain(platform: THREE.Object3D, clips: THREE.AnimationClip[]): void {
    platform.updateWorldMatrix(true, true);
    const animated = new Set<THREE.Object3D>();
    for (const clip of clips) {
      for (const track of clip.tracks) {
        const binding = THREE.PropertyBinding.parseTrackName(track.name);
        const node = THREE.PropertyBinding.findNode(platform, binding.nodeName);
        if (node) animated.add(node);
      }
    }

    const buckets = new Map<
      string,
      { material: THREE.Material; parts: THREE.BufferGeometry[]; sources: THREE.Mesh[] }
    >();
    const materialPool = new Map<string, THREE.Material>();
    const renderGroup = new THREE.Group();
    renderGroup.name = 'EtherStaticDistricts';

    const textureKey = (t: THREE.Texture | null | undefined): string =>
      t
        ? [
            t.source.uuid,
            t.colorSpace,
            t.channel,
            t.wrapS,
            t.wrapT,
            ...t.repeat.toArray(),
            ...t.offset.toArray(),
            t.rotation,
          ].join(':')
        : '';

    platform.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (
        !mesh.isMesh ||
        !mesh.visible ||
        Array.isArray(mesh.material) ||
        (obj as THREE.SkinnedMesh).isSkinnedMesh
      ) {
        return;
      }
      for (let node: THREE.Object3D | null = mesh; node && node !== platform; node = node.parent) {
        if (animated.has(node)) return;
      }
      const m = mesh.material as THREE.MeshStandardMaterial;
      if (m.transparent || m.alphaTest < 0 || mesh.geometry.morphAttributes.position) return;

      const key = JSON.stringify([
        m.type,
        m.color?.getHex(),
        m.opacity,
        m.alphaTest,
        m.side,
        m.roughness,
        m.metalness,
        m.envMapIntensity,
        m.emissive?.getHex(),
        m.emissiveIntensity,
        textureKey(m.map),
        textureKey(m.normalMap),
        textureKey(m.roughnessMap),
        textureKey(m.metalnessMap),
        textureKey(m.emissiveMap),
      ]);
      if (!materialPool.has(key)) materialPool.set(key, m);

      const geometry = mesh.geometry.clone().applyMatrix4(mesh.matrixWorld);
      geometry.computeBoundingBox();
      const centre = geometry.boundingBox
        ? geometry.boundingBox.getCenter(new THREE.Vector3())
        : new THREE.Vector3();
      const attributes = Object.entries(geometry.attributes)
        .map(
          ([name, attr]) =>
            `${name}:${attr.itemSize}:${attr.normalized}:${attr.array.constructor.name}`,
        )
        .sort()
        .join('|');
      const bucketKey = `${key}/${Math.floor(centre.x / 240)}/${Math.floor(centre.z / 240)}/${attributes}/${
        geometry.index ? 'indexed' : 'plain'
      }`;
      if (!buckets.has(bucketKey)) {
        const mat = materialPool.get(key);
        if (mat) buckets.set(bucketKey, { material: mat, parts: [], sources: [] });
      }
      const bucket = buckets.get(bucketKey);
      if (bucket) {
        bucket.parts.push(geometry);
        bucket.sources.push(mesh);
      }
    });

    let mergedCount = 0;
    for (const bucket of buckets.values()) {
      if (bucket.parts.length < 2) {
        bucket.parts.forEach((p) => p.dispose());
        continue;
      }
      const merged = mergeGeometries(bucket.parts, false);
      if (!merged) {
        bucket.parts.forEach((p) => p.dispose());
        continue;
      }
      merged.computeBoundingBox();
      merged.computeBoundingSphere();
      const mesh = new THREE.Mesh(merged, bucket.material);
      mesh.name = `EtherDistrict_${mergedCount++}`;
      mesh.receiveShadow = true;
      mesh.castShadow = false;
      mesh.matrixAutoUpdate = false;
      renderGroup.add(mesh);
      bucket.sources.forEach((src) => {
        src.visible = false;
      });
      bucket.parts.forEach((p) => p.dispose());
    }

    this.scene.add(renderGroup);
    renderGroup.updateWorldMatrix(true, true);

    platform.traverse((node) => {
      node.matrixAutoUpdate = false;
    });
    animated.forEach((node) => {
      node.matrixAutoUpdate = true;
    });
  }

  private buildSpiritExtras(
    key: AnimusKey,
    def: AnimusDefinition,
    model: THREE.Object3D,
    manifest: GradeAniManifest,
  ): SpiritEntry['extras'] {
    const group = new THREE.Group();
    const emitters: Array<{
      object: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.ShaderMaterial>;
      joint: THREE.Object3D;
      profile: GradeAniManifest['effects'][AnimusKey][number];
    }> = [];

    const inverse = new THREE.Matrix4();
    const position = new THREE.Vector3();
    const scale = new THREE.Vector3();
    const parentRotation = new THREE.Quaternion();
    const particleBasis = new THREE.Quaternion().setFromAxisAngle(
      new THREE.Vector3(1, 0, 0),
      -Math.PI / 2,
    );

    const nodes = new Map<string, THREE.Object3D>();
    model.traverse((o) => nodes.set(o.name.replaceAll('_', ' ').toUpperCase(), o));
    const unit = (model.userData.clientUnit as number) || 0.01;
    const random = (seed: number) => {
      const n = Math.sin(seed * 127.1 + 311.7) * 43758.5453;
      return n - Math.floor(n);
    };
    const pick = (range: [number, number], seed: number) =>
      range[0] + (range[1] - range[0]) * random(seed);

    const sampleCount = 128;

    for (const profile of manifest.effects[key]) {
      const joint = nodes.get(profile.bone.replaceAll('_', ' ').toUpperCase());
      if (!joint) {
        throw new Error(`Grade Ani attachment missing: ${key} / ${profile.bone}`);
      }

      const geometry = new THREE.InstancedBufferGeometry();
      if (profile.geometry) {
        geometry.setAttribute(
          'position',
          new THREE.Float32BufferAttribute(profile.geometry.position, 3),
        );
        geometry.setAttribute('uv', new THREE.Float32BufferAttribute(profile.geometry.uv, 2));
      } else {
        const [w, h] = profile.extent;
        geometry.setAttribute(
          'position',
          new THREE.Float32BufferAttribute(
            [-w / 2, -h / 2, 0, w / 2, -h / 2, 0, w / 2, h / 2, 0, -w / 2, h / 2, 0],
            3,
          ),
        );
        geometry.setAttribute('uv', new THREE.Float32BufferAttribute([0, 0, 1, 0, 1, 1, 0, 1], 2));
        geometry.setIndex([0, 1, 2, 0, 2, 3]);
      }

      geometry.instanceCount = profile.count;
      const indices = new Float32Array(profile.count);
      const curveWidth = sampleCount * 3;
      const curves = new Float32Array(curveWidth * profile.count * 4);

      interface ResolvedFrame {
        time: number;
        scale: number;
        alpha: number;
        angle: number;
        yaw: number;
        color: [number, number, number];
        power: [number, number, number];
      }

      for (let i = 0; i < profile.count; i++) {
        indices[i] = i;
        const seed = profile.id * 97 + i * 23;
        const resolve = (
          entry: Partial<GradeAniManifest['effects'][AnimusKey][number]['keys'][number]>,
          prior: ResolvedFrame,
          salt: number,
        ): ResolvedFrame => ({
          time: entry.time ?? 0,
          scale: entry.scale ? pick(entry.scale, seed + salt) : prior.scale,
          alpha: entry.alpha ? pick(entry.alpha, seed + salt + 1) : prior.alpha,
          angle: entry.angle ? pick(entry.angle, seed + salt + 2) : prior.angle,
          yaw: entry.yaw ? pick(entry.yaw, seed + salt + 3) : prior.yaw,
          color: entry.color
            ? [
                pick(entry.color[0], seed + salt + 4),
                pick(entry.color[1], seed + salt + 5),
                pick(entry.color[2], seed + salt + 6),
              ]
            : prior.color,
          power: entry.power
            ? [
                pick(entry.power[0], seed + salt + 7),
                pick(entry.power[1], seed + salt + 8),
                pick(entry.power[2], seed + salt + 9),
              ]
            : prior.power,
        });

        const frames: ResolvedFrame[] = [
          resolve(
            profile.start,
            { time: 0, scale: 1, alpha: 1, angle: 0, yaw: 0, color: [1, 1, 1], power: [0, 0, 0] },
            0,
          ),
        ];
        profile.keys.forEach((frame, j) => {
          const prev = frames[frames.length - 1];
          if (prev) frames.push(resolve(frame, prev, j * 17 + 12));
        });

        const spawn: [number, number, number] = [
          pick(profile.pos[0], seed + 80),
          pick(profile.pos[1], seed + 81),
          pick(profile.pos[2], seed + 82),
        ];

        for (let j = 0; j < sampleCount; j++) {
          const age = (j / (sampleCount - 1)) * profile.life;
          let a = frames[0]!;
          let b = frames[frames.length - 1]!;
          for (let f = 1; f < frames.length; f++) {
            const candidate = frames[f]!;
            b = candidate;
            if (age <= candidate.time) break;
            a = candidate;
          }
          const k =
            a === b
              ? 0
              : THREE.MathUtils.clamp((age - a.time) / Math.max(0.0001, b.time - a.time), 0, 1);
          const lerp = (x: number, y: number) => x + (y - x) * k;
          const motion = (i * curveWidth + j) * 4;
          const colorIdx = motion + sampleCount * 4;
          const rotationIdx = colorIdx + sampleCount * 4;
          for (let axis = 0; axis < 3; axis++) {
            const grav = profile.gravity[axis] ?? 0;
            curves[motion + axis] =
              unit *
              ((spawn[axis] ?? 0) +
                lerp(a.power[axis] ?? 0, b.power[axis] ?? 0) * age +
                grav * age * age * 0.5);
            curves[colorIdx + axis] = lerp(a.color[axis] ?? 1, b.color[axis] ?? 1);
          }
          curves[motion + 3] = Math.max(0, lerp(a.scale, b.scale) * unit);
          curves[colorIdx + 3] = THREE.MathUtils.clamp(lerp(a.alpha, b.alpha), 0, 1);
          curves[rotationIdx] = lerp(a.angle, b.angle);
          curves[rotationIdx + 1] = lerp(a.yaw, b.yaw);
        }
      }

      const curveTexture = new THREE.DataTexture(
        curves,
        curveWidth,
        profile.count,
        THREE.RGBAFormat,
        THREE.FloatType,
      );
      curveTexture.minFilter = curveTexture.magFilter = THREE.NearestFilter;
      curveTexture.generateMipmaps = false;
      curveTexture.needsUpdate = true;

      geometry.setAttribute('aParticle', new THREE.InstancedBufferAttribute(indices, 1));
      const texUrl = normalizeAssetPath(profile.texture);
      const material = new THREE.ShaderMaterial({
        uniforms: {
          uMap: { value: this.effectTextures.get(texUrl) ?? null },
          uCurves: { value: curveTexture },
          uTime: { value: 0 },
          uReveal: { value: 0 },
          uPlanar: { value: profile.planar ? 1 : 0 },
          uLife: { value: profile.life },
          uSpeed: { value: profile.speed },
          uCount: { value: profile.count },
        },
        vertexShader: `attribute float aParticle;
          uniform sampler2D uCurves;uniform float uTime,uPlanar,uLife,uSpeed,uCount;
          varying vec2 vUv;varying vec3 vTint;varying float vAlpha;
          vec4 curve(float frame,float section){return texture2D(uCurves,vec2((frame+section*128.0+.5)/384.0,(aParticle+.5)/uCount));}
          void main(){
            float age=fract(uTime*uSpeed/max(uLife,.001)+(aParticle+.37)/uCount)*127.0;
            float a=floor(age),b=min(a+1.0,127.0),k=fract(age);
            vec4 motion=mix(curve(a,0.0),curve(b,0.0),k);
            vec4 appearance=mix(curve(a,1.0),curve(b,1.0),k);
            vec2 angles=mix(curve(a,2.0),curve(b,2.0),k).xy;
            vec3 p=position*motion.w;
            float c=cos(angles.x),s=sin(angles.x);p.xy=mat2(c,-s,s,c)*p.xy;
            vec4 mv=modelViewMatrix*vec4(motion.xyz,1.0);
            if(uPlanar>.5){c=cos(angles.y);s=sin(angles.y);p.xz=mat2(c,-s,s,c)*p.xz;mv=modelViewMatrix*vec4(p+motion.xyz,1.0);}
            else{mv.xy+=p.xy;}
            gl_Position=projectionMatrix*mv;vUv=uv;vTint=clamp(appearance.rgb,0.0,1.0);vAlpha=clamp(appearance.a,0.0,1.0);
          }`,
        fragmentShader: `uniform sampler2D uMap;uniform float uReveal,uPlanar;
          varying vec2 vUv;varying vec3 vTint;varying float vAlpha;
          void main(){
            vec4 tex=texture2D(uMap,vUv);
            float dist=length(vUv-0.5);
            float radial=uPlanar>.5?smoothstep(0.54,0.34,dist):smoothstep(0.5,0.14,dist);
            float alpha=clamp(tex.a*vAlpha*uReveal*radial*0.76,0.0,0.92);
            if(alpha<.002)discard;
            float mask=dot(tex.rgb,vec3(.299,.587,.114));
            float hotCore=smoothstep(0.55,1.0,mask);
            vec3 chroma=mix(vTint,vec3(1.0),hotCore*0.32);
            gl_FragColor=vec4(clamp(chroma*mask*1.58,0.0,2.35),alpha);
          }`,
        transparent: true,
        depthWrite: false,
        depthTest: true,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        toneMapped: true,
      });

      const mesh = new THREE.Mesh(geometry, material);
      mesh.frustumCulled = false;
      mesh.name = `GradeAni_${key}_${profile.bone}_${profile.id}`;
      group.add(mesh);
      emitters.push({ object: mesh, joint, profile });
    }

    const seal = new THREE.Mesh(
      new THREE.PlaneGeometry(2.7, 2.7),
      new THREE.MeshBasicMaterial({
        map: this.runeTexture,
        color: def.light,
        transparent: true,
        opacity: 0.32,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        side: THREE.DoubleSide,
        toneMapped: true,
      }),
    );
    seal.rotation.x = -Math.PI / 2;
    group.add(seal);

    return {
      group,
      emitterCount: emitters.length,
      update: (t: number, spirit: SpiritEntry) => {
        model.updateWorldMatrix(true, true);
        group.updateWorldMatrix(false, false);
        inverse.copy(group.matrixWorld).invert();
        group.matrixWorld.decompose(position, parentRotation, scale);
        parentRotation.invert();
        const reveal = THREE.MathUtils.clamp(spirit.dissolve.uReveal.value, 0, 1);

        for (const { object, joint, profile } of emitters) {
          object.position.setFromMatrixPosition(joint.matrixWorld).applyMatrix4(inverse);
          if (profile.absaxis === 0) {
            joint.matrixWorld.decompose(position, object.quaternion, scale);
            object.quaternion.premultiply(parentRotation);
            if (profile.planar) object.quaternion.multiply(particleBasis);
          } else {
            object.quaternion.identity();
          }
          object.material.uniforms.uReveal!.value = reveal;
          object.material.uniforms.uTime!.value = this.reducedMotion ? 0.65 / profile.speed : t;
        }
        seal.position.y = spirit.groundY - spirit.group.position.y + 0.022;
        seal.rotation.z = this.reducedMotion ? 0 : t * 0.14;
        seal.material.opacity = 0.32 * reveal;
      },
    };
  }

  public async init(): Promise<void> {
    if (this.disposed) return;

    try {
      this.callbacks.onProgress?.(2, 'Loading Grade Ani manifest');
      const manifestResp = await fetch('/assets/animus-effects/grade-ani.json');
      if (!manifestResp.ok) {
        throw new Error(`Failed to load Grade Ani manifest (${manifestResp.status})`);
      }
      const manifest = (await manifestResp.json()) as GradeAniManifest;
      if (this.disposed) return;

      const manager = new THREE.LoadingManager();
      const gltfLoader = new GLTFLoader(manager);
      const textureLoader = new THREE.TextureLoader(manager);
      const maxAniso = Math.min(16, this.renderer.capabilities.getMaxAnisotropy());

      const totalBytes = Object.values(ASSET_MANIFEST).reduce((sum, item) => sum + item.bytes, 0);
      const loadedBytes: Partial<Record<AssetKey, number>> = {};

      const reportBytes = () => {
        const done = Object.values(loadedBytes).reduce((sum, v) => sum + (v ?? 0), 0);
        const pct = Math.min(82, Math.floor((done / totalBytes) * 82));
        this.callbacks.onProgress?.(pct, 'Streaming Ether assets');
      };

      const loadAsset = async (key: AssetKey) => {
        const entry = ASSET_MANIFEST[key];
        loadedBytes[key] = 0;
        const gltf = await gltfLoader.loadAsync(entry.url, (ev) => {
          loadedBytes[key] = Math.min(ev.loaded || 0, entry.bytes);
          reportBytes();
        });
        loadedBytes[key] = entry.bytes;
        reportBytes();
        return gltf;
      };

      const textureUrls = new Set<string>();
      const overlayUrls = new Set<string>();
      for (const list of Object.values(manifest.effects)) {
        for (const item of list) textureUrls.add(normalizeAssetPath(item.texture));
      }
      for (const list of Object.values(manifest.overlays)) {
        for (const item of list) {
          const norm = normalizeAssetPath(item.texture);
          textureUrls.add(norm);
          overlayUrls.add(norm);
        }
      }

      const loadTextures = Promise.all(
        [...textureUrls].map(async (url) => {
          const tex = await textureLoader.loadAsync(url);
          tex.colorSpace = THREE.SRGBColorSpace;
          tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
          tex.anisotropy = maxAniso;
          this.effectTextures.set(url, tex);
          if (overlayUrls.has(url)) this.flowingTextures.add(tex);
        }),
      );

      const [gPlatform, gCora, gWings, gStaff, gIsis, gPaimon, gHecate, gInanna] = await Promise.all([
        loadAsset('platform'),
        loadAsset('cora'),
        loadAsset('wings'),
        loadAsset('staff'),
        loadAsset('isis'),
        loadAsset('paimon'),
        loadAsset('hecate'),
        loadAsset('inanna'),
        loadTextures,
      ]);

      if (this.disposed) {
        [gPlatform, gCora, gWings, gStaff, gIsis, gPaimon, gHecate, gInanna].forEach((gltf) =>
          disposeObject3D(gltf.scene),
        );
        this.effectTextures.forEach((t) => t.dispose());
        this.effectTextures.clear();
        this.flowingTextures.clear();
        return;
      }
      this.callbacks.onProgress?.(85, 'Restoring the Ether fortress');

      // 1. Platform01 (155 static batches + 19 animated shelves)
      const platform = gPlatform.scene;
      platform.scale.setScalar(STAGE_CONFIG.worldScale);
      conditionModel(platform, SURFACE_PRESETS.world, { cast: false, receive: true, maxAnisotropy: maxAniso });
      platform.traverse((o) => {
        if ((o as THREE.Mesh).isMesh) {
          o.updateMatrix();
          o.matrixAutoUpdate = false;
        }
      });
      this.scene.add(platform);
      this.platform = platform;
      this.batchEtherTerrain(platform, gPlatform.animations || []);

      if (gPlatform.animations?.length) {
        this.mixer = new THREE.AnimationMixer(platform);
        gPlatform.animations.forEach((clip) => {
          const action = this.mixer!.clipAction(clip);
          action.setLoop(THREE.LoopPingPong, Infinity);
          action.timeScale = 0.25;
          action.play();
        });
      }

      platform.updateMatrixWorld(true);
      this.heroY = this.resolveDeckHeight(STAGE_CONFIG.heroSpot.x, STAGE_CONFIG.heroSpot.z);
      this.anchor.set(STAGE_CONFIG.heroSpot.x, this.heroY, STAGE_CONFIG.heroSpot.z);

      // 2. Cora Grazier + Authentic RF Two-Handed Staff Stance + Dimensional Wings + Belcor Relic 138
      this.callbacks.onProgress?.(88, 'Fitting the Dimensional armour set');
      const cora = gCora.scene;
      conditionModel(cora, SURFACE_PRESETS.armour, { cast: true, receive: true, cull: false, maxAnisotropy: maxAniso });
      this.animusUnit =
        this.heights.cora / Math.max(measureObject(cora).getSize(new THREE.Vector3()).y, 0.001);
      fitToHeight(cora, this.heights.cora);
      standOnOrigin(cora);

      const coraSpot = this.anchor.clone().add(STAGE_CONFIG.coraPadOffset);
      this.coraPadY = this.resolveDeckHeight(coraSpot.x, coraSpot.z);
      coraSpot.y = this.coraPadY;

      const coraGroup = new THREE.Group();
      coraGroup.position.copy(coraSpot);
      coraGroup.rotation.y = STAGE_CONFIG.heroFacing;
      coraGroup.add(cora);
      coraGroup.add(createContactShadow(0.76));

      const coraSeal = new THREE.Mesh(
        new THREE.PlaneGeometry(1.72, 1.72),
        new THREE.MeshBasicMaterial({
          map: this.runeTexture,
          color: 0xd8b065,
          transparent: true,
          opacity: 0.24,
          blending: THREE.AdditiveBlending,
          depthWrite: false,
          side: THREE.DoubleSide,
          toneMapped: true,
        }),
      );
      coraSeal.rotation.x = -Math.PI / 2;
      coraSeal.position.y = 0.019;
      coraGroup.add(coraSeal);
      this.coraSeal = coraSeal;

      this.scene.add(coraGroup);
      this.coraGroup = coraGroup;

      if (gCora.animations?.length) {
        this.coraMixer = new THREE.AnimationMixer(cora);
        const standClip =
          gCora.animations.find((c) => c.name === 'StaffStand') ?? gCora.animations[0] ?? null;
        const castClip = gCora.animations.find((c) => c.name === 'SummonCast') ?? null;
        if (standClip) {
          const standAction = this.coraMixer.clipAction(standClip);
          standAction.setLoop(THREE.LoopRepeat, Infinity);
          standAction.timeScale = 0.88;
          standAction.play();
          this.coraActions.stand = standAction;
        }
        if (castClip) {
          const castAction = this.coraMixer.clipAction(castClip);
          castAction.setLoop(THREE.LoopOnce, 1);
          castAction.clampWhenFinished = true;
          castAction.timeScale = 0.92;
          this.coraActions.cast = castAction;
        }
        this.coraMixer.update(0);
      } else {
        this.coraRig = new IdleRig(cora, { breath: 1.0, sway: 1.0, wind: 1.0, flap: 0, armLife: 1.0 });
      }

      this.coraHeadBones = {
        neck: findBone(cora, 'Bip01 Neck'),
        head: findBone(cora, 'Bip01 Head'),
      };

      const rightHand = findBone(cora, 'Bip01 R Hand');
      const leftHand = findBone(cora, 'Bip01 L Hand');
      if (rightHand && leftHand) {
        this.coraHands = {
          right: rightHand,
          left: leftHand,
          rightFinger: findBone(cora, 'Bip01 R Finger1') ?? findBone(cora, 'Bip01 R Finger0'),
          leftFinger: findBone(cora, 'Bip01 L Finger1') ?? findBone(cora, 'Bip01 L Finger0'),
        };
      }

      const wings = gWings.scene;
      conditionModel(wings, SURFACE_PRESETS.armour, { cast: true, receive: false, cull: false, maxAnisotropy: maxAniso });
      const wingBox = measureObject(wings);
      const wingSpan = Math.max(wingBox.max.y - wingBox.min.y, 0.001);
      wings.scale.multiplyScalar(1.04 / wingSpan);
      const wingCentre = measureObject(wings).getCenter(new THREE.Vector3());
      wings.position.sub(wingCentre);
      const wingHolder = new THREE.Group();
      wingHolder.position.copy(STAGE_CONFIG.wingMount);
      wingHolder.add(wings);
      coraGroup.add(wingHolder);
      coraGroup.updateMatrixWorld(true);
      const spine1 = findBone(cora, 'Bip01 Spine1');
      if (spine1) {
        spine1.attach(wingHolder);
      }
      this.wingsHolder = wingHolder;

      if (gWings.animations?.length) {
        this.wingsMixer = new THREE.AnimationMixer(wings);
        const wingClip = gWings.animations[0];
        if (wingClip) {
          const wingAction = this.wingsMixer.clipAction(wingClip);
          wingAction.setLoop(THREE.LoopRepeat, Infinity);
          wingAction.timeScale = 0.72;
          wingAction.play();
          this.wingsMixer.update(0);
        }
      }

      const staff = gStaff.scene;
      conditionModel(staff, SURFACE_PRESETS.relic, { cast: true, receive: false, cull: false, maxAnisotropy: maxAniso });
      staff.rotation.x = Math.PI / 2;
      const sBox = measureObject(staff);
      const sLen = Math.max(sBox.max.y - sBox.min.y, 0.001);
      const targetStaffLen = 2.06;
      staff.scale.multiplyScalar(targetStaffLen / sLen);
      standOnOrigin(staff);
      // Anchor (0, 0, 0) in staffHolder at the Right-Hand lower shaft grip (~0.56m above pommel),
      // so +Y runs straight through the Left-Hand upper shaft grip up to the crescent crown.
      const rHandGripOffset = 0.56;
      staff.position.y -= rHandGripOffset;

      const staffHolder = new THREE.Group();
      coraGroup.add(staffHolder);
      staffHolder.add(staff);
      this.staffState = { holder: staffHolder, model: staff, baseY: staff.position.y };

      const auraGroup = new THREE.Group();
      const staffCrownLocalY = targetStaffLen - 0.2;
      (
        [
          [0.24, 0xffe6b0, 1],
          [0.33, 0x9fd4f2, -0.7],
        ] as const
      ).forEach(([r, col, dir]) => {
        const ring = new THREE.Mesh(
          new THREE.TorusGeometry(r, 0.0068, 8, 64),
          new THREE.MeshBasicMaterial({
            color: col,
            transparent: true,
            opacity: 0.78,
            blending: THREE.AdditiveBlending,
            depthWrite: false,
            toneMapped: true,
            fog: false,
          }),
        );
        ring.rotation.x = Math.PI / 2;
        ring.userData.dir = dir;
        auraGroup.add(ring);
      });
      const crescent = new THREE.PointLight(0xffd9a0, 2.2, 2.8, 2);
      auraGroup.add(crescent);
      auraGroup.position.set(0, staffCrownLocalY - rHandGripOffset, 0);
      staffHolder.add(auraGroup);
      this.staffAura = { group: auraGroup, light: crescent };

      this.setupBelcorRelic(staffHolder, staff);
      this.syncTwoHandedStaffGrip(0);

      // 3. Four Grade Ani spirits (grounded inside the 3.215m octagonal summoning pad + real RF .ANI clips)
      this.callbacks.onProgress?.(91, 'Binding Animus contracts');
      const gltfSources: Record<AnimusKey, { scene: THREE.Group; animations: THREE.AnimationClip[] }> = {
        isis: gIsis,
        paimon: gPaimon,
        hecate: gHecate,
        inanna: gInanna,
      };

      for (const key of ANIMUS_KEYS) {
        const def = ANIMUS_REGISTRY[key];
        const gltfEntry = gltfSources[key];
        const model = gltfEntry.scene;
        conditionModel(model, SURFACE_PRESETS.spirit, { cast: true, receive: true, cull: false, maxAnisotropy: maxAniso });
        reseatRig(model, key);
        const clientRate = manifest.scaleRates[key]['81'];
        const clientUnit = (this.animusUnit * clientRate) / 100;
        if (key === 'inanna') {
          // Calibrated 1.82 m covenant presence beside Cora so her hood, wings, and restorative aura read crisply
          const rawH = Math.max(measureObject(model).getSize(new THREE.Vector3()).y, 0.001);
          const calibratedUnit = 1.82 / rawH;
          model.scale.multiplyScalar(calibratedUnit);
          model.userData.clientUnit = calibratedUnit;
        } else {
          model.scale.multiplyScalar(clientUnit);
          model.userData.clientUnit = clientUnit;
        }
        model.userData.scaleRate = clientRate;
        this.heights[key] = measureObject(model).getSize(new THREE.Vector3()).y;

        const replacedMaterials = new Set<THREE.Material>();
        model.traverse((obj) => {
          const mesh = obj as THREE.Mesh;
          if (!mesh.isMesh) return;
          const overlay = manifest.overlays[key].find(
            (p) => p.mesh && p.mesh.toUpperCase() === mesh.name.toUpperCase(),
          );
          if (!overlay) return;
          const overlayTex = this.effectTextures.get(normalizeAssetPath(overlay.texture)) ?? null;
          const applyFlow = (mat: THREE.Material) => {
            replacedMaterials.add(mat);
            const copy = mat.clone() as THREE.MeshStandardMaterial;
            if (copy.emissive) {
              copy.emissiveMap = overlayTex;
              copy.emissive.setHex(0xffffff);
              copy.emissiveIntensity = 1.05;
            }
            return copy;
          };
          mesh.material = Array.isArray(mesh.material)
            ? mesh.material.map(applyFlow)
            : applyFlow(mesh.material);
        });
        if (replacedMaterials.size > 0) {
          const activeMats = new Set<THREE.Material>();
          model.traverse((obj) => {
            const m = (obj as THREE.Mesh).material;
            if (!m) return;
            if (Array.isArray(m)) m.forEach((entry) => activeMats.add(entry));
            else activeMats.add(m);
          });
          for (const mat of replacedMaterials) {
            if (!activeMats.has(mat)) {
              // Dispose only the cloned-away material instance; keep shared textures owned by active clones.
              mat.dispose();
            }
          }
        }

        standOnOrigin(model);

        const group = new THREE.Group();
        // Keep all 4 Animus squarely on the raised octagonal summoning pad (radius 3.215m), clear of all 8 pylons
        const padVec =
          key === 'paimon'
            ? new THREE.Vector3(1.38, 0, 0.52)
            : new THREE.Vector3(1.26, 0, 0.32);
        group.position.copy(this.anchor).add(
          padVec.applyAxisAngle(new THREE.Vector3(0, 1, 0), STAGE_CONFIG.heroFacing),
        );
        const groundY = this.resolveDeckHeight(group.position.x, group.position.z);
        group.position.y = groundY;
        group.rotation.y = STAGE_CONFIG.heroFacing + 0.1;
        group.add(model);
        group.visible = false;

        const shadow = createContactShadow(def.hover > 0.3 ? 1.0 : 1.05);
        (shadow.material as THREE.MeshBasicMaterial).opacity = def.hover > 0.3 ? 0.48 : 0.82;
        group.add(shadow);

        const rig = new IdleRig(model, {
          breath: key === 'paimon' ? 0.7 : 1.0,
          sway: key === 'paimon' ? 0.6 : 1.1,
          wind: key === 'inanna' ? 0.7 : 1.0,
          flap: key === 'isis' ? 0.18 : key === 'inanna' ? 1.1 : key === 'hecate' ? 0.9 : 0.55,
          flapSpeed: key === 'isis' || key === 'paimon' ? 0.55 : 1.0,
          armLife: key === 'paimon' ? 0.6 : 1.0,
        });

        let spiritMixer: THREE.AnimationMixer | null = null;
        let standAction: THREE.AnimationAction | null = null;
        let idleAction: THREE.AnimationAction | null = null;
        let recallAction: THREE.AnimationAction | null = null;
        if (gltfEntry.animations?.length) {
          spiritMixer = new THREE.AnimationMixer(model);
          const standClip = gltfEntry.animations.find((c) => c.name === 'Stand') ?? gltfEntry.animations[0] ?? null;
          const idleClip = gltfEntry.animations.find((c) => c.name === 'Idle') ?? null;
          const recallClip = gltfEntry.animations.find((c) => c.name === 'Recall') ?? null;
          if (standClip) {
            standAction = spiritMixer.clipAction(standClip);
            standAction.setLoop(THREE.LoopRepeat, Infinity);
            standAction.timeScale = key === 'paimon' ? 0.85 : 0.92;
            standAction.play();
          }
          if (idleClip) {
            idleAction = spiritMixer.clipAction(idleClip);
            idleAction.setLoop(THREE.LoopOnce, 1);
            idleAction.clampWhenFinished = true;
            idleAction.timeScale = 0.92;
          }
          if (recallClip) {
            recallAction = spiritMixer.clipAction(recallClip);
            recallAction.setLoop(THREE.LoopOnce, 1);
            recallAction.clampWhenFinished = true;
            recallAction.timeScale = 0.96;
          }
          spiritMixer.update(0);
        }

        const dissolve = makeDissolve(model, def.light);
        dissolve.uReveal.value = 0;

        const extras = this.buildSpiritExtras(key, def, model, manifest);
        group.add(extras.group);
        this.scene.add(group);

        this.spirits[key] = {
          group,
          model,
          groundY,
          shadow,
          rig,
          mixer: spiritMixer,
          actions: { stand: standAction, idle: idleAction, recall: recallAction },
          activeAction: standAction,
          recallFadeAt: 0,
          nextIdleAt: 8 + Math.random() * 6,
          idleEndAt: 0,
          dissolve,
          extras,
          def,
          state: 'out',
          tOut: 0,
          startReveal: 0,
        };
      }

      // 4. Pre-compile shaders & warm first frame
      this.callbacks.onProgress?.(95, 'Preparing light and atmosphere');
      await this.prepareEntrance();
      if (this.disposed) return;

      this.ready = true;
      this.callbacks.onProgress?.(100, 'Ether awaits');
      this.callbacks.onReady?.();

      // Start render loop
      this.clock.start();
      this.tick();
    } catch (err) {
      if (this.disposed) return;
      const error = err instanceof Error ? err : new Error('Failed to initialize Ether of Heaven');
      this.callbacks.onError?.(error);
    }
  }

  private syncTwoHandedStaffGrip(dt = 0): void {
    if (!this.coraGroup || !this.staffState || !this.coraHands) return;
    this.coraGroup.updateWorldMatrix(true, true);

    _staffRight.setFromMatrixPosition(this.coraHands.right.matrixWorld);
    _staffLeft.setFromMatrixPosition(this.coraHands.left.matrixWorld);

    if (this.coraHands.rightFinger) {
      _staffFinger.setFromMatrixPosition(this.coraHands.rightFinger.matrixWorld);
      _staffRight.lerp(_staffFinger, 0.38);
    }
    if (this.coraHands.leftFinger) {
      _staffFinger.setFromMatrixPosition(this.coraHands.leftFinger.matrixWorld);
      _staffLeft.lerp(_staffFinger, 0.38);
    }

    // Convert both palm centers into coraGroup local space so staffHolder locks seamlessly to both hands
    this.coraGroup.worldToLocal(_staffRight);
    this.coraGroup.worldToLocal(_staffLeft);

    _staffYAxis.subVectors(_staffLeft, _staffRight);
    if (_staffYAxis.lengthSq() < 1e-6) return;
    _staffYAxis.normalize();

    // Defensive guard: if hands are ever nearly horizontal (e.g. bind A-pose fallback), hold upright instead of across waist
    if (Math.abs(_staffYAxis.y) < 0.25) {
      _staffYAxis.set(0.08, 0.99, -0.06).normalize();
    }

    // Orient crescent blade forward (-Z in coraGroup local space) without roll twist
    _staffXAxis.crossVectors(_staffYAxis, _STAFF_FWD_LOCAL);
    if (_staffXAxis.lengthSq() < 1e-5) {
      _staffXAxis.set(1, 0, 0);
    } else {
      _staffXAxis.normalize();
    }
    _staffZAxis.crossVectors(_staffXAxis, _staffYAxis).normalize();
    _staffBasis.makeBasis(_staffXAxis, _staffYAxis, _staffZAxis);
    _staffTargetQuat.setFromRotationMatrix(_staffBasis);

    if (!this.staffGripBound || dt <= 0) {
      this.staffSmoothedPos.copy(_staffRight);
      this.staffSmoothedQuat.copy(_staffTargetQuat);
      this.staffGripBound = true;
    } else {
      // Frame-rate-independent micro-spring (lambda = 42) eliminates micro-jitter during StaffStand <-> SummonCast
      const alpha = 1 - Math.exp(-42 * dt);
      this.staffSmoothedPos.lerp(_staffRight, alpha);
      this.staffSmoothedQuat.slerp(_staffTargetQuat, alpha);
    }

    this.staffState.holder.position.copy(this.staffSmoothedPos);
    this.staffState.holder.quaternion.copy(this.staffSmoothedQuat);
  }

  private setupBelcorRelic(staffHolder: THREE.Group, staff: THREE.Object3D): void {
    const box = localBox(staffHolder);
    const span = Math.max(box.max.y - box.min.y, 0.001);

    staffHolder.updateWorldMatrix(true, true);
    const toHolder = new THREE.Matrix4().copy(staffHolder.matrixWorld).invert();
    let shaftBox: THREE.Box3 | null = null;
    let bestSlenderness = -Infinity;

    staff.traverse((o) => {
      const mesh = o as THREE.Mesh;
      if (!mesh.geometry || !mesh.name) return;
      if (!mesh.geometry.boundingBox) mesh.geometry.computeBoundingBox();
      const b = mesh.geometry.boundingBox
        ?.clone()
        .applyMatrix4(new THREE.Matrix4().multiplyMatrices(toHolder, mesh.matrixWorld));
      if (!b) return;
      const sz = b.getSize(new THREE.Vector3());
      const slenderness = sz.y / Math.max(sz.x + sz.z, 1e-4);
      if (slenderness > bestSlenderness) {
        bestSlenderness = slenderness;
        shaftBox = b;
      }
    });

    const shaft = shaftBox ?? box;
    const axisX = (shaft.min.x + shaft.max.x) / 2;
    const axisZ = (shaft.min.z + shaft.max.z) / 2;
    const shaftR = Math.max(
      (shaft.max.x - shaft.min.x + (shaft.max.z - shaft.min.z)) * 0.25,
      0.022,
    );

    const relic = new THREE.Group();
    staffHolder.add(relic);

    const c = document.createElement('canvas');
    c.width = c.height = 128;
    const g = c.getContext('2d');
    if (g) {
      const rad = g.createRadialGradient(64, 64, 0, 64, 64, 64);
      rad.addColorStop(0.0, 'rgba(255,248,230,1)');
      rad.addColorStop(0.18, 'rgba(255,214,140,0.85)');
      rad.addColorStop(0.45, 'rgba(224,138,74,0.34)');
      rad.addColorStop(1.0, 'rgba(180,90,40,0)');
      g.fillStyle = rad;
      g.fillRect(0, 0, 128, 128);
    }
    const flareTex = new THREE.CanvasTexture(c);
    flareTex.colorSpace = THREE.SRGBColorSpace;

    const crownY = box.max.y - span * 0.115;
    const flare = new THREE.Sprite(
      new THREE.SpriteMaterial({
        map: flareTex,
        color: 0xffffff,
        transparent: true,
        opacity: 0.9,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        toneMapped: false,
        fog: false,
      }),
    );
    flare.position.set(axisX, crownY, axisZ);
    flare.scale.setScalar(span * 0.3);
    relic.add(flare);

    const core = flare.clone();
    core.material = flare.material.clone();
    core.material.color.setHex(0xfff0d2);
    core.scale.setScalar(span * 0.125);
    relic.add(core);

    const emberLight = new THREE.PointLight(0xffb267, 2.2, 2.4, 2);
    emberLight.position.copy(flare.position);
    relic.add(emberLight);

    const ARCS = 3;
    const SEG = 30;
    const y0 = shaft.min.y + (shaft.max.y - shaft.min.y) * 0.04;
    const y1 = shaft.max.y - (shaft.max.y - shaft.min.y) * 0.03;
    const ySpan = y1 - y0;
    const arcs: THREE.Line<THREE.BufferGeometry, THREE.LineBasicMaterial>[] = [];
    const staticSphereCenter = new THREE.Vector3(axisX, (y0 + y1) * 0.5, axisZ);
    const staticSphereRadius = Math.abs(ySpan) * 0.65 + shaftR * 3.0;

    for (let a = 0; a < ARCS; a++) {
      const geo = new THREE.BufferGeometry();
      geo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(SEG * 3), 3));
      // Pre-sized static boundingSphere so plasma updates never trigger per-frame computeBoundingSphere()
      geo.boundingSphere = new THREE.Sphere(staticSphereCenter.clone(), staticSphereRadius);
      const line = new THREE.Line(
        geo,
        new THREE.LineBasicMaterial({
          color: a === 0 ? 0xdfe9ff : 0xa9c8ff,
          transparent: true,
          opacity: 0.75,
          blending: THREE.AdditiveBlending,
          depthWrite: false,
          toneMapped: false,
          fog: false,
        }),
      );
      line.frustumCulled = false;
      relic.add(line);
      arcs.push(line);
    }

    this.relicUpdater = (time: number) => {
      const burn = 0.72 + 0.28 * Math.sin(time * 1.9) + 0.1 * Math.sin(time * 7.3 + 1.1);
      flare.material.opacity = 0.55 + burn * 0.32;
      flare.scale.setScalar(span * (0.27 + burn * 0.06));
      core.scale.setScalar(span * (0.11 + burn * 0.035));
      emberLight.intensity = 1.5 + burn * 1.9;

      // Continuous 60-144Hz multi-frequency harmonic plasma filaments (zero random stepping, zero GC)
      for (let a = 0; a < ARCS; a++) {
        const line = arcs[a]!;
        const pos = line.geometry.attributes.position as THREE.BufferAttribute;
        const arr = pos.array as Float32Array;
        const phase = time * (4.2 + a * 1.15) + a * 2.0943951;
        const pulse =
          0.52 +
          0.3 * Math.sin(time * (3.1 + a * 0.9) + a * 1.7) +
          0.18 * Math.sin(time * (7.4 + a * 1.4) + a * 0.6);
        for (let i = 0; i < SEG; i++) {
          const u = i / (SEG - 1);
          const taper = Math.sin(u * Math.PI);
          const harmonic1 = Math.sin(u * 14.0 - time * (6.2 + a * 1.3) + a * 1.9);
          const harmonic2 = Math.cos(u * 23.0 + time * (9.5 - a * 1.1) + a * 3.1);
          const ang = phase + u * 8.4 + harmonic1 * 0.34 * taper;
          const r =
            shaftR *
            (0.62 + 0.82 * taper) *
            (0.84 + 0.22 * harmonic1 + 0.12 * harmonic2);
          const idx = i * 3;
          arr[idx] = axisX + Math.cos(ang) * r;
          arr[idx + 1] = y0 + ySpan * u;
          arr[idx + 2] = axisZ + Math.sin(ang) * r;
        }
        pos.needsUpdate = true;
        line.material.opacity = 0.28 + pulse * 0.52;
      }
    };
  }

  private async prepareEntrance(): Promise<void> {
    const saved: Array<[THREE.Object3D, boolean]> = [];
    this.scene.traverse((obj) => {
      if ((obj as THREE.Mesh).isMesh || (obj as THREE.Points).isPoints || (obj as THREE.Sprite).isSprite) {
        saved.push([obj, obj.frustumCulled]);
        obj.frustumCulled = false;
      }
    });

    for (const spirit of Object.values(this.spirits)) {
      if (!spirit) continue;
      spirit.group.visible = true;
      spirit.dissolve.uReveal.value = 1;
      spirit.extras.update(0, spirit);
    }

    this.summonGroup.visible = true;
    this.beamMat.uniforms.uPower!.value = 0.1;
    this.summonRibbonMat.uniforms.uPower!.value = 0.1;

    this.setCameraMode('hero', true);
    this.updateCamera(0, 0);
    this.scene.updateMatrixWorld(true);

    await this.renderer.compileAsync(this.scene, this.camera);
    if (this.disposed) return;

    this.renderer.shadowMap.needsUpdate = true;
    this.composer.render();

    if (this.shaderFailure) throw this.shaderFailure;

    for (const [obj, cull] of saved) obj.frustumCulled = cull;
    for (const spirit of Object.values(this.spirits)) {
      if (!spirit) continue;
      spirit.group.visible = false;
      spirit.dissolve.uReveal.value = 0;
    }

    this.summonGroup.visible = false;
    this.beamMat.uniforms.uPower!.value = 0;
    this.summonRibbonMat.uniforms.uPower!.value = 0;
    this.setCameraMode('hero', true);
    this.updateCamera(0, 0);
    this.renderer.shadowMap.needsUpdate = true;
    this.composer.render();
  }

  public summon(key: AnimusKey | null): void {
    if (!this.ready || this.disposed) return;

    if (key === null) {
      if (!this.activeAnimus) return;
      const current = this.spirits[this.activeAnimus];
      if (current) {
        current.startReveal = current.dissolve.uReveal.value;
        current.state = 'leaving';
        current.tOut = 0;
      }
      this.activeAnimus = null;
      return;
    }

    const entry = this.spirits[key];
    if (!entry || this.activeAnimus === key) return;

    const previous = this.activeAnimus;
    const reframing = this.activeAnimus !== null;
    this.activeAnimus = key;
    if (this.cameraMode === 'hero') {
      this.setCameraMode('hero', !reframing);
    }

    for (const otherKey of ANIMUS_KEYS) {
      if (otherKey === key || otherKey === previous) continue;
      const other = this.spirits[otherKey];
      if (!other) continue;
      other.state = 'out';
      other.group.visible = false;
      other.dissolve.uReveal.value = 0;
    }

    if (previous && this.spirits[previous]) {
      const prev = this.spirits[previous]!;
      prev.startReveal = prev.dissolve.uReveal.value;
      prev.state = 'leaving';
      prev.tOut = 0;
    }

    _summonSpot.copy(entry.group.position);
    _summonSpot.y = entry.groundY;
    this.playSummonFX(_summonSpot, entry.def.light);

    // Channel Cora's authentic RF Force/Summon staff animation gently layered over StaffStand
    if (this.coraMixer && this.coraActions.cast && this.coraActions.stand && !this.reducedMotion) {
      const { cast, stand } = this.coraActions;
      if (this.coraCastTimer) clearTimeout(this.coraCastTimer);
      cast.enabled = true;
      stand.enabled = true;
      stand.setEffectiveWeight(1.0);
      if (!stand.isRunning()) {
        stand.setEffectiveTimeScale(0.88).play();
      }
      cast.reset().setEffectiveTimeScale(0.84).setEffectiveWeight(0.52).fadeIn(0.28).play();
      const castDurMs = Math.max(480, (cast.getClip().duration / 0.84 - 0.42) * 1000);
      this.coraCastTimer = setTimeout(() => {
        if (this.disposed || !this.coraActions.stand || !this.coraActions.cast) return;
        this.coraActions.stand.enabled = true;
        this.coraActions.stand.setEffectiveWeight(1.0);
        this.coraActions.cast.fadeOut(0.42);
      }, castDurMs);
    }

    // Play the incoming Animus's authentic RF Recall animation, crossfading smoothly into Stand
    if (entry.mixer && entry.actions.stand) {
      const { stand, recall, idle } = entry.actions;
      idle?.stop();
      if (recall && !this.reducedMotion) {
        stand.stop();
        recall.reset().setEffectiveTimeScale(0.96).setEffectiveWeight(1).play();
        entry.activeAction = recall;
        entry.recallFadeAt = this.elapsed + Math.max(0.35, recall.getClip().duration / 0.96 - 0.35);
      } else {
        recall?.stop();
        stand.reset().setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92).setEffectiveWeight(1).play();
        entry.activeAction = stand;
        entry.recallFadeAt = 0;
      }
      entry.nextIdleAt = this.elapsed + 8 + Math.random() * 6;
      entry.idleEndAt = 0;
    }

    if (!this.reducedMotion) {
      this.shake = Math.min(this.shake + 0.14, 0.85);
    }

    const nowMs = performance.now();
    if (this.lastSummonAudioKey !== key || nowMs - this.lastSummonAudioAt > 1500) {
      this.lastSummonAudioKey = key;
      this.lastSummonAudioAt = nowMs;
      this.audio?.playRiser(0.42);
      if (this.summonAudioTimer) clearTimeout(this.summonAudioTimer);
      this.summonAudioTimer = setTimeout(() => {
        this.audio?.playAnimusChord(key);
      }, 360);
    }

    entry.startReveal = entry.group.visible ? entry.dissolve.uReveal.value : 0;
    entry.state = 'arriving';
    entry.tOut = 0;
    entry.group.visible = true;
    entry.dissolve.uReveal.value = entry.startReveal;
    this.renderer.shadowMap.needsUpdate = true;
  }

  private playSummonFX(position: THREE.Vector3, colorHex: number): void {
    this.summonColor.setHex(colorHex);
    this.beamMat.uniforms.uColor!.value.copy(this.summonColor);
    this.summonRibbonMat.uniforms.uColor!.value.copy(this.summonColor);
    this.waveMat.uniforms.uColor!.value.copy(this.summonColor);
    this.moteMat.uniforms.uColor!.value.copy(this.summonColor);
    (this.embers.material.uniforms.uAccent!.value as THREE.Color).copy(this.summonColor).lerp(_WHITE_COLOR, 0.25);
    this.summonGroup.position.copy(position);
    this.summonGroup.visible = true;
    this.summonTime = 0;
    this.summonActive = true;
    this.summonLamp.color.copy(this.summonColor).lerp(_WHITE_COLOR, 0.45);
    this.summonLamp.position.set(position.x, position.y + 1.6, position.z);

    for (let i = 0; i < this.snowLayers.length; i++) {
      const mat = this.snowLayers[i]!.material as THREE.ShaderMaterial;
      (mat.uniforms.uVortexCenter!.value as THREE.Vector3).copy(position);
    }
  }

  private computeShotPose(
    mode: CameraMode,
    out: { pos: THREE.Vector3; look: THREE.Vector3; fov: number },
  ): void {
    const s = CAMERA_SHOTS[mode];
    out.pos.copy(this.anchor).add(s.offset);
    out.look.copy(this.anchor).add(s.look);

    const activeKey = this.activeAnimus ?? 'isis';
    const spirit = this.spirits[activeKey];
    const height = this.heights[activeKey];

    if (mode === 'hero' && spirit && height > 3.6) {
      // Frame tall Animus (Paimon / Hecate) with clean headroom below the 72px masthead at 1080p & 4K
      _shotOffset.set(0.32, height * 0.5, 0.08);
      out.look.copy(this.anchor).add(_shotOffset);
      if (this.camera.aspect < 0.85) {
        out.look.copy(spirit.group.position);
        out.look.y = this.anchor.y + height * 0.48;
      }
      const distance = Math.max(
        s.offset.length(),
        height * (this.camera.aspect < 0.85 ? 3.35 : 2.34),
      );
      // Aim straight through the open front-center pylon corridor with balanced pitch so wing tips stay well below masthead
      _shotDir.set(s.offset.x, s.offset.y * 1.16, s.offset.z).normalize();
      out.pos.copy(out.look).addScaledVector(_shotDir, distance);
      _shotRight.set(-_shotDir.z, 0, _shotDir.x).normalize();
      out.look.addScaledVector(_shotRight, this.camera.aspect < 0.85 ? 0 : height * 0.06);
    } else if (this.camera.aspect < 0.85 && mode === 'hero') {
      out.pos.copy(this.anchor).addScaledVector(s.offset, 1.22);
      _shotOffset.set(0.55, 1.48, 0.0);
      out.look.copy(this.anchor).add(_shotOffset);
    }

    out.fov = s.fov;
  }

  public setCameraMode(mode: CameraMode, instant = false): void {
    if (this.disposed) return;
    const isReframing = mode === this.cameraMode;
    this.camDur = isReframing ? 1.28 : 3.2;
    this.travelLift = isReframing ? 0.22 : 17.5;
    this.travelSweep = isReframing ? 0 : mode === 'aerial' ? 14 : -12;
    // Start from the un-orbited base pose so smooth expDecay on yaw/pitch/dolly never double-applies or snaps
    this.camFrom.pos.copy(this.liveBasePos);
    this.camFrom.look.copy(this.liveBaseLook);
    this.camFrom.fov = this.camera.fov;
    this.cameraMode = mode;
    this.audio?.setMode(mode);
    this.computeShotPose(mode, this.camTo);
    this.camBlend = instant || this.reducedMotion ? 1 : 0;

    if (instant || this.reducedMotion) {
      this.yaw = this.pitch = this.dolly = 0;
      this.yawT = this.pitchT = this.dollyT = 0;
      this.mouse.set(0, 0);
      this.mouseT.set(0, 0);
      this.liveBasePos.copy(this.camTo.pos);
      this.liveBaseLook.copy(this.camTo.look);
    } else if (isReframing) {
      // Smooth orbit decay on Animus reframing instead of snapping yaw/pitch/dolly to 0
      this.yawT = 0;
      this.pitchT = 0;
      this.dollyT *= 0.35;
    } else {
      this.yawT = 0;
      this.pitchT = 0;
      this.dollyT = 0;
    }

    if (!isReframing && mode === 'hero') {
      // Returning from Stratosphere to Summoner's Watch: immediately restore full crisp resolution
      this.adaptiveDprScale = 1.0;
      this.lastDprChangeAt = performance.now();
      this.emaFrameMs = 16.67;
      this.lastGovernorAdjust = performance.now();
      this.applyQualitySettings();
      this.sizeRenderPipeline();
    }

    if (instant) {
      this.camera.position.copy(this.camTo.pos);
      this.camera.fov = this.camTo.fov;
      this.camera.lookAt(this.camTo.look);
      this.liveLook.copy(this.camTo.look);
      this.camera.updateProjectionMatrix();
    }
  }

  private updateCamera(dt: number, time: number): void {
    const s = CAMERA_SHOTS[this.cameraMode];
    if (this.camBlend < 1) {
      this.camBlend = Math.min(this.camBlend + dt / this.camDur, 1);
    }
    // Cinema-grade C2-continuous quintic smoothstep for zero jerk at departure and landing
    const e = quinticSmoothstep(this.camBlend);

    this.computeShotPose(this.cameraMode, this.camTo);
    _camPos.copy(this.camFrom.pos).lerp(this.camTo.pos, e);
    const arcEnv = Math.sin(Math.PI * e);
    _camPos.y += arcEnv * this.travelLift;
    if (Math.abs(this.travelSweep) > 0.001) {
      _camPos.x += arcEnv * this.travelSweep;
    }
    _camLook.copy(this.camFrom.look).lerp(this.camTo.look, e);
    this.liveBasePos.copy(_camPos);
    this.liveBaseLook.copy(_camLook);
    const fov = THREE.MathUtils.lerp(this.camFrom.fov, this.camTo.fov, e);

    // Subtle anticipation pullback -> controlled settle during Animus summon choreography (zero snapping)
    let summonDollyOffset = 0;
    if (this.summonActive && !this.reducedMotion && this.cameraMode === 'hero') {
      const p = THREE.MathUtils.clamp(this.summonTime / this.summonDur, 0, 1);
      summonDollyOffset =
        Math.sin(p * Math.PI) * 0.042 - Math.sin(Math.min(p * 2.2, 1) * Math.PI) * 0.022;
    }

    // Frame-rate-independent exponential spring damping (identical feel across 60Hz, 120Hz, 144Hz)
    this.yaw = expDecay(this.yaw, this.yawT, 5.2, dt);
    this.pitch = expDecay(this.pitch, this.pitchT, 5.2, dt);
    this.dolly = expDecay(this.dolly, this.dollyT, 4.4, dt);

    _camRel.copy(_camPos).sub(_camLook);
    _camSph.setFromVector3(_camRel);
    _camSph.theta += this.yaw;
    _camSph.phi = THREE.MathUtils.clamp(_camSph.phi - this.pitch, 0.12, Math.PI * 0.86);
    _camSph.radius *= 1 + this.dolly + summonDollyOffset;
    _camRel.setFromSpherical(_camSph);
    _camFinalPos.copy(_camLook).add(_camRel);

    const br = this.reducedMotion ? 0 : s.parallax * e;
    _camFinalPos.x += Math.sin(time * 0.237) * 0.09 * br;
    _camFinalPos.y += Math.sin(time * 0.191 + 1.7) * 0.07 * br;
    _camFinalPos.z += Math.sin(time * 0.163 + 3.1) * 0.08 * br;

    this.mouse.x = expDecay(this.mouse.x, this.mouseT.x, 3.4, dt);
    this.mouse.y = expDecay(this.mouse.y, this.mouseT.y, 3.4, dt);
    _camFinalPos.x += this.mouse.x * 0.3 * br;
    _camFinalPos.y += -this.mouse.y * 0.22 * br;
    _camLook.x += this.mouse.x * 0.07 * br;
    _camLook.y += -this.mouse.y * 0.05 * br;

    if (this.shake > 0.0005) {
      const m = this.shake * this.shake * 0.42;
      _camFinalPos.x += (Math.random() - 0.5) * m;
      _camFinalPos.y += (Math.random() - 0.5) * m;
      _camFinalPos.z += (Math.random() - 0.5) * m;
      this.shake *= Math.pow(0.0007, dt);
    } else {
      this.shake = 0;
    }

    this.camera.position.copy(_camFinalPos);
    this.camera.lookAt(_camLook);
    this.liveLook.copy(_camLook);

    const targetFov = fov - this.shake * 3.2;
    if (Math.abs(this.camera.fov - targetFov) > 0.002) {
      this.camera.fov = targetFov;
      this.camera.updateProjectionMatrix();
    }
    this.gradePass.uniforms.uShake!.value = this.shake;
  }

  private tick = (): void => {
    this.rafId = 0;
    if (this.disposed || this.contextLost) return;

    if (document.hidden) {
      this.rafId = requestAnimationFrame(this.tick);
      this.clock.getDelta();
      this.lastTickTime = 0;
      return;
    }

    // Background GPU Hibernation: once 1 clean static frame is painted for the header strip,
    // pause composer.render() and stop rAF loop completely (0% background GPU load).
    if (this.backgroundMode && this.bgStaticRendered) {
      this.clock.getDelta();
      this.lastTickTime = 0;
      return;
    }

    if (!this.backgroundMode) {
      this.rafId = requestAnimationFrame(this.tick);
    }

    const now = performance.now();

    if (this.backgroundMode) {
      this.lastRenderTime = now;
      this.lastTickTime = 0;
    } else {
      // Adaptive FPS Governor (target < 24ms; 0.7s warmup, 750ms cadence; ultra mode stays pinned at crisp 4K)
      if (this.elapsed > 0.7 && this.lastTickTime > 0) {
        const frameMs = THREE.MathUtils.clamp(now - this.lastTickTime, 4, 150);
        this.emaFrameMs = this.emaFrameMs * 0.84 + frameMs * 0.16;
        if (this.quality !== 'ultra' && now - this.lastGovernorAdjust > 750) {
          this.lastGovernorAdjust = now;
          let dirty = false;
          let levelIdx = 0;
          ADAPTIVE_DPR_LEVELS.forEach((level, i) => {
            if (
              Math.abs(level - this.adaptiveDprScale) <
              Math.abs(ADAPTIVE_DPR_LEVELS[levelIdx]! - this.adaptiveDprScale)
            ) {
              levelIdx = i;
            }
          });
          if (
            this.camBlend >= 1 &&
            this.emaFrameMs > 28 &&
            levelIdx < ADAPTIVE_DPR_LEVELS.length - 1 &&
            now - this.lastDprChangeAt >= 1500
          ) {
            this.adaptiveDprScale = ADAPTIVE_DPR_LEVELS[levelIdx + 1]!;
            this.lastDprChangeAt = now;
            dirty = true;
          } else if (
            this.emaFrameMs <= 18 &&
            levelIdx > 0 &&
            now - this.lastDprChangeAt >= 6000
          ) {
            this.adaptiveDprScale = ADAPTIVE_DPR_LEVELS[levelIdx - 1]!;
            this.lastDprChangeAt = now;
            dirty = true;
          }
          const wantBloom =
            this.quality !== 'mobile' &&
            !(this.quality === 'auto' && window.innerWidth < 768) &&
            this.emaFrameMs <= 24;
          if (this.bloomPass.enabled !== wantBloom) {
            this.bloomPass.enabled = wantBloom;
          }
          if (dirty) {
            this.applyQualitySettings();
            this.sizeRenderPipeline();
          }
        }
      }
      this.lastTickTime = now;
    }

    const dt = Math.min(this.clock.getDelta(), 0.05);
    this.elapsed += dt;
    const t = this.elapsed;
    const animTime = this.reducedMotion ? 0 : t;

    // Adaptive shadow pacing: 20Hz ultra / 15Hz auto during motion, 6-10Hz during calm idle
    const isMotionActive =
      this.summonActive ||
      this.dragging ||
      this.camBlend < 1 ||
      Math.abs(this.yawT - this.yaw) > 0.002 ||
      Math.abs(this.pitchT - this.pitch) > 0.002 ||
      Math.abs(this.dollyT - this.dolly) > 0.002;
    const shadowInterval =
      this.quality === 'ultra'
        ? isMotionActive
          ? 1 / 24
          : 1 / 10
        : isMotionActive
          ? 1 / 15
          : 1 / 6;
    if (this.renderer.shadowMap.enabled && (this.shadowUpdatedAt < 0 || t - this.shadowUpdatedAt >= shadowInterval)) {
      this.renderer.shadowMap.needsUpdate = true;
      this.shadowUpdatedAt = t;
    }

    if (this.mixer && !this.reducedMotion) this.mixer.update(dt);

    if (this.coraGroup) {
      if (this.coraMixer) {
        if (!this.reducedMotion) {
          this.coraMixer.update(dt);
        }
      } else if (this.coraRig) {
        this.coraRig.update(animTime);
      }

      if (this.wingsMixer && !this.reducedMotion) {
        this.wingsMixer.update(dt);
      }

      // Subtle frame-rate-independent spring-damped cursor glance on Cora's head
      const targetYaw = this.dragging || this.reducedMotion ? 0 : this.mouse.x * 0.09;
      const targetPitch = this.dragging || this.reducedMotion ? 0 : -this.mouse.y * 0.055;
      this.coraLookYaw = expDecay(this.coraLookYaw, targetYaw, 6.2, dt);
      this.coraLookPitch = expDecay(this.coraLookPitch, targetPitch, 6.2, dt);
      if (this.coraHeadBones.head && (Math.abs(this.coraLookYaw) > 0.0005 || Math.abs(this.coraLookPitch) > 0.0005)) {
        _glanceEuler.set(this.coraLookPitch, 0, this.coraLookYaw, 'XYZ');
        _glanceQuat.setFromEuler(_glanceEuler);
        this.coraHeadBones.head.quaternion.multiply(_glanceQuat);
      }

      this.coraGroup.position.y = this.coraPadY;
      this.coraGroup.rotation.y = STAGE_CONFIG.heroFacing + Math.sin(animTime * 0.22) * 0.016;

      if (this.coraSeal) {
        this.coraSeal.rotation.z = this.reducedMotion ? 0 : -t * 0.11;
        (this.coraSeal.material as THREE.MeshBasicMaterial).opacity =
          0.2 + Math.sin(animTime * 1.1) * 0.04;
      }

      this.syncTwoHandedStaffGrip(dt);
      this.relicUpdater?.(animTime);

      if (this.staffAura) {
        const pulse = 0.6 + Math.abs(Math.sin(animTime * 1.25)) * 0.6;
        this.staffAura.light.intensity = 1.5 + pulse * 1.4;
        const auraChildren = this.staffAura.group.children;
        for (let i = 0; i < auraChildren.length; i++) {
          const mesh = auraChildren[i] as THREE.Mesh;
          if (!mesh.isMesh) continue;
          mesh.rotation.z += (this.reducedMotion ? 0 : dt) * 0.9 * (mesh.userData.dir as number);
          mesh.rotation.x = Math.PI / 2 + Math.sin(animTime * 0.8) * 0.22;
          (mesh.material as THREE.MeshBasicMaterial).opacity = 0.45 + pulse * 0.42;
        }
      }

      this.heroLamp.position.set(
        this.coraGroup.position.x - 0.6,
        this.coraGroup.position.y + 1.55,
        this.coraGroup.position.z - 1.1,
      );
      this.keyLight.target.position.copy(this.anchor);
      this.keyLight.position.copy(this.anchor).add(_KEY_LIGHT_OFFSET);
      this.frontFill.target.position.copy(this.coraGroup.position).add(_FRONT_FILL_TARGET_OFFSET);
      this.frontFill.position.copy(this.coraGroup.position).add(_FRONT_FILL_POS_OFFSET);
    }

    for (let kIdx = 0; kIdx < ANIMUS_KEYS.length; kIdx++) {
      const key = ANIMUS_KEYS[kIdx]!;
      const s = this.spirits[key];
      if (!s || !s.group.visible) continue;
      const def = s.def;

      if (s.mixer) {
        if (!this.reducedMotion) {
          s.mixer.update(dt);
          const { stand, idle, recall } = s.actions;
          if (recall && s.activeAction === recall && stand && s.recallFadeAt > 0 && t >= s.recallFadeAt) {
            stand.reset().setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92).setEffectiveWeight(1).play();
            recall.crossFadeTo(stand, 0.35, false);
            s.activeAction = stand;
            s.recallFadeAt = 0;
          } else if (s.state === 'in' && stand && idle) {
            if (s.activeAction === stand && t >= s.nextIdleAt) {
              idle.reset().setEffectiveTimeScale(0.92).setEffectiveWeight(1).play();
              stand.crossFadeTo(idle, 0.38, false);
              s.activeAction = idle;
              s.idleEndAt = t + Math.max(0.5, idle.getClip().duration / 0.92 - 0.38);
            } else if (s.activeAction === idle && s.idleEndAt > 0 && t >= s.idleEndAt) {
              stand.reset().setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92).setEffectiveWeight(1).play();
              idle.crossFadeTo(stand, 0.38, false);
              s.activeAction = stand;
              s.idleEndAt = 0;
              s.nextIdleAt = t + 9 + Math.random() * 7;
            }
          }
        }
      } else {
        s.rig.update(animTime * (key === 'paimon' ? 0.75 : 1.0));
      }

      s.group.position.y =
        s.groundY + def.hover + Math.sin(animTime * def.hoverSpeed + 1.4) * def.hoverAmp;
      s.group.rotation.y = STAGE_CONFIG.heroFacing + 0.1 + Math.sin(animTime * 0.26) * 0.022;
      if (def.hover > 0.3) s.group.rotation.z = Math.sin(animTime * 0.47) * 0.014;

      s.shadow.position.y = s.groundY - s.group.position.y + 0.018;
      s.dissolve.uDisLo.value = s.group.position.y;
      s.dissolve.uDisHi.value = s.group.position.y + this.heights[key];

      if (key === this.activeAnimus) {
        this.spiritRim.color.setHex(def.light).lerp(_WHITE_COLOR, 0.35);
        this.spiritRim.intensity = 1.1;
        this.spiritRim.target.position.copy(s.group.position);
        this.spiritRim.position.copy(s.group.position).add(_SPIRIT_RIM_OFFSET);
      }

      if (s.state === 'arriving') {
        s.tOut += dt;
        const k = Math.min(s.tOut / 0.85, 1);
        const e = quinticSmoothstep(k);
        s.dissolve.uReveal.value = s.startReveal + (1 - s.startReveal) * e;
        s.dissolve.uDisGlow.value = 1 - e * 0.85;
        if (k >= 1) s.state = 'in';
      } else if (s.state === 'leaving') {
        s.tOut += dt;
        const k = Math.min(s.tOut / 0.42, 1);
        const e = quinticSmoothstep(k);
        s.dissolve.uReveal.value = s.startReveal * (1 - e);
        s.dissolve.uDisGlow.value = 0.4 + e * 0.6;
        if (k >= 1) {
          s.state = 'out';
          s.group.visible = false;
        }
      }
    }

    for (let kIdx = 0; kIdx < ANIMUS_KEYS.length; kIdx++) {
      const spirit = this.spirits[ANIMUS_KEYS[kIdx]!];
      if (spirit?.group.visible) spirit.extras.update(t, spirit);
    }

    for (const tex of this.flowingTextures) {
      tex.offset.y = this.reducedMotion ? 0 : -t * 0.07;
    }

    const gustWave = Math.max(0, Math.sin(animTime * 0.11) * 0.6 + Math.sin(animTime * 0.047 + 2.1) * 0.5);
    const vortexPulse =
      this.summonActive && !this.reducedMotion && this.summonTime < 1.8
        ? Math.sin((this.summonTime / 1.8) * Math.PI)
        : 0;
    for (let i = 0; i < this.snowLayers.length; i++) {
      const mat = this.snowLayers[i]!.material as THREE.ShaderMaterial;
      mat.uniforms.uTime!.value = animTime;
      (mat.uniforms.uCam!.value as THREE.Vector3).copy(this.camera.position);
      mat.uniforms.uGust!.value = gustWave;
      mat.uniforms.uVortex!.value = vortexPulse;
    }

    if (this.gusts.group.visible && !this.reducedMotion) {
      this.camera.getWorldDirection(_gustFwd);
      _gustRight.crossVectors(_gustFwd, this.camera.up).normalize();
      const sheets = this.gusts.sheets;
      for (let i = 0; i < sheets.length; i++) {
        const s = sheets[i]!;
        s.userData.t = (s.userData.t as number) + dt * (s.userData.speed as number);
        const k = (s.userData.t as number) % 1;
        s.position
          .copy(this.camera.position)
          .addScaledVector(_gustFwd, 9 + i * 2.5)
          .addScaledVector(_gustRight, (k - 0.5) * 46);
        s.position.y += ((s.userData.lane as number) - 0.5) * 11;
        s.material.opacity = Math.sin(k * Math.PI) * 0.055 * (0.35 + gustWave);
      }
    }

    if (!this.reducedMotion) {
      this.cloudDeck.tex.offset.x += dt * 0.0035;
      this.cloudDeck.tex.offset.y += dt * 0.0012;
    }
    this.cloudDeck.group.position.x = this.camera.position.x * 0.55;
    this.cloudDeck.group.position.z = this.camera.position.z * 0.55;

    this.haze.group.position.set(this.anchor.x, this.heroY, this.anchor.z);
    const hazePlanes = this.haze.planes;
    for (let i = 0; i < hazePlanes.length; i++) {
      const p = hazePlanes[i]!;
      if (!this.reducedMotion) {
        p.rotation.z += dt * (p.userData.spin as number);
      }
      (p.material as THREE.MeshBasicMaterial).opacity =
        0.3 + Math.sin(animTime * 0.33 + (p.userData.phase as number)) * 0.13;
    }

    if (this.lightShafts.group.visible) {
      this.lightShafts.group.position.set(this.anchor.x, this.heroY, this.anchor.z);
      for (let i = 0; i < this.lightShafts.materials.length; i++) {
        this.lightShafts.materials[i]!.uniforms.uTime!.value = animTime;
      }
    }

    if (this.embers.visible) {
      this.embers.position.set(this.anchor.x, this.heroY + 0.08, this.anchor.z);
      this.embers.material.uniforms.uTime!.value = animTime;
      this.embers.material.uniforms.uBoost!.value = vortexPulse;
    }

    if (this.summonActive) {
      this.summonTime += dt;
      const st = this.summonTime;
      const d = this.summonDur;
      const strike =
        st < 0.28
          ? Math.pow(st / 0.28, 0.45)
          : Math.pow(Math.max(0, 1 - (st - 0.28) / (d - 0.28)), 2.2);

      this.beamMat.uniforms.uTime!.value = t;
      this.beamMat.uniforms.uPower!.value = Math.max(strike, 0) * 0.72;
      const beamScale = 0.42 + Math.min(st / 0.22, 1) * 0.58;
      this.beamMesh.scale.set(beamScale, 1, beamScale);

      this.summonRibbonMat.uniforms.uTime!.value = t;
      this.summonRibbonMat.uniforms.uPower!.value = Math.max(strike, 0) * 0.85;
      const ribbonScale = 0.72 + Math.min(st / 0.45, 1) * 0.38;
      this.summonRibbonMesh.scale.set(ribbonScale, 1, ribbonScale);

      const sealIn = Math.min(st / 0.4, 1);
      const sealOut = 1 - Math.max(0, (st - (d - 0.75)) / 0.75);
      for (let i = 0; i < this.summonRings.length; i++) {
        const m = this.summonRings[i]!;
        m.rotation.z += dt * 0.52 * (m.userData.dir as number);
        const sc = 0.3 + Math.pow(sealIn, 0.6) * 0.7 + Math.sin(t * 1.9 + i) * 0.012;
        m.scale.setScalar(sc);
        const mat = m.material as THREE.MeshBasicMaterial;
        mat.opacity = Math.max(0, sealIn * sealOut) * (i === 0 ? 0.72 : 0.88);
        mat.color.copy(this.summonColor).lerp(_WHITE_COLOR, 0.42);
      }

      const wv = Math.min(Math.max((st - 0.22) / 0.78, 0), 1);
      this.waveMat.uniforms.uR!.value = wv;
      this.waveMat.uniforms.uA!.value = wv > 0 && wv < 1 ? Math.sin(wv * Math.PI) * 0.78 : 0;
      this.moteMat.uniforms.uT!.value = Math.min(st / (d * 0.88), 1);
      this.summonLamp.intensity = Math.max(0, strike) * 6.8;

      if (st >= d) {
        this.summonActive = false;
        this.summonGroup.visible = false;
        this.summonLamp.intensity = 0;
        this.summonRibbonMat.uniforms.uPower!.value = 0;
      }
    }

    this.updateCamera(dt, t);
    this.gradePass.uniforms.uTime!.value = animTime;

    this.renderer.info.reset();
    this.composer.render();

    if (now - this.lastMetricsPublishAt >= 250 || this.backgroundMode) {
      this.lastMetricsPublishAt = now;
      const avgMs = Math.max(1, this.emaFrameMs);
      publishWebGLMetrics({
        engine: 'ether-stage',
        drawCalls: this.renderer.info.render.calls,
        triangles: this.renderer.info.render.triangles,
        geometries: this.renderer.info.memory.geometries,
        textures: this.renderer.info.memory.textures,
        fps: Math.round((1000 / avgMs) * 10) / 10,
        avgFrameMs: Math.round(avgMs * 100) / 100,
        quality: this.quality,
        dpr: Math.round(this.renderer.getPixelRatio() * 100) / 100,
        active: !this.backgroundMode && !this.contextLost,
        updatedAt: now,
      });
    }

    if (this.backgroundMode) {
      this.bgStaticRendered = true;
    }
  };

  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.ready = false;

    if (this.rafId) {
      cancelAnimationFrame(this.rafId);
      this.rafId = 0;
    }
    if (this.summonAudioTimer) {
      clearTimeout(this.summonAudioTimer);
      this.summonAudioTimer = null;
    }
    if (this.coraCastTimer) {
      clearTimeout(this.coraCastTimer);
      this.coraCastTimer = null;
    }
    if (this.contextLostTimer) {
      clearTimeout(this.contextLostTimer);
      this.contextLostTimer = null;
    }

    this.resizeObserver.disconnect();
    this.motionQuery.removeEventListener('change', this.onMotionChange);
    window.removeEventListener('pointermove', this.onWindowPointerMove);
    this.renderer.domElement.removeEventListener('pointerdown', this.onPointerDown);
    this.renderer.domElement.removeEventListener('pointerup', this.onPointerUp);
    this.renderer.domElement.removeEventListener('pointermove', this.onPointerMove);
    this.renderer.domElement.removeEventListener('wheel', this.onWheel);
    this.renderer.domElement.removeEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.removeEventListener('webglcontextrestored', this.onContextRestored);

    this.mixer?.stopAllAction();
    this.mixer = null;
    this.coraMixer?.stopAllAction();
    this.coraMixer = null;
    this.wingsMixer?.stopAllAction();
    this.wingsMixer = null;
    for (const s of Object.values(this.spirits)) {
      s?.mixer?.stopAllAction();
    }

    this.scene.environment = null;
    this.scene.background = null;
    disposeObject3D(this.scene);
    this.effectTextures.forEach((t) => t.dispose());
    this.effectTextures.clear();
    this.flowingTextures.clear();

    this.skyTexture.dispose();
    this.snowSprite.dispose();
    this.sparkSprite.dispose();
    this.runeTexture.dispose();
    this.envTarget?.dispose();
    this.envTarget = null;
    this.pmrem.dispose();

    this.renderPass.dispose();
    this.bloomPass.dispose();
    this.outputPass.dispose();
    this.gradePass.dispose();
    this.fxaaPass.dispose();
    this.composer.dispose();
    this.renderer.renderLists.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();

    clearWebGLMetrics('ether-stage');

    if (this.renderer.domElement.parentNode === this.container) {
      this.container.removeChild(this.renderer.domElement);
    }
  }
}
