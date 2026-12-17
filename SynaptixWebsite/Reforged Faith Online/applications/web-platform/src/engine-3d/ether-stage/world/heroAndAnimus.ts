import * as THREE from 'three';
import type { GLTF, GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';

import { IdleRig } from '../../shared/IdleRig';
import {
  applyThemeRimFresnel,
  conditionModel,
  createSoftContactShadow,
  disposeObject3D,
  findBone,
  fitToHeight,
  localBox,
  measureObject,
  standOnOrigin,
  SURFACE_PRESETS,
} from '../../shared/modelConditioning';
import {
  ANIMUS_KEYS,
  ANIMUS_REGISTRY,
  type AnimusDefinition,
  type AnimusKey,
  type GradeAniManifest,
} from '../etherTypes';
import { buildGradeAniExtras, type GradeAniExtrasHandle } from '../vfx/sanctuaryVfx';

export const HERO_ASSET_VERSION = 'absolut-zero-v1';

const HERO_ASSET_URLS = {
  cora: `/models/absolut-zero/cora_character_absolut_zero.glb?v=${HERO_ASSET_VERSION}`,
  wings: `/models/absolut-zero/cora_wings_absolut_zero.glb?v=${HERO_ASSET_VERSION}`,
  staff: `/models/absolut-zero/cora_weapon_absolut_zero.glb?v=${HERO_ASSET_VERSION}`,
  isis: `/models/isis_75.glb?v=${HERO_ASSET_VERSION}`,
  paimon: `/models/paimon_75.glb?v=${HERO_ASSET_VERSION}`,
  hecate: `/models/hecate_75.glb?v=${HERO_ASSET_VERSION}`,
  inanna: `/models/inanna_75.glb?v=${HERO_ASSET_VERSION}`,
} as const;

const LAZY_ANIMUS_KEYS: readonly AnimusKey[] = ['paimon', 'hecate', 'inanna'];

const CORA_TARGET_HEIGHT = 1.74;
// Authentic RF Online AoP 4.15 Cora raw model height in client units (matching cora_character_dimensional.glb & Animus *_75.glb)
const RF_CORA_RAW_HEIGHT = 21.253;
const CORA_WING_MOUNT = new THREE.Vector3(0, 1.27, -0.19);
const STAFF_FWD_LOCAL = new THREE.Vector3(0, 0, 1);

const DEFAULT_HERO_SPAWN = new THREE.Vector3(-0.72, 0.45, 0.35);
const DEFAULT_HERO_YAW = 0.24;
const DEFAULT_ANIMUS_SPAWN = new THREE.Vector3(1.42, 0.45, -0.35);
const DEFAULT_ANIMUS_YAW = -0.18;

// Module-level scratch pool for zero-GC 60-144Hz updates
const _staffRight = new THREE.Vector3();
const _staffLeft = new THREE.Vector3();
const _staffFinger = new THREE.Vector3();
const _staffYAxis = new THREE.Vector3();
const _staffXAxis = new THREE.Vector3();
const _staffZAxis = new THREE.Vector3();
const _staffBasis = new THREE.Matrix4();
const _staffTargetQuat = new THREE.Quaternion();
const _glanceEuler = new THREE.Euler(0, 0, 0, 'XYZ');
const _glanceQuat = new THREE.Quaternion();

const _v1CoraRim = new THREE.Color(0x9bd6f8);
const _v2CoraRim = new THREE.Color(0xf28c42);
const _v1SpiritRim = new THREE.Color(0xa6ddff);
const _v2SpiritRim = new THREE.Color(0xff9848);
const _tempRimColor = new THREE.Color();
const _tempAccentColor = new THREE.Color();
const _v1CrownCyan = new THREE.Color(0x7ce4ff);
const _v1CrownGold = new THREE.Color(0xffe6b0);
const _v2CrownAmber = new THREE.Color(0xffaa5c);
const _v2CrownEmber = new THREE.Color(0xe86a48);
const _v1ArcBright = new THREE.Color(0xb8f2ff);
const _v1ArcFrost = new THREE.Color(0x7ce4ff);
const _v2ArcBright = new THREE.Color(0xffcfa0);
const _v2ArcAmber = new THREE.Color(0xff8e42);

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  return target + (current - target) * Math.exp(-lambda * dt);
}

function expDecayAngle(current: number, target: number, lambda: number, dt: number): number {
  let diff = target - current;
  while (diff > Math.PI) diff -= Math.PI * 2;
  while (diff < -Math.PI) diff += Math.PI * 2;
  return current + diff * (1 - Math.exp(-lambda * dt));
}

function quinticSmoothstep(t: number): number {
  const k = t <= 0 ? 0 : t >= 1 ? 1 : t;
  return k * k * k * (k * (k * 6 - 15) + 10);
}

function normalizeAssetPath(path: string): string {
  if (path.startsWith('./')) return `/${path.slice(2)}`;
  if (path.startsWith('/')) return path;
  return `/${path}`;
}

export interface DissolveUniforms {
  uReveal: { value: number };
  uDisLo: { value: number };
  uDisHi: { value: number };
  uDisColor: { value: THREE.Color };
  uDisGlow: { value: number };
}

export interface AnimusEntry {
  key: AnimusKey;
  group: THREE.Group;
  model: THREE.Object3D;
  groundY: number;
  targetX: number;
  targetGroundY: number;
  targetZ: number;
  targetYaw: number;
  currentYaw: number;
  height: number;
  shadow: THREE.Mesh<THREE.PlaneGeometry, THREE.MeshBasicMaterial>;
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
  extras: GradeAniExtrasHandle;
  def: AnimusDefinition;
  state: 'out' | 'arriving' | 'in' | 'leaving';
  tOut: number;
  startReveal: number;
}

export interface LoadHeroAndAnimusOptions {
  scene: THREE.Scene;
  gltfLoader: GLTFLoader;
  textureLoader: THREE.TextureLoader;
  maxAniso: number;
  runeTexture: THREE.Texture;
  heroSpawn?: THREE.Vector3;
  heroYaw?: number;
  animusSpawn?: THREE.Vector3;
  animusYaw?: number;
  onProgress?: (fraction: number, label: string) => void;
}

export interface CoraLocomotionInput {
  speedNorm: number;
  bankAngle: number;
  pitchAngle: number;
  hoverLift: number;
  hovering: boolean;
  grounded: boolean;
  velY: number;
  dashing: boolean;
  justJumped: boolean;
  justLanded: boolean;
  dt: number;
}

export interface HeroAndAnimusHandle {
  group: THREE.Group;
  coraGroup: THREE.Group;
  heroBaseY: number;
  getHeroHeight(): number;
  getAnimusHeight(key: AnimusKey): number;
  getAnimusEntry(key: AnimusKey): AnimusEntry | null;
  isAnimusLoaded(key: AnimusKey): boolean;
  ensureAnimusLoaded(key: AnimusKey): Promise<AnimusEntry | null>;
  preloadRemainingAnimus(): void;
  setCursorLook(nx: number, ny: number): void;
  setCoraLocomotion(input: CoraLocomotionInput): void;
  playCoraCast(): void;
  playCoraNovaCast(): void;
  summonAnimus(
    key: AnimusKey | null,
    targetPos: THREE.Vector3,
    onReady?: (entry: AnimusEntry) => void,
  ): void;
  setAnimusTargetTransform(
    key: AnimusKey,
    x: number,
    groundY: number,
    z: number,
    facingYaw: number,
    instant?: boolean,
  ): void;
  warmForCompile(enable: boolean): void;
  setReflectionPass(active: boolean): void;
  update(
    dt: number,
    elapsed: number,
    cameraPos: THREE.Vector3,
    activeAnimus: AnimusKey | null,
    themeMix: number,
    reducedMotion: boolean,
  ): void;
  dispose(): void;
}

/**
 * Injects arrival/departure vertical dissolve shader calibrated for AgX linear HDR
 * while chaining cleanly with any existing onBeforeCompile hook (e.g. theme Fresnel rim).
 */
