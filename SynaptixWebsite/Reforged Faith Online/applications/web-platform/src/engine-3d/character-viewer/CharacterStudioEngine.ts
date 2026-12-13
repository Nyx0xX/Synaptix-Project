import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { IdleRig } from '../shared/IdleRig';
import {
  conditionModel,
  disposeObject3D,
  fitToHeight,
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
    keyColor: 0xffe4bd,
    rimColor: 0x7cb7e8,
    fillSky: 0x9ec0de,
    fillGround: 0x1a1e28,
    pedestalAccent: 0xd8b065,
  },
  BELFEMALE: {
    keyColor: 0xffe4bd,
    rimColor: 0x7cb7e8,
    fillSky: 0x9ec0de,
    fillGround: 0x1a1e28,
    pedestalAccent: 0xd8b065,
  },
  CORMALE: {
    keyColor: 0xd9e8f5,
    rimColor: 0xb49bdf,
    fillSky: 0xbcd4ea,
    fillGround: 0x161c2c,
    pedestalAccent: 0x8fc9ea,
  },
  CORFEMALE: {
    keyColor: 0xd9e8f5,
    rimColor: 0xb49bdf,
    fillSky: 0xbcd4ea,
    fillGround: 0x161c2c,
    pedestalAccent: 0x8fc9ea,
  },
  ACCRETIA: {
    keyColor: 0xe2e8f0,
    rimColor: 0xe66a54,
    fillSky: 0x8fa3b8,
    fillGround: 0x1c1416,
    pedestalAccent: 0xe66a54,
  },
};

const TALIC_AURA_COLORS: Record<number, number> = {
  4: 0x7fd4ff, // +4 Ice Blue
  5: 0xffd37a, // +5 Sovereign Gold
  6: 0xff4d6d, // +6 Crimson Storm
  7: 0xb46cff, // +7 Void Amethyst
};

const CAMERA_PRESETS: Record<
  StudioCameraPreset,
  { distance: number; height: number; targetY: number; targetX: number }
> = {
  stance: { distance: 3.15, height: 1.15, targetY: 0.9, targetX: 0 },
  armor: { distance: 2.1, height: 1.28, targetY: 1.12, targetX: 0 },
  weapon: { distance: 1.85, height: 1.1, targetY: 0.95, targetX: 0.24 },
};

function createStudioAuraSprite(): THREE.CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 64;
  const g = c.getContext('2d');
  if (g) {
    const grd = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    grd.addColorStop(0.0, 'rgba(255,255,255,1)');
    grd.addColorStop(0.35, 'rgba(255,255,255,0.6)');
    grd.addColorStop(1.0, 'rgba(255,255,255,0)');
    g.fillStyle = grd;
    g.fillRect(0, 0, 64, 64);
  }
  const tex = new THREE.CanvasTexture(c);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

/**
 * Interactive 3D Character Studio engine for RF Online archetypes with
 * automatic ~1.74m framing, IdleRig breathing, faction lighting, and Talic Resonance Aura.
 */
export class CharacterStudioEngine {
  private readonly container: HTMLElement;
  private readonly onReady?: () => void;
  private readonly onError?: (error: Error) => void;

  private readonly renderer: THREE.WebGLRenderer;
  private readonly scene: THREE.Scene;
  private readonly camera: THREE.PerspectiveCamera;
  private readonly loader = new GLTFLoader();

  private readonly keyLight: THREE.DirectionalLight;
  private readonly rimLight: THREE.DirectionalLight;
  private readonly fillLight: THREE.HemisphereLight;
  private readonly talicLight: THREE.PointLight;

  private readonly pedestalRing: THREE.Mesh<THREE.RingGeometry, THREE.MeshBasicMaterial>;
  private readonly talicRing: THREE.Mesh<THREE.TorusGeometry, THREE.MeshBasicMaterial>;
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

  // Faction Fresnel Rim-Light uniform
  private readonly fresnelRimColor = new THREE.Color(0x8fc9ea);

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
  private cameraPreset: StudioCameraPreset = 'stance';
  private autoRotate = true;
  private animationEnabled = true;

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
  private readonly clock = new THREE.Clock();
  private elapsed = 0;
  private shadowUpdatedAt = -1;
  private rafId = 0;
  private disposed = false;
  private contextLost = false;
  private inView = true;
  private dirtyFrames = 3;
  private lastRenderAt = 0;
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

