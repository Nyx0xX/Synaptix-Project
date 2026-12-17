import * as THREE from 'three';
import type { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';

import { disposeObject3D } from '../../shared/modelConditioning';
import { createAtmosphereSystem, type AtmosphereSystem } from '../shaders/atmosphereShaders';
import {
  createBrushedGoldMaterial,
  createIcebergMaterial,
  createObsidianDaisMaterial,
  updateBrushedGoldTheme,
  type SanctuaryTextureSet,
  type SharedSanctuaryUniforms,
} from '../shaders/icebergShader';
import { createMirrorPool, type MirrorPoolHandle } from '../shaders/mirrorPool';

export const ASSET_VERSION = 'sanctuary-v2';

export interface SanctuaryPortalDef {
  id: string;
  label: string;
  subtitle: string;
  route: string;
  x: number;
  y: number;
  z: number;
  yaw: number;
}

export interface SanctuaryShardDef {
  id: number;
  title: string;
  lore: string;
  x: number;
  y: number;
  z: number;
}

export interface SanctuaryObstacleDef {
  x: number;
  z: number;
  radius: number;
}

export interface SanctuaryHeightmap {
  version: number;
  size: number;
  halfExtent: number;
  walkableRadius: number;
  daisRadius: number;
  poolRadius: number;
  poolY: number;
  daisTopY: number;
  portals: SanctuaryPortalDef[];
  shards: SanctuaryShardDef[];
  obstacles: SanctuaryObstacleDef[];
  heights: number[];
  walkable?: number[];
}

export interface SanctuaryWorldHandle {
  group: THREE.Group;
  heightmap: SanctuaryHeightmap;
  textures: SanctuaryTextureSet;
  mirrorPool: MirrorPoolHandle;
  atmosphere: AtmosphereSystem;
  portals: ReadonlyArray<SanctuaryPortalDef>;
  shards: ReadonlyArray<SanctuaryShardDef>;
  obstacles: ReadonlyArray<SanctuaryObstacleDef>;
  sampleHeight(x: number, z: number): number;
  isWalkable(x: number, z: number): boolean;
  setShardLit(index: number, lit: boolean): void;
  setNearestPortal(portalId: string | null): void;
  setThemeMix(mix: number): void;
  setAuroraIntensity(v: number): void;
  setReflectionScale(scale: number, width: number, height: number, dpr: number): void;
  update(
    dt: number,
    elapsed: number,
    cameraPos: THREE.Vector3,
    heroPos: THREE.Vector3,
    reducedMotion: boolean,
  ): void;
  dispose(): void;
}

interface ArchipelagoSpec {
  meshName: string;
  x: number;
  y: number;
  z: number;
  scale: number;
  rotY: number;
  tiltX: number;
  tiltZ: number;
  bobAmp: number;
  bobSpeed: number;
  phase: number;
}

// 34 artfully composed floating archipelago monoliths, crystal spires, broken bridges & clusters
// matching lookdev_v1 & lookdev_v2:
// - 3 dramatic BrokenBridge_0 spans in the scenic midground left/right flanks angled toward the dais
// - Giant CrystalSpire_0/1 pushed back (r = 56..86m) strictly outside the wide panoramic -Z window
//   (|x| < 22m for z < 0) so ZERO spires photobomb Cora, Animus, Aurora Borealis, or Planet Novus!
// - Distant lower islets (y = -15..-7) add epic abyss depth beneath the curved horizon.
const ARCHIPELAGO_SPECS: readonly ArchipelagoSpec[] = [
  // 3 Midground Broken Bridges angled dramatically toward the central sanctuary (lookdev_v1 & lookdev_v2)
  { meshName: 'BrokenBridge_0', x: -32.0, y: -0.5, z: -5.0, scale: 1.12, rotY: 0.16, tiltX: 0.05, tiltZ: 0.06, bobAmp: 0.24, bobSpeed: 0.26, phase: 0.6 },
  { meshName: 'BrokenBridge_0', x: 34.0, y: -0.2, z: -9.0, scale: 1.08, rotY: -0.28, tiltX: -0.04, tiltZ: -0.06, bobAmp: 0.26, bobSpeed: 0.28, phase: 2.1 },
  { meshName: 'BrokenBridge_0', x: -36.0, y: -3.2, z: 14.0, scale: 1.16, rotY: -0.44, tiltX: 0.06, tiltZ: 0.08, bobAmp: 0.28, bobSpeed: 0.24, phase: 3.8 },

  // Scenic Left Flank (-X, z < 0) — clear of |x| < 22 panoramic window
  { meshName: 'IceChunk_2', x: -46.0, y: -2.2, z: -26.0, scale: 1.28, rotY: 0.52, tiltX: 0.04, tiltZ: -0.05, bobAmp: 0.32, bobSpeed: 0.22, phase: 0.3 },
  { meshName: 'CrystalSpire_0', x: -44.0, y: 1.6, z: -52.0, scale: 1.32, rotY: 1.15, tiltX: -0.05, tiltZ: 0.06, bobAmp: 0.38, bobSpeed: 0.20, phase: 1.4 },
  { meshName: 'IceChunk_0', x: -58.0, y: -5.8, z: -18.0, scale: 1.35, rotY: 2.10, tiltX: -0.03, tiltZ: 0.04, bobAmp: 0.34, bobSpeed: 0.19, phase: 3.4 },
  { meshName: 'ShardCluster_0', x: -34.0, y: 2.4, z: -22.0, scale: 0.88, rotY: 0.88, tiltX: 0.08, tiltZ: -0.06, bobAmp: 0.42, bobSpeed: 0.34, phase: 0.9 },
  { meshName: 'CrystalSpire_1', x: -64.0, y: 0.6, z: -34.0, scale: 1.24, rotY: 2.85, tiltX: 0.04, tiltZ: -0.06, bobAmp: 0.34, bobSpeed: 0.24, phase: 4.2 },
  { meshName: 'IceChunk_3', x: -52.0, y: -9.8, z: -46.0, scale: 1.42, rotY: 1.42, tiltX: 0.02, tiltZ: 0.05, bobAmp: 0.28, bobSpeed: 0.20, phase: 5.1 },

  // Scenic Right Flank (+X, z < 0) — clear of |x| < 22 panoramic window
  { meshName: 'IceChunk_2', x: 48.0, y: -2.4, z: -24.0, scale: 1.30, rotY: -0.78, tiltX: -0.04, tiltZ: 0.05, bobAmp: 0.33, bobSpeed: 0.22, phase: 1.9 },
  { meshName: 'CrystalSpire_0', x: 46.0, y: 2.2, z: -56.0, scale: 1.36, rotY: 0.44, tiltX: 0.06, tiltZ: -0.06, bobAmp: 0.40, bobSpeed: 0.19, phase: 2.8 },
  { meshName: 'IceChunk_0', x: 56.0, y: -4.8, z: -16.0, scale: 1.24, rotY: 1.75, tiltX: 0.05, tiltZ: -0.03, bobAmp: 0.34, bobSpeed: 0.23, phase: 3.9 },
  { meshName: 'ShardCluster_0', x: 35.0, y: 2.0, z: -23.0, scale: 0.86, rotY: -1.24, tiltX: -0.07, tiltZ: 0.06, bobAmp: 0.44, bobSpeed: 0.36, phase: 4.7 },
  { meshName: 'CrystalSpire_1', x: 66.0, y: 0.2, z: -38.0, scale: 1.28, rotY: 2.15, tiltX: -0.04, tiltZ: 0.05, bobAmp: 0.36, bobSpeed: 0.21, phase: 5.6 },
  { meshName: 'IceChunk_1', x: 42.0, y: -3.2, z: -38.0, scale: 1.14, rotY: 0.96, tiltX: 0.03, tiltZ: 0.04, bobAmp: 0.30, bobSpeed: 0.26, phase: 1.2 },

  // Deep Lower Horizon Rim (far below the -Z Novus/Aurora corridor, y = -15.5..-10.5)
  { meshName: 'IceChunk_1', x: -24.0, y: -11.8, z: -64.0, scale: 1.38, rotY: 0.35, tiltX: 0.03, tiltZ: -0.04, bobAmp: 0.26, bobSpeed: 0.18, phase: 2.4 },
  { meshName: 'IceChunk_1', x: 26.0, y: -12.6, z: -68.0, scale: 1.44, rotY: -0.92, tiltX: -0.04, tiltZ: 0.03, bobAmp: 0.24, bobSpeed: 0.17, phase: 4.1 },
  { meshName: 'IceChunk_3', x: -4.0, y: -15.8, z: -76.0, scale: 1.48, rotY: 1.18, tiltX: 0.02, tiltZ: -0.02, bobAmp: 0.22, bobSpeed: 0.16, phase: 0.8 },

  // Western Wing (-X, z near 0..+24)
  { meshName: 'IceChunk_0', x: -52.0, y: -3.6, z: 4.0, scale: 1.22, rotY: 2.45, tiltX: 0.04, tiltZ: -0.05, bobAmp: 0.31, bobSpeed: 0.23, phase: 3.1 },
  { meshName: 'CrystalSpire_0', x: -68.0, y: 1.4, z: 16.0, scale: 1.32, rotY: -1.62, tiltX: -0.05, tiltZ: 0.05, bobAmp: 0.38, bobSpeed: 0.20, phase: 5.3 },
  { meshName: 'IceChunk_3', x: -42.0, y: -1.2, z: 24.0, scale: 0.96, rotY: 0.74, tiltX: 0.06, tiltZ: -0.04, bobAmp: 0.32, bobSpeed: 0.31, phase: 1.6 },
  { meshName: 'IceChunk_1', x: -56.0, y: -5.4, z: 32.0, scale: 1.18, rotY: 2.88, tiltX: -0.03, tiltZ: 0.06, bobAmp: 0.29, bobSpeed: 0.25, phase: 2.7 },

  // Eastern Wing (+X, z near 0..+26)
  { meshName: 'IceChunk_0', x: 52.0, y: -3.2, z: 6.0, scale: 1.24, rotY: -2.14, tiltX: -0.05, tiltZ: 0.04, bobAmp: 0.33, bobSpeed: 0.22, phase: 0.4 },
  { meshName: 'CrystalSpire_0', x: 66.0, y: 1.8, z: 20.0, scale: 1.34, rotY: 1.88, tiltX: 0.05, tiltZ: -0.05, bobAmp: 0.39, bobSpeed: 0.19, phase: 2.2 },
  { meshName: 'IceChunk_3', x: 40.0, y: -0.6, z: 22.0, scale: 0.94, rotY: -0.58, tiltX: -0.06, tiltZ: 0.05, bobAmp: 0.34, bobSpeed: 0.32, phase: 4.5 },
  { meshName: 'IceChunk_1', x: 54.0, y: -4.2, z: 34.0, scale: 1.18, rotY: 2.34, tiltX: 0.05, tiltZ: 0.06, bobAmp: 0.29, bobSpeed: 0.25, phase: 3.7 },

  // Southern / Behind-Hero Arc (+Z — visible in Explore & 360 Photo Mode, kept clear of aerial camera at (0, 16.5, 40.5))
  { meshName: 'IceChunk_2', x: 34.0, y: -4.4, z: 54.0, scale: 1.30, rotY: 1.12, tiltX: 0.03, tiltZ: -0.05, bobAmp: 0.32, bobSpeed: 0.21, phase: 1.1 },
  { meshName: 'CrystalSpire_1', x: 48.0, y: 1.2, z: 58.0, scale: 1.22, rotY: -0.84, tiltX: -0.05, tiltZ: 0.06, bobAmp: 0.36, bobSpeed: 0.24, phase: 2.9 },
  { meshName: 'IceChunk_1', x: 16.0, y: -8.8, z: 68.0, scale: 1.40, rotY: 2.55, tiltX: 0.04, tiltZ: 0.03, bobAmp: 0.28, bobSpeed: 0.19, phase: 4.8 },
  { meshName: 'ShardCluster_0', x: -24.0, y: 1.8, z: 48.0, scale: 0.92, rotY: 0.32, tiltX: 0.07, tiltZ: -0.07, bobAmp: 0.42, bobSpeed: 0.33, phase: 0.7 },
  { meshName: 'IceChunk_2', x: -34.0, y: -4.2, z: 56.0, scale: 1.28, rotY: -1.45, tiltX: -0.04, tiltZ: 0.05, bobAmp: 0.34, bobSpeed: 0.22, phase: 3.3 },
  { meshName: 'CrystalSpire_1', x: -50.0, y: 1.0, z: 60.0, scale: 1.24, rotY: 1.62, tiltX: 0.05, tiltZ: -0.05, bobAmp: 0.37, bobSpeed: 0.20, phase: 5.4 },
  { meshName: 'IceChunk_0', x: -18.0, y: -9.2, z: 72.0, scale: 1.36, rotY: -2.72, tiltX: -0.03, tiltZ: -0.04, bobAmp: 0.29, bobSpeed: 0.18, phase: 1.8 },
  { meshName: 'IceChunk_3', x: 28.0, y: -5.4, z: 42.0, scale: 0.90, rotY: 2.04, tiltX: -0.05, tiltZ: 0.06, bobAmp: 0.34, bobSpeed: 0.30, phase: 2.5 },
];

// Module-level scratch objects for zero-GC instanced matrix updates & color morphing
const _instPos = new THREE.Vector3();
const _instEuler = new THREE.Euler(0, 0, 0, 'YXZ');
const _instQuat = new THREE.Quaternion();
const _instScale = new THREE.Vector3();
const _instMat = new THREE.Matrix4();

const _runeColorV1 = new THREE.Color(0xc89a45);
const _runeColorV2 = new THREE.Color(0xe67a32);
const _runeTemp = new THREE.Color();
const _portalColorV1 = new THREE.Color(0x6ad6ff);
const _portalColorV2 = new THREE.Color(0xff8a38);
const _portalTemp = new THREE.Color();
const _shardColorV1 = new THREE.Color(0xf2c464);
const _shardColorV2 = new THREE.Color(0xff8e36);
const _shardTemp = new THREE.Color();

function expDecay(current: number, target: number, lambda: number, dt: number): number {
  return target + (current - target) * Math.exp(-lambda * dt);
}

/**
 * Loads all 15 seamless/radial WebP textures for the Sanctuary PBR shaders with exact color-space
 * and wrapping configuration.
 */
export async function loadSanctuaryTextures(
  loader: THREE.TextureLoader,
  maxAniso: number,
): Promise<SanctuaryTextureSet> {
  const clampedAniso = Math.max(1, maxAniso);

  const loadTex = async (
    filename: string,
    srgb: boolean,
    clamp = false,
  ): Promise<THREE.Texture> => {
    const tex = await loader.loadAsync(`/textures/sanctuary/${filename}?v=${ASSET_VERSION}`);
    tex.colorSpace = srgb ? THREE.SRGBColorSpace : THREE.NoColorSpace;
    tex.wrapS = clamp ? THREE.ClampToEdgeWrapping : THREE.RepeatWrapping;
    tex.wrapT = clamp ? THREE.ClampToEdgeWrapping : THREE.RepeatWrapping;
    tex.anisotropy = clampedAniso;
    tex.generateMipmaps = true;
    tex.minFilter = THREE.LinearMipmapLinearFilter;
    tex.magFilter = THREE.LinearFilter;
    tex.needsUpdate = true;
    return tex;
  };

  const [
    glacialIceAlbedo,
    glacialIceNormal,
    glacialIceRoughness,
    glacialIceCracksMask,
    snowAlbedo,
    snowNormal,
    snowSparkleMask,
    basaltAlbedo,
    basaltNormal,
    basaltMagmaMask,
    obsidianAlbedo,
    obsidianNormal,
    brushedGoldRoughness,
    frostPoolMask,
    cloudNoiseFbm,
  ] = await Promise.all([
    loadTex('glacial_ice_albedo.webp', true),
    loadTex('glacial_ice_normal.webp', false),
    loadTex('glacial_ice_roughness.webp', false),
    loadTex('glacial_ice_cracks_mask.webp', false),
    loadTex('snow_albedo.webp', true),
    loadTex('snow_normal.webp', false),
    loadTex('snow_sparkle_mask.webp', false),
    loadTex('basalt_albedo.webp', true),
    loadTex('basalt_normal.webp', false),
    loadTex('basalt_magma_mask.webp', false),
    loadTex('obsidian_albedo.webp', true),
    loadTex('obsidian_normal.webp', false),
    loadTex('brushed_gold_roughness.webp', false),
    loadTex('frost_pool_mask.webp', false, true),
    loadTex('cloud_noise_fbm.webp', false),
  ]);

  return {
    glacialIceAlbedo,
    glacialIceNormal,
    glacialIceRoughness,
    glacialIceCracksMask,
    snowAlbedo,
    snowNormal,
    snowSparkleMask,
    basaltAlbedo,
    basaltNormal,
    basaltMagmaMask,
    obsidianAlbedo,
    obsidianNormal,
    brushedGoldRoughness,
    frostPoolMask,
    cloudNoiseFbm,
  };
}

interface PortalRuntime {
  def: SanctuaryPortalDef;
  group: THREE.Group;
  apex: THREE.Object3D | null;
  apexBaseY: number;
  runeMat: THREE.MeshStandardMaterial;
  apexMat: THREE.MeshStandardMaterial;
  proximityGlow: number;
}

interface ShardRuntime {
  def: SanctuaryShardDef;
  group: THREE.Group;
  core: THREE.Object3D | null;
  ring: THREE.Object3D | null;
  coreMat: THREE.MeshStandardMaterial;
  baseY: number;
  collected: boolean;
}

interface InstancedBatch {
  mesh: THREE.InstancedMesh;
  specs: ArchipelagoSpec[];
}

/**
 * Loads and assembles the Floating Glacial Iceberg Sanctuary world:
 * - Hero fractured iceberg + 4 obsidian bastion staircases
 * - Central obsidian & brushed-gold Ether Crest Dais + 5 collectible shard rune sockets
 * - Planar reflective frozen mirror pool inside the dais basin
 * - Multi-layer stratospheric atmosphere (sky dome, Planet Novus limb, cloud sea, aurora, god rays)
 * - 4 Runestone Obelisk portals & 5 collectible Ether Shards
 * - 34 instanced floating archipelago monoliths & crystal spires
 */
export async function loadSanctuaryWorld(
  gltfLoader: GLTFLoader,
  textureLoader: THREE.TextureLoader,
  maxAniso: number,
  sharedUniforms: SharedSanctuaryUniforms,
  onProgress?: (fraction: number, label: string) => void,
): Promise<SanctuaryWorldHandle> {
  onProgress?.(0.05, 'Streaming Sanctuary glacier & atmosphere');

  const fetchHeightmap = async (): Promise<SanctuaryHeightmap> => {
    const resp = await fetch(`/models/sanctuary/sanctuary_heightmap.json?v=${ASSET_VERSION}`);
    if (!resp.ok) {
      throw new Error(`Failed to load sanctuary heightmap (${resp.status})`);
    }
    return (await resp.json()) as SanctuaryHeightmap;
  };

  const [
    textures,
    heightmap,
    gIceberg,
    gDais,
    gObelisk,
    gArchipelago,
    gShard,
  ] = await Promise.all([
    loadSanctuaryTextures(textureLoader, maxAniso),
    fetchHeightmap(),
    gltfLoader.loadAsync(`/models/sanctuary/hero_iceberg.glb?v=${ASSET_VERSION}`),
    gltfLoader.loadAsync(`/models/sanctuary/sanctuary_dais.glb?v=${ASSET_VERSION}`),
    gltfLoader.loadAsync(`/models/sanctuary/runestone_obelisk.glb?v=${ASSET_VERSION}`),
    gltfLoader.loadAsync(`/models/sanctuary/archipelago_pack.glb?v=${ASSET_VERSION}`),
    gltfLoader.loadAsync(`/models/sanctuary/ether_shard.glb?v=${ASSET_VERSION}`),
  ]);

  onProgress?.(0.75, 'Forging glacial shaders & mirror pool');

  sharedUniforms.uWalkableRadius.value = heightmap.walkableRadius;

  const worldGroup = new THREE.Group();
  worldGroup.name = 'SanctuaryWorldRoot';

  const ownedMaterials: THREE.Material[] = [];
  const trackMat = <T extends THREE.Material>(m: T): T => {
    ownedMaterials.push(m);
    return m;
  };

  const icebergMat = trackMat(createIcebergMaterial(textures, sharedUniforms));
  const instancedIceMat = trackMat(
    createIcebergMaterial(textures, sharedUniforms, { isInstanced: true }),
  );
  const instancedCrystalMat = trackMat(
    createIcebergMaterial(textures, sharedUniforms, { isCrystal: true, isInstanced: true }),
  );
  const obsidianMat = trackMat(createObsidianDaisMaterial(textures, sharedUniforms));
  // Match createObsidianDaisMaterial's restrained envMapIntensity so horizontal Dais_ObsidianBase & BastionStairs stay pitch-obsidian
  obsidianMat.envMapIntensity = 0.18;

  const goldMat = trackMat(createBrushedGoldMaterial(textures, sharedUniforms));
  goldMat.envMapIntensity = 1.05;

  // Restrained burnished antique gold inlay for recessed crest rings (zero neon cream glow!)
  const crestInlayMat = trackMat(
    new THREE.MeshStandardMaterial({
      color: 0xa87e38,
      emissive: _runeColorV1.clone(),
      emissiveIntensity: 0.24,
      roughness: 0.30,
      metalness: 0.86,
      envMapIntensity: 0.95,
    }),
  );

  // Dispose original placeholder materials from GLBs when swapping to our custom PBR shaders
  const replaceMaterial = (mesh: THREE.Mesh, nextMat: THREE.Material): void => {
    const prev = mesh.material;
    mesh.material = nextMat;
    if (Array.isArray(prev)) {
      prev.forEach((m) => m?.dispose());
    } else if (prev) {
      prev.dispose();
    }
  };

  // 1. Hero Iceberg + 4 Bastion Staircases
  const heroIceberg = gIceberg.scene;
  heroIceberg.name = 'HeroIcebergRoot';
  heroIceberg.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh) return;
    const isStair = /^BastionStairs/i.test(mesh.name);
    replaceMaterial(mesh, isStair ? obsidianMat : icebergMat);
    mesh.receiveShadow = true;
    mesh.castShadow = isStair;
    mesh.matrixAutoUpdate = false;
    mesh.updateMatrix();
  });
  worldGroup.add(heroIceberg);

  // 2. Central Sanctuary Dais + 5 Shard Rune Sockets
  const dais = gDais.scene;
  dais.name = 'SanctuaryDaisRoot';
  const shardRuneMats: Array<THREE.MeshStandardMaterial | null> = [null, null, null, null, null];
  const shardLitState: boolean[] = [false, false, false, false, false];

  dais.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh) return;
    const name = mesh.name;
    if (name === 'Dais_ObsidianBase' || name === 'Dais_PoolBed') {
      replaceMaterial(mesh, obsidianMat);
      mesh.receiveShadow = true;
      mesh.castShadow = name === 'Dais_ObsidianBase';
    } else if (name === 'Dais_GoldTrim' || name === 'Crest_FourPointStar') {
      // Sculpted burnished antique-gold outer chevron triangles & rim trim (zero blown-out cream emissive)
      replaceMaterial(mesh, goldMat);
      mesh.receiveShadow = true;
      mesh.castShadow = name === 'Dais_GoldTrim';
    } else if (name === 'Crest_OuterDashedRing' || name === 'Crest_InnerRing') {
      replaceMaterial(mesh, crestInlayMat);
      mesh.receiveShadow = true;
      mesh.castShadow = false;
    } else if (/^ShardRune_(\d)$/.test(name)) {
      const idx = Number(name.slice('ShardRune_'.length));
      const runeMat = trackMat(
        new THREE.MeshStandardMaterial({
          color: 0x2a3038,
          emissive: _runeColorV1.clone(),
          emissiveIntensity: 0.12,
          roughness: 0.32,
          metalness: 0.65,
        }),
      );
      replaceMaterial(mesh, runeMat);
      mesh.receiveShadow = false;
      mesh.castShadow = false;
      if (idx >= 0 && idx < 5) {
        shardRuneMats[idx] = runeMat;
      }
    } else {
      replaceMaterial(mesh, obsidianMat);
      mesh.receiveShadow = true;
      mesh.castShadow = false;
    }
    mesh.matrixAutoUpdate = false;
    mesh.updateMatrix();
  });
  worldGroup.add(dais);

  // 3. Frozen Planar Mirror Pool inside the dais basin
  const mirrorPool = createMirrorPool(textures, sharedUniforms, {
    radius: heightmap.poolRadius,
    y: heightmap.poolY,
  });
  worldGroup.add(mirrorPool.object);

  // 4. Stratospheric Atmosphere (Sky Dome, Planet Novus Limb, Cloud Sea, Aurora, God Rays)
  const atmosphere = createAtmosphereSystem(textures, sharedUniforms);
  worldGroup.add(atmosphere.group);

  // 5. Four Runestone Obelisk Portals at exact heightmap coordinates
  const portalsGroup = new THREE.Group();
  portalsGroup.name = 'SanctuaryPortalsGroup';
  const portalRuntimes: PortalRuntime[] = [];

  for (const portalDef of heightmap.portals) {
    const clone = gObelisk.scene.clone(true);
    clone.name = `PortalObelisk_${portalDef.id}`;
    clone.position.set(portalDef.x, portalDef.y - 0.04, portalDef.z);
    clone.rotation.y = portalDef.yaw;

    const runeMat = trackMat(
      new THREE.MeshStandardMaterial({
        color: 0x8fdfff,
        emissive: _portalColorV1.clone(),
        emissiveIntensity: 1.45,
        roughness: 0.22,
        metalness: 0.2,
      }),
    );
    const apexMat = trackMat(
      new THREE.MeshStandardMaterial({
        color: 0xb6ecff,
        emissive: _portalColorV1.clone(),
        emissiveIntensity: 1.85,
        roughness: 0.12,
        metalness: 0.35,
        envMapIntensity: 1.8,
      }),
    );

    let apex: THREE.Object3D | null = null;
    let apexBaseY = 5.4;

    clone.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh) return;
      if (mesh.name === 'Obelisk_Body') {
        mesh.material = obsidianMat;
        mesh.castShadow = true;
        mesh.receiveShadow = true;
      } else if (mesh.name === 'Obelisk_GoldTrim') {
        mesh.material = goldMat;
        mesh.castShadow = true;
        mesh.receiveShadow = true;
      } else if (mesh.name === 'Obelisk_Runes') {
        mesh.material = runeMat;
        mesh.castShadow = false;
        mesh.receiveShadow = false;
      } else if (mesh.name === 'Obelisk_Apex') {
        mesh.material = apexMat;
        mesh.castShadow = false;
        mesh.receiveShadow = false;
        apex = mesh;
        apexBaseY = mesh.position.y;
      } else {
        mesh.material = obsidianMat;
      }
    });

    portalsGroup.add(clone);
    portalRuntimes.push({
      def: portalDef,
      group: clone,
      apex,
      apexBaseY,
      runeMat,
      apexMat,
      proximityGlow: 0,
    });
  }
  worldGroup.add(portalsGroup);

  // Dispose only the template placeholder materials on gObelisk.scene (geometries are shared with clones!)
  gObelisk.scene.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh) return;
    if (Array.isArray(mesh.material)) mesh.material.forEach((m) => m?.dispose());
    else mesh.material?.dispose();
  });

  // 6. Five Collectible Ether Shards
  const shardsGroup = new THREE.Group();
  shardsGroup.name = 'SanctuaryShardsGroup';
  const shardRuntimes: ShardRuntime[] = [];

  for (const shardDef of heightmap.shards) {
    const clone = gShard.scene.clone(true);
    clone.name = `EtherShard_${shardDef.id}`;
    const baseY = shardDef.y + 1.15;
    clone.position.set(shardDef.x, baseY, shardDef.z);

    const coreMat = trackMat(
      new THREE.MeshStandardMaterial({
        color: 0xf2c464,
        emissive: _shardColorV1.clone(),
        emissiveIntensity: 1.48,
        roughness: 0.14,
        metalness: 0.28,
        envMapIntensity: 1.5,
      }),
    );

    let core: THREE.Object3D | null = null;
    let ring: THREE.Object3D | null = null;

    clone.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh) return;
      if (mesh.name === 'EtherShard_Core') {
        mesh.material = coreMat;
        mesh.castShadow = false;
        mesh.receiveShadow = false;
        core = mesh;
      } else if (mesh.name === 'EtherShard_Ring') {
        mesh.material = goldMat;
        mesh.castShadow = false;
        mesh.receiveShadow = false;
        ring = mesh;
      }
    });

    shardsGroup.add(clone);
    shardRuntimes.push({
      def: shardDef,
      group: clone,
      core,
      ring,
      coreMat,
      baseY,
      collected: false,
    });
  }
  worldGroup.add(shardsGroup);

  gShard.scene.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh) return;
    if (Array.isArray(mesh.material)) mesh.material.forEach((m) => m?.dispose());
    else mesh.material?.dispose();
  });

  // 7. 34 Floating Archipelago InstancedMesh monoliths & crystal spires
  const archipelagoGroup = new THREE.Group();
  archipelagoGroup.name = 'FloatingArchipelagoGroup';

  const sourceGeometries = new Map<string, THREE.BufferGeometry>();
  gArchipelago.scene.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (!mesh.isMesh || !mesh.geometry) return;
    sourceGeometries.set(mesh.name, mesh.geometry);
    if (Array.isArray(mesh.material)) mesh.material.forEach((m) => m?.dispose());
    else mesh.material?.dispose();
  });

  const groupedSpecs = new Map<string, ArchipelagoSpec[]>();
  for (const spec of ARCHIPELAGO_SPECS) {
    let bucket = groupedSpecs.get(spec.meshName);
    if (!bucket) {
      bucket = [];
      groupedSpecs.set(spec.meshName, bucket);
    }
    bucket.push(spec);
  }

  const instancedBatches: InstancedBatch[] = [];
  for (const [meshName, specs] of groupedSpecs.entries()) {
    const geo = sourceGeometries.get(meshName);
    if (!geo || specs.length === 0) continue;
    const isCrystal = /^CrystalSpire|^ShardCluster/i.test(meshName);
    const mat = isCrystal ? instancedCrystalMat : instancedIceMat;
    const inst = new THREE.InstancedMesh(geo, mat, specs.length);
    inst.name = `ArchipelagoInstanced_${meshName}`;
    inst.castShadow = false;
    inst.receiveShadow = false;
    inst.frustumCulled = false;

    for (let i = 0; i < specs.length; i++) {
      const s = specs[i]!;
      _instPos.set(s.x, s.y, s.z);
      _instEuler.set(s.tiltX, s.rotY, s.tiltZ, 'YXZ');
      _instQuat.setFromEuler(_instEuler);
      _instScale.setScalar(s.scale);
      _instMat.compose(_instPos, _instQuat, _instScale);
      inst.setMatrixAt(i, _instMat);
    }
    inst.instanceMatrix.needsUpdate = true;
    archipelagoGroup.add(inst);
    instancedBatches.push({ mesh: inst, specs });
  }
  worldGroup.add(archipelagoGroup);

  // 8. Bilinear height sampling & walkability query
  const hmSize = heightmap.size;
  const hmHalf = heightmap.halfExtent;
  const hmInvSpan = 1 / (hmHalf * 2);
  const hmHeights = heightmap.heights;
  const hmWalkable = heightmap.walkable;

  const sampleHeight = (x: number, z: number): number => {
    const rSq = x * x + z * z;
    if (rSq <= heightmap.poolRadius * heightmap.poolRadius) {
      return heightmap.daisTopY;
    }

    const u = THREE.MathUtils.clamp((x + hmHalf) * hmInvSpan, 0, 1) * (hmSize - 1);
    const v = THREE.MathUtils.clamp((z + hmHalf) * hmInvSpan, 0, 1) * (hmSize - 1);
    const x0 = Math.floor(u);
    const z0 = Math.floor(v);
    const x1 = Math.min(x0 + 1, hmSize - 1);
    const z1 = Math.min(z0 + 1, hmSize - 1);
    const tx = u - x0;
    const tz = v - z0;

    const h00 = hmHeights[z0 * hmSize + x0] ?? -2.0;
    const h10 = hmHeights[z0 * hmSize + x1] ?? -2.0;
    const h01 = hmHeights[z1 * hmSize + x0] ?? -2.0;
    const h11 = hmHeights[z1 * hmSize + x1] ?? -2.0;

    // Avoid blending valid cliff heights with -2.0 void sentinels right on the outer edge
    const valid00 = h00 > -1.5;
    const valid10 = h10 > -1.5;
    const valid01 = h01 > -1.5;
    const valid11 = h11 > -1.5;

    let sampled: number;
    if (valid00 && valid10 && valid01 && valid11) {
      const a = h00 + (h10 - h00) * tx;
      const b = h01 + (h11 - h01) * tx;
      sampled = a + (b - a) * tz;
    } else {
      let sum = 0;
      let wSum = 0;
      const w00 = (1 - tx) * (1 - tz);
      const w10 = tx * (1 - tz);
      const w01 = (1 - tx) * tz;
      const w11 = tx * tz;
      if (valid00) { sum += h00 * w00; wSum += w00; }
      if (valid10) { sum += h10 * w10; wSum += w10; }
      if (valid01) { sum += h01 * w01; wSum += w01; }
      if (valid11) { sum += h11 * w11; wSum += w11; }
      sampled = wSum > 0.0001 ? sum / wSum : heightmap.daisTopY;
    }

    // Ensure the raised central dais deck stays crisp and never dips below daisTopY inside pool rim
    if (rSq <= heightmap.daisRadius * heightmap.daisRadius) {
      const r = Math.sqrt(rSq);
      const blend = THREE.MathUtils.smoothstep(r, heightmap.poolRadius, heightmap.poolRadius + 0.55);
      return THREE.MathUtils.lerp(heightmap.daisTopY, sampled, blend);
    }

    return sampled;
  };

  const isWalkable = (x: number, z: number): boolean => {
    const rSq = x * x + z * z;
    if (rSq > heightmap.walkableRadius * heightmap.walkableRadius) {
      return false;
    }
    if (rSq <= heightmap.daisRadius * heightmap.daisRadius) {
      return true;
    }
    const ix = Math.round(THREE.MathUtils.clamp((x + hmHalf) * hmInvSpan, 0, 1) * (hmSize - 1));
    const iz = Math.round(THREE.MathUtils.clamp((z + hmHalf) * hmInvSpan, 0, 1) * (hmSize - 1));
    const idx = iz * hmSize + ix;
    if (hmWalkable && hmWalkable[idx] === 0) {
      return false;
    }
    return (hmHeights[idx] ?? -2.0) > -1.2;
  };

  // Runtime state
  let disposed = false;
  let nearestPortalId: string | null = null;
  let currentThemeMix = sharedUniforms.uThemeMix.value;

  const setShardLit = (index: number, lit: boolean): void => {
    if (index < 0 || index >= 5) return;
    shardLitState[index] = lit;
    const runeMat = shardRuneMats[index];
    if (runeMat) {
      runeMat.color.setHex(lit ? 0xdca84e : 0x2a3038);
      runeMat.emissiveIntensity = lit ? 1.65 : 0.12;
    }
    const shard = shardRuntimes[index];
    if (shard) {
      shard.collected = lit;
      shard.group.visible = !lit;
    }
  };

  const setNearestPortal = (portalId: string | null): void => {
    nearestPortalId = portalId;
  };

  const setThemeMix = (mix: number): void => {
    currentThemeMix = THREE.MathUtils.clamp(mix, 0, 1);
    sharedUniforms.uThemeMix.value = currentThemeMix;
    updateBrushedGoldTheme(goldMat, currentThemeMix);
  };

  const setAuroraIntensity = (v: number): void => {
    atmosphere.setAuroraIntensity(v);
  };

  const setReflectionScale = (
    scale: number,
    width: number,
    height: number,
    dpr: number,
  ): void => {
    mirrorPool.setResolutionScale(scale, width, height, dpr);
  };

  const update = (
    dt: number,
    elapsed: number,
    cameraPos: THREE.Vector3,
    heroPos: THREE.Vector3,
    reducedMotion: boolean,
  ): void => {
    if (disposed) return;

    const animTime = reducedMotion ? 0 : elapsed;
    sharedUniforms.uTime.value = animTime;
    sharedUniforms.uHeroPos.value.copy(heroPos);

    const mixClamped = THREE.MathUtils.clamp(sharedUniforms.uThemeMix.value, 0, 1);
    if (Math.abs(mixClamped - currentThemeMix) > 0.0005) {
      currentThemeMix = mixClamped;
      updateBrushedGoldTheme(goldMat, currentThemeMix);
    }

    // 1. Update restrained antique-gold crest inlay & shard rune sockets
    _runeTemp.copy(_runeColorV1).lerp(_runeColorV2, currentThemeMix);
    crestInlayMat.emissive.copy(_runeTemp);
    crestInlayMat.emissiveIntensity = 0.24 + Math.sin(animTime * 1.25) * 0.06;

    for (let i = 0; i < shardRuneMats.length; i++) {
      const mat = shardRuneMats[i];
      if (!mat) continue;
      mat.emissive.copy(_runeTemp);
      if (shardLitState[i]) {
        mat.emissiveIntensity = 1.62 + Math.sin(animTime * 2.1 + i * 0.9) * 0.20;
      }
    }

    // 2. Update 4 Runestone Obelisk portals (apex bob/spin + proximity rune glow)
    _portalTemp.copy(_portalColorV1).lerp(_portalColorV2, currentThemeMix);
    for (let i = 0; i < portalRuntimes.length; i++) {
      const p = portalRuntimes[i]!;
      const isNear = nearestPortalId === p.def.id;
      p.proximityGlow = expDecay(p.proximityGlow, isNear ? 1 : 0, 7.5, dt);

      const breathe = 0.88 + 0.12 * Math.sin(animTime * 1.7 + i * 1.57);
      p.runeMat.emissive.copy(_portalTemp);
      p.runeMat.emissiveIntensity = (1.35 + p.proximityGlow * 1.15) * breathe;
      p.apexMat.emissive.copy(_portalTemp);
      p.apexMat.emissiveIntensity = (1.75 + p.proximityGlow * 0.95) * breathe;

      if (p.apex) {
        p.apex.position.y =
          p.apexBaseY + Math.sin(animTime * (1.45 + p.proximityGlow * 0.8) + i * 1.4) * 0.14;
        if (!reducedMotion) {
          p.apex.rotation.y += dt * (0.48 + p.proximityGlow * 1.15);
        }
      }
    }

    // 3. Update 5 collectible Ether Shards (luminous golden-amber crystal core)
    _shardTemp.copy(_shardColorV1).lerp(_shardColorV2, currentThemeMix);
    for (let i = 0; i < shardRuntimes.length; i++) {
      const s = shardRuntimes[i]!;
      if (s.collected || !s.group.visible) continue;
      s.group.position.y = s.baseY + Math.sin(animTime * 1.85 + i * 1.25) * 0.16;
      s.coreMat.emissive.copy(_shardTemp);
      s.coreMat.emissiveIntensity = 1.48 + Math.sin(animTime * 2.4 + i * 1.1) * 0.16;
      if (!reducedMotion) {
        if (s.core) s.core.rotation.y += dt * 0.95;
        if (s.ring) {
          s.ring.rotateY(-dt * 1.35);
          s.ring.rotateZ(dt * 0.42);
        }
      }
    }

    // 4. Gently bob & drift 34 floating archipelago monoliths (zero GC)
    if (!reducedMotion) {
      for (let b = 0; b < instancedBatches.length; b++) {
        const batch = instancedBatches[b]!;
        const { mesh, specs } = batch;
        for (let i = 0; i < specs.length; i++) {
          const s = specs[i]!;
          const dy = Math.sin(animTime * s.bobSpeed + s.phase) * s.bobAmp;
          const swayX = Math.sin(animTime * s.bobSpeed * 0.6 + s.phase * 1.3) * 0.014;
          const swayZ = Math.cos(animTime * s.bobSpeed * 0.5 + s.phase * 0.9) * 0.014;
          _instPos.set(s.x, s.y + dy, s.z);
          _instEuler.set(s.tiltX + swayX, s.rotY + Math.sin(animTime * 0.08 + s.phase) * 0.03, s.tiltZ + swayZ, 'YXZ');
          _instQuat.setFromEuler(_instEuler);
          _instScale.setScalar(s.scale);
          _instMat.compose(_instPos, _instQuat, _instScale);
          mesh.setMatrixAt(i, _instMat);
        }
        mesh.instanceMatrix.needsUpdate = true;
      }
    }

    // 5. Update mirror pool & stratospheric atmosphere layers
    mirrorPool.update(dt);
    atmosphere.update(elapsed, cameraPos, heroPos, reducedMotion);
  };

  const dispose = (): void => {
    if (disposed) return;
    disposed = true;

    // Detach and dispose mirror pool & atmosphere before traversing worldGroup
    mirrorPool.object.parent?.remove(mirrorPool.object);
    mirrorPool.dispose();
    atmosphere.group.parent?.remove(atmosphere.group);
    atmosphere.dispose();

    worldGroup.parent?.remove(worldGroup);
    disposeObject3D(worldGroup);

    for (const mat of ownedMaterials) {
      mat.dispose();
    }
    ownedMaterials.length = 0;

    // Dispose all 15 sanctuary textures cleanly
    const texList: THREE.Texture[] = [
      textures.glacialIceAlbedo,
      textures.glacialIceNormal,
      textures.glacialIceRoughness,
      textures.glacialIceCracksMask,
      textures.snowAlbedo,
      textures.snowNormal,
      textures.snowSparkleMask,
      textures.basaltAlbedo,
      textures.basaltNormal,
      textures.basaltMagmaMask,
      textures.obsidianAlbedo,
      textures.obsidianNormal,
      textures.brushedGoldRoughness,
      textures.frostPoolMask,
      textures.cloudNoiseFbm,
    ];
    for (const tex of texList) {
      tex.dispose();
    }
  };

  onProgress?.(1.0, 'Sanctuary world forged');

  return {
    group: worldGroup,
    heightmap,
    textures,
    mirrorPool,
    atmosphere,
    portals: heightmap.portals,
    shards: heightmap.shards,
    obstacles: heightmap.obstacles,
    sampleHeight,
    isWalkable,
    setShardLit,
    setNearestPortal,
    setThemeMix,
    setAuroraIntensity,
    setReflectionScale,
    update,
    dispose,
  };
}
