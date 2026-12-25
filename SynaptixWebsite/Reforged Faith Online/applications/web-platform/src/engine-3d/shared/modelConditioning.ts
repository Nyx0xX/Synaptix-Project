import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { MeshoptDecoder } from 'three/addons/libs/meshopt_decoder.module.js';

/** Nodes left by the RF converter that must never reach the rendered frame. */
export const JUNK_NODE_PATTERN = /^(cube|000_collision|dummy|damage\d*)|_mesh[\d.]*$/i;
/** Geometry/materials that require additive blending. */
export const EFFECT_PATTERN = /(effect|_ef_|aura|glow|flare)/i;
/** Cloth, wings, foliage: preserve both faces. */
export const TWO_SIDED_PATTERN = /(wing|cloak|skirt|ponytail|tail|hair|plant|leaf|flag|cape|shield)/i;
/** Metallic hardware, blades, and gilded trim that benefit from crisp HDR specular response. */
export const METAL_TRIM_PATTERN = /(metal|steel|iron|gold|silver|blade|sword|staff|crown|armor|armour|plate|pauldron|helm|helmet|gauntlet|greave|visor|mech|launcher|cannon)/i;
/** Organic skin, face, cloth, and hair surfaces that should avoid plastic/metallic glare. */
export const ORGANIC_SURFACE_PATTERN = /(face|skin|head|hair|ponytail|cloth|skirt|cloak|cape|robe|fabric|leather|fur)/i;
/** Crystalline cores, gems, and ethereal wings with polished clear specular highlights. */
export const CRYSTAL_SURFACE_PATTERN = /(crystal|gem|orb|core|jewel|prism|rune|wing)/i;

export interface SurfaceOptions {
  roughness: number;
  metalness: number;
  env: number;
  tint: number;
  selfLit?: number;
  /** Keep material parameters uniform across meshes so terrain batching merges maximally. */
  uniformSurface?: boolean;
}

export const SURFACE_PRESETS = {
  world: { roughness: 0.84, metalness: 0.08, env: 0.78, tint: 0.95, uniformSurface: true },
  armour: { roughness: 0.32, metalness: 0.38, env: 1.42, tint: 1.04, selfLit: 0.09 },
  spirit: { roughness: 0.40, metalness: 0.24, env: 1.56, tint: 1.09, selfLit: 0.20 },
  relic: { roughness: 0.18, metalness: 0.78, env: 1.88, tint: 1.12, selfLit: 0.16 },
} as const satisfies Record<string, SurfaceOptions>;

export type ProceduralIBLPreset = 'ether' | 'cauldron' | 'studio';

export interface WebGLEngineTelemetry {
  engine: 'ether-stage' | 'character-studio';
  drawCalls: number;
  triangles: number;
  geometries: number;
  textures: number;
  fps: number;
  avgFrameMs: number;
  quality: string;
  dpr: number;
  active: boolean;
  updatedAt: number;
}

export interface GlobalWebGLMetricsSnapshot {
  activeEngine: 'ether-stage' | 'character-studio' | null;
  drawCalls: number;
  triangles: number;
  geometries: number;
  textures: number;
  fps: number;
  avgFrameMs: number;
  quality: string;
  dpr: number;
  updatedAt: number;
  totals: {
    drawCalls: number;
    triangles: number;
    geometries: number;
    textures: number;
  };
  engines: Partial<Record<'ether-stage' | 'character-studio', Readonly<WebGLEngineTelemetry>>>;
}

declare global {
  interface Window {
    __RFO_WEBGL_METRICS__?: Readonly<GlobalWebGLMetricsSnapshot>;
  }
}

const _telemetryRegistry: Partial<Record<'ether-stage' | 'character-studio', WebGLEngineTelemetry>> = {};