    const width = Math.max(container.clientWidth || 480, 1);
    const height = Math.max(container.clientHeight || 640, 1);

    this.renderer = new THREE.WebGLRenderer({
      antialias: true,
      alpha: true,
      powerPreference: 'high-performance',
    });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(width, height);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.0;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.renderer.shadowMap.autoUpdate = false;
    this.renderer.shadowMap.needsUpdate = true;
    this.container.appendChild(this.renderer.domElement);

    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(36, width / height, 0.1, 50);

    // Studio lighting
    this.fillLight = new THREE.HemisphereLight(0xbcd4ea, 0x161c2c, 0.85);
    this.scene.add(this.fillLight);

    this.keyLight = new THREE.DirectionalLight(0xd9e8f5, 2.2);
    this.keyLight.position.set(2.8, 3.8, 3.4);
    this.keyLight.castShadow = true;
    this.keyLight.shadow.mapSize.set(1024, 1024);
    this.keyLight.shadow.camera.near = 0.5;
    this.keyLight.shadow.camera.far = 14;
    this.keyLight.shadow.camera.left = -2;
    this.keyLight.shadow.camera.right = 2;
    this.keyLight.shadow.camera.top = 2.5;
    this.keyLight.shadow.camera.bottom = -0.5;
    this.keyLight.shadow.bias = -0.0006;
    this.scene.add(this.keyLight);

    this.rimLight = new THREE.DirectionalLight(0x8fc9ea, 1.65);
    this.rimLight.position.set(-2.6, 2.4, -3.2);
    this.scene.add(this.rimLight);

    this.talicLight = new THREE.PointLight(0xffffff, 0, 4.5, 2);
    this.talicLight.position.set(0, 1.0, 0.4);
    this.scene.add(this.talicLight);

    // Pedestal floor & ring
    const floor = new THREE.Mesh(
      new THREE.CircleGeometry(1.4, 48),
      new THREE.MeshStandardMaterial({
        color: 0x0b111c,
        roughness: 0.78,
        metalness: 0.28,
        transparent: true,
        opacity: 0.85,
      }),
    );
    floor.rotation.x = -Math.PI / 2;
    floor.receiveShadow = true;
    this.scene.add(floor);

    this.pedestalRing = new THREE.Mesh(
      new THREE.RingGeometry(0.88, 0.91, 64),
      new THREE.MeshBasicMaterial({
        color: 0x8fc9ea,
        transparent: true,
        opacity: 0.42,
        side: THREE.DoubleSide,
      }),
    );
    this.pedestalRing.rotation.x = -Math.PI / 2;
    this.pedestalRing.position.y = 0.004;
    this.scene.add(this.pedestalRing);

    // Talic Resonance Aura ring + rising motes
    this.talicRing = new THREE.Mesh(
      new THREE.TorusGeometry(0.72, 0.012, 10, 72),
      new THREE.MeshBasicMaterial({
        color: 0x7fd4ff,
        transparent: true,
        opacity: 0,
        blending: THREE.AdditiveBlending,
        depthWrite: false,
        toneMapped: false,
      }),
    );
    this.talicRing.rotation.x = Math.PI / 2;
    this.talicRing.position.y = 0.03;
    this.talicRing.visible = false;
    this.scene.add(this.talicRing);

