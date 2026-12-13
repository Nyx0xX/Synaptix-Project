import * as THREE from 'three';

/** Nodes left by the RF converter that must never reach the rendered frame. */
export const JUNK_NODE_PATTERN = /^(cube|000_collision|dummy|damage\d*)|_mesh[\d.]*$/i;
/** Geometry/materials that require additive blending. */
export const EFFECT_PATTERN = /(effect|_ef_|aura|glow|flare)/i;
/** Cloth, wings, foliage: preserve both faces. */
export const TWO_SIDED_PATTERN = /(wing|cloak|skirt|ponytail|tail|hair|plant|leaf|flag|cape|shield)/i;

export interface SurfaceOptions {
  roughness: number;
  metalness: number;
  env: number;
  tint: number;
  selfLit?: number;
}

export const SURFACE_PRESETS = {
  world: { roughness: 0.86, metalness: 0.06, env: 0.68, tint: 0.94 },
  armour: { roughness: 0.36, metalness: 0.28, env: 1.45, tint: 1.06, selfLit: 0.09 },
  spirit: { roughness: 0.46, metalness: 0.18, env: 1.65, tint: 1.12, selfLit: 0.22 },
  relic: { roughness: 0.24, metalness: 0.68, env: 1.85, tint: 1.14, selfLit: 0.16 },
} as const satisfies Record<string, SurfaceOptions>;

export function conditionMaterial(
  mat: THREE.Material | null | undefined,
  meshName: string,
  opts: SurfaceOptions,
  maxAnisotropy = 16,
): THREE.Material | null | undefined {
  if (!mat || mat.userData.__rf) return mat;
  mat.userData.__rf = true;

  const isEffect = EFFECT_PATTERN.test(mat.name || '') || EFFECT_PATTERN.test(meshName);
  const stdMat = mat as THREE.MeshStandardMaterial;

  for (const slot of ['map', 'emissiveMap', 'normalMap', 'roughnessMap', 'metalnessMap'] as const) {
    const tex = stdMat[slot];
    if (tex) {
      if (slot === 'map' || slot === 'emissiveMap') {
        tex.colorSpace = THREE.SRGBColorSpace;
      }
      tex.anisotropy = maxAnisotropy;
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
    mat.transparent = false;
    mat.alphaTest = 0.42;
    mat.depthWrite = true;
    mat.side =
      TWO_SIDED_PATTERN.test(mat.name || '') || TWO_SIDED_PATTERN.test(meshName)
        ? THREE.DoubleSide
        : THREE.FrontSide;

    if (
      mat instanceof THREE.MeshStandardMaterial ||
      mat instanceof THREE.MeshPhysicalMaterial
    ) {
      mat.roughness = opts.roughness;
      mat.metalness = opts.metalness;
      mat.envMapIntensity = opts.env;
      if (mat.color) mat.color.multiplyScalar(opts.tint);
      if (opts.selfLit && mat.map) {
        mat.emissiveMap = mat.map;
        mat.emissive = new THREE.Color(0xffffff);
        mat.emissiveIntensity = opts.selfLit;
      }
    }
  }

  mat.shadowSide = THREE.FrontSide;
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
  kill.forEach((m) => m.parent?.remove(m));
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

export function disposeMaterial(material: THREE.Material | null | undefined): void {
  if (!material) return;
  const matRecord = material as unknown as Record<string, unknown>;
  for (const slot of TEXTURE_SLOTS) {
    const tex = matRecord[slot];
    if (tex instanceof THREE.Texture) {
      tex.dispose();
    }
  }
  if (material instanceof THREE.ShaderMaterial && material.uniforms) {
    for (const uniform of Object.values(material.uniforms)) {
      if (uniform?.value instanceof THREE.Texture) {
        uniform.value.dispose();
      }
    }
  }
  material.dispose();
}

export function disposeObject3D(root: THREE.Object3D | null | undefined): void {
  if (!root) return;
  root.traverse((obj) => {
    const mesh = obj as THREE.Mesh;
    if (mesh.geometry) {
      mesh.geometry.dispose();
    }
    if (mesh.material) {
      if (Array.isArray(mesh.material)) {
        mesh.material.forEach((m) => disposeMaterial(m));
      } else {
        disposeMaterial(mesh.material);
      }
    }
  });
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