function syncGlobalWebGLMetrics(): void {
  if (typeof window === 'undefined') return;
  const ether = _telemetryRegistry['ether-stage'];
  const studio = _telemetryRegistry['character-studio'];

  // Prefer the active foreground engine so flat fields always reflect what the user is viewing.
  const primary: WebGLEngineTelemetry | undefined =
    ether && ether.active
      ? ether
      : studio && studio.active
        ? studio
        : ether ?? studio;

  const list = [ether, studio].filter((e): e is WebGLEngineTelemetry => Boolean(e));
  const totals = list.reduce(
    (acc, item) => {
      acc.drawCalls += item.drawCalls;
      acc.triangles += item.triangles;
      acc.geometries += item.geometries;
      acc.textures += item.textures;
      return acc;
    },
    { drawCalls: 0, triangles: 0, geometries: 0, textures: 0 },
  );

  const snapshot: GlobalWebGLMetricsSnapshot = {
    activeEngine: primary?.engine ?? null,
    drawCalls: primary?.drawCalls ?? 0,
    triangles: primary?.triangles ?? 0,
    geometries: primary?.geometries ?? 0,
    textures: primary?.textures ?? 0,
    fps: primary?.fps ?? 0,
    avgFrameMs: primary?.avgFrameMs ?? 0,
    quality: primary?.quality ?? 'none',
    dpr: primary?.dpr ?? 1,
    updatedAt: primary?.updatedAt ?? performance.now(),
    totals,
    engines: {
      ...(ether ? { 'ether-stage': { ...ether } } : {}),
      ...(studio ? { 'character-studio': { ...studio } } : {}),
    },
  };

  window.__RFO_WEBGL_METRICS__ = snapshot;
}

export function publishWebGLMetrics(metrics: WebGLEngineTelemetry): void {
  _telemetryRegistry[metrics.engine] = { ...metrics };
  syncGlobalWebGLMetrics();
}

export function clearWebGLMetrics(engine: 'ether-stage' | 'character-studio'): void {
  delete _telemetryRegistry[engine];
  syncGlobalWebGLMetrics();
}

/**
 * Generates a high-dynamic-range procedural IBL environment map via PMREMGenerator.fromScene()
 * using >1.0 linear emissive light panels (modeled after Three.js RoomEnvironment) so PBR metals,
 * armor trim, Belcor staff, and wings receive physically grounded specular highlights without
 * external HDR network fetches or washing out authentic RF Online 4.15 diffuse textures.
 */