    this.auraSprite = createStudioAuraSprite();
    const moteCount = 96;
    const pos = new Float32Array(moteCount * 3);
    const seed = new Float32Array(moteCount * 3);
    for (let i = 0; i < moteCount; i++) {
      const a = Math.random() * Math.PI * 2;
      const r = 0.32 + Math.random() * 0.46;
      pos[i * 3] = Math.cos(a) * r;
      pos[i * 3 + 1] = Math.random() * 0.2;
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
        uColor: { value: new THREE.Color(0x7fd4ff) },
        uIntensity: { value: 0 },
        uMap: { value: this.auraSprite },
      },
      vertexShader: `
        uniform float uTime;
        attribute vec3 aSeed;
        varying float vAlpha;
        void main() {
          float life = fract(uTime * (0.28 + aSeed.x * 0.25) + aSeed.y);
          vec3 p = position;
          float spin = life * (1.8 + aSeed.z * 1.4);
          float c = cos(spin), s = sin(spin);
          p.xz = mat2(c, -s, s, c) * p.xz * (1.0 - life * 0.22);
          p.y += life * 1.85;
          vAlpha = sin(life * 3.14159) * (0.45 + aSeed.z * 0.55);
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = (18.0 + aSeed.y * 16.0) / max(-mv.z, 0.2);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: `
        uniform sampler2D uMap;
        uniform vec3 uColor;
        uniform float uIntensity;
        varying float vAlpha;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vAlpha * uIntensity;
          if (a < 0.005) discard;
          gl_FragColor = vec4(mix(uColor, vec3(1.0), 0.35) * 1.6, a);
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: false,
    });
    this.talicMotes = new THREE.Points(moteGeo, moteMat);
    this.talicMotes.visible = false;
    this.scene.add(this.talicMotes);

    this.scene.add(this.characterSlot);

    this.resizeObserver = new ResizeObserver(() => this.handleResize());
    this.resizeObserver.observe(this.container);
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

    this.clock.start();
    this.tick();
  }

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
    this.clock.getDelta();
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
    this.clock.getDelta();
    this.renderer.shadowMap.needsUpdate = true;
    this.invalidate();
    this.startLoop();
  };

  private handleResize(): void {
    if (this.disposed) return;
    this.invalidate();
    const w = Math.max(this.container.clientWidth || 1, 1);
    const h = Math.max(this.container.clientHeight || 1, 1);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setSize(w, h);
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

      const model = gltf.scene;
      conditionModel(model, SURFACE_PRESETS.armour, {
        cast: true,
        receive: true,
        cull: false,
        maxAnisotropy: 4,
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
          this.animationEnabled && this.cameraPreset === 'weapon'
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

      // Keep IdleRig as fallback when no glTF animation clip is present
      this.currentRig = new IdleRig(model, {
        breath: 1.0,
        sway: 0.75,
        wind: 0.6,
        flap: 0.4,
        armLife: 0.85,
      });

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
        mat.customProgramCacheKey = () => 'rf-faction-fresnel';
        mat.onBeforeCompile = (shader) => {
          shader.uniforms.uRimColor = rimColorUniform;
          shader.uniforms.uRimPower = { value: 3.1 };
          shader.uniforms.uRimStrength = { value: 0.38 };
          shader.fragmentShader = shader.fragmentShader
            .replace(
              '#include <common>',
              '#include <common>\nuniform vec3 uRimColor;\nuniform float uRimPower;\nuniform float uRimStrength;',
            )
            .replace(
              '#include <dithering_fragment>',
              `
              vec3 _rfN = normalize( vNormal );
              vec3 _rfV = normalize( vViewPosition );
              float _rfFres = pow( clamp( 1.0 - abs( dot( _rfN, _rfV ) ), 0.0, 1.0 ), uRimPower );
              gl_FragColor.rgb += uRimColor * _rfFres * uRimStrength;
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
    const colorHex = TALIC_AURA_COLORS[clampedTier];

    if (!colorHex) {
      this.talicRing.visible = false;
      this.talicMotes.visible = false;
      this.talicLight.intensity = 0;
      return;
    }

    const intensity = 0.55 + (clampedTier - 4) * 0.22;
    this.talicRing.visible = true;
    this.talicRing.material.color.setHex(colorHex);
    this.talicRing.material.opacity = 0.55 + (clampedTier - 4) * 0.12;

    this.talicMotes.visible = true;
    (this.talicMotes.material.uniforms.uColor!.value as THREE.Color).setHex(colorHex);
    this.talicMotes.material.uniforms.uIntensity!.value = intensity;

    this.talicLight.color.setHex(colorHex);
    this.talicLight.intensity = 1.6 + (clampedTier - 4) * 0.7;
  }

  public setCameraPreset(preset: StudioCameraPreset): void {
    this.invalidate();
    this.cameraPreset = preset;
    if (preset === 'weapon') {
      this.targetYaw = 0.65;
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

    if (this.mixer && this.hasClipAnimations) {
      const desired =
        preset === 'weapon'
          ? (this.readyAction ?? this.peaceAction)
          : (this.peaceAction ?? this.readyAction);
      if (desired && desired !== this.activeAction) {
        desired.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
        if (this.activeAction && this.animationEnabled) {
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
        this.currentRig?.update(0);
      }
      this.renderer.shadowMap.needsUpdate = true;
    } else if (this.mixer && this.hasClipAnimations) {
      const desired =
        this.cameraPreset === 'weapon'
          ? (this.readyAction ?? this.peaceAction)
          : (this.peaceAction ?? this.readyAction);
      if (desired && desired !== this.activeAction) {
        desired.reset().setEffectiveTimeScale(1).setEffectiveWeight(1).play();
        if (this.activeAction) {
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
      this.clock.getDelta();
      return;
    }

    const dt = Math.min(this.clock.getDelta(), 0.05);
    this.elapsed += dt;
    const t = this.elapsed;

    if (this.animationEnabled) {
      if (this.mixer && this.hasClipAnimations) {
        this.mixer.update(dt);
      } else {
        this.currentRig?.update(t);
      }
    }

    if (this.autoRotate && !this.dragging) {
      this.targetYaw += dt * 0.24;
    }

    this.yaw = expDecay(this.yaw, this.targetYaw, 7.2, dt);
    this.pitch = expDecay(this.pitch, this.targetPitch, 7.2, dt);
    this.zoom = expDecay(this.zoom, this.targetZoom, 7.2, dt);

    const preset = CAMERA_PRESETS[this.cameraPreset];
    _studioDesiredTarget.set(preset.targetX, preset.targetY, 0);
    this.currentTarget.lerp(_studioDesiredTarget, 1 - Math.exp(-6.0 * dt));

    const dist = preset.distance * this.zoom;
    const cosP = Math.cos(this.pitch);
    this.camera.position.set(
      this.currentTarget.x + Math.sin(this.yaw) * cosP * dist,
      this.currentTarget.y + Math.sin(this.pitch) * dist + (preset.height - preset.targetY),
      this.currentTarget.z + Math.cos(this.yaw) * cosP * dist,
    );
    this.camera.lookAt(this.currentTarget);

    if (this.talicMotes.visible) {
      this.talicMotes.material.uniforms.uTime!.value = t;
      this.talicRing.rotation.z = t * 0.65;
      const peak = Math.max(this.weaponTier, this.armorTier);
      const baseInt = 1.6 + Math.max(0, peak - 4) * 0.7;
      this.talicLight.intensity = baseInt + Math.sin(t * 2.6) * 0.35;
    }

    const converged =
      Math.abs(this.yaw - this.targetYaw) < 1e-4 &&
      Math.abs(this.pitch - this.targetPitch) < 1e-4 &&
      Math.abs(this.zoom - this.targetZoom) < 1e-4 &&
      this.currentTarget.distanceTo(_studioDesiredTarget) < 1e-4;
    const animating =
      this.animationEnabled ||
      (this.autoRotate && !this.dragging) ||
      this.dragging ||
      this.talicMotes.visible ||
      !converged;
    const nowMs = performance.now();
    if (!animating && this.dirtyFrames <= 0 && nowMs - this.lastRenderAt < 500) {
      return;
    }

    // 20 FPS throttled shadow map updates for smooth GPU headroom on 60-144Hz monitors
    if (this.renderer.shadowMap.enabled && (this.shadowUpdatedAt < 0 || t - this.shadowUpdatedAt >= 0.05)) {
      this.renderer.shadowMap.needsUpdate = true;
      this.shadowUpdatedAt = t;
    }

    this.renderer.render(this.scene, this.camera);
    this.lastRenderAt = nowMs;
    this.dirtyFrames = Math.max(0, this.dirtyFrames - 1);
  };

  public dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.loadGeneration++;

    if (this.rafId) cancelAnimationFrame(this.rafId);

    this.resizeObserver.disconnect();
    this.renderer.domElement.removeEventListener('pointerdown', this.onPointerDown);
    window.removeEventListener('pointerup', this.onPointerUp);
    window.removeEventListener('pointermove', this.onPointerMove);
    this.renderer.domElement.removeEventListener('wheel', this.onWheel);
    this.renderer.domElement.removeEventListener('webglcontextlost', this.onContextLost);
    this.renderer.domElement.removeEventListener('webglcontextrestored', this.onContextRestored);
    this.intersectionObserver?.disconnect();

    this.clearCurrentCharacter();
    disposeObject3D(this.scene);
    this.auraSprite.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();

    if (this.renderer.domElement.parentNode === this.container) {
      this.container.removeChild(this.renderer.domElement);
    }
  }
}
