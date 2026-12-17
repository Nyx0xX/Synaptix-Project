import * as THREE from 'three';

import type { AnimusKey, GradeAniEmitterProfile, GradeAniKeyframe, GradeAniManifest } from '../etherTypes';

export type QualityTierScale = 'performance' | 'high' | 'ultra';

export interface GradeAniExtrasHandle {
  group: THREE.Group;
  emitterCount: number;
  update(t: number, reveal: number, groundY: number, groupPosY: number, reducedMotion: boolean): void;
  dispose(): void;
}

export interface SanctuaryVfxHandle {
  group: THREE.Group;
  runeTexture: THREE.CanvasTexture;
  setQualityTier(tier: QualityTierScale, dpr: number): void;
  setThemeMix(mix: number): void;
  setBloomIntensity(v: number): void;
  triggerSummon(position: THREE.Vector3, colorHex: number): void;
  triggerDash(position: THREE.Vector3, forwardDir: THREE.Vector3, colorHex: number): void;
  triggerEtherNova(position: THREE.Vector3, colorHex: number): void;
  triggerShardCollect(position: THREE.Vector3, count: number): void;
  setSanctuaryAwakened(awakened: boolean): void;
  triggerPortalFlash(position: THREE.Vector3): void;
  setHeroTrailState(active: boolean, position: THREE.Vector3, velocity: THREE.Vector3, hovering: boolean): void;
  registerPortalBeacon(position: THREE.Vector3, colorHex: number): void;
  update(
    dt: number,
    elapsed: number,
    cameraPos: THREE.Vector3,
    heroPos: THREE.Vector3,
    reducedMotion: boolean,
  ): void;
  getSummonLampState(outPos: THREE.Vector3, outColor: THREE.Color): number;
  dispose(): void;
}

const QUALITY_SCALE_MAP: Record<QualityTierScale, number> = {
  performance: 0.5,
  high: 0.85,
  ultra: 1.0,
};

const TAU = Math.PI * 2;
const DAIS_CENTER_Y = 0.43;
const SUMMON_DURATION = 2.15;
const SUMMON_SHARD_LIFESPAN = 1.5;
const SUMMON_SHARD_COUNT = 36;
const SUMMON_MOTE_COUNT = 200;
const DASH_DURATION = 0.62;
const DASH_SPARK_COUNT = 32;
const NOVA_DURATION = 1.35;
const NOVA_SPARK_COUNT = 64;
const SHARD_COLLECT_DURATION = 1.45;
const SHARD_MOTE_COUNT = 48;
const PORTAL_FLASH_DURATION = 1.15;
const PORTAL_FLASH_MOTE_COUNT = 64;
const HERO_TRAIL_CAPACITY = 96;
const AMBIENT_MOTE_COUNT = 180;
const BEACON_MOTE_COUNT = 36;

// Pre-allocated module-level scratch math objects for zero-GC per-frame updates
const _scratchMat4 = new THREE.Matrix4();
const _scratchPos = new THREE.Vector3();
const _scratchScale = new THREE.Vector3();
const _scratchQuat = new THREE.Quaternion();
const _scratchEuler = new THREE.Euler(0, 0, 0, 'YXZ');
const _scratchDir = new THREE.Vector3();
const _scratchFwd = new THREE.Vector3(0, 0, 1);
const _scratchColorA = new THREE.Color();
const _scratchColorB = new THREE.Color();
const _gradeAniInverse = new THREE.Matrix4();
const _gradeAniPos = new THREE.Vector3();
const _gradeAniScale = new THREE.Vector3();
const _gradeAniParentRot = new THREE.Quaternion();
const _gradeAniParticleBasis = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(1, 0, 0), -Math.PI / 2);

const _GOLD_COLOR = new THREE.Color(0xe6be6a);
const _PORTAL_CYAN_GOLD = new THREE.Color(0x9ed8ff);
const _DASH_ICE_COLOR = new THREE.Color(0xa6ddff);
const _DASH_EMBER_COLOR = new THREE.Color(0xff9c48);

function normalizeAssetPath(path: string): string {
  if (path.startsWith('./')) return `/${path.slice(2)}`;
  if (path.startsWith('/')) return path;
  return `/${path}`;
}

function seededRandom(seed: number): number {
  const n = Math.sin(seed * 127.1 + 311.7) * 43758.5453123;
  return n - Math.floor(n);
}

function pickRange(range: [number, number], seed: number): number {
  return range[0] + (range[1] - range[0]) * seededRandom(seed);
}

function expApproach(current: number, target: number, lambda: number, dt: number): number {
  return target + (current - target) * Math.exp(-lambda * dt);
}

function createCanvas2D(width: number, height: number): {
  canvas: HTMLCanvasElement;
  ctx: CanvasRenderingContext2D | null;
} {
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  return { canvas, ctx: canvas.getContext('2d') };
}

/**
 * Procedural soft radial snow/bokeh sprite (64x64).
 */