export function createProceduralIBL(
  pmrem: THREE.PMREMGenerator,
  preset: ProceduralIBLPreset,
  accentHex?: number,
): THREE.WebGLRenderTarget {
  const envScene = new THREE.Scene();
  const resources: Array<{ dispose: () => void }> = [];

  const trackGeo = <T extends THREE.BufferGeometry>(g: T): T => {
    resources.push(g);
    return g;
  };
  const trackMat = <T extends THREE.Material>(m: T): T => {
    resources.push(m);
    return m;
  };

  const addPanel = (
    colorHex: number,
    intensity: number,
    pos: [number, number, number],
    scale: [number, number, number],
    lookAtOrigin = true,
  ) => {
    const mat = trackMat(new THREE.MeshBasicMaterial({ side: THREE.DoubleSide }));
    mat.color.setHex(colorHex).multiplyScalar(intensity);
    const mesh = new THREE.Mesh(panelGeo, mat);
    mesh.position.set(pos[0], pos[1], pos[2]);
    mesh.scale.set(scale[0], scale[1], scale[2]);
    if (lookAtOrigin) mesh.lookAt(0, 0, 0);
    envScene.add(mesh);
  };

  const panelGeo = trackGeo(new THREE.PlaneGeometry(1, 1));
  const domeGeo = trackGeo(new THREE.SphereGeometry(42, 32, 20));

  if (preset === 'ether') {
    // Arctic stratosphere gradient dome (deep zenith -> icy horizon -> cool snow ground bounce)
    const domeMat = trackMat(
      new THREE.ShaderMaterial({
        side: THREE.BackSide,
        depthWrite: false,
        uniforms: {
          uZenith: { value: new THREE.Color(0x071326) },
          uMidSky: { value: new THREE.Color(0x284e76) },
          uHorizon: { value: new THREE.Color(0xa6c4de) },
          uGround: { value: new THREE.Color(0x223346) },
        },
        vertexShader: `
          varying vec3 vDir;
          void main() {
            vDir = normalize(position);
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: `
          uniform vec3 uZenith, uMidSky, uHorizon, uGround;
          varying vec3 vDir;
          void main() {
            float y = vDir.y;
            vec3 col;
            if (y >= 0.0) {
              float hBand = pow(1.0 - y, 2.4);
              col = mix(uZenith, uMidSky, smoothstep(0.0, 0.72, 1.0 - y));
              col = mix(col, uHorizon, hBand * 0.92);
            } else {
              col = mix(uHorizon * 0.78, uGround, smoothstep(0.0, 0.65, -y));
            }
            gl_FragColor = vec4(col, 1.0);
          }
        `,
      }),
    );
    envScene.add(new THREE.Mesh(domeGeo, domeMat));

    // Primary warm sovereign-gold solar key panel (matches keyLight azimuth)
    addPanel(0xffe7c2, 16.5, [-18, 13, -15], [9.5, 6.2, 1]);
    // Secondary crisp glacial sky-blue skylight strip
    addPanel(0x9bd0ff, 7.2, [-6, 22, 10], [16, 8, 1]);
    // Cool Ether rim panel for silhouette edge-glint on armor & blades
    addPanel(0x88c9f8, 11.5, [18, 9, 17], [10.5, 6.5, 1]);
    // Warm zenith gold bounce panel for metallic crown/shoulder specular depth
    addPanel(0xffdda4, 5.2, [4, 26, -6], [11, 11, 1]);
    // Broad soft horizon snow-bounce fill so shadowed armor planes retain sculptural detail
    addPanel(0x7ca0c4, 1.65, [0, -14, -10], [28, 18, 1]);
  } else if (preset === 'cauldron') {
    // Brooding volcanic obsidian dome (#0a0504 -> #24120c -> #5c2e1c) for Cauldron of Ash (v2)
    const domeMat = trackMat(
      new THREE.ShaderMaterial({
        side: THREE.BackSide,
        depthWrite: false,
        uniforms: {
          uZenith: { value: new THREE.Color(0x0a0504) },
          uMidSky: { value: new THREE.Color(0x24120c) },
          uHorizon: { value: new THREE.Color(0x5c2e1c) },
          uGround: { value: new THREE.Color(0x160906) },
        },
        vertexShader: `
          varying vec3 vDir;
          void main() {
            vDir = normalize(position);
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: `
          uniform vec3 uZenith, uMidSky, uHorizon, uGround;
          varying vec3 vDir;
          void main() {
            float y = vDir.y;
            vec3 col;
            if (y >= 0.0) {
              float hBand = pow(1.0 - y, 2.2);
              col = mix(uZenith, uMidSky, smoothstep(0.0, 0.72, 1.0 - y));
              col = mix(col, uHorizon, hBand * 0.94);
            } else {
              col = mix(uHorizon * 0.72, uGround, smoothstep(0.0, 0.65, -y));
            }
            gl_FragColor = vec4(col, 1.0);
          }
        `,
      }),
    );
    envScene.add(new THREE.Mesh(domeGeo, domeMat));

    const rimTint = accentHex ?? 0xe86a48;
    // Dramatic warm molten-gold key panel
    addPanel(0xffb978, 15.0, [-18, 13, -15], [9.5, 6.2, 1]);
    // Restrained ember-crimson rim strip for volcanic silhouette edge separation
    addPanel(rimTint, 9.5, [18, 9, 17], [10.5, 6.5, 1]);
    // Dark smoky charcoal-amber overhead fill so horizontal v2 basalt & obsidian never wash out
    addPanel(0x261d19, 1.15, [0, 24, 2], [12.0, 8.5, 1]);
    // Warm lava-glow floor bounce illuminating underside of armor and wings
    addPanel(0xc94a22, 2.4, [0, -14, -6], [26.0, 18.0, 1]);
  } else {
    // Character Studio: high-contrast obsidian cyclorama with calibrated 3-point HDR softboxes
    const domeMat = trackMat(
      new THREE.ShaderMaterial({
        side: THREE.BackSide,
        depthWrite: false,
        uniforms: {
          uZenith: { value: new THREE.Color(0x0b1220) },
          uHorizon: { value: new THREE.Color(0x1f3047) },
          uGround: { value: new THREE.Color(0x080c14) },
        },
        vertexShader: `
          varying vec3 vDir;
          void main() {
            vDir = normalize(position);
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: `
          uniform vec3 uZenith, uHorizon, uGround;
          varying vec3 vDir;
          void main() {
            float y = vDir.y;
            vec3 col = y >= 0.0
              ? mix(uHorizon, uZenith, smoothstep(0.0, 0.78, y))
              : mix(uHorizon * 0.65, uGround, smoothstep(0.0, 0.55, -y));
            gl_FragColor = vec4(col, 1.0);
          }
        `,
      }),
    );
    envScene.add(new THREE.Mesh(domeGeo, domeMat));

    const rimTint = accentHex ?? 0x8fc9ea;
    // Key 3/4 neutral-warm studio softbox
    addPanel(0xfff1dc, 13.5, [14, 13, 15], [9.5, 11.0, 1]);
    // Overhead warm gold zenith bounce softbox
    addPanel(0xffe2b0, 6.4, [0, 24, 2], [13.0, 11.0, 1]);
    // Faction-tinted crisp rim strip light
    addPanel(rimTint, 9.8, [-15, 10, -14], [7.5, 13.5, 1]);
    // Secondary cool steel fill strip for metallic contrast edges
    addPanel(0x9fc2e6, 4.4, [-16, 7, 12], [8.0, 10.0, 1]);
    // Subtle dark-slate floor bounce
    addPanel(0x304560, 1.15, [0, -16, 6], [20.0, 20.0, 1]);
  }

  const target = pmrem.fromScene(envScene, 0.04, 0.1, 100);

  for (const res of resources) {
    res.dispose();
  }
  return target;
}

/** Translucent crystal & wing materials authored with glTF alphaMode: "BLEND" (Absolute Zero & Infernal Dragonborn). */
const TRANSLUCENT_BLEND_PATTERN =
  /(AZ_Wings_IceCrystal|AZ_Wings_Core_Metal|AZ_Staff_Crown_Crystal|ID_Wings_FlameCrystal|ID_Wings_Core_Metal|ID_Staff_Crown_Crystal)/i;
/** Skin surfaces that must never receive fallback self-illumination. */
const SKIN_SURFACE_PATTERN = /skin/i;
/** Flagship hero weapon/staff surfaces calibrated for crisp AgX Relic bloom. */
const HERO_STAFF_SURFACE_PATTERN = /(AZ|ID)_Staff_/i;
/** Flagship hero wing surfaces calibrated for glacial/infernal emissive glow. */
const HERO_WING_SURFACE_PATTERN = /(AZ|ID)_Wings?_/i;

export function conditionMaterial(
  mat: THREE.Material | null | undefined,
  meshName: string,
  opts: SurfaceOptions,
  maxAnisotropy = 16,
): THREE.Material | null | undefined {
  if (!mat || mat.userData.__rf) return mat;
  mat.userData.__rf = true;

  const matName = mat.name || '';
  const combinedName = `${matName} ${meshName}`;
  const isEffect = EFFECT_PATTERN.test(matName) || EFFECT_PATTERN.test(meshName);
  const stdMat = mat as THREE.MeshStandardMaterial;
  const clampedAniso = Math.max(1, maxAnisotropy);

  for (const slot of ['map', 'emissiveMap', 'normalMap', 'roughnessMap', 'metalnessMap'] as const) {
    const tex = stdMat[slot];
    if (tex) {
      if (slot === 'map' || slot === 'emissiveMap') {
        tex.colorSpace = THREE.SRGBColorSpace;
      }
      tex.anisotropy = clampedAniso;
      tex.generateMipmaps = true;
      tex.magFilter = THREE.LinearFilter;
      tex.minFilter = THREE.LinearMipmapLinearFilter;
      tex.needsUpdate = true;
    }
  }

  if (isEffect) {
    mat.transparent = true;
    mat.blending = THREE.AdditiveBlending;
    mat.depthWrite = false;
    mat.side = THREE.DoubleSide;
    mat.toneMapped = false;
    mat.opacity = 0.85;
    if (stdMat.emissive) {
      stdMat.emissive.setHex(0xffffff);
      stdMat.emissiveIntensity = 1.0;
    }
  } else {
    const isTranslucentBlend = TRANSLUCENT_BLEND_PATTERN.test(combinedName);
    const isTwoSided =
      isTranslucentBlend ||
      mat.side === THREE.DoubleSide ||
      TWO_SIDED_PATTERN.test(matName) ||
      TWO_SIDED_PATTERN.test(meshName);

    if (isTranslucentBlend) {
      // Preserve authored glTF alphaMode: "BLEND" on Absolut Zero ice wings & staff crystal orb
      mat.transparent = true;
      mat.alphaTest = 0;
      mat.depthWrite = false;
      mat.side = THREE.DoubleSide;
    } else {
      mat.transparent = false;
      mat.alphaTest = 0.42;
      mat.depthWrite = true;
      mat.side = isTwoSided ? THREE.DoubleSide : THREE.FrontSide;
    }

    if (
      mat instanceof THREE.MeshStandardMaterial ||
      mat instanceof THREE.MeshPhysicalMaterial
    ) {
      let roughness = opts.roughness;
      let metalness = opts.metalness;
      let envIntensity = opts.env;

      // Subtle material-aware PBR calibration for characters/spirits/relics while keeping terrain uniform for draw-call batching
      if (!opts.uniformSurface) {
        if (ORGANIC_SURFACE_PATTERN.test(combinedName)) {
          roughness = Math.max(roughness, 0.72);
          metalness = Math.min(metalness, 0.05);
          envIntensity *= 0.72;
        } else if (CRYSTAL_SURFACE_PATTERN.test(combinedName)) {
          roughness = Math.min(roughness, isTranslucentBlend ? 0.18 : 0.24);
          metalness = isTranslucentBlend
            ? Math.min(metalness, 0.36)
            : Math.max(metalness, 0.34);
          envIntensity *= 1.18;
        } else if (METAL_TRIM_PATTERN.test(combinedName)) {
          roughness = Math.max(0.16, roughness * 0.82);
          metalness = Math.min(0.84, metalness + 0.14);
          envIntensity *= 1.14;
        }
      }

      mat.roughness = roughness;
      mat.metalness = metalness;
      mat.envMapIntensity = envIntensity;
      if (mat.color) mat.color.multiplyScalar(opts.tint);

      const isSkinSurface = SKIN_SURFACE_PATTERN.test(matName) || SKIN_SURFACE_PATTERN.test(meshName);
      if (isSkinSurface) {
        // Skin materials (AZ_Upper_Skin, AZ_Lower_Skin, ID_Upper_Skin, ID_Lower_Skin) must remain strictly non-emissive
        mat.emissiveIntensity = 0;
      } else if (mat.emissiveMap) {
        // Preserve authored dedicated emissiveMap & emissiveFactor (frost runes, molten veins, crystal cores & flame plumes)
        mat.emissiveMap.colorSpace = THREE.SRGBColorSpace;
        mat.emissiveMap.anisotropy = clampedAniso;
        mat.emissiveMap.needsUpdate = true;
        if (!mat.emissive || (mat.emissive.r === 0 && mat.emissive.g === 0 && mat.emissive.b === 0)) {
          mat.emissive = new THREE.Color(0xffffff);
        }
        if (HERO_STAFF_SURFACE_PATTERN.test(combinedName)) {
          mat.emissiveIntensity = 1.38;
        } else if (HERO_WING_SURFACE_PATTERN.test(combinedName)) {
          mat.emissiveIntensity = 1.24;
        } else {
          mat.emissiveIntensity = 1.22;
        }
      } else if (opts.selfLit && mat.map) {
        mat.emissiveMap = mat.map;
        mat.emissive = new THREE.Color(0xffffff);
        mat.emissiveIntensity = opts.selfLit;
      }
    }
  }

  mat.shadowSide = mat.side === THREE.DoubleSide ? THREE.DoubleSide : THREE.FrontSide;
  return mat;
}

export function conditionModel(
  root: THREE.Object3D,
  opts: SurfaceOptions,
  {
    cast = true,
    receive = true,
    cull = true,
    maxAnisotropy = 16,
  }: { cast?: boolean; receive?: boolean; cull?: boolean; maxAnisotropy?: number } = {},
): THREE.Object3D {
  const kill: THREE.Object3D[] = [];
  root.traverse((obj) => {
    if (JUNK_NODE_PATTERN.test(obj.name || '')) {
      if ((obj as THREE.Mesh).isMesh) kill.push(obj);
      return;
    }
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh && !(obj as THREE.SkinnedMesh).isSkinnedMesh) return;
    mesh.castShadow = cast;
    mesh.receiveShadow = receive;
    mesh.frustumCulled = cull;
    const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
    mats.forEach((m) => conditionMaterial(m, mesh.name || '', opts, maxAnisotropy));
  });
  kill.forEach((m) => {
    m.parent?.remove(m);
    disposeObject3D(m);
  });
  return root;
}

export function findBone(root: THREE.Object3D, name: string): THREE.Object3D | null {
  return root.getObjectByName(name) || root.getObjectByName(name.replace(/ /g, '_')) || null;
}

export function measureObject(obj: THREE.Object3D): THREE.Box3 {
  obj.updateWorldMatrix(true, true);
  const box = new THREE.Box3();
  obj.traverse((o) => {
    const mesh = o as THREE.Mesh;
    if (!mesh.isMesh && !(o as THREE.SkinnedMesh).isSkinnedMesh) return;
    if (!mesh.geometry) return;
    if (!mesh.geometry.boundingBox) mesh.geometry.computeBoundingBox();
    const b = mesh.geometry.boundingBox;
    if (!b || !Number.isFinite(b.min.x) || Math.abs(b.min.x) > 1e7) return;
    box.union(new THREE.Box3().copy(b).applyMatrix4(mesh.matrixWorld));
  });
  return box;
}

export function fitToHeight(obj: THREE.Object3D, targetHeight: number): THREE.Object3D {
  const box = measureObject(obj);
  const size = box.getSize(new THREE.Vector3());
  if (size.y <= 0.0001) return obj;
  obj.scale.multiplyScalar(targetHeight / size.y);
  return obj;
}

export function standOnOrigin(obj: THREE.Object3D): THREE.Object3D {
  const box = measureObject(obj);
  const centre = box.getCenter(new THREE.Vector3());
  obj.position.x -= centre.x;
  obj.position.z -= centre.z;
  obj.position.y -= box.min.y;
  return obj;
}

export function localBox(
  root: THREE.Object3D,
  accept?: (obj: THREE.Object3D) => boolean,
): THREE.Box3 {
  root.updateWorldMatrix(true, true);
  const inv = new THREE.Matrix4().copy(root.matrixWorld).invert();
  const box = new THREE.Box3();
  root.traverse((o) => {
    const mesh = o as THREE.Mesh;
    if (!mesh.geometry || (accept && !accept(o))) return;
    if (!mesh.geometry.boundingBox) mesh.geometry.computeBoundingBox();
    const b = mesh.geometry.boundingBox;
    if (!b || !Number.isFinite(b.min.x)) return;
    box.union(b.clone().applyMatrix4(new THREE.Matrix4().multiplyMatrices(inv, o.matrixWorld)));
  });
  return box;
}

const TEXTURE_SLOTS = [
  'map',
  'emissiveMap',
  'normalMap',
  'roughnessMap',
  'metalnessMap',
  'alphaMap',
  'aoMap',
  'bumpMap',
  'displacementMap',
  'envMap',
] as const;

export function disposeMaterial(
  material: THREE.Material | null | undefined,
  seenTextures?: Set<THREE.Texture>,
): void {
  if (!material) return;
  const matRecord = material as unknown as Record<string, unknown>;
  for (const slot of TEXTURE_SLOTS) {
    const tex = matRecord[slot];
    if (tex instanceof THREE.Texture) {
      if (!seenTextures || !seenTextures.has(tex)) {
        seenTextures?.add(tex);
        tex.dispose();
      }
    }
  }
  if (material instanceof THREE.ShaderMaterial && material.uniforms) {
    for (const uniform of Object.values(material.uniforms)) {
      if (uniform?.value instanceof THREE.Texture) {
        if (!seenTextures || !seenTextures.has(uniform.value)) {
          seenTextures?.add(uniform.value);
          uniform.value.dispose();
        }
      }
    }
  }
  material.dispose();
}

export function disposeObject3D(root: THREE.Object3D | null | undefined): void {
  if (!root) return;
  const geometries = new Set<THREE.BufferGeometry>();
  const materials = new Set<THREE.Material>();
  const textures = new Set<THREE.Texture>();
  const skeletons = new Set<THREE.Skeleton>();
  const lights = new Set<THREE.Light>();

  root.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (mesh.geometry) {
      geometries.add(mesh.geometry);
    }
    if (mesh.material) {
      if (Array.isArray(mesh.material)) {
        mesh.material.forEach((m) => {
          if (m) materials.add(m);
        });
      } else {
        materials.add(mesh.material);
      }
    }
    const skinned = obj as THREE.SkinnedMesh;
    if (skinned.isSkinnedMesh && skinned.skeleton) {
      skeletons.add(skinned.skeleton);
    }
    const light = obj as THREE.Light;
    if (light.isLight) {
      lights.add(light);
    }
  });

  for (const geo of geometries) {
    geo.dispose();
  }
  for (const mat of materials) {
    disposeMaterial(mat, textures);
  }
  for (const skel of skeletons) {
    skel.dispose();
  }
  for (const light of lights) {
    light.dispose();
  }
}

export function isWebGLAvailable(): boolean {
  try {
    const canvas = document.createElement('canvas');
    return !!(
      window.WebGLRenderingContext &&
      (canvas.getContext('webgl2') || canvas.getContext('webgl') || canvas.getContext('experimental-webgl'))
    );
  } catch {
    return false;
  }
}

/**
 * Creates a GLTFLoader pre-configured with the self-hosted MeshoptDecoder
 * so Meshopt-compressed sanctuary GLBs decode cleanly without external CDN fetches.
 */
export function createConfiguredGLTFLoader(manager?: THREE.LoadingManager): GLTFLoader {
  const loader = new GLTFLoader(manager);
  loader.setMeshoptDecoder(MeshoptDecoder);
  return loader;
}

/**
 * Smooth radial soft dark contact shadow disc resting at y = 0.015 with polygonOffset
 * so grounded characters & Animus sit naturally on the reflective mirror pool without z-fighting.
 */
export function createSoftContactShadow(
  radius: number,
  opacity = 0.78,
): THREE.Mesh<THREE.PlaneGeometry, THREE.MeshBasicMaterial> {
  const c = document.createElement('canvas');
  c.width = c.height = 128;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(64, 64, 3, 64, 64, 62);
    grd.addColorStop(0.0, 'rgba(3, 6, 12, 0.76)');
    grd.addColorStop(0.38, 'rgba(4, 8, 16, 0.44)');
    grd.addColorStop(0.72, 'rgba(4, 8, 16, 0.14)');
    grd.addColorStop(1.0, 'rgba(4, 8, 16, 0.0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 128, 128);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;

  const mat = new THREE.MeshBasicMaterial({
    map: tex,
    transparent: true,
    opacity,
    depthWrite: false,
    polygonOffset: true,
    polygonOffsetFactor: -1,
    polygonOffsetUnits: -1,
    fog: false,
  });

  const mesh = new THREE.Mesh(new THREE.PlaneGeometry(radius * 2, radius * 2), mat);
  mesh.rotation.x = -Math.PI / 2;
  mesh.position.y = 0.015;
  mesh.renderOrder = 2;
  mesh.name = 'SoftContactShadow';
  return mesh;
}

/**
 * Injects subtle physical grazing Fresnel rim lighting into MeshStandardMaterial / MeshPhysicalMaterial
 * meshes under `root`, driven by shared uniforms so Cora & Animus adapt dynamically between
 * Ether of Heaven (icy-gold aurora) and Cauldron of Ash (molten amber) without material rebuilds.
 * Chains safely with existing `onBeforeCompile` hooks (e.g. Animus dissolve shader).
 */
export function applyThemeRimFresnel(
  root: THREE.Object3D,
  rimColorUniform: { value: THREE.Color },
  rimStrengthUniform: { value: number },
): void {
  const patched = new Set<THREE.Material>();

  root.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh && !(obj as THREE.SkinnedMesh).isSkinnedMesh) return;
    const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];

    for (const mat of mats) {
      if (!mat || patched.has(mat) || mat.userData.__rfThemeRim) continue;
      if (mat.blending === THREE.AdditiveBlending) continue;
      if (
        !(mat instanceof THREE.MeshStandardMaterial) &&
        !(mat instanceof THREE.MeshPhysicalMaterial)
      ) {
        continue;
      }

      patched.add(mat);
      mat.userData.__rfThemeRim = true;

      const prevCacheKey = mat.customProgramCacheKey?.bind(mat);
      mat.customProgramCacheKey = () => {
        const base = prevCacheKey ? prevCacheKey() : '';
        return base ? `${base}|rf-theme-rim-v1` : 'rf-theme-rim-v1';
      };

      const prevOnBeforeCompile = mat.onBeforeCompile;
      mat.onBeforeCompile = (shader, renderer) => {
        if (prevOnBeforeCompile) {
          prevOnBeforeCompile.call(mat, shader, renderer);
        }
        shader.uniforms.uRfRimColor = rimColorUniform;
        shader.uniforms.uRfRimStrength = rimStrengthUniform;

        if (!shader.fragmentShader.includes('uniform vec3 uRfRimColor;')) {
          shader.fragmentShader = shader.fragmentShader.replace(
            '#include <common>',
            '#include <common>\nuniform vec3 uRfRimColor;\nuniform float uRfRimStrength;',
          );
        }

        if (
          !shader.fragmentShader.includes('_rfRimTerm') &&
          shader.fragmentShader.includes('#include <emissivemap_fragment>')
        ) {
          shader.fragmentShader = shader.fragmentShader.replace(
            '#include <emissivemap_fragment>',
            `#include <emissivemap_fragment>
            vec3 _rfRimViewDir = normalize( vViewPosition );
            float _rfRimNdotV = clamp( abs( dot( normalize( normal ), _rfRimViewDir ) ), 0.0, 1.0 );
            float _rfRimTerm = pow( 1.0 - _rfRimNdotV, 3.2 );
            totalEmissiveRadiance += uRfRimColor * ( _rfRimTerm * uRfRimStrength );`,
          );
        }
      };

      mat.needsUpdate = true;
    }
  });
}