function makeDissolve(root: THREE.Object3D, colorHex: number): DissolveUniforms {
  const box = measureObject(root);
  const uni: DissolveUniforms = {
    uReveal: { value: 1 },
    uDisLo: { value: box.min.y },
    uDisHi: { value: box.max.y },
    uDisColor: { value: new THREE.Color(colorHex) },
    uDisGlow: { value: 1 },
  };

  const patched = new Set<THREE.Material>();
  root.traverse((o) => {
    const mesh = o as THREE.Mesh;
    if (!mesh.isMesh && !(o as THREE.SkinnedMesh).isSkinnedMesh) return;
    const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
    for (const m of mats) {
      if (!m || patched.has(m) || m.userData.__dissolve) continue;
      patched.add(m);
      m.userData.__dissolve = true;

      const prevCacheKey = m.customProgramCacheKey?.bind(m);
      m.customProgramCacheKey = () => {
        const base = prevCacheKey ? prevCacheKey() : '';
        return base ? `${base}|rf-dissolve-agx` : 'rf-dissolve-agx';
      };

      const prevOnBeforeCompile = m.onBeforeCompile;
      m.onBeforeCompile = (shader, renderer) => {
        if (prevOnBeforeCompile) {
          prevOnBeforeCompile.call(m, shader, renderer);
        }
        Object.assign(shader.uniforms, uni);

        if (!shader.vertexShader.includes('varying float vDisY;')) {
          shader.vertexShader = shader.vertexShader
            .replace('#include <common>', '#include <common>\nvarying float vDisY;')
            .replace(
              '#include <skinning_vertex>',
              '#include <skinning_vertex>\nvDisY = ( modelMatrix * vec4( transformed, 1.0 ) ).y;',
            );
        }

        if (!shader.fragmentShader.includes('uniform float uReveal;')) {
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
              gl_FragColor.rgb += uDisColor * _burn * 2.15 * uDisGlow;
              #include <dithering_fragment>
            `,
            );
        }
      };
      m.needsUpdate = true;
    }
  });

  return uni;
}

/**
 * Re-parents non-skinned RF 4.15 Animus weapon/wing attachments to their authoritative Bip01 joints.
 */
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

function setupFrostRelicFX(
  staffHolder: THREE.Group,
  staff: THREE.Object3D,
  crownLocalPos: THREE.Vector3,
): { group: THREE.Group; update: (time: number, themeMix: number) => void } {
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
  relic.name = 'FrostRelicFX';
  staffHolder.add(relic);

  const c = document.createElement('canvas');
  c.width = c.height = 128;
  const g = c.getContext('2d');
  if (g) {
    const rad = g.createRadialGradient(64, 64, 0, 64, 64, 64);
    rad.addColorStop(0.0, 'rgba(255,255,255,1)');
    rad.addColorStop(0.2, 'rgba(220,248,255,0.82)');
    rad.addColorStop(0.48, 'rgba(130,224,255,0.32)');
    rad.addColorStop(1.0, 'rgba(80,180,240,0)');
    g.fillStyle = rad;
    g.fillRect(0, 0, 128, 128);
  }
  const flareTex = new THREE.CanvasTexture(c);
  flareTex.colorSpace = THREE.SRGBColorSpace;

  const flare = new THREE.Sprite(
    new THREE.SpriteMaterial({
      map: flareTex,
      color: 0x7ce4ff,
      transparent: true,
      opacity: 0.78,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
      toneMapped: false,
      fog: false,
    }),
  );
  flare.position.copy(crownLocalPos);
  flare.scale.setScalar(span * 0.24);
  flare.castShadow = false;
  flare.receiveShadow = false;
  relic.add(flare);

  const core = flare.clone();
  core.material = flare.material.clone();
  core.material.color.setHex(0xebfbff);
  core.scale.setScalar(span * 0.105);
  core.castShadow = false;
  core.receiveShadow = false;
  relic.add(core);

  const frostLight = new THREE.PointLight(0x7ce4ff, 2.0, 2.6, 2);
  frostLight.position.copy(crownLocalPos);
  frostLight.castShadow = false;
  relic.add(frostLight);

  const ARCS = 3;
  const SEG = 30;
  const y0 = shaft.min.y + (shaft.max.y - shaft.min.y) * 0.32;
  const y1 = Math.max(shaft.max.y, crownLocalPos.y + 0.14);
  const ySpan = y1 - y0;
  const arcs: THREE.Line<THREE.BufferGeometry, THREE.LineBasicMaterial>[] = [];
  const staticSphereCenter = new THREE.Vector3(axisX, (y0 + y1) * 0.5, crownLocalPos.z * 0.5);
  const staticSphereRadius = Math.abs(ySpan) * 0.65 + shaftR * 3.5;

  for (let a = 0; a < ARCS; a++) {
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(SEG * 3), 3));
    geo.boundingSphere = new THREE.Sphere(staticSphereCenter.clone(), staticSphereRadius);
    const line = new THREE.Line(
      geo,
      new THREE.LineBasicMaterial({
        color: a === 0 ? 0xb8f2ff : 0x7ce4ff,
        transparent: true,
        opacity: 0.56,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        toneMapped: false,
        fog: false,
      }),
    );
    line.frustumCulled = false;
    line.castShadow = false;
    line.receiveShadow = false;
    relic.add(line);
    arcs.push(line);
  }

  const update = (time: number, themeMix: number) => {
    const burn = 0.72 + 0.24 * Math.sin(time * 1.9) + 0.08 * Math.sin(time * 7.3 + 1.1);
    flare.material.color.copy(_v1CrownCyan).lerp(_v2CrownAmber, themeMix);
    flare.material.opacity = 0.42 + burn * 0.26;
    flare.scale.setScalar(span * (0.21 + burn * 0.045));
    core.material.color.copy(_v1ArcBright).lerp(_v2ArcBright, themeMix);
    core.scale.setScalar(span * (0.095 + burn * 0.028));
    frostLight.color.copy(_v1CrownCyan).lerp(_v2CrownAmber, themeMix);
    frostLight.intensity = 1.35 + burn * 1.45;

    for (let a = 0; a < ARCS; a++) {
      const line = arcs[a]!;
      const pos = line.geometry.attributes.position as THREE.BufferAttribute;
      const arr = pos.array as Float32Array;
      const phase = time * (3.8 + a * 1.05) + a * 2.0943951;
      const pulse =
        0.5 +
        0.28 * Math.sin(time * (2.9 + a * 0.85) + a * 1.7) +
        0.16 * Math.sin(time * (6.8 + a * 1.3) + a * 0.6);
      for (let i = 0; i < SEG; i++) {
        const u = i / (SEG - 1);
        const taper = Math.sin(u * Math.PI);
        const crownBias = u * u;
        const harmonic1 = Math.sin(u * 13.0 - time * (5.6 + a * 1.2) + a * 1.9);
        const harmonic2 = Math.cos(u * 21.0 + time * (8.4 - a * 1.0) + a * 3.1);
        const ang = phase + u * 7.8 + harmonic1 * 0.32 * taper;
        const r =
          (shaftR * (0.68 + 0.95 * taper) + crownBias * 0.07) *
          (0.84 + 0.2 * harmonic1 + 0.11 * harmonic2);
        const idx = i * 3;
        arr[idx] = axisX + Math.cos(ang) * r;
        arr[idx + 1] = y0 + ySpan * u;
        arr[idx + 2] = axisZ + crownLocalPos.z * crownBias + Math.sin(ang) * r;
      }
      pos.needsUpdate = true;
      if (a === 0) {
        line.material.color.copy(_v1ArcBright).lerp(_v2ArcBright, themeMix);
      } else {
        line.material.color.copy(_v1ArcFrost).lerp(_v2ArcAmber, themeMix);
      }
      line.material.opacity = 0.22 + pulse * 0.42;
    }
  };

  return { group: relic, update };
}

/**
 * Boots Cora Grazier (Absolut Zero armor + Ice Crystal Wings + Frost Relic Staff) and Isis immediately,
 * while progressively lazy-loading Paimon, Hecate, and Inanna on demand or post-entrance.
 */
export async function loadHeroAndAnimus(
  options: LoadHeroAndAnimusOptions,
): Promise<HeroAndAnimusHandle> {
  const {
    scene,
    gltfLoader,
    textureLoader,
    maxAniso,
    runeTexture,
    heroSpawn = DEFAULT_HERO_SPAWN,
    heroYaw = DEFAULT_HERO_YAW,
    animusSpawn = DEFAULT_ANIMUS_SPAWN,
    animusYaw = DEFAULT_ANIMUS_YAW,
    onProgress,
  } = options;

  let disposed = false;
  const rootGroup = new THREE.Group();
  rootGroup.name = 'HeroAndAnimusRoot';
  scene.add(rootGroup);

  const effectTextures = new Map<string, THREE.Texture>();
  const flowingTextures = new Set<THREE.Texture>();
  const loadedTexturePromises = new Map<string, Promise<THREE.Texture>>();

  // 1. Fetch Grade Ani manifest
  onProgress?.(0.05, 'Loading Grade Ani covenant manifest');
  const manifestResp = await fetch('/assets/animus-effects/grade-ani.json');
  if (!manifestResp.ok) {
    throw new Error(`Failed to load Grade Ani manifest (${manifestResp.status})`);
  }
  const manifest = (await manifestResp.json()) as GradeAniManifest;

  const loadEffectTexture = (rawPath: string, isFlowing: boolean): Promise<THREE.Texture> => {
    const url = normalizeAssetPath(rawPath);
    const existing = loadedTexturePromises.get(url);
    if (existing) {
      if (isFlowing) {
        existing.then((tex) => {
          if (!disposed) flowingTextures.add(tex);
        });
      }
      return existing;
    }
    const p = textureLoader.loadAsync(url).then((tex) => {
      if (disposed) {
        tex.dispose();
        return tex;
      }
      tex.colorSpace = THREE.SRGBColorSpace;
      tex.wrapS = tex.wrapT = THREE.RepeatWrapping;
      tex.anisotropy = maxAniso;
      effectTextures.set(url, tex);
      if (isFlowing) flowingTextures.add(tex);
      return tex;
    });
    loadedTexturePromises.set(url, p);
    return p;
  };

  const ensureAnimusTextures = async (key: AnimusKey): Promise<void> => {
    const tasks: Promise<THREE.Texture>[] = [];
    for (const item of manifest.effects[key]) {
      tasks.push(loadEffectTexture(item.texture, false));
    }
    for (const item of manifest.overlays[key]) {
      tasks.push(loadEffectTexture(item.texture, true));
    }
    await Promise.all(tasks);
  };

  // 2. Parallel boot download: Cora + Wings + Belcor Staff + Isis + Isis Grade Ani textures
  onProgress?.(0.15, 'Summoning Cora Grazier & Isis');
  const [gCora, gWings, gStaff, gIsis] = await Promise.all([
    gltfLoader.loadAsync(HERO_ASSET_URLS.cora),
    gltfLoader.loadAsync(HERO_ASSET_URLS.wings),
    gltfLoader.loadAsync(HERO_ASSET_URLS.staff),
    gltfLoader.loadAsync(HERO_ASSET_URLS.isis),
    ensureAnimusTextures('isis'),
  ]);

  onProgress?.(0.75, 'Fitting Absolut Zero armor & Frost Relic');

  // Shared theme Fresnel rim uniforms
  const coraRimColor = { value: _v1CoraRim.clone() };
  const coraRimStrength = { value: 0.42 };
  const spiritRimColor = { value: _v1SpiritRim.clone() };
  const spiritRimStrength = { value: 0.48 };

  // 3. Assemble Cora Grazier
  const cora = gCora.scene;
  conditionModel(cora, SURFACE_PRESETS.armour, {
    cast: true,
    receive: true,
    cull: false,
    maxAnisotropy: maxAniso,
  });
  // Derive Animus meters-per-RF-unit from canonical RF raw height so Animus scaling is invariant to Cora's GLB units
  const animusUnit = CORA_TARGET_HEIGHT / RF_CORA_RAW_HEIGHT;
  fitToHeight(cora, CORA_TARGET_HEIGHT);
  standOnOrigin(cora);
  applyThemeRimFresnel(cora, coraRimColor, coraRimStrength);
  cora.traverse((obj) => {
    const m = obj as THREE.Mesh;
    if (!m.isMesh) return;
    const mats = Array.isArray(m.material) ? m.material : [m.material];
    if (mats.some((mat) => mat && (mat.blending === THREE.AdditiveBlending || mat.transparent))) {
      m.castShadow = false;
    }
  });

  const heroBaseY = heroSpawn.y;
  const coraGroup = new THREE.Group();
  coraGroup.name = 'CoraHeroGroup';
  coraGroup.position.copy(heroSpawn);
  coraGroup.rotation.y = heroYaw;

  // Inner locomotion pivot so hoverLift, forward pitch, and turn bank stay clean above grounded shadow/seal
  const coraBodyPivot = new THREE.Group();
  coraBodyPivot.name = 'CoraBodyPivot';
  coraBodyPivot.add(cora);
  coraGroup.add(coraBodyPivot);

  const coraShadow = createSoftContactShadow(0.76, 0.78);
  coraShadow.castShadow = false;
  coraShadow.receiveShadow = false;
  coraGroup.add(coraShadow);

  const coraSealMat = new THREE.MeshBasicMaterial({
    map: runeTexture,
    color: 0xd8b065,
    transparent: true,
    opacity: 0.24,
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    side: THREE.DoubleSide,
    toneMapped: true,
    fog: false,
  });
  const coraSeal = new THREE.Mesh(new THREE.PlaneGeometry(1.72, 1.72), coraSealMat);
  coraSeal.rotation.x = -Math.PI / 2;
  coraSeal.position.y = 0.019;
  coraSeal.castShadow = false;
  coraSeal.receiveShadow = false;
  coraSeal.name = 'CoraGroundSeal';
  coraGroup.add(coraSeal);
  rootGroup.add(coraGroup);

  // Cora 10-clip locomotion & cast state machine (StaffStand, PeaceStand, SummonCast, StaffWalk, StaffRun, JumpStart, JumpLoop, JumpLand, Dash, NovaCast)
  type CoraLocoState = 'stand' | 'walk' | 'run' | 'jumpStart' | 'jumpLoop' | 'jumpLand' | 'dash';

  let coraMixer: THREE.AnimationMixer | null = null;
  let coraRig: IdleRig | null = null;
  const coraActions: {
    stand: THREE.AnimationAction | null;
    peaceStand: THREE.AnimationAction | null;
    walk: THREE.AnimationAction | null;
    run: THREE.AnimationAction | null;
    jumpStart: THREE.AnimationAction | null;
    jumpLoop: THREE.AnimationAction | null;
    jumpLand: THREE.AnimationAction | null;
    dash: THREE.AnimationAction | null;
    summonCast: THREE.AnimationAction | null;
    novaCast: THREE.AnimationAction | null;
  } = {
    stand: null,
    peaceStand: null,
    walk: null,
    run: null,
    jumpStart: null,
    jumpLoop: null,
    jumpLand: null,
    dash: null,
    summonCast: null,
    novaCast: null,
  };
  let currentLocoState: CoraLocoState = 'stand';
  let activeBaseAction: THREE.AnimationAction | null = null;
  let baseCrossfadeTimer = 0;

  let activeCastAction: THREE.AnimationAction | null = null;
  let castElapsed = 0;
  let castDuration = 0;
  let castFadingOut = false;

  if (gCora.animations?.length) {
    coraMixer = new THREE.AnimationMixer(cora);
    const findClip = (name: string) => gCora.animations.find((c) => c.name === name) ?? null;

    const makeLoopAction = (clip: THREE.AnimationClip | null, timeScale: number) => {
      if (!clip || !coraMixer) return null;
      const action = coraMixer.clipAction(clip);
      action.setLoop(THREE.LoopRepeat, Infinity);
      action.timeScale = timeScale;
      return action;
    };
    const makeOnceAction = (clip: THREE.AnimationClip | null, timeScale: number) => {
      if (!clip || !coraMixer) return null;
      const action = coraMixer.clipAction(clip);
      action.setLoop(THREE.LoopOnce, 1);
      action.clampWhenFinished = true;
      action.timeScale = timeScale;
      return action;
    };

    const standClip = findClip('StaffStand') ?? findClip('PeaceStand') ?? gCora.animations[0] ?? null;
    coraActions.stand = makeLoopAction(standClip, 0.9);
    coraActions.peaceStand = makeLoopAction(findClip('PeaceStand'), 0.9);
    coraActions.walk = makeLoopAction(findClip('StaffWalk'), 1.0);
    coraActions.run = makeLoopAction(findClip('StaffRun'), 1.0);
    coraActions.jumpStart = makeOnceAction(findClip('JumpStart'), 1.0);
    coraActions.jumpLoop = makeLoopAction(findClip('JumpLoop'), 1.0);
    coraActions.jumpLand = makeOnceAction(findClip('JumpLand'), 1.0);
    coraActions.dash = makeLoopAction(findClip('Dash'), 1.05);
    coraActions.summonCast = makeOnceAction(findClip('SummonCast'), 1.0);
    coraActions.novaCast = makeOnceAction(findClip('NovaCast'), 1.0);

    if (coraActions.stand) {
      coraActions.stand.play();
      activeBaseAction = coraActions.stand;
      currentLocoState = 'stand';
    }
    coraMixer.update(0);
  } else {
    coraRig = new IdleRig(cora, { breath: 1.0, sway: 1.0, wind: 1.0, flap: 0, armLife: 1.0 });
  }

  const coraHeadBone = findBone(cora, 'Bip01 Head');
  const rightHand = findBone(cora, 'Bip01 R Hand');
  const leftHand = findBone(cora, 'Bip01 L Hand');
  const coraHands =
    rightHand && leftHand
      ? {
          right: rightHand,
          left: leftHand,
          rightFinger: findBone(cora, 'Bip01 R Finger1') ?? findBone(cora, 'Bip01 R Finger0'),
          leftFinger: findBone(cora, 'Bip01 L Finger1') ?? findBone(cora, 'Bip01 L Finger0'),
        }
      : null;

  // 4. Absolut Zero Ice Crystal Wings mounted behind Bip01 Spine1 (sweeping -Z)
  const wings = gWings.scene;
  conditionModel(wings, SURFACE_PRESETS.armour, {
    cast: true,
    receive: false,
    cull: false,
    maxAnisotropy: maxAniso,
  });
  wings.traverse((obj) => {
    const m = obj as THREE.Mesh;
    if (!m.isMesh) return;
    if (/IceCrystal/i.test(m.name)) {
      m.castShadow = false;
    }
  });
  const wingBox = measureObject(wings);
  const wingSpan = Math.max(wingBox.max.y - wingBox.min.y, 0.001);
  wings.scale.multiplyScalar(1.04 / wingSpan);
  const wingBoxAfter = measureObject(wings);
  const wingCentre = wingBoxAfter.getCenter(new THREE.Vector3());
  // Center X, anchor metallic wing clasps (min.y + 0.14 => AZ_Wings_*_Core_Metal hinge root) at origin Y,
  // and anchor wing root (max.z) cleanly at origin Z so wings sweep -Z behind Cora's back.
  wings.position.x -= wingCentre.x;
  wings.position.y -= wingBoxAfter.min.y + 0.14;
  wings.position.z -= wingBoxAfter.max.z;
  applyThemeRimFresnel(wings, coraRimColor, coraRimStrength);

  const wingHolder = new THREE.Group();
  wingHolder.name = 'CoraWingHolder';
  wingHolder.add(wings);
  coraGroup.updateMatrixWorld(true);
  const spine1 = findBone(cora, 'Bip01 Spine1');
  if (spine1) {
    const spineLocal = new THREE.Vector3();
    spine1.getWorldPosition(spineLocal);
    coraBodyPivot.worldToLocal(spineLocal);
    // Anchor wing clasps flush against Cora's upper-back armor plate (behind Bip01 Spine1 centerline)
    wingHolder.position.set(spineLocal.x, spineLocal.y + 0.06, spineLocal.z - 0.05);
    coraBodyPivot.add(wingHolder);
    coraGroup.updateMatrixWorld(true);
    spine1.attach(wingHolder);
  } else {
    wingHolder.position.copy(CORA_WING_MOUNT);
    coraBodyPivot.add(wingHolder);
  }

  let wingsMixer: THREE.AnimationMixer | null = null;
  let wingDefaultAction: THREE.AnimationAction | null = null;
  let wingHoverAction: THREE.AnimationAction | null = null;
  let activeWingState: 'default' | 'hover' = 'default';
  if (gWings.animations?.length) {
    wingsMixer = new THREE.AnimationMixer(wings);
    const defaultClip =
      gWings.animations.find((c) => c.name === 'WingDefault') ?? gWings.animations[0] ?? null;
    const hoverClip = gWings.animations.find((c) => c.name === 'WingHover') ?? null;
    if (defaultClip) {
      wingDefaultAction = wingsMixer.clipAction(defaultClip);
      wingDefaultAction.setLoop(THREE.LoopRepeat, Infinity);
      wingDefaultAction.timeScale = 0.88;
      wingDefaultAction.play();
    }
    if (hoverClip) {
      wingHoverAction = wingsMixer.clipAction(hoverClip);
      wingHoverAction.setLoop(THREE.LoopRepeat, Infinity);
      wingHoverAction.timeScale = 1.25;
    }
    wingsMixer.update(0);
  }

  // 5. Absolut Zero Frost Relic Staff (+Y shaft native) + Two-Handed Palm IK + Crown Aura & Crystal Idle
  const staff = gStaff.scene;
  conditionModel(staff, SURFACE_PRESETS.relic, {
    cast: true,
    receive: false,
    cull: false,
    maxAnisotropy: maxAniso,
  });
  staff.traverse((obj) => {
    const m = obj as THREE.Mesh;
    if (!m.isMesh) return;
    const mats = Array.isArray(m.material) ? m.material : [m.material];
    if (mats.some((mat) => mat && (mat.blending === THREE.AdditiveBlending || mat.transparent))) {
      m.castShadow = false;
    }
  });
  // Shaft is natively authored along +Y (0..2.06 m) — no legacy X rotation
  const sBox = measureObject(staff);
  const sLen = Math.max(sBox.max.y - sBox.min.y, 0.001);
  const targetStaffLen = 2.06;
  if (Math.abs(sLen - targetStaffLen) > 0.005) {
    staff.scale.multiplyScalar(targetStaffLen / sLen);
  }
  standOnOrigin(staff);
  const rHandGripOffset = 0.48;
  staff.position.y -= rHandGripOffset;
  applyThemeRimFresnel(staff, coraRimColor, coraRimStrength);

  let staffMixer: THREE.AnimationMixer | null = null;
  if (gStaff.animations?.length) {
    staffMixer = new THREE.AnimationMixer(staff);
    const crystalClip =
      gStaff.animations.find((c) => c.name === 'StaffCrystalIdle') ?? gStaff.animations[0] ?? null;
    if (crystalClip) {
      const crystalAction = staffMixer.clipAction(crystalClip);
      crystalAction.setLoop(THREE.LoopRepeat, Infinity);
      crystalAction.timeScale = 1.0;
      crystalAction.play();
      staffMixer.update(0);
    }
  }

  const staffHolder = new THREE.Group();
  staffHolder.name = 'FrostRelicStaffHolder';
  coraBodyPivot.add(staffHolder);
  staffHolder.add(staff);

  const staffCrownLocalPos = new THREE.Vector3(0, 1.88 - rHandGripOffset, 0.08);
  const staffAuraGroup = new THREE.Group();
  staffAuraGroup.name = 'FrostRelicCrownAura';
  const crownRings: Array<{
    mesh: THREE.Mesh<THREE.TorusGeometry, THREE.MeshBasicMaterial>;
    dir: number;
    primary: boolean;
  }> = [];
  (
    [
      [0.21, 0x7ce4ff, 1, true],
      [0.29, 0xffe6b0, -0.72, false],
    ] as const
  ).forEach(([r, col, dir, primary]) => {
    const ring = new THREE.Mesh(
      new THREE.TorusGeometry(r, 0.0062, 8, 64),
      new THREE.MeshBasicMaterial({
        color: col,
        transparent: true,
        opacity: 0.72,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        toneMapped: true,
        fog: false,
      }),
    );
    ring.rotation.x = Math.PI / 2;
    ring.castShadow = false;
    ring.receiveShadow = false;
    staffAuraGroup.add(ring);
    crownRings.push({ mesh: ring, dir, primary });
  });
  const crescentLight = new THREE.PointLight(0x7ce4ff, 1.9, 2.8, 2);
  crescentLight.castShadow = false;
  staffAuraGroup.add(crescentLight);
  staffAuraGroup.position.copy(staffCrownLocalPos);
  staffHolder.add(staffAuraGroup);

  const frostRelic = setupFrostRelicFX(staffHolder, staff, staffCrownLocalPos);
  const updateFrostRelic = frostRelic.update;

  const staffSmoothedPos = new THREE.Vector3();
  const staffSmoothedQuat = new THREE.Quaternion();
  let staffGripBound = false;

  const syncTwoHandedStaffGrip = (dt: number) => {
    if (!coraHands) return;
    coraGroup.updateWorldMatrix(true, true);

    _staffRight.setFromMatrixPosition(coraHands.right.matrixWorld);
    _staffLeft.setFromMatrixPosition(coraHands.left.matrixWorld);

    if (coraHands.rightFinger) {
      _staffFinger.setFromMatrixPosition(coraHands.rightFinger.matrixWorld);
      _staffRight.lerp(_staffFinger, 0.38);
    }
    if (coraHands.leftFinger) {
      _staffFinger.setFromMatrixPosition(coraHands.leftFinger.matrixWorld);
      _staffLeft.lerp(_staffFinger, 0.38);
    }

    // Transform both palm centers into coraBodyPivot local space so staff locks cleanly through bank/pitch/hover
    coraBodyPivot.worldToLocal(_staffRight);
    coraBodyPivot.worldToLocal(_staffLeft);

    _staffYAxis.subVectors(_staffLeft, _staffRight);
    if (_staffYAxis.lengthSq() < 1e-6) return;
    _staffYAxis.normalize();

    _staffXAxis.crossVectors(_staffYAxis, STAFF_FWD_LOCAL);
    if (_staffXAxis.lengthSq() < 1e-5) {
      _staffXAxis.set(1, 0, 0);
    } else {
      _staffXAxis.normalize();
    }
    _staffZAxis.crossVectors(_staffXAxis, _staffYAxis).normalize();
    _staffBasis.makeBasis(_staffXAxis, _staffYAxis, _staffZAxis);
    _staffTargetQuat.setFromRotationMatrix(_staffBasis);

    if (!staffGripBound || dt <= 0) {
      staffSmoothedPos.copy(_staffRight);
      staffSmoothedQuat.copy(_staffTargetQuat);
      staffGripBound = true;
    } else {
      const alpha = 1 - Math.exp(-42 * dt);
      staffSmoothedPos.lerp(_staffRight, alpha);
      staffSmoothedQuat.slerp(_staffTargetQuat, alpha);
    }

    staffHolder.position.copy(staffSmoothedPos);
    staffHolder.quaternion.copy(staffSmoothedQuat);
  };

  syncTwoHandedStaffGrip(0);

  // 6. Spirit assembly & lazy-load infrastructure
  const spirits: Partial<Record<AnimusKey, AnimusEntry>> = {};
  const spiritHeights: Record<AnimusKey, number> = {
    isis: 2.3,
    paimon: 3.15,
    hecate: 2.25,
    inanna: 1.82,
  };
  const loadingPromises: Partial<Record<AnimusKey, Promise<AnimusEntry | null>>> = {};

  let pendingSummonKey: AnimusKey | null = null;
  const pendingSummonPos = animusSpawn.clone();
  let pendingSummonOnReady: ((entry: AnimusEntry) => void) | undefined;
  let lastElapsed = 0;

  const assembleAnimus = (key: AnimusKey, gltfEntry: GLTF): AnimusEntry => {
    const def = ANIMUS_REGISTRY[key];
    const model = gltfEntry.scene;
    conditionModel(model, SURFACE_PRESETS.spirit, {
      cast: true,
      receive: true,
      cull: false,
      maxAnisotropy: maxAniso,
    });
    reseatRig(model, key);

    const clientRate = manifest.scaleRates[key]['81'];
    const clientUnit = (animusUnit * clientRate) / 100;
    if (key === 'inanna') {
      const rawH = Math.max(measureObject(model).getSize(new THREE.Vector3()).y, 0.001);
      const calibratedUnit = 1.82 / rawH;
      model.scale.multiplyScalar(calibratedUnit);
      model.userData.clientUnit = calibratedUnit;
    } else {
      model.scale.multiplyScalar(clientUnit);
      model.userData.clientUnit = clientUnit;
    }
    model.userData.scaleRate = clientRate;

    const measuredHeight = measureObject(model).getSize(new THREE.Vector3()).y;
    spiritHeights[key] = measuredHeight;

    // Apply flowing Grade Ani emissive overlay textures
    const replacedMaterials = new Set<THREE.Material>();
    model.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh) return;
      const overlay = manifest.overlays[key].find(
        (p) => p.mesh && p.mesh.toUpperCase() === mesh.name.toUpperCase(),
      );
      if (!overlay) return;
      const overlayTex = effectTextures.get(normalizeAssetPath(overlay.texture)) ?? null;
      const applyFlow = (mat: THREE.Material) => {
        replacedMaterials.add(mat);
        const copy = mat.clone() as THREE.MeshStandardMaterial;
        if (copy.emissive) {
          copy.emissiveMap = overlayTex;
          copy.emissive.setHex(0xffffff);
          copy.emissiveIntensity = 1.12;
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
        if (!activeMats.has(mat)) mat.dispose();
      }
    }

    standOnOrigin(model);

    // Chain both Fresnel rim lighting AND AgX dissolve shader cleanly
    applyThemeRimFresnel(model, spiritRimColor, spiritRimStrength);
    const dissolve = makeDissolve(model, def.light);
    dissolve.uReveal.value = 0;

    const group = new THREE.Group();
    group.name = `AnimusGroup_${key}`;
    group.position.copy(animusSpawn);
    group.rotation.y = animusYaw;
    group.add(model);
    group.visible = false;

    const shadow = createSoftContactShadow(
      def.hover > 0.3 ? 1.0 : 1.12,
      def.hover > 0.3 ? 0.46 : 0.78,
    );
    shadow.castShadow = false;
    shadow.receiveShadow = false;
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
      const standClip =
        gltfEntry.animations.find((c) => c.name === 'Stand') ?? gltfEntry.animations[0] ?? null;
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

    // Disable shadow casting on additive/transparent GradeAni particle & effect meshes
    model.traverse((obj) => {
      const m = obj as THREE.Mesh;
      if (!m.isMesh) return;
      const mats = Array.isArray(m.material) ? m.material : [m.material];
      if (mats.some((mat) => mat && (mat.blending === THREE.AdditiveBlending || mat.transparent))) {
        m.castShadow = false;
      }
    });

    const extras = buildGradeAniExtras(
      key,
      def.light,
      model,
      manifest,
      effectTextures,
      runeTexture,
    );
    extras.group.traverse((obj) => {
      obj.castShadow = false;
    });
    group.add(extras.group);
    rootGroup.add(group);

    const entry: AnimusEntry = {
      key,
      group,
      model,
      groundY: animusSpawn.y,
      targetX: animusSpawn.x,
      targetGroundY: animusSpawn.y,
      targetZ: animusSpawn.z,
      targetYaw: animusYaw,
      currentYaw: animusYaw,
      height: measuredHeight,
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

    spirits[key] = entry;
    return entry;
  };

  // Assemble Isis immediately on boot
  onProgress?.(0.92, 'Binding Isis Grade Ani contract');
  assembleAnimus('isis', gIsis);
  onProgress?.(1.0, 'Covenant ready');

  const ensureAnimusLoaded = (key: AnimusKey): Promise<AnimusEntry | null> => {
    if (disposed) return Promise.resolve(null);
    const existing = spirits[key];
    if (existing) return Promise.resolve(existing);
    const inflight = loadingPromises[key];
    if (inflight) return inflight;

    const promise = (async (): Promise<AnimusEntry | null> => {
      try {
        const [gltf] = await Promise.all([
          gltfLoader.loadAsync(HERO_ASSET_URLS[key]),
          ensureAnimusTextures(key),
        ]);
        if (disposed) {
          disposeObject3D(gltf.scene);
          return null;
        }
        return assembleAnimus(key, gltf);
      } catch (err) {
        console.warn(`[HeroAndAnimus] Failed to lazy-load Animus "${key}":`, err);
        return null;
      } finally {
        delete loadingPromises[key];
      }
    })();

    loadingPromises[key] = promise;
    return promise;
  };

  let preloadStarted = false;
  const preloadRemainingAnimus = (): void => {
    if (preloadStarted || disposed) return;
    preloadStarted = true;
    // Stream remaining 3 spirits sequentially so the main thread & GPU stay silky at 60+ FPS
    void (async () => {
      for (const key of LAZY_ANIMUS_KEYS) {
        if (disposed) return;
        await ensureAnimusLoaded(key);
      }
    })();
  };

  const activateSummonEntry = (
    entry: AnimusEntry,
    targetPos: THREE.Vector3,
    reducedMotion: boolean,
  ): void => {
    const key = entry.key;
    for (const otherKey of ANIMUS_KEYS) {
      if (otherKey === key) continue;
      const other = spirits[otherKey];
      if (!other) continue;
      if (other.group.visible && (other.state === 'in' || other.state === 'arriving')) {
        other.startReveal = other.dissolve.uReveal.value;
        other.state = 'leaving';
        other.tOut = 0;
      }
    }

    entry.targetX = targetPos.x;
    entry.targetGroundY = targetPos.y;
    entry.targetZ = targetPos.z;
    entry.groundY = targetPos.y;
    entry.group.position.set(targetPos.x, targetPos.y + entry.def.hover, targetPos.z);

    if (entry.mixer && entry.actions.stand) {
      const { stand, recall, idle } = entry.actions;
      idle?.stop();
      if (recall && !reducedMotion) {
        stand.stop();
        recall.reset().setEffectiveTimeScale(0.96).setEffectiveWeight(1).play();
        entry.activeAction = recall;
        entry.recallFadeAt =
          lastElapsed + Math.max(0.35, recall.getClip().duration / 0.96 - 0.35);
      } else {
        recall?.stop();
        stand
          .reset()
          .setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92)
          .setEffectiveWeight(1)
          .play();
        entry.activeAction = stand;
        entry.recallFadeAt = 0;
      }
      entry.nextIdleAt = lastElapsed + 8 + Math.random() * 6;
      entry.idleEndAt = 0;
    }

    entry.startReveal = entry.group.visible ? entry.dissolve.uReveal.value : 0;
    entry.state = 'arriving';
    entry.tOut = 0;
    entry.group.visible = true;
    entry.dissolve.uReveal.value = entry.startReveal;
  };

  // Locomotion & look state
  let cursorTargetX = 0;
  let cursorTargetY = 0;
  let coraLookYaw = 0;
  let coraLookPitch = 0;
  let smoothSpeedNorm = 0;
  let smoothBank = 0;
  let smoothPitch = 0;
  let smoothHoverLift = 0;
  let isHovering = false;
  let isGrounded = true;
  let lastSpeedNormInput = 0;
  let lastReducedMotion = false;

  const getBaseActionForState = (state: CoraLocoState): THREE.AnimationAction | null => {
    switch (state) {
      case 'dash':
        return coraActions.dash ?? coraActions.run ?? coraActions.stand;
      case 'jumpStart':
        return coraActions.jumpStart ?? coraActions.jumpLoop ?? coraActions.stand;
      case 'jumpLoop':
        return coraActions.jumpLoop ?? coraActions.stand;
      case 'jumpLand':
        return coraActions.jumpLand ?? coraActions.stand;
      case 'run':
        return coraActions.run ?? coraActions.walk ?? coraActions.stand;
      case 'walk':
        return coraActions.walk ?? coraActions.stand;
      case 'stand':
      default:
        return coraActions.stand;
    }
  };

  const transitionBaseState = (
    nextState: CoraLocoState,
    fadeSec: number,
    forceRetrigger = false,
  ): void => {
    if (!coraMixer) return;
    const nextAction = getBaseActionForState(nextState);
    if (!nextAction) return;
    if (!forceRetrigger && currentLocoState === nextState && activeBaseAction === nextAction) {
      return;
    }

    nextAction.enabled = true;
    nextAction.reset();
    nextAction.setEffectiveWeight(1.0);
    nextAction.play();

    if (activeBaseAction && activeBaseAction !== nextAction) {
      activeBaseAction.enabled = true;
      activeBaseAction.crossFadeTo(nextAction, fadeSec, false);
    }

    activeBaseAction = nextAction;
    currentLocoState = nextState;
    baseCrossfadeTimer = fadeSec;
  };

  const cancelActiveCast = (fadeSec = 0.1): void => {
    if (!activeCastAction) return;
    if (!castFadingOut) {
      activeCastAction.fadeOut(fadeSec);
      castFadingOut = true;
      castElapsed = Math.max(castElapsed, castDuration - fadeSec);
    }
  };

  const playCastOverlay = (action: THREE.AnimationAction | null): void => {
    if (disposed || !coraMixer || !action || lastReducedMotion) return;
    if (activeCastAction && activeCastAction !== action) {
      activeCastAction.fadeOut(0.1);
    }
    if (activeBaseAction) {
      activeBaseAction.enabled = true;
      if (!activeBaseAction.isRunning()) {
        activeBaseAction.setEffectiveWeight(1.0).play();
      }
    }
    action.enabled = true;
    action.reset();
    action.setEffectiveTimeScale(1.0);
    action.setEffectiveWeight(1.0);
    action.fadeIn(0.14);
    action.play();

    activeCastAction = action;
    castDuration = Math.max(0.45, action.getClip().duration);
    castElapsed = 0;
    castFadingOut = false;
  };

  const playCoraCast = (): void => {
    playCastOverlay(coraActions.summonCast);
  };

  const playCoraNovaCast = (): void => {
    playCastOverlay(coraActions.novaCast ?? coraActions.summonCast);
  };

  const resolveGroundedState = (speedNorm: number): CoraLocoState => {
    if (speedNorm > 0.52) return 'run';
    if (speedNorm > 0.06) return 'walk';
    return 'stand';
  };

  const setCoraLocomotion = (input: CoraLocomotionInput): void => {
    const safeDt = Math.max(input.dt, 0.0001);
    const clampedSpeed = THREE.MathUtils.clamp(input.speedNorm, 0, 1.5);
    lastSpeedNormInput = clampedSpeed;
    smoothSpeedNorm = expDecay(smoothSpeedNorm, clampedSpeed, 12.0, safeDt);
    smoothBank = expDecay(smoothBank, input.bankAngle, 12.0, safeDt);
    smoothPitch = expDecay(smoothPitch, input.pitchAngle, 11.0, safeDt);

    isGrounded = input.grounded;
    isHovering = input.hovering;
    const targetHoverLift =
      input.grounded && !input.hovering ? 0 : Math.max(0, input.hoverLift);
    smoothHoverLift = expDecay(smoothHoverLift, targetHoverLift, 14.0, safeDt);

    // 1. 2-clip Wings state machine (WingDefault <-> WingHover)
    if (wingsMixer) {
      const wantHoverWings = !input.grounded || input.hovering || input.dashing;
      if (wantHoverWings && activeWingState !== 'hover' && wingHoverAction) {
        wingHoverAction.enabled = true;
        wingHoverAction.reset().setEffectiveWeight(1).play();
        wingDefaultAction?.crossFadeTo(wingHoverAction, 0.18, false);
        activeWingState = 'hover';
      } else if (!wantHoverWings && activeWingState !== 'default' && wingDefaultAction) {
        wingDefaultAction.enabled = true;
        wingDefaultAction.reset().setEffectiveWeight(1).play();
        wingHoverAction?.crossFadeTo(wingDefaultAction, 0.18, false);
        activeWingState = 'default';
      }

      if (activeWingState === 'hover' && wingHoverAction) {
        const targetWingScale = input.dashing
          ? 1.55
          : input.hovering
            ? 1.35
            : THREE.MathUtils.lerp(1.15, 1.42, Math.min(smoothSpeedNorm, 1.0));
        wingHoverAction.timeScale = expDecay(wingHoverAction.timeScale, targetWingScale, 8.0, safeDt);
      } else if (wingDefaultAction) {
        const targetWingScale = THREE.MathUtils.lerp(0.85, 1.15, Math.min(smoothSpeedNorm, 1.0));
        wingDefaultAction.timeScale = expDecay(
          wingDefaultAction.timeScale,
          targetWingScale,
          8.0,
          safeDt,
        );
      }
    }

    // 2. 10-clip Character locomotion state machine (priority order)
    if (coraMixer) {
      if (input.dashing) {
        cancelActiveCast(0.1);
        transitionBaseState('dash', 0.1);
      } else if (input.justJumped) {
        cancelActiveCast(0.1);
        transitionBaseState('jumpStart', 0.08, true);
      } else if (!input.grounded) {
        if (currentLocoState === 'jumpStart' && coraActions.jumpStart) {
          const clipDur = coraActions.jumpStart.getClip().duration;
          if (coraActions.jumpStart.time >= Math.max(0.08, clipDur - 0.1)) {
            transitionBaseState('jumpLoop', 0.12);
          }
        } else {
          transitionBaseState('jumpLoop', 0.14);
        }
      } else if (input.justLanded && clampedSpeed <= 0.52) {
        transitionBaseState('jumpLand', 0.08, true);
      } else if (currentLocoState === 'jumpLand') {
        if (clampedSpeed > 0.52) {
          transitionBaseState('run', 0.12);
        } else if (coraActions.jumpLand) {
          const clipDur = coraActions.jumpLand.getClip().duration;
          if (coraActions.jumpLand.time >= Math.max(0.1, clipDur - 0.12)) {
            const groundedNext = resolveGroundedState(clampedSpeed);
            transitionBaseState(groundedNext, 0.14);
          }
        }
      } else if (clampedSpeed > 0.52) {
        transitionBaseState('run', 0.16);
      } else if (clampedSpeed > 0.06) {
        transitionBaseState('walk', 0.16);
      } else {
        transitionBaseState('stand', 0.2);
      }

      // Smooth stride speed scaling for zero foot-sliding
      if (coraActions.run) {
        const runFactor = THREE.MathUtils.clamp((smoothSpeedNorm - 0.52) / 0.48, 0, 1);
        const targetRunScale = THREE.MathUtils.lerp(0.88, 1.24, runFactor);
        coraActions.run.timeScale = expDecay(coraActions.run.timeScale, targetRunScale, 10.0, safeDt);
      }
      if (coraActions.walk) {
        const walkFactor = THREE.MathUtils.clamp((smoothSpeedNorm - 0.06) / 0.46, 0, 1);
        const targetWalkScale = THREE.MathUtils.lerp(0.8, 1.2, walkFactor);
        coraActions.walk.timeScale = expDecay(
          coraActions.walk.timeScale,
          targetWalkScale,
          10.0,
          safeDt,
        );
      }
      if (coraActions.stand) {
        coraActions.stand.timeScale = 0.9;
      }
      if (coraActions.jumpLoop) {
        coraActions.jumpLoop.timeScale = input.hovering ? 1.05 : 0.96;
      }
    }
  };

  const summonAnimus = (
    key: AnimusKey | null,
    targetPos: THREE.Vector3,
    onReady?: (entry: AnimusEntry) => void,
  ): void => {
    if (disposed) return;

    if (key === null) {
      pendingSummonKey = null;
      pendingSummonOnReady = undefined;
      for (const k of ANIMUS_KEYS) {
        const s = spirits[k];
        if (!s || !s.group.visible) continue;
        if (s.state === 'in' || s.state === 'arriving') {
          s.startReveal = s.dissolve.uReveal.value;
          s.state = 'leaving';
          s.tOut = 0;
        }
      }
      return;
    }

    pendingSummonKey = key;
    pendingSummonPos.copy(targetPos);
    pendingSummonOnReady = onReady;

    const existing = spirits[key];
    if (existing) {
      activateSummonEntry(existing, targetPos, lastReducedMotion);
      onReady?.(existing);
      return;
    }

    void ensureAnimusLoaded(key).then((loaded) => {
      if (disposed || !loaded || pendingSummonKey !== key) return;
      activateSummonEntry(loaded, pendingSummonPos, lastReducedMotion);
      pendingSummonOnReady?.(loaded);
    });
  };

  const setAnimusTargetTransform = (
    key: AnimusKey,
    x: number,
    groundY: number,
    z: number,
    facingYaw: number,
    instant = false,
  ): void => {
    const entry = spirits[key];
    if (!entry) {
      if (pendingSummonKey === key) {
        pendingSummonPos.set(x, groundY, z);
      }
      return;
    }
    entry.targetX = x;
    entry.targetGroundY = groundY;
    entry.targetZ = z;
    entry.targetYaw = facingYaw;

    if (instant) {
      entry.groundY = groundY;
      entry.currentYaw = facingYaw;
      entry.group.position.x = x;
      entry.group.position.z = z;
      entry.group.position.y = groundY + entry.def.hover;
      entry.group.rotation.y = facingYaw;
    }
  };

  const warmForCompile = (enable: boolean): void => {
    for (const key of ANIMUS_KEYS) {
      const s = spirits[key];
      if (!s) continue;
      if (enable) {
        s.group.visible = true;
        s.dissolve.uReveal.value = 1;
        s.extras.update(0, 1, s.groundY, s.group.position.y, false);
      } else if (s.state === 'out') {
        s.group.visible = false;
        s.dissolve.uReveal.value = 0;
      }
    }
  };

  /**
   * Toggles heavy non-body auxiliary FX (63 GradeAni emitters, ground seals/shadows, Belcor plasma arcs)
   * off during Reflector's internal planar reflection render pass so mirror reflections remain razor-clean
   * while slashing reflection pass draw calls. Zero allocations.
   */
  const setReflectionPass = (active: boolean): void => {
    const showAux = !active;
    coraShadow.visible = showAux;
    coraSeal.visible = showAux;
    staffAuraGroup.visible = showAux;
    frostRelic.group.visible = showAux;
    for (let i = 0; i < ANIMUS_KEYS.length; i++) {
      const s = spirits[ANIMUS_KEYS[i]!];
      if (!s) continue;
      s.extras.group.visible = showAux;
      s.shadow.visible = showAux;
    }
  };

  const update = (
    dt: number,
    elapsed: number,
    _cameraPos: THREE.Vector3,
    activeAnimus: AnimusKey | null,
    themeMix: number,
    reducedMotion: boolean,
  ): void => {
    if (disposed) return;
    lastElapsed = elapsed;
    lastReducedMotion = reducedMotion;

    const animTime = reducedMotion ? 0 : elapsed;
    const mixClamped = THREE.MathUtils.clamp(themeMix, 0, 1);

    // 1. Update dynamic theme Fresnel rim colors (zero GC; pure warm molten amber in v2, zero cool-blue bleed)
    coraRimColor.value.copy(_v1CoraRim).lerp(_v2CoraRim, mixClamped);
    coraRimStrength.value = THREE.MathUtils.lerp(0.36, 0.48, mixClamped);

    _tempRimColor.copy(_v1SpiritRim).lerp(_v2SpiritRim, mixClamped);
    if (activeAnimus) {
      _tempAccentColor.setHex(ANIMUS_REGISTRY[activeAnimus].light);
      _tempRimColor.lerp(_tempAccentColor, THREE.MathUtils.lerp(0.36, 0.24, mixClamped));
    }
    spiritRimColor.value.copy(_tempRimColor);
    spiritRimStrength.value = THREE.MathUtils.lerp(0.42, 0.52, mixClamped);

    // 2. Cora 10-clip locomotion, 1-shot completions & overlay cast fade-out
    if (coraMixer) {
      if (!reducedMotion) {
        coraMixer.update(dt);
        if (baseCrossfadeTimer > 0) {
          baseCrossfadeTimer = Math.max(0, baseCrossfadeTimer - dt);
        }

        // Auto-advance timed 1-shots (JumpStart -> JumpLoop, JumpLand -> Stand/Walk/Run)
        if (currentLocoState === 'jumpStart' && !isGrounded && coraActions.jumpStart) {
          const clipDur = coraActions.jumpStart.getClip().duration;
          if (coraActions.jumpStart.time >= Math.max(0.08, clipDur - 0.1)) {
            transitionBaseState('jumpLoop', 0.12);
          }
        } else if (currentLocoState === 'jumpLand' && isGrounded && coraActions.jumpLand) {
          const clipDur = coraActions.jumpLand.getClip().duration;
          if (coraActions.jumpLand.time >= Math.max(0.1, clipDur - 0.12)) {
            transitionBaseState(resolveGroundedState(lastSpeedNormInput), 0.14);
          }
        }

        // Overlay cast lifecycle (SummonCast / NovaCast): fadeIn(0.14) -> fadeOut(0.24) near end, zero stuck weights
        if (activeCastAction) {
          castElapsed += dt;
          const fadeOutStart = Math.max(0.16, castDuration - 0.24);
          if (!castFadingOut && castElapsed >= fadeOutStart) {
            castFadingOut = true;
            activeCastAction.fadeOut(0.24);
          }

          if (castElapsed >= castDuration) {
            activeCastAction.stop();
            activeCastAction = null;
            castFadingOut = false;
            if (activeBaseAction) {
              activeBaseAction.enabled = true;
              activeBaseAction.setEffectiveWeight(1.0);
            }
          } else if (activeBaseAction && baseCrossfadeTimer <= 0) {
            const inBlend = THREE.MathUtils.clamp(castElapsed / 0.14, 0, 1);
            const outBlend =
              castElapsed >= fadeOutStart
                ? THREE.MathUtils.clamp((castDuration - castElapsed) / 0.24, 0, 1)
                : 1;
            const castStrength = Math.min(inBlend, outBlend);
            const minBaseWeight = currentLocoState === 'stand' ? 0.14 : 0.3;
            activeBaseAction.setEffectiveWeight(
              THREE.MathUtils.lerp(1.0, minBaseWeight, castStrength),
            );
          }
        }
      }
    } else if (coraRig) {
      coraRig.update(animTime);
    }

    if (wingsMixer && !reducedMotion) {
      wingsMixer.update(dt);
    }

    if (staffMixer && !reducedMotion) {
      staffMixer.update(dt);
    }

    // Subtle cursor head glance (Bip01 Head local +X = world -Y yaw, local +Y = world +X pitch on +Z-facing Cora)
    const targetLookYaw = reducedMotion ? 0 : cursorTargetX * 0.085;
    const targetLookPitch = reducedMotion ? 0 : cursorTargetY * 0.05;
    coraLookYaw = expDecay(coraLookYaw, targetLookYaw, 6.2, dt);
    coraLookPitch = expDecay(coraLookPitch, targetLookPitch, 6.2, dt);
    if (coraHeadBone && (Math.abs(coraLookYaw) > 0.0005 || Math.abs(coraLookPitch) > 0.0005)) {
      _glanceEuler.set(-coraLookYaw, coraLookPitch, 0, 'XYZ');
      _glanceQuat.setFromEuler(_glanceEuler);
      coraHeadBone.quaternion.multiply(_glanceQuat);
    }

    // Plant boots firmly on snow & stairs when grounded; only hover-bob when airborne & hovering
    if (isGrounded && !isHovering) {
      coraBodyPivot.position.y = 0;
    } else {
      const hoverBob =
        !reducedMotion && !isGrounded && isHovering
          ? Math.sin(animTime * 2.6) * 0.042
          : 0;
      coraBodyPivot.position.y = smoothHoverLift + hoverBob;
    }
    coraBodyPivot.rotation.x = smoothPitch;
    coraBodyPivot.rotation.z = smoothBank;

    // Grounded soft shadow softens and widens smoothly with altitude
    const liftFactor =
      isGrounded && !isHovering ? 0 : THREE.MathUtils.clamp(smoothHoverLift / 2.2, 0, 1);
    coraShadow.scale.setScalar(1.0 + liftFactor * 0.35);
    coraShadow.material.opacity = THREE.MathUtils.lerp(0.78, 0.32, liftFactor);

    // Subtle rotating ground rune seal beneath Cora (fades gently during sprint/glide)
    coraSeal.rotation.z = reducedMotion ? 0 : -elapsed * 0.11;
    const sealFade = THREE.MathUtils.clamp(1 - smoothSpeedNorm * 0.72 - liftFactor * 0.65, 0.12, 1);
    coraSealMat.opacity = (0.20 + Math.sin(animTime * 1.1) * 0.04) * sealFade;
    coraSealMat.color.copy(_v1CrownGold).lerp(_v2CrownAmber, mixClamped);

    // Sync Frost Relic Staff two-handed palm grip + icy-cyan plasma filaments + crown rings
    syncTwoHandedStaffGrip(dt);
    updateFrostRelic(animTime, mixClamped);

    const pulse = 0.6 + Math.abs(Math.sin(animTime * 1.25)) * 0.6;
    crescentLight.intensity = 1.35 + pulse * 1.2;
    crescentLight.color.copy(_v1CrownCyan).lerp(_v2CrownAmber, mixClamped);
    for (let i = 0; i < crownRings.length; i++) {
      const ring = crownRings[i]!;
      ring.mesh.rotation.z += (reducedMotion ? 0 : dt) * 0.9 * ring.dir;
      ring.mesh.rotation.x = Math.PI / 2 + Math.sin(animTime * 0.8) * 0.22;
      ring.mesh.material.opacity = 0.42 + pulse * 0.36;
      if (ring.primary) {
        ring.mesh.material.color.copy(_v1CrownCyan).lerp(_v2CrownAmber, mixClamped);
      } else {
        ring.mesh.material.color.copy(_v1CrownGold).lerp(_v2CrownEmber, mixClamped);
      }
    }

    // 3. Update loaded Animus spirits
    for (let kIdx = 0; kIdx < ANIMUS_KEYS.length; kIdx++) {
      const key = ANIMUS_KEYS[kIdx]!;
      const s = spirits[key];
      if (!s || !s.group.visible) continue;
      const def = s.def;

      if (s.mixer) {
        if (!reducedMotion) {
          s.mixer.update(dt);
          const { stand, idle, recall } = s.actions;
          if (
            recall &&
            s.activeAction === recall &&
            stand &&
            s.recallFadeAt > 0 &&
            elapsed >= s.recallFadeAt
          ) {
            stand
              .reset()
              .setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92)
              .setEffectiveWeight(1)
              .play();
            recall.crossFadeTo(stand, 0.35, false);
            s.activeAction = stand;
            s.recallFadeAt = 0;
          } else if (s.state === 'in' && stand && idle) {
            if (s.activeAction === stand && elapsed >= s.nextIdleAt) {
              idle.reset().setEffectiveTimeScale(0.92).setEffectiveWeight(1).play();
              stand.crossFadeTo(idle, 0.38, false);
              s.activeAction = idle;
              s.idleEndAt = elapsed + Math.max(0.5, idle.getClip().duration / 0.92 - 0.38);
            } else if (s.activeAction === idle && s.idleEndAt > 0 && elapsed >= s.idleEndAt) {
              stand
                .reset()
                .setEffectiveTimeScale(key === 'paimon' ? 0.85 : 0.92)
                .setEffectiveWeight(1)
                .play();
              idle.crossFadeTo(stand, 0.38, false);
              s.activeAction = stand;
              s.idleEndAt = 0;
              s.nextIdleAt = elapsed + 9 + Math.random() * 7;
            }
          }
        }
      } else {
        s.rig.update(animTime * (key === 'paimon' ? 0.75 : 1.0));
      }

      // Smoothly follow target transform
      s.group.position.x = expDecay(s.group.position.x, s.targetX, 6.2, dt);
      s.group.position.z = expDecay(s.group.position.z, s.targetZ, 6.2, dt);
      s.groundY = expDecay(s.groundY, s.targetGroundY, 9.0, dt);
      s.currentYaw = expDecayAngle(s.currentYaw, s.targetYaw, 6.8, dt);

      s.group.position.y =
        s.groundY + def.hover + Math.sin(animTime * def.hoverSpeed + 1.4) * def.hoverAmp;
      s.group.rotation.y = s.currentYaw + Math.sin(animTime * 0.26) * 0.02;
      if (def.hover > 0.3) {
        s.group.rotation.z = Math.sin(animTime * 0.47) * 0.014;
      }

      s.shadow.position.y = s.groundY - s.group.position.y + 0.015;
      s.dissolve.uDisLo.value = s.group.position.y;
      s.dissolve.uDisHi.value = s.group.position.y + s.height;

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

      // Update authentic 63-emitter Grade Ani VFX
      s.extras.update(
        elapsed,
        THREE.MathUtils.clamp(s.dissolve.uReveal.value, 0, 1),
        s.groundY,
        s.group.position.y,
        reducedMotion,
      );
    }

    // 4. Scroll flowing Animus emissive overlay textures
    for (const tex of flowingTextures) {
      tex.offset.y = reducedMotion ? 0 : -elapsed * 0.07;
    }
  };

  const dispose = (): void => {
    if (disposed) return;
    disposed = true;
    pendingSummonKey = null;
    pendingSummonOnReady = undefined;

    coraMixer?.stopAllAction();
    coraMixer = null;
    wingsMixer?.stopAllAction();
    wingsMixer = null;
    staffMixer?.stopAllAction();
    staffMixer = null;
    activeBaseAction = null;
    activeCastAction = null;

    for (const key of ANIMUS_KEYS) {
      const s = spirits[key];
      if (!s) continue;
      s.mixer?.stopAllAction();
      s.extras.dispose();
      delete spirits[key];
    }

    rootGroup.parent?.remove(rootGroup);
    disposeObject3D(rootGroup);

    effectTextures.forEach((tex) => tex.dispose());
    effectTextures.clear();
    flowingTextures.clear();
    loadedTexturePromises.clear();
  };

  return {
    group: rootGroup,
    coraGroup,
    heroBaseY,
    getHeroHeight: () => CORA_TARGET_HEIGHT,
    getAnimusHeight: (key: AnimusKey) => spiritHeights[key],
    getAnimusEntry: (key: AnimusKey) => spirits[key] ?? null,
    isAnimusLoaded: (key: AnimusKey) => Boolean(spirits[key]),
    ensureAnimusLoaded,
    preloadRemainingAnimus,
    setCursorLook: (nx: number, ny: number) => {
      cursorTargetX = nx;
      cursorTargetY = ny;
    },
    setCoraLocomotion,
    playCoraCast,
    playCoraNovaCast,
    summonAnimus,
    setAnimusTargetTransform,
    warmForCompile,
    setReflectionPass,
    update,
    dispose,
  };
}