export function createSnowSprite(): THREE.CanvasTexture {
  const { canvas, ctx } = createCanvas2D(64, 64);
  if (ctx) {
    ctx.clearRect(0, 0, 64, 64);
    const outer = ctx.createRadialGradient(32, 32, 0, 32, 32, 31);
    outer.addColorStop(0.0, 'rgba(255,255,255,1.0)');
    outer.addColorStop(0.28, 'rgba(240,248,255,0.82)');
    outer.addColorStop(0.62, 'rgba(220,236,252,0.28)');
    outer.addColorStop(1.0, 'rgba(205,228,248,0.0)');
    ctx.fillStyle = outer;
    ctx.fillRect(0, 0, 64, 64);
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.needsUpdate = true;
  return tex;
}

/**
 * Procedural soft luminous spark sprite with a crisp 4-point celestial star core (128x128).
 */
export function createSparkSprite(): THREE.CanvasTexture {
  const { canvas, ctx } = createCanvas2D(128, 128);
  if (ctx) {
    ctx.clearRect(0, 0, 128, 128);
    const halo = ctx.createRadialGradient(64, 64, 0, 64, 64, 54);
    halo.addColorStop(0.0, 'rgba(255,255,255,1.0)');
    halo.addColorStop(0.14, 'rgba(255,248,236,0.92)');
    halo.addColorStop(0.38, 'rgba(218,236,255,0.28)');
    halo.addColorStop(1.0, 'rgba(180,210,255,0.0)');
    ctx.fillStyle = halo;
    ctx.fillRect(0, 0, 128, 128);

    ctx.save();
    ctx.translate(64, 64);
    ctx.fillStyle = 'rgba(255,255,255,0.9)';
    for (let k = 0; k < 2; k++) {
      ctx.beginPath();
      ctx.ellipse(0, 0, k === 0 ? 44 : 30, k === 0 ? 2.4 : 1.9, (k * Math.PI) / 2, 0, TAU);
      ctx.fill();
    }
    ctx.restore();
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.needsUpdate = true;
  return tex;
}

/**
 * Procedural soft multi-lobe seamless spindrift/mist puff sprite (256x256, repeat-wrapped).
 */
export function createMistSprite(): THREE.CanvasTexture {
  const size = 256;
  const { canvas, ctx } = createCanvas2D(size, size);
  if (ctx) {
    ctx.clearRect(0, 0, size, size);
    const puffs: ReadonlyArray<[number, number, number, number]> = [
      [0.5, 0.5, 0.42, 0.36],
      [0.36, 0.44, 0.32, 0.24],
      [0.64, 0.54, 0.34, 0.24],
      [0.48, 0.34, 0.28, 0.18],
      [0.55, 0.66, 0.29, 0.18],
      [0.28, 0.58, 0.24, 0.14],
      [0.72, 0.42, 0.24, 0.14],
    ];
    for (let i = 0; i < puffs.length; i++) {
      const puff = puffs[i]!;
      const px = puff[0] * size;
      const py = puff[1] * size;
      const pr = puff[2] * size;
      const alpha = puff[3];
      const grad = ctx.createRadialGradient(px, py, 0, px, py, pr);
      grad.addColorStop(0.0, `rgba(255,255,255,${alpha.toFixed(3)})`);
      grad.addColorStop(0.45, `rgba(242,248,255,${(alpha * 0.48).toFixed(3)})`);
      grad.addColorStop(1.0, 'rgba(224,238,252,0.0)');
      ctx.fillStyle = grad;
      ctx.fillRect(0, 0, size, size);
    }
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.wrapS = THREE.RepeatWrapping;
  tex.wrapT = THREE.RepeatWrapping;
  tex.needsUpdate = true;
  return tex;
}

/**
 * Procedural canonical Ether Crest & dashed astrolabe rune seal texture.
 * Matches brand-emblems.md geometry (outer track, canonical dashed ring 6.7 / 1.68 / 6.7 / 10.05,
 * cardinal ticks & diamonds, 4-point Ether star with inner core rings).
 */
export function createRuneSealTexture(maxAniso: number, size = 1024): THREE.CanvasTexture {
  const { canvas, ctx } = createCanvas2D(size, size);
  if (ctx) {
    const C = size * 0.5;
    const S = size / 1024;
    ctx.clearRect(0, 0, size, size);
    ctx.strokeStyle = '#ffffff';
    ctx.fillStyle = '#ffffff';
    ctx.lineCap = 'butt';
    ctx.lineJoin = 'round';

    const drawRing = (radius: number, lineWidth: number, alpha: number) => {
      ctx.save();
      ctx.globalAlpha = alpha;
      ctx.lineWidth = lineWidth * S;
      ctx.beginPath();
      ctx.arc(C, C, radius, 0, TAU);
      ctx.stroke();
      ctx.restore();
    };

    // Outer astrolabe containment rings
    drawRing(C * 0.96, 2.6, 0.85);
    drawRing(C * 0.915, 1.2, 0.42);
    drawRing(C * 0.72, 1.8, 0.58);
    drawRing(C * 0.49, 1.4, 0.46);

    // Canonical dashed orbit ring from Crest.svelte (r=48/60 -> scaled to 0.815*C)
    ctx.save();
    const dashR = C * 0.815;
    const dashScale = (TAU * dashR) / (TAU * 48);
    ctx.globalAlpha = 0.76;
    ctx.lineWidth = 2.6 * S;
    ctx.setLineDash([6.7 * dashScale, 1.68 * dashScale, 6.7 * dashScale, 10.05 * dashScale]);
    ctx.beginPath();
    ctx.arc(C, C, dashR, 0, TAU);
    ctx.stroke();
    ctx.restore();

    // 96 fine astrolabe degree ticks along outer track
    ctx.save();
    ctx.globalAlpha = 0.72;
    for (let i = 0; i < 96; i++) {
      const a = (i / 96) * TAU;
      const major = i % 8 === 0;
      const r0 = C * 0.915;
      const r1 = C * (major ? 0.845 : 0.885);
      ctx.lineWidth = (major ? 2.8 : 1.15) * S;
      ctx.beginPath();
      ctx.moveTo(C + Math.cos(a) * r0, C + Math.sin(a) * r0);
      ctx.lineTo(C + Math.cos(a) * r1, C + Math.sin(a) * r1);
      ctx.stroke();
    }
    ctx.restore();

    // 4 canonical cardinal ticks + outer cardinal diamonds (N / E / S / W)
    ctx.save();
    ctx.lineCap = 'round';
    ctx.globalAlpha = 0.92;
    ctx.lineWidth = 3.2 * S;
    for (let i = 0; i < 4; i++) {
      const a = (i / 4) * TAU - Math.PI * 0.5;
      const ca = Math.cos(a);
      const sa = Math.sin(a);
      ctx.beginPath();
      ctx.moveTo(C + ca * C * 0.95, C + sa * C * 0.95);
      ctx.lineTo(C + ca * C * 0.76, C + sa * C * 0.76);
      ctx.stroke();

      // Cardinal diamond accent at r = 0.72 * C
      const dx = C + ca * C * 0.72;
      const dy = C + sa * C * 0.72;
      const dSize = 11 * S;
      ctx.save();
      ctx.translate(dx, dy);
      ctx.rotate(a);
      ctx.beginPath();
      ctx.moveTo(dSize, 0);
      ctx.lineTo(0, dSize * 0.62);
      ctx.lineTo(-dSize, 0);
      ctx.lineTo(0, -dSize * 0.62);
      ctx.closePath();
      ctx.globalAlpha = 0.35;
      ctx.fill();
      ctx.globalAlpha = 0.92;
      ctx.lineWidth = 1.8 * S;
      ctx.stroke();
      ctx.restore();
    }
    ctx.restore();

    // 8 arcane chevrons & star nodes in the mid-ring
    ctx.save();
    ctx.globalAlpha = 0.56;
    ctx.lineWidth = 1.8 * S;
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * TAU + Math.PI / 8;
      const r0 = C * 0.51;
      const r1 = C * 0.695;
      const spread = 0.082;
      ctx.beginPath();
      ctx.moveTo(C + Math.cos(a - spread) * r0, C + Math.sin(a - spread) * r0);
      ctx.lineTo(C + Math.cos(a) * r1, C + Math.sin(a) * r1);
      ctx.lineTo(C + Math.cos(a + spread) * r0, C + Math.sin(a + spread) * r0);
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(C + Math.cos(a) * r1, C + Math.sin(a) * r1, 4.2 * S, 0, TAU);
      ctx.stroke();
    }
    ctx.restore();

    // Secondary diagonal 4-point star (from crest.svg dual star)
    ctx.save();
    ctx.beginPath();
    const diagOuter = C * 0.35;
    const diagInner = C * 0.125;
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * TAU + Math.PI * 0.25;
      const r = i % 2 === 0 ? diagOuter : diagInner;
      const x = C + Math.cos(a) * r;
      const y = C + Math.sin(a) * r;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.closePath();
    ctx.globalAlpha = 0.14;
    ctx.fill();
    ctx.globalAlpha = 0.55;
    ctx.lineWidth = 1.6 * S;
    ctx.stroke();
    ctx.restore();

    // Primary canonical 4-point Ether Crest star (Crest.svelte exact 41:17 outer:waist ratio)
    ctx.save();
    const starOuter = C * 0.47;
    const starInner = C * (0.47 * (16.97 / 41.0));
    ctx.beginPath();
    for (let i = 0; i < 8; i++) {
      const a = (i / 8) * TAU - Math.PI * 0.5;
      const r = i % 2 === 0 ? starOuter : starInner;
      const x = C + Math.cos(a) * r;
      const y = C + Math.sin(a) * r;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.closePath();
    ctx.globalAlpha = 0.24;
    ctx.fill();
    ctx.globalAlpha = 0.95;
    ctx.lineWidth = 3.2 * S;
    ctx.stroke();
    ctx.restore();

    // Canonical core rings & center pip (r=16, r=7.8, r=3.2 in 120x120 Crest.svelte)
    drawRing(C * 0.185, 2.0, 0.65);

    ctx.save();
    ctx.globalAlpha = 0.85;
    ctx.beginPath();
    ctx.arc(C, C, C * 0.082, 0, TAU);
    ctx.fill();

    ctx.globalAlpha = 1.0;
    ctx.beginPath();
    ctx.arc(C, C, C * 0.036, 0, TAU);
    ctx.fill();
    ctx.restore();
  }

  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.anisotropy = Math.max(1, Math.min(16, maxAniso));
  tex.generateMipmaps = true;
  tex.minFilter = THREE.LinearMipmapLinearFilter;
  tex.magFilter = THREE.LinearFilter;
  tex.needsUpdate = true;
  return tex;
}

interface ResolvedGradeAniFrame {
  time: number;
  scale: number;
  alpha: number;
  angle: number;
  yaw: number;
  color: [number, number, number];
  power: [number, number, number];
}

interface GradeAniEmitterEntry {
  object: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.ShaderMaterial>;
  joint: THREE.Object3D;
  profile: GradeAniEmitterProfile;
  uTime: { value: number };
  uReveal: { value: number };
  curveTexture: THREE.DataTexture;
}

/**
 * Builds the authentic 63-emitter Grade Ani .SPT texture-baked particle system for an Animus.
 * Preserves per-bone joint tracking, absaxis alignment, planar/billboard modes, and baked
 * 128-sample motion/color/angle DataTextures with fog: false and clean HDR luminance.
 */
export function buildGradeAniExtras(
  key: AnimusKey,
  accentHex: number,
  model: THREE.Object3D,
  manifest: GradeAniManifest,
  effectTextures: Map<string, THREE.Texture>,
  runeTexture: THREE.Texture,
): GradeAniExtrasHandle {
  const group = new THREE.Group();
  group.name = `GradeAniExtras_${key}`;

  const emitters: GradeAniEmitterEntry[] = [];
  const nodes = new Map<string, THREE.Object3D>();
  model.traverse((obj) => {
    if (obj.name) {
      nodes.set(obj.name.replaceAll('_', ' ').toUpperCase(), obj);
    }
  });

  const unit = (model.userData.clientUnit as number | undefined) || 0.01;
  const sampleCount = 128;
  const curveWidth = sampleCount * 3;
  const profiles = manifest.effects[key] ?? [];

  for (let pIdx = 0; pIdx < profiles.length; pIdx++) {
    const profile = profiles[pIdx]!;
    const joint = nodes.get(profile.bone.replaceAll('_', ' ').toUpperCase());
    if (!joint) continue;

    const geometry = new THREE.InstancedBufferGeometry();
    if (profile.geometry) {
      geometry.setAttribute('position', new THREE.Float32BufferAttribute(profile.geometry.position, 3));
      geometry.setAttribute('uv', new THREE.Float32BufferAttribute(profile.geometry.uv, 2));
    } else {
      const w = profile.extent[0];
      const h = profile.extent[1];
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

    const count = Math.max(1, profile.count);
    geometry.instanceCount = count;
    const indices = new Float32Array(count);
    const curves = new Float32Array(curveWidth * count * 4);

    for (let i = 0; i < count; i++) {
      indices[i] = i;
      const seed = profile.id * 97 + i * 23;

      const resolveFrame = (
        entry: Partial<GradeAniKeyframe>,
        prior: ResolvedGradeAniFrame,
        salt: number,
      ): ResolvedGradeAniFrame => ({
        time: entry.time ?? 0,
        scale: entry.scale ? pickRange(entry.scale, seed + salt) : prior.scale,
        alpha: entry.alpha ? pickRange(entry.alpha, seed + salt + 1) : prior.alpha,
        angle: entry.angle ? pickRange(entry.angle, seed + salt + 2) : prior.angle,
        yaw: entry.yaw ? pickRange(entry.yaw, seed + salt + 3) : prior.yaw,
        color: entry.color
          ? [
              pickRange(entry.color[0], seed + salt + 4),
              pickRange(entry.color[1], seed + salt + 5),
              pickRange(entry.color[2], seed + salt + 6),
            ]
          : prior.color,
        power: entry.power
          ? [
              pickRange(entry.power[0], seed + salt + 7),
              pickRange(entry.power[1], seed + salt + 8),
              pickRange(entry.power[2], seed + salt + 9),
            ]
          : prior.power,
      });

      const frames: ResolvedGradeAniFrame[] = [
        resolveFrame(
          profile.start,
          { time: 0, scale: 1, alpha: 1, angle: 0, yaw: 0, color: [1, 1, 1], power: [0, 0, 0] },
          0,
        ),
      ];
      for (let j = 0; j < profile.keys.length; j++) {
        const frame = profile.keys[j]!;
        const prev = frames[frames.length - 1];
        if (prev) frames.push(resolveFrame(frame, prev, j * 17 + 12));
      }

      const spawn: [number, number, number] = [
        pickRange(profile.pos[0], seed + 80),
        pickRange(profile.pos[1], seed + 81),
        pickRange(profile.pos[2], seed + 82),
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
        const lerpVal = (x: number, y: number) => x + (y - x) * k;
        const motion = (i * curveWidth + j) * 4;
        const colorIdx = motion + sampleCount * 4;
        const rotationIdx = colorIdx + sampleCount * 4;

        for (let axis = 0; axis < 3; axis++) {
          const grav = profile.gravity[axis] ?? 0;
          curves[motion + axis] =
            unit *
            ((spawn[axis] ?? 0) +
              lerpVal(a.power[axis] ?? 0, b.power[axis] ?? 0) * age +
              grav * age * age * 0.5);
          curves[colorIdx + axis] = lerpVal(a.color[axis] ?? 1, b.color[axis] ?? 1);
        }
        curves[motion + 3] = Math.max(0, lerpVal(a.scale, b.scale) * unit);
        curves[colorIdx + 3] = THREE.MathUtils.clamp(lerpVal(a.alpha, b.alpha), 0, 1);
        curves[rotationIdx] = lerpVal(a.angle, b.angle);
        curves[rotationIdx + 1] = lerpVal(a.yaw, b.yaw);
      }
    }

    const curveTexture = new THREE.DataTexture(
      curves,
      curveWidth,
      count,
      THREE.RGBAFormat,
      THREE.FloatType,
    );
    curveTexture.minFilter = THREE.NearestFilter;
    curveTexture.magFilter = THREE.NearestFilter;
    curveTexture.generateMipmaps = false;
    curveTexture.needsUpdate = true;

    geometry.setAttribute('aParticle', new THREE.InstancedBufferAttribute(indices, 1));
    const texUrl = normalizeAssetPath(profile.texture);
    const effectMap = effectTextures.get(texUrl) ?? effectTextures.get(profile.texture) ?? null;

    const uTime = { value: 0 };
    const uReveal = { value: 0 };
    const material = new THREE.ShaderMaterial({
      uniforms: {
        uMap: { value: effectMap },
        uCurves: { value: curveTexture },
        uTime,
        uReveal,
        uPlanar: { value: profile.planar ? 1 : 0 },
        uLife: { value: profile.life },
        uSpeed: { value: profile.speed },
        uCount: { value: count },
      },
      vertexShader: /* glsl */ `
        attribute float aParticle;
        uniform sampler2D uCurves;
        uniform float uTime, uPlanar, uLife, uSpeed, uCount;
        varying vec2 vUv;
        varying vec3 vTint;
        varying float vAlpha;

        vec4 sampleCurve(float frame, float section) {
          return texture2D(
            uCurves,
            vec2((frame + section * 128.0 + 0.5) / 384.0, (aParticle + 0.5) / uCount)
          );
        }

        void main() {
          float age = fract(uTime * uSpeed / max(uLife, 0.001) + (aParticle + 0.37) / uCount) * 127.0;
          float a = floor(age);
          float b = min(a + 1.0, 127.0);
          float k = fract(age);
          vec4 motion = mix(sampleCurve(a, 0.0), sampleCurve(b, 0.0), k);
          vec4 appearance = mix(sampleCurve(a, 1.0), sampleCurve(b, 1.0), k);
          vec2 angles = mix(sampleCurve(a, 2.0), sampleCurve(b, 2.0), k).xy;
          vec3 p = position * motion.w;
          float c = cos(angles.x);
          float s = sin(angles.x);
          p.xy = mat2(c, -s, s, c) * p.xy;
          vec4 mv = modelViewMatrix * vec4(motion.xyz, 1.0);
          if (uPlanar > 0.5) {
            c = cos(angles.y);
            s = sin(angles.y);
            p.xz = mat2(c, -s, s, c) * p.xz;
            mv = modelViewMatrix * vec4(p + motion.xyz, 1.0);
          } else {
            mv.xy += p.xy;
          }
          gl_Position = projectionMatrix * mv;
          vUv = uv;
          vTint = clamp(appearance.rgb, 0.0, 1.0);
          vAlpha = clamp(appearance.a, 0.0, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uReveal, uPlanar;
        varying vec2 vUv;
        varying vec3 vTint;
        varying float vAlpha;

        void main() {
          vec4 tex = texture2D(uMap, vUv);
          float dist = length(vUv - 0.5);
          float radial = uPlanar > 0.5 ? smoothstep(0.54, 0.34, dist) : smoothstep(0.5, 0.14, dist);
          float alpha = clamp(tex.a * vAlpha * uReveal * radial * 0.74, 0.0, 0.90);
          if (alpha < 0.002) discard;
          float mask = dot(tex.rgb, vec3(0.299, 0.587, 0.114));
          float hotCore = smoothstep(0.55, 1.0, mask);
          vec3 chroma = mix(vTint, vec3(1.0), hotCore * 0.28);
          gl_FragColor = vec4(clamp(chroma * mask * 1.52, 0.0, 2.25), alpha);
        }
      `,
      transparent: true,
      depthWrite: false,
      depthTest: true,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    });

    const mesh = new THREE.Mesh(geometry, material);
    mesh.frustumCulled = false;
    mesh.castShadow = false;
    mesh.receiveShadow = false;
    mesh.name = `GradeAni_${key}_${profile.bone}_${profile.id}`;
    group.add(mesh);
    emitters.push({ object: mesh, joint, profile, uTime, uReveal, curveTexture });
  }

  // Ground arcane seal beneath the Animus
  const sealGeo = new THREE.PlaneGeometry(2.7, 2.7);
  const sealMat = new THREE.MeshBasicMaterial({
    map: runeTexture,
    color: accentHex,
    transparent: true,
    opacity: 0.32,
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    side: THREE.DoubleSide,
    toneMapped: true,
    fog: false,
  });
  const seal = new THREE.Mesh(sealGeo, sealMat);
  seal.rotation.x = -Math.PI * 0.5;
  seal.castShadow = false;
  seal.receiveShadow = false;
  group.add(seal);

  let disposed = false;

  return {
    group,
    emitterCount: emitters.length,
    update(t: number, reveal: number, groundY: number, groupPosY: number, reducedMotion: boolean): void {
      if (disposed) return;
      model.updateWorldMatrix(true, true);
      group.updateWorldMatrix(false, false);
      _gradeAniInverse.copy(group.matrixWorld).invert();
      group.matrixWorld.decompose(_gradeAniPos, _gradeAniParentRot, _gradeAniScale);
      _gradeAniParentRot.invert();

      const clampedReveal = THREE.MathUtils.clamp(reveal, 0, 1);

      for (let i = 0; i < emitters.length; i++) {
        const entry = emitters[i]!;
        const { object, joint, profile, uTime, uReveal } = entry;
        object.position.setFromMatrixPosition(joint.matrixWorld).applyMatrix4(_gradeAniInverse);
        if (profile.absaxis === 0) {
          joint.matrixWorld.decompose(_gradeAniPos, object.quaternion, _gradeAniScale);
          object.quaternion.premultiply(_gradeAniParentRot);
          if (profile.planar) object.quaternion.multiply(_gradeAniParticleBasis);
        } else {
          object.quaternion.identity();
        }
        uReveal.value = clampedReveal;
        uTime.value = reducedMotion ? 0.65 / Math.max(0.001, profile.speed) : t;
      }

      seal.position.y = groundY - groupPosY + 0.022;
      seal.rotation.z = reducedMotion ? 0 : t * 0.14;
      sealMat.opacity = 0.32 * clampedReveal;
    },
    dispose(): void {
      if (disposed) return;
      disposed = true;
      for (let i = 0; i < emitters.length; i++) {
        const entry = emitters[i]!;
        entry.object.geometry.dispose();
        entry.object.material.dispose();
        entry.curveTexture.dispose();
      }
      emitters.length = 0;
      sealGeo.dispose();
      sealMat.dispose();
      group.clear();
    },
  };
}

/**
 * Creates a sleek, elongated needle-like crystalline shard geometry (asymmetric faceted octahedron).
 */
function createFacetedShardGeometry(): THREE.BufferGeometry {
  const geo = new THREE.OctahedronGeometry(0.052, 0);
  const pos = geo.attributes.position as THREE.BufferAttribute;
  for (let i = 0; i < pos.count; i++) {
    const x = pos.getX(i);
    const y = pos.getY(i);
    const z = pos.getZ(i);
    // Slender crystalline needle splinter with asymmetric upper/lower taper
    const taper = y > 0 ? 2.35 : 1.3;
    pos.setXYZ(i, x * 0.36, y * taper, z * 0.26);
  }
  const result = geo.index ? geo.toNonIndexed() : geo.clone();
  geo.dispose();
  result.computeVertexNormals();
  return result;
}

/**
 * Creates an elongated diamond streak quad aligned along +Z for directional dash sparks.
 */
function createStreakQuadGeometry(): THREE.BufferGeometry {
  const geo = new THREE.BufferGeometry();
  const vertices = new Float32Array([
    0, 0.028, 0.24,
    0, -0.028, 0.24,
    0, 0.0, -0.58,
    0, 0.028, 0.24,
    0, 0.0, 0.42,
    0, -0.028, 0.24,
    0.028, 0, 0.24,
    -0.028, 0, 0.24,
    0, 0.0, -0.58,
    0.028, 0, 0.24,
    0, 0.0, 0.42,
    -0.028, 0, 0.24,
  ]);
  const uvs = new Float32Array([
    0.5, 0.8, 0.5, 0.8, 0.5, 0.0,
    0.5, 0.8, 0.5, 1.0, 0.5, 0.8,
    0.5, 0.8, 0.5, 0.8, 0.5, 0.0,
    0.5, 0.8, 0.5, 1.0, 0.5, 0.8,
  ]);
  geo.setAttribute('position', new THREE.BufferAttribute(vertices, 3));
  geo.setAttribute('uv', new THREE.BufferAttribute(uvs, 2));
  return geo;
}

interface WeatherLayerSpec {
  count: number;
  box: number;
  size: number;
  fall: number;
  wind: number;
  opacitySnow: number;
  opacityCinder: number;
  sizeMax: number;
  cinderRatio: number;
  nearFadeMin: number;
  nearFadeMax: number;
}

interface WeatherLayerInstance {
  points: THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial>;
  maxCount: number;
  uniforms: {
    uTime: { value: number };
    uCam: { value: THREE.Vector3 };
    uDpr: { value: number };
    uThemeMix: { value: number };
    uGust: { value: number };
    uVortex: { value: number };
    uVortexCenter: { value: THREE.Vector3 };
    uHdrScale: { value: number };
  };
}

interface SpindriftPlaneEntry {
  mesh: THREE.Mesh<THREE.PlaneGeometry, THREE.ShaderMaterial>;
  uniforms: {
    uTime: { value: number };
    uThemeMix: { value: number };
    uGust: { value: number };
    uOpacity: { value: number };
  };
  baseY: number;
  phase: number;
}

interface PortalBeaconEntry {
  group: THREE.Group;
  ribbonMat: THREE.ShaderMaterial;
  ribbonTime: { value: number };
  ribbonHdr: { value: number };
  motes: THREE.Points<THREE.BufferGeometry, THREE.ShaderMaterial>;
  moteTime: { value: number };
  moteDpr: { value: number };
  moteHdr: { value: number };
  seal: THREE.Mesh<THREE.PlaneGeometry, THREE.ShaderMaterial>;
  sealHdr: { value: number };
  maxMotes: number;
  phase: number;
}

/**
 * Builds the complete Sanctuary VFX & Atmosphere system for the Floating Glacial Iceberg Sanctuary.
 * Supports seamless v1 (arctic snow / spindrift / celestial gold) <-> v2 (volcanic cinders / ash)
 * transitions, HDR AGX-calibrated bloom discipline, quality-tier draw scaling, and zero-GC updates.
 */
export function createSanctuaryVfx(
  maxAniso: number,
  initialDpr: number,
  cloudNoiseTex?: THREE.Texture,
): SanctuaryVfxHandle {
  const group = new THREE.Group();
  group.name = 'SanctuaryVfxRoot';

  const ownedGeometries: THREE.BufferGeometry[] = [];
  const ownedMaterials: THREE.Material[] = [];
  const ownedTextures: THREE.Texture[] = [];
  const ownedInstancedMeshes: THREE.InstancedMesh[] = [];

  const trackGeo = <T extends THREE.BufferGeometry>(g: T): T => {
    ownedGeometries.push(g);
    return g;
  };
  const trackMat = <T extends THREE.Material>(m: T): T => {
    ownedMaterials.push(m);
    return m;
  };
  const trackTex = <T extends THREE.Texture>(t: T): T => {
    ownedTextures.push(t);
    return t;
  };
  const trackInstanced = <T extends THREE.InstancedMesh>(m: T): T => {
    ownedInstancedMeshes.push(m);
    return m;
  };

  const snowSprite = trackTex(createSnowSprite());
  const sparkSprite = trackTex(createSparkSprite());
  const mistSprite = trackTex(createMistSprite());
  const runeTexture = trackTex(createRuneSealTexture(maxAniso));

  let currentDpr = Math.max(0.75, Math.min(3.0, initialDpr));
  let qualityRatio = 1.0;
  let themeMix = 0;
  let targetThemeMix = 0;
  let bloomMod = 1.0;
  let hdrGain = 1.0;
  let weatherClock = 0;
  let disposed = false;

  // ---------------------------------------------------------------------------
  // 1. MULTI-DEPTH GPU WEATHER PARTICLES (3 layers: 220 near, 1200 mid, 1600 far)
  // ---------------------------------------------------------------------------
  const weatherSpecs: readonly WeatherLayerSpec[] = [
    {
      count: 220,
      box: 26,
      size: 0.86,
      fall: 1.05,
      wind: 1.55,
      opacitySnow: 0.46,
      opacityCinder: 0.94,
      sizeMax: 15.0,
      cinderRatio: 0.62,
      nearFadeMin: 1.2,
      nearFadeMax: 3.6,
    },
    {
      count: 1200,
      box: 56,
      size: 0.54,
      fall: 1.42,
      wind: 2.55,
      opacitySnow: 0.52,
      opacityCinder: 0.90,
      sizeMax: 9.0,
      cinderRatio: 0.50,
      nearFadeMin: 0.9,
      nearFadeMax: 3.4,
    },
    {
      count: 1600,
      box: 145,
      size: 0.80,
      fall: 1.95,
      wind: 3.35,
      opacitySnow: 0.28,
      opacityCinder: 0.72,
      sizeMax: 5.2,
      cinderRatio: 0.38,
      nearFadeMin: 2.2,
      nearFadeMax: 7.0,
    },
  ];

  const weatherLayers: WeatherLayerInstance[] = [];
  for (let layerIdx = 0; layerIdx < weatherSpecs.length; layerIdx++) {
    const spec = weatherSpecs[layerIdx]!;
    const pos = new Float32Array(spec.count * 3);
    const seed = new Float32Array(spec.count * 3);
    for (let i = 0; i < spec.count; i++) {
      const s = layerIdx * 10000 + i * 13 + 7;
      pos[i * 3] = seededRandom(s) * spec.box;
      pos[i * 3 + 1] = seededRandom(s + 1) * spec.box;
      pos[i * 3 + 2] = seededRandom(s + 2) * spec.box;
      seed[i * 3] = seededRandom(s + 3);
      seed[i * 3 + 1] = seededRandom(s + 4);
      seed[i * 3 + 2] = seededRandom(s + 5);
    }
    const geo = trackGeo(new THREE.BufferGeometry());
    geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
    geo.setAttribute('aSeed', new THREE.BufferAttribute(seed, 3));

    const uniforms = {
      uTime: { value: 0 },
      uCam: { value: new THREE.Vector3() },
      uDpr: { value: currentDpr },
      uThemeMix: { value: 0 },
      uGust: { value: 0 },
      uVortex: { value: 0 },
      uVortexCenter: { value: new THREE.Vector3() },
      uHdrScale: { value: 1.0 },
    };

    const mat = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          ...uniforms,
          uBox: { value: spec.box },
          uSize: { value: spec.size },
          uFall: { value: spec.fall },
          uWind: { value: spec.wind },
          uOpacitySnow: { value: spec.opacitySnow },
          uOpacityCinder: { value: spec.opacityCinder },
          uSizeMax: { value: spec.sizeMax },
          uCinderRatio: { value: spec.cinderRatio },
          uNearFadeMin: { value: spec.nearFadeMin },
          uNearFadeMax: { value: spec.nearFadeMax },
          uMap: { value: snowSprite },
        },
        vertexShader: /* glsl */ `
          uniform float uTime, uBox, uSize, uFall, uWind, uGust, uSizeMax;
          uniform float uDpr, uThemeMix, uVortex, uNearFadeMin, uNearFadeMax, uCinderRatio;
          uniform vec3 uCam, uVortexCenter;
          attribute vec3 aSeed;
          varying float vFade;
          varying float vSeed;
          varying float vEmber;

          void main() {
            vec3 p = position;
            float t = uTime;
            float gust = 1.0 + uGust * 0.78;
            // Morph smoothly from falling snow (-1) to rising buoyant cinders (+1.35)
            float verticalDir = mix(-1.0, 1.35, uThemeMix);
            float emberFlag = step(1.0 - uCinderRatio, aSeed.z);
            float buoyancy = mix(1.0, emberFlag > 0.5 ? 1.38 : 0.42, uThemeMix);

            p.y += t * uFall * verticalDir * buoyancy * (0.55 + aSeed.y * 0.85);
            float swirlAmp = mix(0.75, 1.35, uThemeMix);
            p.x += t * uWind * gust * mix(0.72 + aSeed.x * 0.55, 0.38 + aSeed.x * 0.42, uThemeMix)
                 + sin(t * (0.85 + uThemeMix * 0.55) + aSeed.z * 6.28318) * swirlAmp;
            p.z += t * uWind * gust * mix(0.32, 0.22, uThemeMix)
                 + cos(t * (0.64 + uThemeMix * 0.42) + aSeed.x * 6.28318) * (swirlAmp * 0.82);

            vec3 rel = mod(p - uCam + uBox * 0.5, uBox) - uBox * 0.5;
            vec3 world = uCam + rel;

            if (uVortex > 0.001) {
              vec2 vd = world.xz - uVortexCenter.xz;
              float vDist = length(vd);
              float influence = exp(-vDist * 0.085) * uVortex;
              float ang = influence * 1.5;
              float cs = cos(ang);
              float sn = sin(ang);
              world.xz = uVortexCenter.xz + mat2(cs, -sn, sn, cs) * vd * (1.0 + influence * 0.14);
              world.y += influence * 1.1;
            }

            vec4 mv = viewMatrix * vec4(world, 1.0);
            float d = max(-mv.z, 0.05);
            vFade = (1.0 - smoothstep(uBox * 0.18, uBox * 0.5, d)) * smoothstep(uNearFadeMin, uNearFadeMax, d);
            vSeed = aSeed.z;
            vEmber = emberFlag * (0.72 + 0.28 * sin(t * (3.4 + aSeed.x * 4.2) + aSeed.y * 18.0));

            float sizeBoost = mix(1.0, emberFlag > 0.5 ? 0.82 : 1.08, uThemeMix);
            gl_PointSize = clamp(uSize * sizeBoost * (0.48 + aSeed.z) * uDpr * (260.0 / d), 1.2, uSizeMax * uDpr);
            gl_Position = projectionMatrix * mv;
          }
        `,
        fragmentShader: /* glsl */ `
          uniform sampler2D uMap;
          uniform float uOpacitySnow, uOpacityCinder, uThemeMix, uHdrScale;
          varying float vFade;
          varying float vSeed;
          varying float vEmber;

          void main() {
            vec4 tex = texture2D(uMap, gl_PointCoord);
            float softAlpha = tex.a * vFade * (0.48 + vSeed * 0.52);

            // v1 delicate crisp snow: strictly below 0.92 luminance (zero bloom!)
            vec3 snowCol = mix(vec3(0.76, 0.85, 0.93), vec3(0.90, 0.92, 0.94), vSeed);

            // v2 vivid glowing amber/orange cinders (HDR 1.55..2.22) + charcoal ash (<= 0.34)
            float core = smoothstep(0.18, 0.86, tex.a);
            float emberActive = step(0.05, vEmber);
            vec3 emberCol = mix(vec3(1.58, 0.46, 0.08), vec3(2.22, 1.38, 0.36), core) * uHdrScale;
            vec3 ashCol = mix(vec3(0.16, 0.13, 0.12), vec3(0.32, 0.24, 0.21), vSeed);
            vec3 v2Col = mix(ashCol, clamp(emberCol, 0.0, 2.25), emberActive * vEmber);

            vec3 finalCol = mix(snowCol, v2Col, uThemeMix);
            float cinderShape = mix(softAlpha, pow(tex.a, 0.78) * vFade * (0.65 + 0.35 * vEmber), uThemeMix * emberActive);
            float baseOpacity = mix(uOpacitySnow, mix(0.38, uOpacityCinder, emberActive), uThemeMix);
            float alpha = cinderShape * baseOpacity;
            if (alpha < 0.004) discard;

            gl_FragColor = vec4(finalCol, clamp(alpha, 0.0, 0.96));
          }
        `,
        transparent: true,
        depthWrite: false,
        blending: THREE.NormalBlending,
        toneMapped: true,
        fog: false,
      }),
    );

    const points = new THREE.Points(geo, mat);
    points.frustumCulled = false;
    points.name = `WeatherLayer_${layerIdx}`;
    group.add(points);
    weatherLayers.push({ points, maxCount: spec.count, uniforms });
  }

  // ---------------------------------------------------------------------------
  // 2. LOW GROUND-HUGGING SPINDRIFT MIST (4 layered scrolling translucent planes)
  // ---------------------------------------------------------------------------
  const spindriftTex = cloudNoiseTex ?? mistSprite;
  const spindriftPlanes: SpindriftPlaneEntry[] = [];
  const spindriftGeo = trackGeo(new THREE.PlaneGeometry(1, 1));
  const spindriftHeights: readonly number[] = [0.54, 0.78, 1.06, 1.34];
  const spindriftScales: readonly number[] = [34, 42, 50, 58];
  const spindriftOpacities: readonly number[] = [0.125, 0.105, 0.088, 0.072];

  for (let i = 0; i < 4; i++) {
    const baseY = spindriftHeights[i]!;
    const scale = spindriftScales[i]!;
    const baseOpacity = spindriftOpacities[i]!;
    const uniforms = {
      uTime: { value: 0 },
      uThemeMix: { value: 0 },
      uGust: { value: 0 },
      uOpacity: { value: baseOpacity },
    };

    const mat = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          ...uniforms,
          uMap: { value: spindriftTex },
          uPhase: { value: i * 1.73 + 0.4 },
          uSpeed: { value: 0.022 + i * 0.007 },
        },
        vertexShader: /* glsl */ `
          varying vec2 vUv;
          void main() {
            vUv = uv;
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: /* glsl */ `
          uniform sampler2D uMap;
          uniform float uTime, uThemeMix, uGust, uOpacity, uPhase, uSpeed;
          varying vec2 vUv;

          void main() {
            vec2 centered = vUv - 0.5;
            float dist = length(centered);
            // Smooth outer fade + clear center window over the mirror pool so reflections stay crisp
            float outerFade = smoothstep(0.5, 0.17, dist);
            float mirrorClear = smoothstep(0.055, 0.175, dist);
            float mask = outerFade * (0.35 + 0.65 * mirrorClear);
            if (mask < 0.004) discard;

            float flow = uTime * uSpeed * (1.0 + uGust * 0.45);
            vec2 uvA = fract(vUv * 1.85 + vec2(flow * 1.35 + uPhase, flow * 0.42));
            vec2 uvB = fract(vUv * 2.75 + vec2(flow * 0.82 - uPhase * 0.6, -flow * 0.36 + uPhase));
            vec4 sA = texture2D(uMap, uvA);
            vec4 sB = texture2D(uMap, uvB);
            float nA = max(sA.r, sA.a);
            float nB = max(sB.r, sB.a);
            float wisp = smoothstep(0.24, 0.82, nA * 0.58 + nB * 0.42);

            // v1 icy spindrift (< 0.88 luminance, zero bloom); v2 warm ash-vent haze (< 0.60 luminance)
            vec3 snowMist = mix(vec3(0.68, 0.80, 0.90), vec3(0.84, 0.89, 0.93), wisp);
            vec3 ashHaze = mix(vec3(0.24, 0.14, 0.11), vec3(0.52, 0.24, 0.13), wisp * 0.72);
            vec3 col = mix(snowMist, ashHaze, uThemeMix);

            float alpha = wisp * mask * uOpacity * (0.82 + uGust * 0.34);
            if (alpha < 0.003) discard;
            gl_FragColor = vec4(col, clamp(alpha, 0.0, 0.24));
          }
        `,
        transparent: true,
        depthWrite: false,
        side: THREE.DoubleSide,
        blending: THREE.NormalBlending,
        toneMapped: true,
        fog: false,
      }),
    );

    const mesh = new THREE.Mesh(spindriftGeo, mat);
    mesh.rotation.x = -Math.PI * 0.5;
    mesh.position.set(0, baseY, 0);
    mesh.scale.set(scale, scale, 1);
    mesh.renderOrder = 2;
    mesh.name = `SpindriftPlane_${i}`;
    group.add(mesh);
    spindriftPlanes.push({ mesh, uniforms, baseY, phase: i * 1.57 });
  }

  // ---------------------------------------------------------------------------
  // 3. AMBIENT RISING GOLDEN ETHER DUST MOTES (180 particles around central dais)
  // ---------------------------------------------------------------------------
  const ambientPos = new Float32Array(AMBIENT_MOTE_COUNT * 3);
  const ambientSeed = new Float32Array(AMBIENT_MOTE_COUNT * 3);
  for (let i = 0; i < AMBIENT_MOTE_COUNT; i++) {
    const s = 4000 + i * 19;
    const angle = seededRandom(s) * TAU;
    const radius = 1.05 + Math.sqrt(seededRandom(s + 1)) * 5.85;
    ambientPos[i * 3] = Math.cos(angle) * radius;
    ambientPos[i * 3 + 1] = DAIS_CENTER_Y + seededRandom(s + 2) * 0.65;
    ambientPos[i * 3 + 2] = Math.sin(angle) * radius;
    ambientSeed[i * 3] = seededRandom(s + 3);
    ambientSeed[i * 3 + 1] = seededRandom(s + 4);
    ambientSeed[i * 3 + 2] = seededRandom(s + 5);
  }
  const ambientGeo = trackGeo(new THREE.BufferGeometry());
  ambientGeo.setAttribute('position', new THREE.BufferAttribute(ambientPos, 3));
  ambientGeo.setAttribute('aSeed', new THREE.BufferAttribute(ambientSeed, 3));

  const ambientUniforms = {
    uTime: { value: 0 },
    uDpr: { value: currentDpr },
    uThemeMix: { value: 0 },
    uBoost: { value: 0 },
    uAwakened: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const ambientMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...ambientUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uTime, uDpr, uBoost, uAwakened;
        attribute vec3 aSeed;
        varying float vAlpha;
        varying float vWarmth;

        void main() {
          float speed = 0.075 + aSeed.x * 0.088 + uBoost * 0.045 + uAwakened * 0.032;
          float life = fract(uTime * speed + aSeed.y);
          vec3 p = position;
          float drift = uTime * (0.26 + aSeed.z * 0.34) + aSeed.x * 6.28318;
          float swirl = life * (0.85 + aSeed.z * 0.95);
          float cs = cos(swirl);
          float sn = sin(swirl);
          p.xz = mat2(cs, -sn, sn, cs) * p.xz;
          p.x += sin(drift) * 0.28;
          p.z += cos(drift * 0.86) * 0.28;
          p.y += life * (4.4 + aSeed.y * 3.1 + uAwakened * 2.2);

          float twinkle = 0.62 + 0.38 * sin(uTime * (2.4 + aSeed.z * 3.6) + aSeed.y * 15.0);
          vAlpha = sin(life * 3.14159) * (0.30 + aSeed.z * 0.38 + uBoost * 0.22 + uAwakened * 0.24) * twinkle;
          vWarmth = aSeed.x;

          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          float d = max(-mv.z, 1.0);
          gl_PointSize = clamp((3.4 + aSeed.y * 5.0) * uDpr * (11.5 / d), 1.4, 14.5 * uDpr);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uThemeMix, uAwakened, uHdrScale;
        varying float vAlpha;
        varying float vWarmth;

        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vAlpha;
          if (a < 0.004) discard;
          vec3 v1Col = mix(vec3(0.68, 0.88, 1.0), vec3(1.0, 0.82, 0.44), smoothstep(0.22, 0.82, vWarmth));
          vec3 v2Col = mix(vec3(1.0, 0.56, 0.22), vec3(1.0, 0.86, 0.46), smoothstep(0.22, 0.82, vWarmth));
          vec3 goldWake = vec3(1.0, 0.86, 0.48);
          vec3 base = mix(mix(v1Col, v2Col, uThemeMix), goldWake, uAwakened * 0.55);
          vec3 col = clamp(base * (1.42 + uAwakened * 0.35) * uHdrScale, 0.0, 2.15);
          gl_FragColor = vec4(col, clamp(a, 0.0, 0.85));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const ambientMotes = new THREE.Points(ambientGeo, ambientMat);
  ambientMotes.frustumCulled = false;
  ambientMotes.name = 'AmbientEtherMotes';
  group.add(ambientMotes);

  // ---------------------------------------------------------------------------
  // 4. SUMMON VFX SYSTEM (rune seals, 36 instanced shards, pillar, helical ribbon, shockwave, 200 motes)
  // ---------------------------------------------------------------------------
  const summonGroup = new THREE.Group();
  summonGroup.name = 'SanctuarySummonFx';
  summonGroup.visible = false;
  group.add(summonGroup);

  const summonColor = new THREE.Color(0xe6be6a);
  const summonPos = new THREE.Vector3(0, DAIS_CENTER_Y, 0);
  let summonActive = false;
  let summonTime = 0;
  let summonStrikePower = 0;

  // 4a. Vertical striated volumetric light pillar
  const pillarUniforms = {
    uTime: { value: 0 },
    uPower: { value: 0 },
    uColor: { value: new THREE.Color(0xffffff) },
    uHdrScale: { value: 1.0 },
  };
  const pillarMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: pillarUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        varying vec3 vWorld;
        varying vec3 vNormalW;
        void main() {
          vUv = uv;
          vec4 w = modelMatrix * vec4(position, 1.0);
          vWorld = w.xyz;
          vNormalW = normalize(mat3(modelMatrix) * normal);
          gl_Position = projectionMatrix * viewMatrix * w;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uTime, uPower, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        varying vec3 vWorld;
        varying vec3 vNormalW;

        void main() {
          float column = pow(clamp(1.0 - vUv.y, 0.0, 1.0), 2.05);
          float striate = 0.60 + 0.40 * sin(vUv.y * 52.0 - uTime * 11.5 + sin(vUv.x * 18.84955) * 1.45);
          vec3 V = normalize(cameraPosition - vWorld);
          float ndv = abs(dot(normalize(vNormalW), V));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 2.2);
          float core = pow(clamp(ndv, 0.0, 1.0), 3.6);
          float a = column * (0.28 + 0.72 * striate) * (0.24 * core + 0.76 * fres) * uPower;
          if (a < 0.003) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.30 + 0.30 * column) * (1.35 + column * 0.75) * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.82));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const pillarMesh = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(0.46, 1.12, 13.0, 48, 1, true)),
    pillarMat,
  );
  pillarMesh.position.y = 6.5;
  summonGroup.add(pillarMesh);

  // 4b. Helical summoning ribbon
  const ribbonUniforms = {
    uTime: { value: 0 },
    uPower: { value: 0 },
    uColor: { value: new THREE.Color(0xffffff) },
    uHdrScale: { value: 1.0 },
  };
  const ribbonMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: ribbonUniforms,
      vertexShader: /* glsl */ `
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
      fragmentShader: /* glsl */ `
        uniform float uTime, uPower, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;

        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.55);
          float hFade = smoothstep(0.0, 0.14, vUv.y) * (1.0 - smoothstep(0.56, 1.0, vUv.y));
          float spiralA = sin(vUv.x * 12.56637 + vUv.y * 14.5 - uTime * 8.6);
          float spiralB = sin(vUv.x * 18.84955 - vUv.y * 10.5 - uTime * 6.4);
          float strand = smoothstep(0.50, 0.96, spiralA * 0.62 + spiralB * 0.38);
          float a = strand * fres * hFade * uPower * 0.76;
          if (a < 0.004) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.32 * strand) * 1.58 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.2), clamp(a, 0.0, 0.8));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const ribbonMesh = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(1.16, 1.88, 6.6, 48, 1, true)),
    ribbonMat,
  );
  ribbonMesh.position.y = 3.3;
  summonGroup.add(ribbonMesh);

  // 4c. Dual counter-rotating expanding ground rune seals
  const summonRings: Array<{
    mesh: THREE.Mesh<THREE.PlaneGeometry, THREE.ShaderMaterial>;
    dir: number;
    uOpacity: { value: number };
    uColor: { value: THREE.Color };
    uHdrScale: { value: number };
  }> = [];
  const ringConfigs: ReadonlyArray<[number, number, number]> = [
    [3.05, 0.026, 1.0],
    [2.02, 0.05, -1.65],
  ];
  for (let i = 0; i < ringConfigs.length; i++) {
    const cfg = ringConfigs[i]!;
    const uOpacity = { value: 0 };
    const uColor = { value: new THREE.Color(0xffffff) };
    const uHdrScale = { value: 1.0 };
    const rMat = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          uMap: { value: runeTexture },
          uOpacity,
          uColor,
          uHdrScale,
        },
        vertexShader: /* glsl */ `
          varying vec2 vUv;
          void main() {
            vUv = uv;
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: /* glsl */ `
          uniform sampler2D uMap;
          uniform float uOpacity, uHdrScale;
          uniform vec3 uColor;
          varying vec2 vUv;
          void main() {
            vec4 tex = texture2D(uMap, vUv);
            float a = tex.a * uOpacity;
            if (a < 0.004) discard;
            vec3 col = mix(uColor, vec3(1.0), 0.34) * 1.62 * uHdrScale;
            gl_FragColor = vec4(clamp(col, 0.0, 2.2), clamp(a, 0.0, 0.92));
          }
        `,
        transparent: true,
        depthWrite: false,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        toneMapped: true,
        fog: false,
      }),
    );
    const rMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(cfg[0] * 2, cfg[0] * 2)), rMat);
    rMesh.rotation.x = -Math.PI * 0.5;
    rMesh.position.y = cfg[1];
    summonGroup.add(rMesh);
    summonRings.push({ mesh: rMesh, dir: cfg[2], uOpacity, uColor, uHdrScale });
  }

  // 4d. Expanding ground shockwave
  const waveUniforms = {
    uR: { value: 0 },
    uA: { value: 0 },
    uColor: { value: new THREE.Color(0xffffff) },
    uHdrScale: { value: 1.0 },
  };
  const waveMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: waveUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uR, uA, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        void main() {
          float r = length(vUv - 0.5) * 2.0;
          float outerBand = smoothstep(uR - 0.095, uR - 0.012, r) * (1.0 - smoothstep(uR, uR + 0.065, r));
          float innerEcho = smoothstep(uR - 0.19, uR - 0.13, r) * (1.0 - smoothstep(uR - 0.11, uR - 0.08, r)) * 0.38;
          float a = (outerBand + innerEcho) * uA;
          if (a < 0.003) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.42) * 1.72 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.85));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const waveMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(24, 24)), waveMat);
  waveMesh.rotation.x = -Math.PI * 0.5;
  waveMesh.position.y = 0.072;
  summonGroup.add(waveMesh);

  // 4e. Swirling InstancedMesh shattered frost/basalt shard burst (36 faceted shards with gravity & spin)
  const shardGeo = trackGeo(createFacetedShardGeometry());
  const shardUniforms = {
    uColor: { value: new THREE.Color(0xffffff) },
    uThemeMix: { value: 0 },
    uOpacity: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const shardMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: shardUniforms,
      vertexShader: /* glsl */ `
        varying vec3 vNormalW;
        varying vec3 vWorldPos;
        void main() {
          #ifdef USE_INSTANCING
            vec4 localPos = instanceMatrix * vec4(position, 1.0);
            mat3 instMat3 = mat3(instanceMatrix);
            vec3 instNormal = normalize(instMat3 * normal);
          #else
            vec4 localPos = vec4(position, 1.0);
            vec3 instNormal = normal;
          #endif
          vec4 worldPos = modelMatrix * localPos;
          vWorldPos = worldPos.xyz;
          vNormalW = normalize(mat3(modelMatrix) * instNormal);
          gl_Position = projectionMatrix * viewMatrix * worldPos;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform vec3 uColor;
        uniform float uThemeMix, uOpacity, uHdrScale;
        varying vec3 vNormalW;
        varying vec3 vWorldPos;

        void main() {
          if (uOpacity < 0.004) discard;
          vec3 N = normalize(vNormalW);
          vec3 V = normalize(cameraPosition - vWorldPos);
          vec3 L = normalize(vec3(-0.42, 0.84, -0.35));
          vec3 H = normalize(L + V);
          float diff = max(dot(N, L), 0.0);
          float spec = pow(max(dot(N, H), 0.0), 22.0);
          float fres = pow(clamp(1.0 - abs(dot(N, V)), 0.0, 1.0), 1.9);

          // v1 translucent icy sapphire-cyan & warm gold glint vs v2 glowing ember-obsidian
          vec3 v1Body = mix(vec3(0.08, 0.32, 0.72), vec3(0.38, 0.84, 1.0), diff * 0.72 + fres * 0.28);
          vec3 v1GoldGlint = vec3(1.68, 1.32, 0.58) * spec * uHdrScale;
          vec3 v1Rim = mix(uColor, vec3(0.45, 0.92, 1.0), 0.45) * (1.38 + fres * 0.65) * uHdrScale;
          vec3 v1Col = mix(v1Body, clamp(v1Rim, 0.0, 2.05), fres * 0.78) + v1GoldGlint;

          vec3 v2Body = mix(vec3(0.05, 0.03, 0.04), vec3(0.18, 0.09, 0.08), diff);
          vec3 v2Rim = mix(vec3(1.85, 0.56, 0.12), vec3(2.15, 1.32, 0.36), spec + fres * 0.45) * uHdrScale;
          vec3 v2Col = mix(v2Body, clamp(v2Rim, 0.0, 2.2), clamp(fres * 0.88 + spec * 0.55, 0.0, 1.0));

          vec3 finalCol = mix(v1Col, v2Col, uThemeMix);
          float alpha = uOpacity * mix(0.44 + fres * 0.42 + spec * 0.25, 0.62 + fres * 0.34, uThemeMix);
          gl_FragColor = vec4(clamp(finalCol, 0.0, 2.2), clamp(alpha, 0.0, 0.84));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      toneMapped: true,
      fog: false,
    }),
  );
  const shardMesh = trackInstanced(new THREE.InstancedMesh(shardGeo, shardMat, SUMMON_SHARD_COUNT));
  shardMesh.frustumCulled = false;
  shardMesh.name = 'SummonShatteredShards';
  summonGroup.add(shardMesh);

  // Pre-allocated shard kinematic arrays (zero per-frame GC)
  const shardPX = new Float32Array(SUMMON_SHARD_COUNT);
  const shardPY = new Float32Array(SUMMON_SHARD_COUNT);
  const shardPZ = new Float32Array(SUMMON_SHARD_COUNT);
  const shardVX = new Float32Array(SUMMON_SHARD_COUNT);
  const shardVY = new Float32Array(SUMMON_SHARD_COUNT);
  const shardVZ = new Float32Array(SUMMON_SHARD_COUNT);
  const shardRX = new Float32Array(SUMMON_SHARD_COUNT);
  const shardRY = new Float32Array(SUMMON_SHARD_COUNT);
  const shardRZ = new Float32Array(SUMMON_SHARD_COUNT);
  const shardSpinX = new Float32Array(SUMMON_SHARD_COUNT);
  const shardSpinY = new Float32Array(SUMMON_SHARD_COUNT);
  const shardSpinZ = new Float32Array(SUMMON_SHARD_COUNT);
  const shardScaleArr = new Float32Array(SUMMON_SHARD_COUNT);

  const resetSummonShards = () => {
    for (let i = 0; i < SUMMON_SHARD_COUNT; i++) {
      const angle = (i / SUMMON_SHARD_COUNT) * TAU + (Math.random() - 0.5) * 0.28;
      const radius = 0.55 + Math.random() * 1.45;
      const ca = Math.cos(angle);
      const sa = Math.sin(angle);
      shardPX[i] = ca * radius;
      shardPY[i] = 0.08 + Math.random() * 0.45;
      shardPZ[i] = sa * radius;

      const radialSpeed = 1.4 + Math.random() * 2.4;
      const swirlSpeed = 2.2 + Math.random() * 2.6;
      shardVX[i] = ca * radialSpeed - sa * swirlSpeed;
      shardVY[i] = 3.2 + Math.random() * 3.8;
      shardVZ[i] = sa * radialSpeed + ca * swirlSpeed;

      shardRX[i] = Math.random() * TAU;
      shardRY[i] = Math.random() * TAU;
      shardRZ[i] = Math.random() * TAU;
      shardSpinX[i] = (Math.random() - 0.5) * 9.5;
      shardSpinY[i] = (Math.random() - 0.5) * 10.5;
      shardSpinZ[i] = (Math.random() - 0.5) * 9.5;
      shardScaleArr[i] = 0.48 + Math.random() * 0.62;
    }
  };
  resetSummonShards();

  // 4f. 200 rising luminous summon motes
  const summonMotePos = new Float32Array(SUMMON_MOTE_COUNT * 3);
  const summonMoteSeed = new Float32Array(SUMMON_MOTE_COUNT * 3);
  for (let i = 0; i < SUMMON_MOTE_COUNT; i++) {
    const s = 8000 + i * 17;
    const a = seededRandom(s) * TAU;
    const r = 0.35 + Math.sqrt(seededRandom(s + 1)) * 2.15;
    summonMotePos[i * 3] = Math.cos(a) * r;
    summonMotePos[i * 3 + 1] = seededRandom(s + 2) * 0.25;
    summonMotePos[i * 3 + 2] = Math.sin(a) * r;
    summonMoteSeed[i * 3] = seededRandom(s + 3);
    summonMoteSeed[i * 3 + 1] = seededRandom(s + 4);
    summonMoteSeed[i * 3 + 2] = seededRandom(s + 5);
  }
  const summonMoteGeo = trackGeo(new THREE.BufferGeometry());
  summonMoteGeo.setAttribute('position', new THREE.BufferAttribute(summonMotePos, 3));
  summonMoteGeo.setAttribute('aSeed', new THREE.BufferAttribute(summonMoteSeed, 3));

  const summonMoteUniforms = {
    uT: { value: 0 },
    uDpr: { value: currentDpr },
    uColor: { value: new THREE.Color(0xffffff) },
    uHdrScale: { value: 1.0 },
  };
  const summonMoteMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...summonMoteUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uT, uDpr;
        attribute vec3 aSeed;
        varying float vA;
        void main() {
          float life = clamp((uT - aSeed.x * 0.25) / 0.75, 0.0, 1.0);
          vec3 p = position;
          float rise = life * (3.1 + aSeed.y * 4.8);
          float spin = life * (1.9 + aSeed.z * 2.7);
          float cs = cos(spin);
          float sn = sin(spin);
          p.xz = mat2(cs, -sn, sn, cs) * p.xz * (1.0 - life * 0.36);
          p.y += rise;
          vA = sin(life * 3.14159) * (0.48 + aSeed.z * 0.52);
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((4.5 + aSeed.y * 8.2) * uDpr * (10.5 / max(-mv.z, 1.2)), 1.5, 18.0 * uDpr);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform vec3 uColor;
        uniform float uHdrScale;
        varying float vA;
        void main() {
          vec4 tex = texture2D(uMap, gl_PointCoord);
          float a = tex.a * vA;
          if (a < 0.004) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.36) * 1.58 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.2), clamp(a, 0.0, 0.9));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const summonMotes = new THREE.Points(summonMoteGeo, summonMoteMat);
  summonMotes.frustumCulled = false;
  summonGroup.add(summonMotes);

  // ---------------------------------------------------------------------------
  // 5. ETHER DASH BURST (expanding frost/ember ring + crystalline slipstream + 32 directional sparks)
  // ---------------------------------------------------------------------------
  const dashGroup = new THREE.Group();
  dashGroup.name = 'SanctuaryDashFx';
  dashGroup.visible = false;
  group.add(dashGroup);

  let dashActive = false;
  let dashTime = 0;

  // 5a. Expanding frost/ember ring perpendicular to dash forward
  const dashRingUniforms = {
    uProgress: { value: 0 },
    uColor: { value: new THREE.Color(0xa6ddff) },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const dashRingMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: dashRingUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uProgress, uThemeMix, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        void main() {
          vec2 c = vUv - 0.5;
          float r = length(c) * 2.0;
          float ang = atan(c.y, c.x);
          float ripple = 1.0 + 0.045 * sin(ang * 12.0 + uProgress * 6.0);
          float targetR = mix(0.16, 0.94, pow(uProgress, 0.55)) * ripple;
          float ring = smoothstep(targetR - 0.14, targetR - 0.02, r) * (1.0 - smoothstep(targetR, targetR + 0.09, r));
          float fade = (1.0 - uProgress) * smoothstep(0.0, 0.08, uProgress);
          float a = ring * fade * 0.92;
          if (a < 0.004) discard;
          vec3 accent = mix(uColor, vec3(1.0, 0.72, 0.36), uThemeMix * 0.35);
          vec3 col = mix(accent, vec3(1.0), 0.38) * 1.72 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.2), clamp(a, 0.0, 0.88));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const dashRingMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(3.4, 3.4)), dashRingMat);
  dashRingMesh.position.set(0, 0.95, 0.25);
  dashGroup.add(dashRingMesh);

  // 5b. Translucent crystalline slipstream cone sheath
  const dashConeUniforms = {
    uProgress: { value: 0 },
    uColor: { value: new THREE.Color(0xa6ddff) },
    uHdrScale: { value: 1.0 },
  };
  const dashConeMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: dashConeUniforms,
      vertexShader: /* glsl */ `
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
      fragmentShader: /* glsl */ `
        uniform float uProgress, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.45);
          float streaks = 0.55 + 0.45 * sin(vUv.x * 50.265 + uProgress * 8.0);
          float axial = smoothstep(0.0, 0.25, vUv.y) * (1.0 - smoothstep(0.55, 1.0, vUv.y));
          float fade = pow(max(0.0, 1.0 - uProgress), 1.45);
          float a = fres * streaks * axial * fade * 0.64;
          if (a < 0.004) discard;
          vec3 col = mix(uColor, vec3(1.0), 0.4) * 1.52 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.05), clamp(a, 0.0, 0.72));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const dashConeGeo = trackGeo(new THREE.CylinderGeometry(0.16, 1.25, 3.6, 28, 1, true));
  dashConeGeo.rotateX(Math.PI * 0.5);
  const dashConeMesh = new THREE.Mesh(dashConeGeo, dashConeMat);
  dashConeMesh.position.set(0, 0.95, -1.2);
  dashGroup.add(dashConeMesh);

  // 5c. 32 directional streak sparks (InstancedMesh oriented along dash direction)
  const dashSparkGeo = trackGeo(createStreakQuadGeometry());
  const dashSparkUniforms = {
    uColor: { value: new THREE.Color(0xa6ddff) },
    uOpacity: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const dashSparkMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: dashSparkUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          #ifdef USE_INSTANCING
            vec4 pos = instanceMatrix * vec4(position, 1.0);
          #else
            vec4 pos = vec4(position, 1.0);
          #endif
          gl_Position = projectionMatrix * modelViewMatrix * pos;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform vec3 uColor;
        uniform float uOpacity, uHdrScale;
        varying vec2 vUv;
        void main() {
          float tail = smoothstep(0.0, 0.85, vUv.y);
          float a = tail * uOpacity;
          if (a < 0.004) discard;
          vec3 col = mix(uColor, vec3(1.0), tail * 0.55) * 1.78 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.92));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const dashSparkMesh = trackInstanced(new THREE.InstancedMesh(dashSparkGeo, dashSparkMat, DASH_SPARK_COUNT));
  dashSparkMesh.frustumCulled = false;
  dashGroup.add(dashSparkMesh);

  const dashSpPX = new Float32Array(DASH_SPARK_COUNT);
  const dashSpPY = new Float32Array(DASH_SPARK_COUNT);
  const dashSpPZ = new Float32Array(DASH_SPARK_COUNT);
  const dashSpVX = new Float32Array(DASH_SPARK_COUNT);
  const dashSpVY = new Float32Array(DASH_SPARK_COUNT);
  const dashSpVZ = new Float32Array(DASH_SPARK_COUNT);
  const dashSpLen = new Float32Array(DASH_SPARK_COUNT);

  // ---------------------------------------------------------------------------
  // 6. ETHER NOVA (sweeping luminous torus + disc shockwave + 64 upward radiating sparks)
  // ---------------------------------------------------------------------------
  const novaGroup = new THREE.Group();
  novaGroup.name = 'SanctuaryEtherNovaFx';
  novaGroup.visible = false;
  group.add(novaGroup);

  const novaColor = new THREE.Color(0xd8b065);
  const novaPos = new THREE.Vector3();
  let novaActive = false;
  let novaTime = 0;

  // 6a. Sweeping horizontal high-contrast dual-tone ground shockwave disc (NormalBlending for bright snow contrast)
  const novaDiscUniforms = {
    uProgress: { value: 0 },
    uColor: { value: new THREE.Color(0xd8b065) },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const novaDiscMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: novaDiscUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uProgress, uThemeMix, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        void main() {
          vec2 c = vUv - 0.5;
          float r = length(c) * 2.0;
          float ang = atan(c.y, c.x);
          float crest = 0.026 * cos(ang * 4.0) + 0.012 * sin(ang * 12.0 + uProgress * 6.0);
          float radius = pow(uProgress, 0.58) * 0.94 + crest;

          // Broad dark framing outer rim so shockwave cuts crisply across bright white snow
          float outerRim = smoothstep(radius - 0.20, radius - 0.04, r) * (1.0 - smoothstep(radius + 0.02, radius + 0.12, r));
          // Sharp luminous HDR inner wave core
          float innerCore = smoothstep(radius - 0.085, radius - 0.014, r) * (1.0 - smoothstep(radius + 0.002, radius + 0.042, r));
          // Trailing arcane energy echo band
          float echoBand = smoothstep(radius - 0.34, radius - 0.14, r) * (1.0 - smoothstep(radius - 0.08, radius - 0.02, r)) * 0.42;

          float fade = sin(clamp(uProgress, 0.0, 1.0) * 3.14159);
          float a = clamp((outerRim * 0.86 + innerCore * 0.96 + echoBand * 0.65) * fade, 0.0, 0.96);
          if (a < 0.004) discard;

          // v1: deep dark-sapphire/violet outer rim + glowing cyan-gold HDR inner wave
          float violetShift = 0.5 + 0.5 * sin(ang * 6.0 - uProgress * 5.0);
          vec3 v1Outer = mix(vec3(0.05, 0.12, 0.38), vec3(0.24, 0.10, 0.48), violetShift);
          vec3 v1Inner = mix(mix(vec3(0.32, 1.48, 2.08), uColor * 1.65, 0.25), vec3(2.2, 1.72, 0.68), smoothstep(0.35, 0.95, innerCore)) * uHdrScale;

          // v2: deep crimson-obsidian outer rim + blazing amber-gold HDR inner wave
          vec3 v2Outer = mix(vec3(0.28, 0.03, 0.05), vec3(0.46, 0.08, 0.06), violetShift);
          vec3 v2Inner = mix(vec3(2.05, 0.48, 0.10), vec3(2.24, 1.56, 0.38), smoothstep(0.35, 0.95, innerCore)) * uHdrScale;

          vec3 outerCol = mix(v1Outer, v2Outer, uThemeMix);
          vec3 innerCol = clamp(mix(v1Inner, v2Inner, uThemeMix), 0.0, 2.25);
          float coreMix = clamp(innerCore * 1.15 + echoBand * 0.35, 0.0, 1.0);
          vec3 finalCol = mix(outerCol, innerCol, coreMix);

          gl_FragColor = vec4(finalCol, a);
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.NormalBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const novaDiscMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(20, 20)), novaDiscMat);
  novaDiscMesh.rotation.x = -Math.PI * 0.5;
  novaDiscMesh.position.y = 0.16;
  novaGroup.add(novaDiscMesh);

  // 6b. Expanding vertical shock-ribbon wall for 3D third-person silhouette over bright snow
  const novaWallUniforms = {
    uProgress: { value: 0 },
    uTime: { value: 0 },
    uColor: { value: new THREE.Color(0xd8b065) },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const novaWallMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: novaWallUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uProgress, uTime, uThemeMix, uHdrScale;
        uniform vec3 uColor;
        varying vec2 vUv;
        void main() {
          float waveTop = 0.72 + 0.18 * sin(vUv.x * 25.1327 + uTime * 7.0) + 0.10 * cos(vUv.x * 50.2655 - uTime * 10.0);
          float hMask = smoothstep(0.0, 0.14, vUv.y) * (1.0 - smoothstep(waveTop - 0.24, waveTop, vUv.y));
          float striate = 0.65 + 0.35 * sin(vUv.x * 37.699 - uTime * 9.0 + vUv.y * 6.0);
          float fade = sin(clamp(uProgress, 0.0, 1.0) * 3.14159);
          float a = hMask * striate * fade * 0.78;
          if (a < 0.004) discard;

          float crestBand = smoothstep(0.28, 0.62, vUv.y);
          vec3 v1Low = vec3(0.08, 0.16, 0.44);
          vec3 v1High = mix(vec3(0.38, 1.56, 2.12), vec3(2.18, 1.72, 0.68), crestBand * 0.55) * uHdrScale;
          vec3 v2Low = vec3(0.34, 0.04, 0.05);
          vec3 v2High = mix(vec3(2.05, 0.54, 0.12), vec3(2.24, 1.55, 0.40), crestBand * 0.6) * uHdrScale;

          vec3 lowCol = mix(v1Low, v2Low, uThemeMix);
          vec3 highCol = clamp(mix(v1High, v2High, uThemeMix), 0.0, 2.25);
          vec3 col = mix(lowCol, mix(highCol, clamp(uColor * 1.6 * uHdrScale, 0.0, 2.15), 0.2), smoothstep(0.12, 0.58, vUv.y));
          gl_FragColor = vec4(col, clamp(a, 0.0, 0.86));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.NormalBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const novaWallMesh = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(1.0, 1.14, 0.95, 64, 1, true)),
    novaWallMat,
  );
  novaWallMesh.position.y = 0.48;
  novaGroup.add(novaWallMesh);

  // 6c. Sweeping 3D luminous torus shockwave ring
  const novaTorusUniforms = {
    uOpacity: { value: 0 },
    uColor: { value: new THREE.Color(0xd8b065) },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const novaTorusMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: novaTorusUniforms,
      vertexShader: /* glsl */ `
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          vec4 mv = modelViewMatrix * vec4(position, 1.0);
          vNormalV = normalize(normalMatrix * normal);
          vViewDir = normalize(-mv.xyz);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uOpacity, uThemeMix, uHdrScale;
        uniform vec3 uColor;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float rim = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.3);
          float glow = 0.42 + 0.58 * rim;
          float a = glow * uOpacity;
          if (a < 0.004) discard;
          vec3 v1Col = mix(vec3(0.32, 1.48, 2.08), vec3(2.18, 1.74, 0.72), rim * 0.65);
          vec3 v2Col = mix(vec3(2.05, 0.48, 0.10), vec3(2.24, 1.56, 0.38), rim * 0.65);
          vec3 col = mix(mix(v1Col, v2Col, uThemeMix), uColor * 1.75, 0.22) * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.94));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const novaTorusMesh = new THREE.Mesh(
    trackGeo(new THREE.TorusGeometry(1.0, 0.072, 12, 64)),
    novaTorusMat,
  );
  novaTorusMesh.rotation.x = Math.PI * 0.5;
  novaTorusMesh.position.y = 0.46;
  novaGroup.add(novaTorusMesh);

  // 6d. 64 upward radiating sparks
  const novaSparkPos = new Float32Array(NOVA_SPARK_COUNT * 3);
  const novaSparkSeed = new Float32Array(NOVA_SPARK_COUNT * 3);
  for (let i = 0; i < NOVA_SPARK_COUNT; i++) {
    const s = 12000 + i * 29;
    const a = (i / NOVA_SPARK_COUNT) * TAU + (seededRandom(s) - 0.5) * 0.25;
    novaSparkPos[i * 3] = Math.cos(a);
    novaSparkPos[i * 3 + 1] = 0.25 + seededRandom(s + 1) * 0.55;
    novaSparkPos[i * 3 + 2] = Math.sin(a);
    novaSparkSeed[i * 3] = seededRandom(s + 2);
    novaSparkSeed[i * 3 + 1] = seededRandom(s + 3);
    novaSparkSeed[i * 3 + 2] = seededRandom(s + 4);
  }
  const novaSparkGeo = trackGeo(new THREE.BufferGeometry());
  novaSparkGeo.setAttribute('position', new THREE.BufferAttribute(novaSparkPos, 3));
  novaSparkGeo.setAttribute('aSeed', new THREE.BufferAttribute(novaSparkSeed, 3));

  const novaSparkUniforms = {
    uProgress: { value: 0 },
    uDpr: { value: currentDpr },
    uColor: { value: new THREE.Color(0xd8b065) },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const novaSparkMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...novaSparkUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uProgress, uDpr;
        attribute vec3 aSeed;
        varying float vA;
        varying float vWarm;
        void main() {
          float life = clamp((uProgress - aSeed.x * 0.14) / 0.86, 0.0, 1.0);
          float easeOut = 1.0 - pow(1.0 - life, 2.4);
          float radial = easeOut * (3.2 + aSeed.y * 5.4);
          float swirl = life * (0.45 + aSeed.z * 0.85);
          float cs = cos(swirl);
          float sn = sin(swirl);
          vec2 dir = mat2(cs, -sn, sn, cs) * position.xz;
          vec3 p = vec3(dir.x * radial, position.y + easeOut * (1.8 + aSeed.z * 3.5) + life * life * 1.4, dir.y * radial);
          vA = sin(life * 3.14159) * (0.62 + aSeed.y * 0.38);
          vWarm = aSeed.z;
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((5.8 + aSeed.z * 8.4) * uDpr * (10.5 / max(-mv.z, 1.1)), 1.8, 19.0 * uDpr);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform vec3 uColor;
        uniform float uThemeMix, uHdrScale;
        varying float vA;
        varying float vWarm;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vA;
          if (a < 0.004) discard;
          vec3 v1Spark = mix(vec3(0.36, 1.54, 2.14), vec3(2.18, 1.72, 0.68), vWarm);
          vec3 v2Spark = mix(vec3(2.05, 0.45, 0.12), vec3(2.24, 1.56, 0.38), vWarm);
          vec3 col = mix(mix(v1Spark, v2Spark, uThemeMix), uColor * 1.8, 0.2) * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.94));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const novaSparks = new THREE.Points(novaSparkGeo, novaSparkMat);
  novaSparks.frustumCulled = false;
  novaGroup.add(novaSparks);

  // ---------------------------------------------------------------------------
  // 7. SHARD COLLECT BURST (48 golden rising motes + expanding halo)
  // ---------------------------------------------------------------------------
  const shardCollectGroup = new THREE.Group();
  shardCollectGroup.name = 'SanctuaryShardCollectFx';
  shardCollectGroup.visible = false;
  group.add(shardCollectGroup);

  const shardCollectPos = new THREE.Vector3();
  let shardCollectActive = false;
  let shardCollectTime = 0;

  const shardMotePos = new Float32Array(SHARD_MOTE_COUNT * 3);
  const shardMoteSeed = new Float32Array(SHARD_MOTE_COUNT * 3);
  for (let i = 0; i < SHARD_MOTE_COUNT; i++) {
    const s = 16000 + i * 23;
    const a = (i / SHARD_MOTE_COUNT) * TAU;
    const r = 0.18 + seededRandom(s) * 0.65;
    shardMotePos[i * 3] = Math.cos(a) * r;
    shardMotePos[i * 3 + 1] = 0.25 + seededRandom(s + 1) * 0.45;
    shardMotePos[i * 3 + 2] = Math.sin(a) * r;
    shardMoteSeed[i * 3] = seededRandom(s + 2);
    shardMoteSeed[i * 3 + 1] = seededRandom(s + 3);
    shardMoteSeed[i * 3 + 2] = seededRandom(s + 4);
  }
  const shardMoteGeo = trackGeo(new THREE.BufferGeometry());
  shardMoteGeo.setAttribute('position', new THREE.BufferAttribute(shardMotePos, 3));
  shardMoteGeo.setAttribute('aSeed', new THREE.BufferAttribute(shardMoteSeed, 3));

  const shardMoteUniforms = {
    uProgress: { value: 0 },
    uDpr: { value: currentDpr },
    uHdrScale: { value: 1.0 },
  };
  const shardMoteMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...shardMoteUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uProgress, uDpr;
        attribute vec3 aSeed;
        varying float vA;
        varying float vGold;
        void main() {
          float life = clamp((uProgress - aSeed.x * 0.16) / 0.84, 0.0, 1.0);
          float spin = life * (3.2 + aSeed.z * 2.8);
          float cs = cos(spin);
          float sn = sin(spin);
          vec3 p = position;
          p.xz = mat2(cs, -sn, sn, cs) * p.xz * (1.0 + life * 1.45);
          p.y += life * (2.6 + aSeed.y * 3.6);
          vA = sin(life * 3.14159) * (0.58 + aSeed.z * 0.42);
          vGold = aSeed.y;
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((5.4 + aSeed.y * 7.2) * uDpr * (10.0 / max(-mv.z, 1.0)), 1.8, 18.0 * uDpr);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uHdrScale;
        varying float vA;
        varying float vGold;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vA;
          if (a < 0.004) discard;
          vec3 col = mix(vec3(1.0, 0.78, 0.34), vec3(1.0, 0.94, 0.72), vGold) * 1.72 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.94));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const shardCollectMotes = new THREE.Points(shardMoteGeo, shardMoteMat);
  shardCollectMotes.frustumCulled = false;
  shardCollectGroup.add(shardCollectMotes);

  const shardHaloUniforms = {
    uProgress: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const shardHaloMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: shardHaloUniforms,
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uProgress, uHdrScale;
        varying vec2 vUv;
        void main() {
          float r = length(vUv - 0.5) * 2.0;
          float targetR = mix(0.12, 0.96, pow(uProgress, 0.58));
          float ring = smoothstep(targetR - 0.14, targetR - 0.015, r) * (1.0 - smoothstep(targetR, targetR + 0.09, r));
          float coreGlow = exp(-r * 3.8) * (1.0 - uProgress);
          float fade = (1.0 - uProgress) * smoothstep(0.0, 0.08, uProgress);
          float a = (ring * 0.92 + coreGlow * 0.55) * fade;
          if (a < 0.004) discard;
          vec3 col = mix(vec3(1.0, 0.78, 0.34), vec3(1.0, 0.95, 0.76), coreGlow) * 1.78 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.92));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const shardHaloMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(5.8, 5.8)), shardHaloMat);
  shardHaloMesh.rotation.x = -Math.PI * 0.5;
  shardHaloMesh.position.y = 0.28;
  shardCollectGroup.add(shardHaloMesh);

  // ---------------------------------------------------------------------------
  // 8. SANCTUARY AWAKENED GOLDEN RESONANCE SKY-BEAM (central Ether Crest mirror pool)
  // ---------------------------------------------------------------------------
  const awakenedGroup = new THREE.Group();
  awakenedGroup.name = 'SanctuaryAwakenedSkyBeam';
  awakenedGroup.position.set(0, DAIS_CENTER_Y, 0);
  awakenedGroup.visible = false;
  group.add(awakenedGroup);

  let targetAwakened = 0;
  let awakenedFactor = 0;

  const skyBeamUniforms = {
    uTime: { value: 0 },
    uPower: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const skyBeamMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: skyBeamUniforms,
      vertexShader: /* glsl */ `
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
      fragmentShader: /* glsl */ `
        uniform float uTime, uPower, uHdrScale;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float core = pow(clamp(ndv, 0.0, 1.0), 1.75);
          float hFade = smoothstep(0.0, 0.07, vUv.y) * (1.0 - smoothstep(0.55, 1.0, vUv.y));
          float harmonic = 0.78 + 0.22 * sin(vUv.y * 28.0 - uTime * 2.6 + sin(vUv.x * 12.56637) * 0.8);
          float shimmer = 0.88 + 0.12 * sin(uTime * 1.45);
          float a = core * hFade * harmonic * shimmer * uPower * 0.42;
          if (a < 0.003) discard;
          vec3 gold = mix(vec3(0.95, 0.74, 0.34), vec3(1.0, 0.94, 0.74), core * 0.65);
          gl_FragColor = vec4(clamp(gold * 1.65 * uHdrScale, 0.0, 2.05), clamp(a, 0.0, 0.56));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const skyBeamCore = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(0.42, 1.05, 42, 36, 1, true)),
    skyBeamMat,
  );
  skyBeamCore.position.y = 21.0;
  awakenedGroup.add(skyBeamCore);

  const skySheathUniforms = {
    uTime: { value: 0 },
    uPower: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const skySheathMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: skySheathUniforms,
      vertexShader: /* glsl */ `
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
      fragmentShader: /* glsl */ `
        uniform float uTime, uPower, uHdrScale;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.8);
          float hFade = smoothstep(0.0, 0.12, vUv.y) * (1.0 - smoothstep(0.48, 1.0, vUv.y));
          float helix = smoothstep(0.35, 0.92, sin(vUv.x * 12.56637 + vUv.y * 16.0 - uTime * 2.2) * 0.5 + 0.5);
          float a = fres * hFade * (0.28 + 0.72 * helix) * uPower * 0.28;
          if (a < 0.003) discard;
          vec3 col = vec3(1.0, 0.84, 0.44) * 1.48 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 1.9), clamp(a, 0.0, 0.42));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const skyBeamSheath = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(1.15, 2.35, 28, 36, 1, true)),
    skySheathMat,
  );
  skyBeamSheath.position.y = 14.0;
  awakenedGroup.add(skyBeamSheath);

  const awakenedSealUniforms = {
    uOpacity: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const awakenedSealMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...awakenedSealUniforms,
        uMap: { value: runeTexture },
      },
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uOpacity, uHdrScale;
        varying vec2 vUv;
        void main() {
          float a = texture2D(uMap, vUv).a * uOpacity;
          if (a < 0.004) discard;
          vec3 col = vec3(1.0, 0.84, 0.44) * 1.55 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 1.95), clamp(a, 0.0, 0.65));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const awakenedSealMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(7.6, 7.6)), awakenedSealMat);
  awakenedSealMesh.rotation.x = -Math.PI * 0.5;
  awakenedSealMesh.position.y = 0.025;
  awakenedGroup.add(awakenedSealMesh);

  // ---------------------------------------------------------------------------
  // 9. PORTAL FLASH COLUMN (ascending runes & sparks on portal activation)
  // ---------------------------------------------------------------------------
  const portalFlashGroup = new THREE.Group();
  portalFlashGroup.name = 'SanctuaryPortalFlashFx';
  portalFlashGroup.visible = false;
  group.add(portalFlashGroup);

  const portalFlashPos = new THREE.Vector3();
  let portalFlashActive = false;
  let portalFlashTime = 0;

  const portalColUniforms = {
    uTime: { value: 0 },
    uProgress: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const portalColMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: portalColUniforms,
      vertexShader: /* glsl */ `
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
      fragmentShader: /* glsl */ `
        uniform float uTime, uProgress, uHdrScale;
        varying vec2 vUv;
        varying vec3 vNormalV;
        varying vec3 vViewDir;
        void main() {
          float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
          float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.4);
          float riseMask = smoothstep(0.0, 0.14, vUv.y) * (1.0 - smoothstep(0.58, 1.0, vUv.y));
          float ribbons = 0.55 + 0.45 * sin(vUv.x * 18.84955 + vUv.y * 18.0 - uTime * 11.0);
          float pulse = sin(clamp(uProgress, 0.0, 1.0) * 3.14159);
          float a = (0.35 + 0.65 * fres) * riseMask * ribbons * pulse * 0.82;
          if (a < 0.004) discard;
          vec3 col = mix(vec3(0.62, 0.88, 1.0), vec3(1.0, 0.88, 0.56), vUv.y * 0.65) * 1.72 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.88));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const portalColMesh = new THREE.Mesh(
    trackGeo(new THREE.CylinderGeometry(0.62, 1.08, 8.6, 32, 1, true)),
    portalColMat,
  );
  portalColMesh.position.y = 4.3;
  portalFlashGroup.add(portalColMesh);

  const portalSealUniforms = {
    uOpacity: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const portalSealMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...portalSealUniforms,
        uMap: { value: runeTexture },
      },
      vertexShader: /* glsl */ `
        varying vec2 vUv;
        void main() {
          vUv = uv;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uOpacity, uHdrScale;
        varying vec2 vUv;
        void main() {
          float a = texture2D(uMap, vUv).a * uOpacity;
          if (a < 0.004) discard;
          vec3 col = vec3(0.84, 0.94, 1.0) * 1.65 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.15), clamp(a, 0.0, 0.9));
        }
      `,
      transparent: true,
      depthWrite: false,
      side: THREE.DoubleSide,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const portalSealMesh = new THREE.Mesh(trackGeo(new THREE.PlaneGeometry(4.4, 4.4)), portalSealMat);
  portalSealMesh.rotation.x = -Math.PI * 0.5;
  portalSealMesh.position.y = 0.05;
  portalFlashGroup.add(portalSealMesh);

  const portalMotePos = new Float32Array(PORTAL_FLASH_MOTE_COUNT * 3);
  const portalMoteSeed = new Float32Array(PORTAL_FLASH_MOTE_COUNT * 3);
  for (let i = 0; i < PORTAL_FLASH_MOTE_COUNT; i++) {
    const s = 21000 + i * 31;
    const a = seededRandom(s) * TAU;
    const r = 0.25 + seededRandom(s + 1) * 1.15;
    portalMotePos[i * 3] = Math.cos(a) * r;
    portalMotePos[i * 3 + 1] = seededRandom(s + 2) * 0.4;
    portalMotePos[i * 3 + 2] = Math.sin(a) * r;
    portalMoteSeed[i * 3] = seededRandom(s + 3);
    portalMoteSeed[i * 3 + 1] = seededRandom(s + 4);
    portalMoteSeed[i * 3 + 2] = seededRandom(s + 5);
  }
  const portalMoteGeo = trackGeo(new THREE.BufferGeometry());
  portalMoteGeo.setAttribute('position', new THREE.BufferAttribute(portalMotePos, 3));
  portalMoteGeo.setAttribute('aSeed', new THREE.BufferAttribute(portalMoteSeed, 3));

  const portalMoteUniforms = {
    uProgress: { value: 0 },
    uDpr: { value: currentDpr },
    uHdrScale: { value: 1.0 },
  };
  const portalMoteMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...portalMoteUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uProgress, uDpr;
        attribute vec3 aSeed;
        varying float vA;
        void main() {
          float life = clamp((uProgress - aSeed.x * 0.18) / 0.82, 0.0, 1.0);
          float spin = life * (3.6 + aSeed.z * 3.0);
          float cs = cos(spin);
          float sn = sin(spin);
          vec3 p = position;
          p.xz = mat2(cs, -sn, sn, cs) * p.xz * (1.0 - life * 0.28);
          p.y += life * (4.8 + aSeed.y * 4.5);
          vA = sin(life * 3.14159) * (0.55 + aSeed.z * 0.45);
          vec4 mv = modelViewMatrix * vec4(p, 1.0);
          gl_PointSize = clamp((5.0 + aSeed.y * 7.5) * uDpr * (10.5 / max(-mv.z, 1.0)), 1.6, 18.0 * uDpr);
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uHdrScale;
        varying float vA;
        void main() {
          float a = texture2D(uMap, gl_PointCoord).a * vA;
          if (a < 0.004) discard;
          vec3 col = vec3(0.76, 0.93, 1.0) * 1.72 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 2.25), clamp(a, 0.0, 0.92));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const portalFlashMotes = new THREE.Points(portalMoteGeo, portalMoteMat);
  portalFlashMotes.frustumCulled = false;
  portalFlashGroup.add(portalFlashMotes);

  // ---------------------------------------------------------------------------
  // 10. HERO ICY-GOLD SLIPSTREAM TRAIL MOTES (ring buffer, zero GC)
  // ---------------------------------------------------------------------------
  const trailPosArr = new Float32Array(HERO_TRAIL_CAPACITY * 3);
  const trailAlphaArr = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailSizeArr = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailWarmArr = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailVelX = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailVelY = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailVelZ = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailAge = new Float32Array(HERO_TRAIL_CAPACITY);
  const trailLife = new Float32Array(HERO_TRAIL_CAPACITY);
  let trailCursor = 0;
  let trailEmitAccum = 0;
  let trailActiveCount = 0;

  let heroTrailEnabled = false;
  let heroHovering = false;
  const heroTrailPos = new THREE.Vector3();
  const heroTrailVel = new THREE.Vector3();

  const trailGeo = trackGeo(new THREE.BufferGeometry());
  const trailPosAttr = new THREE.BufferAttribute(trailPosArr, 3);
  const trailAlphaAttr = new THREE.BufferAttribute(trailAlphaArr, 1);
  const trailSizeAttr = new THREE.BufferAttribute(trailSizeArr, 1);
  const trailWarmAttr = new THREE.BufferAttribute(trailWarmArr, 1);
  trailPosAttr.setUsage(THREE.DynamicDrawUsage);
  trailAlphaAttr.setUsage(THREE.DynamicDrawUsage);
  trailSizeAttr.setUsage(THREE.DynamicDrawUsage);
  trailWarmAttr.setUsage(THREE.DynamicDrawUsage);
  trailGeo.setAttribute('position', trailPosAttr);
  trailGeo.setAttribute('aAlpha', trailAlphaAttr);
  trailGeo.setAttribute('aSize', trailSizeAttr);
  trailGeo.setAttribute('aWarm', trailWarmAttr);

  const trailUniforms = {
    uDpr: { value: currentDpr },
    uThemeMix: { value: 0 },
    uHdrScale: { value: 1.0 },
  };
  const trailMat = trackMat(
    new THREE.ShaderMaterial({
      uniforms: {
        ...trailUniforms,
        uMap: { value: sparkSprite },
      },
      vertexShader: /* glsl */ `
        uniform float uDpr;
        attribute float aAlpha;
        attribute float aSize;
        attribute float aWarm;
        varying float vAlpha;
        varying float vWarm;
        void main() {
          vAlpha = aAlpha;
          vWarm = aWarm;
          vec4 mv = modelViewMatrix * vec4(position, 1.0);
          float d = max(-mv.z, 0.8);
          gl_PointSize = aAlpha > 0.002 ? clamp(aSize * uDpr * (9.5 / d), 1.4, 15.0 * uDpr) : 0.0;
          gl_Position = projectionMatrix * mv;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform sampler2D uMap;
        uniform float uThemeMix, uHdrScale;
        varying float vAlpha;
        varying float vWarm;
        void main() {
          if (vAlpha < 0.004) discard;
          float a = texture2D(uMap, gl_PointCoord).a * vAlpha;
          if (a < 0.004) discard;
          vec3 iceGold = mix(vec3(0.70, 0.90, 1.0), vec3(1.0, 0.84, 0.48), vWarm);
          vec3 forgeGold = mix(vec3(1.0, 0.62, 0.28), vec3(1.0, 0.88, 0.52), vWarm);
          vec3 col = mix(iceGold, forgeGold, uThemeMix) * 1.48 * uHdrScale;
          gl_FragColor = vec4(clamp(col, 0.0, 1.98), clamp(a, 0.0, 0.84));
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
      toneMapped: true,
      fog: false,
    }),
  );
  const heroTrailPoints = new THREE.Points(trailGeo, trailMat);
  heroTrailPoints.frustumCulled = false;
  heroTrailPoints.visible = false;
  heroTrailPoints.name = 'HeroSlipstreamTrail';
  group.add(heroTrailPoints);

  // ---------------------------------------------------------------------------
  // 11. PORTAL OBELISK BEACONS (swirling vertical rune-mote ribbons hugging obelisks)
  // ---------------------------------------------------------------------------
  const beaconsGroup = new THREE.Group();
  beaconsGroup.name = 'SanctuaryPortalBeacons';
  group.add(beaconsGroup);
  const beacons: PortalBeaconEntry[] = [];
  const sharedBeaconCylinderGeo = trackGeo(new THREE.CylinderGeometry(0.56, 0.82, 4.6, 24, 1, true));
  const sharedBeaconSealGeo = trackGeo(new THREE.PlaneGeometry(2.35, 2.35));

  const applyQualityDrawRanges = () => {
    for (let i = 0; i < weatherLayers.length; i++) {
      const layer = weatherLayers[i]!;
      layer.points.geometry.setDrawRange(0, Math.max(1, Math.floor(layer.maxCount * qualityRatio)));
      layer.uniforms.uDpr.value = currentDpr;
    }
    ambientGeo.setDrawRange(0, Math.max(1, Math.floor(AMBIENT_MOTE_COUNT * qualityRatio)));
    ambientUniforms.uDpr.value = currentDpr;

    summonMoteGeo.setDrawRange(0, Math.max(1, Math.floor(SUMMON_MOTE_COUNT * qualityRatio)));
    summonMoteUniforms.uDpr.value = currentDpr;

    novaSparkUniforms.uDpr.value = currentDpr;
    shardMoteUniforms.uDpr.value = currentDpr;
    portalMoteUniforms.uDpr.value = currentDpr;
    trailUniforms.uDpr.value = currentDpr;

    for (let i = 0; i < beacons.length; i++) {
      const b = beacons[i]!;
      b.motes.geometry.setDrawRange(0, Math.max(1, Math.floor(b.maxMotes * qualityRatio)));
      b.moteDpr.value = currentDpr;
    }
  };

  const applyHdrScale = () => {
    // Keep HDR gain calibrated cleanly inside AGX bloom bounds (1.3 - 2.3)
    hdrGain = THREE.MathUtils.clamp(0.84 + 0.16 * bloomMod, 0.72, 1.18);
    for (let i = 0; i < weatherLayers.length; i++) {
      weatherLayers[i]!.uniforms.uHdrScale.value = hdrGain;
    }
    ambientUniforms.uHdrScale.value = hdrGain;
    pillarUniforms.uHdrScale.value = hdrGain;
    ribbonUniforms.uHdrScale.value = hdrGain;
    for (let i = 0; i < summonRings.length; i++) {
      summonRings[i]!.uHdrScale.value = hdrGain;
    }
    waveUniforms.uHdrScale.value = hdrGain;
    shardUniforms.uHdrScale.value = hdrGain;
    summonMoteUniforms.uHdrScale.value = hdrGain;
    dashRingUniforms.uHdrScale.value = hdrGain;
    dashConeUniforms.uHdrScale.value = hdrGain;
    dashSparkUniforms.uHdrScale.value = hdrGain;
    novaDiscUniforms.uHdrScale.value = hdrGain;
    novaWallUniforms.uHdrScale.value = hdrGain;
    novaTorusUniforms.uHdrScale.value = hdrGain;
    novaSparkUniforms.uHdrScale.value = hdrGain;
    shardMoteUniforms.uHdrScale.value = hdrGain;
    shardHaloUniforms.uHdrScale.value = hdrGain;
    skyBeamUniforms.uHdrScale.value = hdrGain;
    skySheathUniforms.uHdrScale.value = hdrGain;
    awakenedSealUniforms.uHdrScale.value = hdrGain;
    portalColUniforms.uHdrScale.value = hdrGain;
    portalSealUniforms.uHdrScale.value = hdrGain;
    portalMoteUniforms.uHdrScale.value = hdrGain;
    trailUniforms.uHdrScale.value = hdrGain;
    for (let i = 0; i < beacons.length; i++) {
      const b = beacons[i]!;
      b.ribbonHdr.value = hdrGain;
      b.moteHdr.value = hdrGain;
      b.sealHdr.value = hdrGain;
    }
  };

  const setSanctuaryAwakened = (awakened: boolean): void => {
    targetAwakened = awakened ? 1 : 0;
    if (awakened) awakenedGroup.visible = true;
  };

  const registerPortalBeacon = (position: THREE.Vector3, colorHex: number): void => {
    if (disposed) return;
    const beaconIdx = beacons.length;
    const bGroup = new THREE.Group();
    bGroup.name = `PortalBeacon_${beaconIdx}`;
    bGroup.position.copy(position);

    const bColor = new THREE.Color(colorHex);
    const ribbonTime = { value: 0 };
    const ribbonHdr = { value: hdrGain };
    const ribbonMatLocal = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          uTime: ribbonTime,
          uColor: { value: bColor },
          uPhase: { value: beaconIdx * 1.618 },
          uHdrScale: ribbonHdr,
        },
        vertexShader: /* glsl */ `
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
        fragmentShader: /* glsl */ `
          uniform float uTime, uPhase, uHdrScale;
          uniform vec3 uColor;
          varying vec2 vUv;
          varying vec3 vNormalV;
          varying vec3 vViewDir;
          void main() {
            float ndv = abs(dot(normalize(vNormalV), normalize(vViewDir)));
            float fres = pow(clamp(1.0 - ndv, 0.0, 1.0), 1.65);
            float hFade = smoothstep(0.0, 0.16, vUv.y) * (1.0 - smoothstep(0.55, 1.0, vUv.y));
            float spiralA = sin(vUv.x * 12.56637 + vUv.y * 10.5 - uTime * 1.45 + uPhase);
            float spiralB = sin(vUv.x * 6.28318 - vUv.y * 8.0 - uTime * 0.95 - uPhase);
            float ribbon = smoothstep(0.46, 0.95, spiralA * 0.65 + spiralB * 0.35);
            float a = ribbon * fres * hFade * 0.36;
            if (a < 0.003) discard;
            vec3 col = mix(uColor, vec3(1.0), 0.28 * ribbon) * 1.46 * uHdrScale;
            gl_FragColor = vec4(clamp(col, 0.0, 1.95), clamp(a, 0.0, 0.52));
          }
        `,
        transparent: true,
        depthWrite: false,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        toneMapped: true,
        fog: false,
      }),
    );
    const ribbonMeshLocal = new THREE.Mesh(sharedBeaconCylinderGeo, ribbonMatLocal);
    ribbonMeshLocal.position.y = 2.3;
    bGroup.add(ribbonMeshLocal);

    // Subtle orbiting rune motes around obelisk
    const mPos = new Float32Array(BEACON_MOTE_COUNT * 3);
    const mSeed = new Float32Array(BEACON_MOTE_COUNT * 3);
    for (let i = 0; i < BEACON_MOTE_COUNT; i++) {
      const s = 30000 + beaconIdx * 1000 + i * 19;
      const a = seededRandom(s) * TAU;
      const r = 0.52 + seededRandom(s + 1) * 0.52;
      mPos[i * 3] = Math.cos(a) * r;
      mPos[i * 3 + 1] = 0.18 + seededRandom(s + 2) * 0.35;
      mPos[i * 3 + 2] = Math.sin(a) * r;
      mSeed[i * 3] = seededRandom(s + 3);
      mSeed[i * 3 + 1] = seededRandom(s + 4);
      mSeed[i * 3 + 2] = seededRandom(s + 5);
    }
    const mGeo = trackGeo(new THREE.BufferGeometry());
    mGeo.setAttribute('position', new THREE.BufferAttribute(mPos, 3));
    mGeo.setAttribute('aSeed', new THREE.BufferAttribute(mSeed, 3));
    mGeo.setDrawRange(0, Math.max(1, Math.floor(BEACON_MOTE_COUNT * qualityRatio)));

    const moteTime = { value: 0 };
    const moteDpr = { value: currentDpr };
    const moteHdr = { value: hdrGain };
    const mMat = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          uTime: moteTime,
          uDpr: moteDpr,
          uColor: { value: bColor },
          uMap: { value: sparkSprite },
          uHdrScale: moteHdr,
        },
        vertexShader: /* glsl */ `
          uniform float uTime, uDpr;
          attribute vec3 aSeed;
          varying float vA;
          void main() {
            float life = fract(uTime * (0.14 + aSeed.x * 0.12) + aSeed.y);
            float spin = life * (2.6 + aSeed.z * 2.2) + uTime * 0.35;
            float cs = cos(spin);
            float sn = sin(spin);
            vec3 p = position;
            p.xz = mat2(cs, -sn, sn, cs) * p.xz * (1.0 - life * 0.26);
            p.y += life * (3.6 + aSeed.y * 1.8);
            vA = sin(life * 3.14159) * (0.34 + aSeed.z * 0.42);
            vec4 mv = modelViewMatrix * vec4(p, 1.0);
            gl_PointSize = clamp((3.2 + aSeed.y * 4.4) * uDpr * (9.5 / max(-mv.z, 1.0)), 1.3, 12.0 * uDpr);
            gl_Position = projectionMatrix * mv;
          }
        `,
        fragmentShader: /* glsl */ `
          uniform sampler2D uMap;
          uniform vec3 uColor;
          uniform float uHdrScale;
          varying float vA;
          void main() {
            float a = texture2D(uMap, gl_PointCoord).a * vA;
            if (a < 0.004) discard;
            vec3 col = mix(uColor, vec3(1.0), 0.32) * 1.52 * uHdrScale;
            gl_FragColor = vec4(clamp(col, 0.0, 2.0), clamp(a, 0.0, 0.8));
          }
        `,
        transparent: true,
        depthWrite: false,
        blending: THREE.AdditiveBlending,
        toneMapped: true,
        fog: false,
      }),
    );
    const mPoints = new THREE.Points(mGeo, mMat);
    mPoints.frustumCulled = false;
    bGroup.add(mPoints);

    // Subtle ground rune ring beneath obelisk
    const sealHdr = { value: hdrGain };
    const bSealMat = trackMat(
      new THREE.ShaderMaterial({
        uniforms: {
          uMap: { value: runeTexture },
          uColor: { value: bColor },
          uHdrScale: sealHdr,
        },
        vertexShader: /* glsl */ `
          varying vec2 vUv;
          void main() {
            vUv = uv;
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
          }
        `,
        fragmentShader: /* glsl */ `
          uniform sampler2D uMap;
          uniform vec3 uColor;
          uniform float uHdrScale;
          varying vec2 vUv;
          void main() {
            float a = texture2D(uMap, vUv).a * 0.22;
            if (a < 0.004) discard;
            vec3 col = mix(uColor, vec3(1.0), 0.25) * 1.42 * uHdrScale;
            gl_FragColor = vec4(clamp(col, 0.0, 1.9), clamp(a, 0.0, 0.45));
          }
        `,
        transparent: true,
        depthWrite: false,
        side: THREE.DoubleSide,
        blending: THREE.AdditiveBlending,
        toneMapped: true,
        fog: false,
      }),
    );
    const bSealMesh = new THREE.Mesh(sharedBeaconSealGeo, bSealMat);
    bSealMesh.rotation.x = -Math.PI * 0.5;
    bSealMesh.position.y = 0.032;
    bGroup.add(bSealMesh);

    bGroup.traverse((obj) => {
      obj.castShadow = false;
      obj.receiveShadow = false;
    });

    beaconsGroup.add(bGroup);
    beacons.push({
      group: bGroup,
      ribbonMat: ribbonMatLocal,
      ribbonTime,
      ribbonHdr,
      motes: mPoints,
      moteTime,
      moteDpr,
      moteHdr,
      seal: bSealMesh,
      sealHdr,
      maxMotes: BEACON_MOTE_COUNT,
      phase: beaconIdx * 1.15,
    });
  };

  // Guarantee zero shadow-map draw calls from any VFX/particle/emitter mesh
  group.traverse((obj) => {
    obj.castShadow = false;
    obj.receiveShadow = false;
  });

  applyQualityDrawRanges();
  applyHdrScale();

  return {
    group,
    runeTexture,

    setQualityTier(tier: QualityTierScale, dpr: number): void {
      if (disposed) return;
      qualityRatio = QUALITY_SCALE_MAP[tier];
      currentDpr = Math.max(0.75, Math.min(3.0, dpr));
      applyQualityDrawRanges();
    },

    setThemeMix(mix: number): void {
      targetThemeMix = THREE.MathUtils.clamp(mix, 0, 1);
    },

    setBloomIntensity(v: number): void {
      bloomMod = THREE.MathUtils.clamp(v, 0.25, 2.0);
      applyHdrScale();
    },

    triggerSummon(position: THREE.Vector3, colorHex: number): void {
      if (disposed) return;
      summonPos.copy(position);
      summonColor.setHex(colorHex);
      summonGroup.position.copy(position);
      summonGroup.visible = true;
      summonActive = true;
      summonTime = 0;
      summonStrikePower = 0;

      pillarUniforms.uColor.value.copy(summonColor);
      ribbonUniforms.uColor.value.copy(summonColor);
      waveUniforms.uColor.value.copy(summonColor);
      shardUniforms.uColor.value.copy(summonColor);
      shardUniforms.uOpacity.value = 0;
      shardMesh.visible = true;
      summonMoteUniforms.uColor.value.copy(summonColor);
      for (let i = 0; i < summonRings.length; i++) {
        summonRings[i]!.uColor.value.copy(summonColor);
      }
      for (let i = 0; i < weatherLayers.length; i++) {
        weatherLayers[i]!.uniforms.uVortexCenter.value.copy(position);
      }
      resetSummonShards();
    },

    triggerDash(position: THREE.Vector3, forwardDir: THREE.Vector3, colorHex: number): void {
      if (disposed) return;
      dashActive = true;
      dashTime = 0;
      dashGroup.visible = true;
      dashGroup.position.copy(position);

      _scratchDir.copy(forwardDir);
      _scratchDir.y = 0;
      if (_scratchDir.lengthSq() < 0.0001) {
        _scratchDir.set(0, 0, 1);
      } else {
        _scratchDir.normalize();
      }
      dashGroup.rotation.set(0, Math.atan2(_scratchDir.x, _scratchDir.z), 0);

      _scratchColorA.setHex(colorHex);
      _scratchColorB.copy(_DASH_ICE_COLOR).lerp(_DASH_EMBER_COLOR, themeMix);
      _scratchColorA.lerp(_scratchColorB, 0.35);

      dashRingUniforms.uColor.value.copy(_scratchColorA);
      dashConeUniforms.uColor.value.copy(_scratchColorA);
      dashSparkUniforms.uColor.value.copy(_scratchColorA);
      dashSparkUniforms.uOpacity.value = 0;

      for (let i = 0; i < DASH_SPARK_COUNT; i++) {
        const a = (i / DASH_SPARK_COUNT) * TAU + (Math.random() - 0.5) * 0.25;
        const r = 0.22 + Math.random() * 0.72;
        dashSpPX[i] = Math.cos(a) * r;
        dashSpPY[i] = 0.65 + Math.sin(a) * r * 0.75;
        dashSpPZ[i] = (Math.random() - 0.35) * 0.9;

        dashSpVX[i] = Math.cos(a) * (1.2 + Math.random() * 2.2);
        dashSpVY[i] = Math.sin(a) * (0.9 + Math.random() * 1.6) + 0.35;
        dashSpVZ[i] = -(5.5 + Math.random() * 8.5);
        dashSpLen[i] = 0.7 + Math.random() * 1.25;
      }
    },

    triggerEtherNova(position: THREE.Vector3, colorHex: number): void {
      if (disposed) return;
      novaActive = true;
      novaTime = 0;
      novaPos.copy(position);
      novaColor.setHex(colorHex);
      novaGroup.position.copy(position);
      novaGroup.visible = true;

      novaDiscUniforms.uColor.value.copy(novaColor);
      novaWallUniforms.uColor.value.copy(novaColor);
      novaTorusUniforms.uColor.value.copy(novaColor);
      novaSparkUniforms.uColor.value.copy(novaColor);
    },

    triggerShardCollect(position: THREE.Vector3, count: number): void {
      if (disposed) return;
      shardCollectActive = true;
      shardCollectTime = 0;
      shardCollectPos.copy(position);
      shardCollectGroup.position.copy(position);
      shardCollectGroup.visible = true;
      if (count >= 5) {
        setSanctuaryAwakened(true);
      }
    },

    setSanctuaryAwakened,

    triggerPortalFlash(position: THREE.Vector3): void {
      if (disposed) return;
      portalFlashActive = true;
      portalFlashTime = 0;
      portalFlashPos.copy(position);
      portalFlashGroup.position.copy(position);
      portalFlashGroup.visible = true;
    },

    setHeroTrailState(
      active: boolean,
      position: THREE.Vector3,
      velocity: THREE.Vector3,
      hovering: boolean,
    ): void {
      heroTrailEnabled = active;
      heroHovering = hovering;
      heroTrailPos.copy(position);
      heroTrailVel.copy(velocity);
    },

    registerPortalBeacon,

    update(
      dt: number,
      elapsed: number,
      cameraPos: THREE.Vector3,
      _heroPos: THREE.Vector3,
      reducedMotion: boolean,
    ): void {
      if (disposed) return;
      const safeDt = Math.min(Math.max(dt, 0), 0.1);
      const motionDt = reducedMotion ? 0 : safeDt;

      // Smooth theme mix transition
      themeMix = expApproach(themeMix, targetThemeMix, 5.5, safeDt);
      weatherClock += motionDt;

      const gustWave = reducedMotion
        ? 0.18
        : Math.max(0, Math.sin(weatherClock * 0.13) * 0.6 + Math.sin(weatherClock * 0.052 + 2.1) * 0.5);

      const vortexPulse =
        summonActive && !reducedMotion && summonTime < 1.85
          ? Math.sin((summonTime / 1.85) * Math.PI)
          : 0;

      // 1. Update 3-layer weather particles
      for (let i = 0; i < weatherLayers.length; i++) {
        const u = weatherLayers[i]!.uniforms;
        u.uTime.value = weatherClock;
        u.uCam.value.copy(cameraPos);
        u.uThemeMix.value = themeMix;
        u.uGust.value = gustWave;
        u.uVortex.value = vortexPulse;
      }

      // 2. Update 4 spindrift mist planes
      for (let i = 0; i < spindriftPlanes.length; i++) {
        const plane = spindriftPlanes[i]!;
        plane.uniforms.uTime.value = weatherClock;
        plane.uniforms.uThemeMix.value = themeMix;
        plane.uniforms.uGust.value = gustWave;
        plane.mesh.position.y =
          plane.baseY + (reducedMotion ? 0 : Math.sin(weatherClock * 0.35 + plane.phase) * 0.06);
      }

      // 3. Update Sanctuary Awakened golden sky-beam
      awakenedFactor = expApproach(awakenedFactor, targetAwakened, 1.8, safeDt);
      if (awakenedFactor > 0.002) {
        awakenedGroup.visible = true;
        skyBeamUniforms.uTime.value = weatherClock;
        skyBeamUniforms.uPower.value = awakenedFactor;
        skySheathUniforms.uTime.value = weatherClock;
        skySheathUniforms.uPower.value = awakenedFactor;
        awakenedSealUniforms.uOpacity.value = awakenedFactor * 0.56;
        if (!reducedMotion) {
          // Canonical calm 44s Ether Crest rotation cadence
          awakenedSealMesh.rotation.z = (elapsed / 44) * TAU;
        }
      } else if (awakenedGroup.visible && targetAwakened === 0) {
        awakenedGroup.visible = false;
      }

      // 4. Update ambient rising golden ether motes
      ambientUniforms.uTime.value = weatherClock;
      ambientUniforms.uThemeMix.value = themeMix;
      ambientUniforms.uBoost.value = vortexPulse;
      ambientUniforms.uAwakened.value = awakenedFactor;

      // 5. Update portal obelisk beacons
      for (let i = 0; i < beacons.length; i++) {
        const b = beacons[i]!;
        b.ribbonTime.value = weatherClock;
        b.moteTime.value = weatherClock;
        if (!reducedMotion) {
          b.seal.rotation.z = elapsed * 0.16 + b.phase;
        }
      }

      // 6. Update Summon spectacle
      if (summonActive) {
        summonTime += safeDt;
        const st = summonTime;
        const d = SUMMON_DURATION;
        const strike =
          st < 0.26
            ? Math.pow(st / 0.26, 0.45)
            : Math.pow(Math.max(0, 1 - (st - 0.26) / (d - 0.26)), 2.15);
        summonStrikePower = Math.max(0, strike);

        pillarUniforms.uTime.value = elapsed;
        pillarUniforms.uPower.value = summonStrikePower * 0.78;
        const beamScale = 0.42 + Math.min(st / 0.22, 1) * 0.58;
        pillarMesh.scale.set(beamScale, 1, beamScale);

        ribbonUniforms.uTime.value = elapsed;
        ribbonUniforms.uPower.value = summonStrikePower * 0.88;
        const ribbonScale = 0.72 + Math.min(st / 0.45, 1) * 0.38;
        ribbonMesh.scale.set(ribbonScale, 1, ribbonScale);

        const sealIn = Math.min(st / 0.38, 1);
        const sealOut = 1 - Math.max(0, (st - (d - 0.72)) / 0.72);
        for (let i = 0; i < summonRings.length; i++) {
          const ring = summonRings[i]!;
          if (!reducedMotion) {
            ring.mesh.rotation.z += safeDt * 0.54 * ring.dir;
          }
          const sc = 0.32 + Math.pow(sealIn, 0.58) * 0.68 + (reducedMotion ? 0 : Math.sin(elapsed * 1.9 + i) * 0.012);
          ring.mesh.scale.setScalar(sc);
          ring.uOpacity.value = Math.max(0, sealIn * sealOut) * (i === 0 ? 0.74 : 0.9);
        }

        const wv = Math.min(Math.max((st - 0.18) / 0.82, 0), 1);
        waveUniforms.uR.value = wv;
        waveUniforms.uA.value = wv > 0 && wv < 1 ? Math.sin(wv * Math.PI) * 0.82 : 0;

        summonMoteUniforms.uT.value = Math.min(st / (d * 0.88), 1);

        // Update 36 sleek crystalline shards with vortex swirl, gravity, spin & clean 1.5s dissolve
        if (st < SUMMON_SHARD_LIFESPAN) {
          const shardFadeIn = Math.min(st / 0.1, 1);
          const shardFadeOut = Math.pow(Math.max(0, 1 - Math.max(0, (st - 0.85) / (SUMMON_SHARD_LIFESPAN - 0.85))), 1.6);
          const shardAlpha = Math.max(0, shardFadeIn * shardFadeOut) * 0.86;
          shardUniforms.uThemeMix.value = themeMix;
          shardUniforms.uOpacity.value = shardAlpha;
          shardMesh.visible = shardAlpha > 0.004;

          const swirlForce = Math.max(0, 1 - st / 0.95) * 3.0;
          for (let i = 0; i < SUMMON_SHARD_COUNT; i++) {
            let px = shardPX[i] ?? 0;
            let py = shardPY[i] ?? 0;
            let pz = shardPZ[i] ?? 0;
            let vx = shardVX[i] ?? 0;
            let vy = shardVY[i] ?? 0;
            let vz = shardVZ[i] ?? 0;

            // Subtle tangential vortex lift in the opening phase
            const distXZ = Math.hypot(px, pz) + 0.001;
            vx += (-pz / distXZ) * swirlForce * safeDt;
            vz += (px / distXZ) * swirlForce * safeDt;
            vy -= 6.8 * safeDt;

            // Gentle air drag
            const drag = Math.exp(-0.95 * safeDt);
            vx *= drag;
            vz *= drag;

            px += vx * safeDt;
            py += vy * safeDt;
            pz += vz * safeDt;

            if (py < 0.06) {
              py = 0.06;
              vy = Math.abs(vy) * 0.26;
              vx *= 0.78;
              vz *= 0.78;
            }

            shardPX[i] = px;
            shardPY[i] = py;
            shardPZ[i] = pz;
            shardVX[i] = vx;
            shardVY[i] = vy;
            shardVZ[i] = vz;

            const rx = (shardRX[i] ?? 0) + (shardSpinX[i] ?? 0) * safeDt;
            const ry = (shardRY[i] ?? 0) + (shardSpinY[i] ?? 0) * safeDt;
            const rz = (shardRZ[i] ?? 0) + (shardSpinZ[i] ?? 0) * safeDt;
            shardRX[i] = rx;
            shardRY[i] = ry;
            shardRZ[i] = rz;

            const baseSc = (shardScaleArr[i] ?? 1) * (0.25 + shardFadeIn * 0.75) * (0.15 + shardFadeOut * 0.85);
            _scratchPos.set(px, py, pz);
            _scratchEuler.set(rx, ry, rz);
            _scratchQuat.setFromEuler(_scratchEuler);
            _scratchScale.setScalar(baseSc);
            _scratchMat4.compose(_scratchPos, _scratchQuat, _scratchScale);
            shardMesh.setMatrixAt(i, _scratchMat4);
          }
          shardMesh.instanceMatrix.needsUpdate = true;
        } else if (shardMesh.visible) {
          shardUniforms.uOpacity.value = 0;
          shardMesh.visible = false;
        }

        if (st >= d) {
          summonActive = false;
          summonStrikePower = 0;
          summonGroup.visible = false;
          shardMesh.visible = false;
          pillarUniforms.uPower.value = 0;
          ribbonUniforms.uPower.value = 0;
          shardUniforms.uOpacity.value = 0;
        }
      }

      // 7. Update Ether Dash burst
      if (dashActive) {
        dashTime += safeDt;
        const p = Math.min(dashTime / DASH_DURATION, 1);
        dashRingUniforms.uProgress.value = p;
        dashRingUniforms.uThemeMix.value = themeMix;
        const ringScale = 0.65 + p * 1.15;
        dashRingMesh.scale.setScalar(ringScale);

        dashConeUniforms.uProgress.value = p;
        dashConeMesh.scale.set(0.85 + p * 0.45, 0.85 + p * 0.45, 1.0 + p * 0.35);

        const sparkFade = Math.pow(Math.max(0, 1 - p), 1.35);
        dashSparkUniforms.uOpacity.value = sparkFade * 0.92;
        const drag = Math.exp(-3.4 * safeDt);
        for (let i = 0; i < DASH_SPARK_COUNT; i++) {
          const vx = (dashSpVX[i] ?? 0) * drag;
          const vy = (dashSpVY[i] ?? 0) * drag;
          const vz = (dashSpVZ[i] ?? 0) * drag;
          const px = (dashSpPX[i] ?? 0) + vx * safeDt;
          const py = (dashSpPY[i] ?? 0) + vy * safeDt;
          const pz = (dashSpPZ[i] ?? 0) + vz * safeDt;
          dashSpVX[i] = vx;
          dashSpVY[i] = vy;
          dashSpVZ[i] = vz;
          dashSpPX[i] = px;
          dashSpPY[i] = py;
          dashSpPZ[i] = pz;

          _scratchPos.set(px, py, pz);
          _scratchDir.set(vx, vy, vz);
          if (_scratchDir.lengthSq() > 0.0001) {
            _scratchDir.normalize();
            _scratchQuat.setFromUnitVectors(_scratchFwd, _scratchDir);
          } else {
            _scratchQuat.identity();
          }
          const len = (dashSpLen[i] ?? 1) * (0.45 + 0.55 * sparkFade);
          _scratchScale.set(1, 1, len);
          _scratchMat4.compose(_scratchPos, _scratchQuat, _scratchScale);
          dashSparkMesh.setMatrixAt(i, _scratchMat4);
        }
        dashSparkMesh.instanceMatrix.needsUpdate = true;

        if (p >= 1) {
          dashActive = false;
          dashGroup.visible = false;
        }
      }

      // 8. Update Ether Nova
      if (novaActive) {
        novaTime += safeDt;
        const p = Math.min(novaTime / NOVA_DURATION, 1);
        novaDiscUniforms.uProgress.value = p;
        novaDiscUniforms.uThemeMix.value = themeMix;
        novaSparkUniforms.uProgress.value = p;
        novaSparkUniforms.uThemeMix.value = themeMix;

        const ease = 1 - Math.pow(1 - p, 2.5);
        const torusR = 0.45 + ease * 8.45;
        novaWallUniforms.uProgress.value = p;
        novaWallUniforms.uTime.value = elapsed;
        novaWallUniforms.uThemeMix.value = themeMix;
        const wallH = 0.65 + Math.sin(p * Math.PI) * 0.72;
        novaWallMesh.scale.set(torusR, wallH, torusR);
        novaWallMesh.position.y = 0.48 * wallH;

        novaTorusMesh.scale.set(torusR, torusR, 1.0 + (1 - p) * 1.4);
        novaTorusUniforms.uOpacity.value = Math.sin(p * Math.PI) * 0.9;
        novaTorusUniforms.uThemeMix.value = themeMix;

        if (p >= 1) {
          novaActive = false;
          novaGroup.visible = false;
        }
      }

      // 9. Update Shard Collect burst
      if (shardCollectActive) {
        shardCollectTime += safeDt;
        const p = Math.min(shardCollectTime / SHARD_COLLECT_DURATION, 1);
        shardMoteUniforms.uProgress.value = p;
        shardHaloUniforms.uProgress.value = p;
        shardHaloMesh.position.y = 0.28 + p * 1.15;

        if (p >= 1) {
          shardCollectActive = false;
          shardCollectGroup.visible = false;
        }
      }

      // 10. Update Portal Flash column
      if (portalFlashActive) {
        portalFlashTime += safeDt;
        const p = Math.min(portalFlashTime / PORTAL_FLASH_DURATION, 1);
        portalColUniforms.uTime.value = elapsed;
        portalColUniforms.uProgress.value = p;
        portalMoteUniforms.uProgress.value = p;
        portalSealUniforms.uOpacity.value = Math.sin(p * Math.PI) * 0.86;
        portalSealMesh.scale.setScalar(0.55 + Math.pow(p, 0.55) * 0.72);
        if (!reducedMotion) {
          portalSealMesh.rotation.z = elapsed * 1.35;
        }

        if (p >= 1) {
          portalFlashActive = false;
          portalFlashGroup.visible = false;
        }
      }

      // 11. Update Hero icy-gold slipstream trail motes
      trailUniforms.uThemeMix.value = themeMix;
      const speedSq = heroTrailVel.lengthSq();
      const shouldEmit = heroTrailEnabled && !reducedMotion && (speedSq > 0.16 || heroHovering);
      if (shouldEmit) {
        const emitRate = heroHovering ? 46 : Math.min(54, 18 + Math.sqrt(speedSq) * 5.2);
        trailEmitAccum += safeDt * emitRate;
        const toSpawn = Math.min(4, Math.floor(trailEmitAccum));
        trailEmitAccum -= toSpawn;

        for (let s = 0; s < toSpawn; s++) {
          const idx = trailCursor;
          trailCursor = (trailCursor + 1) % HERO_TRAIL_CAPACITY;

          const spreadX = (Math.random() - 0.5) * (heroHovering ? 0.82 : 0.52);
          const spreadZ = (Math.random() - 0.5) * (heroHovering ? 0.82 : 0.52);
          const heightOff = heroHovering ? 0.22 + Math.random() * 1.05 : 0.16 + Math.random() * 0.62;

          trailPosArr[idx * 3] = heroTrailPos.x + spreadX;
          trailPosArr[idx * 3 + 1] = heroTrailPos.y + heightOff;
          trailPosArr[idx * 3 + 2] = heroTrailPos.z + spreadZ;

          trailVelX[idx] = -heroTrailVel.x * 0.18 + (Math.random() - 0.5) * 0.45;
          trailVelY[idx] = (heroHovering ? 0.42 : 0.24) + Math.random() * 0.35;
          trailVelZ[idx] = -heroTrailVel.z * 0.18 + (Math.random() - 0.5) * 0.45;

          trailAge[idx] = 0.001;
          trailLife[idx] = 0.55 + Math.random() * 0.48;
          trailSizeArr[idx] = 3.2 + Math.random() * 4.2;
          trailWarmArr[idx] = Math.random();
          trailAlphaArr[idx] = 0.01;
        }
      } else {
        trailEmitAccum = 0;
      }

      if (trailActiveCount > 0 || shouldEmit) {
        let alive = 0;
        for (let i = 0; i < HERO_TRAIL_CAPACITY; i++) {
          const age = trailAge[i] ?? 0;
          if (age <= 0) {
            trailAlphaArr[i] = 0;
            continue;
          }
          const maxLife = trailLife[i] ?? 0.6;
          const nextAge = age + safeDt;
          if (nextAge >= maxLife) {
            trailAge[i] = 0;
            trailAlphaArr[i] = 0;
            continue;
          }
          trailAge[i] = nextAge;
          const frac = nextAge / maxLife;
          const vx = (trailVelX[i] ?? 0) * Math.exp(-1.6 * safeDt);
          const vy = trailVelY[i] ?? 0;
          const vz = (trailVelZ[i] ?? 0) * Math.exp(-1.6 * safeDt);
          trailVelX[i] = vx;
          trailVelZ[i] = vz;

          trailPosArr[i * 3] = (trailPosArr[i * 3] ?? 0) + vx * safeDt;
          trailPosArr[i * 3 + 1] = (trailPosArr[i * 3 + 1] ?? 0) + vy * safeDt;
          trailPosArr[i * 3 + 2] = (trailPosArr[i * 3 + 2] ?? 0) + vz * safeDt;
          trailAlphaArr[i] = Math.sin(frac * Math.PI) * (heroHovering ? 0.68 : 0.56);
          alive++;
        }
        trailActiveCount = alive;
        heroTrailPoints.visible = alive > 0;
        trailPosAttr.needsUpdate = true;
        trailAlphaAttr.needsUpdate = true;
        trailSizeAttr.needsUpdate = true;
        trailWarmAttr.needsUpdate = true;
      }
    },

    getSummonLampState(outPos: THREE.Vector3, outColor: THREE.Color): number {
      if (summonActive && summonStrikePower > 0.002) {
        outPos.set(summonPos.x, summonPos.y + 1.85, summonPos.z);
        outColor.copy(summonColor);
        return Math.min(7, summonStrikePower * 6.8);
      }
      if (novaActive) {
        const p = Math.min(novaTime / NOVA_DURATION, 1);
        const intensity = Math.sin(p * Math.PI) * 3.8;
        if (intensity > 0.01) {
          outPos.set(novaPos.x, novaPos.y + 1.4, novaPos.z);
          outColor.copy(novaColor);
          return intensity;
        }
      }
      if (portalFlashActive) {
        const p = Math.min(portalFlashTime / PORTAL_FLASH_DURATION, 1);
        const intensity = Math.sin(p * Math.PI) * 3.4;
        if (intensity > 0.01) {
          outPos.set(portalFlashPos.x, portalFlashPos.y + 2.2, portalFlashPos.z);
          outColor.copy(_PORTAL_CYAN_GOLD);
          return intensity;
        }
      }
      if (shardCollectActive) {
        const p = Math.min(shardCollectTime / SHARD_COLLECT_DURATION, 1);
        const intensity = Math.sin(p * Math.PI) * 2.8;
        if (intensity > 0.01) {
          outPos.set(shardCollectPos.x, shardCollectPos.y + 1.35, shardCollectPos.z);
          outColor.copy(_GOLD_COLOR);
          return intensity;
        }
      }
      return 0;
    },

    dispose(): void {
      if (disposed) return;
      disposed = true;
      for (let i = 0; i < ownedInstancedMeshes.length; i++) {
        ownedInstancedMeshes[i]!.dispose();
      }
      ownedInstancedMeshes.length = 0;
      for (let i = 0; i < ownedGeometries.length; i++) {
        ownedGeometries[i]!.dispose();
      }
      ownedGeometries.length = 0;
      for (let i = 0; i < ownedMaterials.length; i++) {
        ownedMaterials[i]!.dispose();
      }
      ownedMaterials.length = 0;
      for (let i = 0; i < ownedTextures.length; i++) {
        ownedTextures[i]!.dispose();
      }
      ownedTextures.length = 0;
      beacons.length = 0;
      weatherLayers.length = 0;
      spindriftPlanes.length = 0;
      summonRings.length = 0;
      group.clear();
    },
  };
}
