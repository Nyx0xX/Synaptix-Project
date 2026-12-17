import * as THREE from 'three';
import { Reflector } from 'three/addons/objects/Reflector.js';

import type { SanctuaryTextureSet, SharedSanctuaryUniforms } from './icebergShader';

export interface MirrorPoolOptions {
  radius?: number;
  y?: number;
  resolutionScale?: number;
  maxDim?: number;
  onBeforeReflect?: () => void;
  onAfterReflect?: () => void;
}

export interface MirrorPoolHandle {
  object: THREE.Object3D;
  setResolutionScale(scale: number, width: number, height: number, dpr: number, maxDim?: number): void;
  setReflectionEnabled(enabled: boolean): void;
  setUpdateInterval(interval: number): void;
  setReflectionCallbacks(onBefore?: (() => void) | null, onAfter?: (() => void) | null): void;
  update(dt: number): void;
  dispose(): void;
}

const MIRROR_POOL_VERTEX_SHADER = /* glsl */ `
uniform mat4 textureMatrix;

varying vec4 vProjUv;
varying vec2 vLocalUv;
varying vec3 vWorldPos;

#include <common>
#include <logdepthbuf_pars_vertex>

void main() {
  vProjUv = textureMatrix * vec4( position, 1.0 );
  vLocalUv = uv;
  vec4 wp = modelMatrix * vec4( position, 1.0 );
  vWorldPos = wp.xyz;

  gl_Position = projectionMatrix * viewMatrix * wp;

  #include <logdepthbuf_vertex>
}
`;

const MIRROR_POOL_FRAGMENT_SHADER = /* glsl */ `
uniform vec3 color;
uniform sampler2D tDiffuse;
uniform sampler2D uFrostPoolMask;
uniform sampler2D uCracksMask;
uniform sampler2D uIceNormal;

uniform float uTime;
uniform float uPoolPhase;
uniform float uThemeMix;
uniform float uReflectionEnabled;
uniform vec3 uNovaOrigin;
uniform float uNovaRadius;
uniform float uNovaIntensity;
uniform vec3 uNovaColor;
uniform vec3 uHeroPos;
uniform vec3 uSunDir;
uniform vec3 uAuroraTint;
uniform float uPoolRadius;

varying vec4 vProjUv;
varying vec2 vLocalUv;
varying vec3 vWorldPos;

#include <common>
#include <logdepthbuf_pars_fragment>

vec3 sampleReflectionSoft( sampler2D tex, vec2 uv, float blurRadius ) {
  vec2 cUv = clamp( uv, vec2( 0.002 ), vec2( 0.998 ) );
  vec3 center = texture2D( tex, cUv ).rgb;
  if ( blurRadius <= 0.0004 ) {
    return min( center, vec3( 6.5 ) );
  }
  vec2 o = vec2( blurRadius );
  vec3 sum = center * 0.36;
  sum += texture2D( tex, clamp( cUv + vec2(  o.x,  o.y ), vec2( 0.002 ), vec2( 0.998 ) ) ).rgb * 0.16;
  sum += texture2D( tex, clamp( cUv + vec2( -o.x,  o.y ), vec2( 0.002 ), vec2( 0.998 ) ) ).rgb * 0.16;
  sum += texture2D( tex, clamp( cUv + vec2(  o.x, -o.y ), vec2( 0.002 ), vec2( 0.998 ) ) ).rgb * 0.16;
  sum += texture2D( tex, clamp( cUv + vec2( -o.x, -o.y ), vec2( 0.002 ), vec2( 0.998 ) ) ).rgb * 0.16;
  return min( sum, vec3( 6.5 ) );
}

void main() {
  #include <logdepthbuf_fragment>

  float theme = clamp( uThemeMix, 0.0, 1.0 );

  // Non-tiled radial pool mask: R = frost opacity/roughness, G = micro-crack depth, B = ripple height
  vec3 poolMask = texture2D( uFrostPoolMask, vLocalUv ).rgb;
  vec2 centeredUv = vLocalUv * 2.0 - 1.0;
  float rNorm = clamp( length( centeredUv ), 0.0, 1.0 );

  float edgeRim = smoothstep( 0.60, 0.99, rNorm );
  float frostMask = clamp( poolMask.r * 0.80 + edgeRim * 0.34, 0.0, 1.0 );
  float microCrack = poolMask.g;
  float rippleH = poolMask.b;

  // --- Micro-ripple + Hero footstep + Ether Nova wave perturbation ---
  vec2 iceNormUv = vWorldPos.xz * 0.18 + vec2( uPoolPhase * 0.012, -uPoolPhase * 0.009 );
  vec2 detailGrad = ( texture2D( uIceNormal, iceNormUv ).xy * 2.0 - 1.0 ) * 0.0036;

  float rippleWave = sin( rNorm * 28.0 - uPoolPhase * 1.4 + rippleH * 6.28318 ) * 0.5 + 0.5;
  vec2 radialDir = ( rNorm > 1e-4 ) ? ( centeredUv / rNorm ) : vec2( 0.0 );
  vec2 rippleOffset = detailGrad + radialDir * ( ( rippleH - 0.5 ) * 0.0056 + ( rippleWave - 0.5 ) * 0.0018 );

  vec2 toHero = vWorldPos.xz - uHeroPos.xz;
  float heroDist = length( toHero );
  float heroRippleMask = smoothstep( 2.4, 0.15, heroDist ) * smoothstep( 1.6, 0.0, abs( uHeroPos.y - vWorldPos.y ) );
  if ( heroRippleMask > 0.001 ) {
    vec2 heroDir = ( heroDist > 1e-4 ) ? ( toHero / heroDist ) : vec2( 0.0 );
    float heroWave = sin( heroDist * 14.0 - uPoolPhase * 4.5 );
    rippleOffset += heroDir * heroWave * heroRippleMask * 0.0042;
  }

  float novaRing = 0.0;
  float novaTrail = 0.0;
  if ( uNovaIntensity > 0.001 ) {
    vec2 toNova = vWorldPos.xz - uNovaOrigin.xz;
    float novaDist = length( toNova );
    float novaDelta = abs( novaDist - uNovaRadius );
    novaRing = exp( -novaDelta * novaDelta * 2.5 ) * uNovaIntensity;
    novaTrail = smoothstep( uNovaRadius - 3.4, uNovaRadius, novaDist ) *
                ( 1.0 - smoothstep( uNovaRadius, uNovaRadius + 0.45, novaDist ) ) * uNovaIntensity;
    vec2 novaDir = ( novaDist > 1e-4 ) ? ( toNova / novaDist ) : vec2( 0.0 );
    float novaWave = sin( ( novaDist - uNovaRadius ) * 7.5 ) * novaRing;
    rippleOffset += novaDir * novaWave * 0.015;
  }

  float liquidFreedom = 1.0 - frostMask * 0.80;

  // --- Perturbed surface normal & view Fresnel ---
  vec3 pertNormal = normalize( vec3( -rippleOffset.x * 16.0, 1.0, -rippleOffset.y * 16.0 ) );
  vec3 viewDir = normalize( cameraPosition - vWorldPos );
  float NdotV = saturate( dot( pertNormal, viewDir ) );
  float fresnel = pow( 1.0 - NdotV, 3.6 );
  vec3 sunL = normalize( uSunDir );

  // --- Planar Reflection OR Performance-Tier Glossy Fresnel Sky/Aurora Fallback ---
  vec3 reflColor;
  if ( uReflectionEnabled > 0.5 ) {
    vec2 projUv = vProjUv.xy / max( vProjUv.w, 1e-4 );
    vec2 perturbedProjUv = projUv + rippleOffset * liquidFreedom;
    float blurRadius = frostMask * frostMask * mix( 0.0046, 0.0032, theme );
    reflColor = sampleReflectionSoft( tDiffuse, perturbedProjUv, blurRadius );
  } else {
    // Sleek performance-tier Fresnel fallback: deep midnight sapphire + shimmering emerald-cyan aurora (v1)
    // morphing into moody obsidian + amber-gold storm break (v2)
    vec3 reflDir = reflect( -viewDir, pertNormal );
    float rElev = clamp( reflDir.y, 0.0, 1.0 );
    float auroraWave = 0.5 + 0.5 * sin( reflDir.x * 9.0 + uPoolPhase * 0.45 + rippleH * 4.0 );
    vec3 fallbackV1 = mix( vec3( 0.014, 0.055, 0.125 ), vec3( 0.003, 0.010, 0.026 ), smoothstep( 0.05, 0.45, rElev ) );
    fallbackV1 += mix( vec3( 0.04, 0.48, 0.34 ), uAuroraTint, 0.55 ) * auroraWave * exp( -pow( ( rElev - 0.18 ) * 5.2, 2.0 ) ) * 0.52;
    vec3 fallbackV2 = mix( vec3( 0.065, 0.036, 0.020 ), vec3( 0.008, 0.005, 0.004 ), smoothstep( 0.04, 0.38, rElev ) );
    vec3 v2Sun = normalize( vec3( 0.46, 0.24, -0.85 ) );
    fallbackV2 += vec3( 0.92, 0.48, 0.16 ) * pow( max( dot( reflDir, v2Sun ), 0.0 ), 10.0 ) * 0.72;
    reflColor = mix( fallbackV1, fallbackV2, theme );
  }

  // --- v1 Deep Glacial Sapphire Pool (#051626) + 2-Layer Parallax Cracks + Crisp Mirror Fresnel (0.58..0.92) ---
  vec3 refractRay = refract( -viewDir, vec3( 0.0, 1.0, 0.0 ), 1.0 / 1.31 );
  vec2 crackUv0 = vWorldPos.xz * 0.20;
  vec2 crackUv1 = ( vWorldPos.xz + refractRay.xz * 0.26 ) * 0.20;
  vec3 c0 = texture2D( uCracksMask, crackUv0 ).rgb;
  vec3 c1 = texture2D( uCracksMask, crackUv1 ).rgb;
  float internalCracks = clamp( c0.r * 0.54 + c1.g * 0.46 + microCrack * 0.52, 0.0, 1.0 );
  float deepBubbles = c1.b;

  vec3 meltwaterBase = vec3( 0.0018, 0.0092, 0.0240 ); // #051626 deep sapphire linear
  vec3 iceCrackCyan  = vec3( 0.018, 0.380, 0.680 );
  vec3 v1Base = meltwaterBase
    + iceCrackCyan * ( internalCracks * 0.28 + deepBubbles * 0.07 ) * ( 0.42 + 0.58 * edgeRim )
    + uAuroraTint * 0.025 * ( 1.0 - rNorm * 0.45 );

  // Crisp frosted crystalline rim (capped well below 0.85 linear so it never washes out)
  vec3 frostTint = vec3( 0.36, 0.56, 0.72 ) * ( 0.84 + 0.16 * rippleWave );
  v1Base = mix( v1Base, frostTint, frostMask * 0.68 );

  float v1Reflectance = mix( 0.58, 0.92, fresnel ) * ( 1.0 - frostMask * 0.46 );
  vec3 v1Refl = reflColor * vec3( 0.95, 0.99, 1.04 );
  vec3 v1Final = mix( v1Base, v1Refl, clamp( v1Reflectance, 0.0, 0.94 ) );

  vec3 halfV = normalize( viewDir + sunL );
  float specV1 = pow( saturate( dot( pertNormal, halfV ) ), 180.0 ) * ( 1.0 - frostMask * 0.85 );
  v1Final += vec3( 0.86, 0.95, 1.0 ) * specV1 * 0.65;

  // --- v2 Pitch Obsidian Lava-Glass (#040303) + Crisp Dark-Bronze Fresnel + Glowing Molten Hairlines ---
  vec3 obsidianGlassBase = vec3( 0.0014, 0.0009, 0.0008 ); // #040303 linear
  float emberPulse = 0.76 + 0.24 * sin( uTime * 1.45 + vWorldPos.x * 0.48 - vWorldPos.z * 0.42 + microCrack * 5.4 );
  float emberCrackMask = smoothstep( 0.24, 0.82, microCrack * 0.88 + c0.r * 0.42 ) * smoothstep( 0.38, 0.96, rNorm );
  vec3 emberGlow = mix( vec3( 0.92, 0.12, 0.01 ), vec3( 1.00, 0.56, 0.12 ), emberCrackMask * emberPulse )
    * emberCrackMask * emberPulse * 2.15;

  float v2Reflectance = mix( 0.58, 0.92, fresnel ) * ( 1.0 - frostMask * 0.36 );
  vec3 v2Refl = reflColor * vec3( 1.04, 0.92, 0.80 );
  vec3 v2Base = obsidianGlassBase + vec3( 0.022, 0.012, 0.008 ) * frostMask * 0.45;
  vec3 v2Final = mix( v2Base, v2Refl, clamp( v2Reflectance, 0.0, 0.94 ) ) + emberGlow;

  vec3 v2SunHalf = normalize( viewDir + normalize( vec3( 0.46, 0.24, -0.85 ) ) );
  float specV2 = pow( saturate( dot( pertNormal, v2SunHalf ) ), 140.0 ) * ( 1.0 - frostMask * 0.75 );
  v2Final += vec3( 1.00, 0.62, 0.24 ) * specV2 * 0.62;

  // --- Blend v1 <-> v2 and overlay high-contrast Ether Nova shockwave ring ---
  vec3 finalColor = mix( v1Final, v2Final, theme );

  if ( uNovaIntensity > 0.001 ) {
    float crackLightup = 0.65 + 1.35 * internalCracks;
    vec3 novaTint = mix( mix( vec3( 0.08, 0.50, 0.98 ), uNovaColor, 0.55 ), vec3( 1.0, 0.44, 0.12 ), theme );
    finalColor += novaTint * ( novaRing * 2.15 + novaTrail * 0.48 ) * crackLightup;
  }

  float outerSeam = 1.0 - smoothstep( 0.94, 1.0, rNorm ) * 0.42;
  finalColor *= outerSeam * color;

  gl_FragColor = vec4( finalColor, 1.0 );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

export function createMirrorPool(
  textures: SanctuaryTextureSet,
  shared: SharedSanctuaryUniforms,
  opts?: MirrorPoolOptions,
): MirrorPoolHandle {
  const radius = opts?.radius ?? 9.0;
  const y = opts?.y ?? 0.43;
  const initialScale = opts?.resolutionScale ?? 0.65;
  let currentMaxDim = Math.max(64, Math.min(2048, opts?.maxDim ?? 1024));

  const geometry = new THREE.CircleGeometry(radius, 96);

  const initialDim = Math.max(64, Math.min(currentMaxDim, Math.round(512 * Math.max(0.25, initialScale))));
  const poolPhaseUniform = { value: 0 };
  const reflectionEnabledUniform = { value: 1.0 };

  const customShader = {
    name: 'RfoFrozenMirrorPoolShader',
    uniforms: {
      color: { value: new THREE.Color(0xffffff) },
      tDiffuse: { value: null },
      textureMatrix: { value: null },
      uFrostPoolMask: { value: null },
      uCracksMask: { value: null },
      uIceNormal: { value: null },
      uTime: { value: 0 },
      uPoolPhase: { value: 0 },
      uThemeMix: { value: 0 },
      uReflectionEnabled: { value: 1.0 },
      uNovaOrigin: { value: new THREE.Vector3() },
      uNovaRadius: { value: 0 },
      uNovaIntensity: { value: 0 },
      uNovaColor: { value: new THREE.Color('#6ee4ff') },
      uHeroPos: { value: new THREE.Vector3() },
      uSunDir: { value: new THREE.Vector3(0, 1, 0) },
      uAuroraTint: { value: new THREE.Color('#5bb8f5') },
      uPoolRadius: { value: radius },
    },
    vertexShader: MIRROR_POOL_VERTEX_SHADER,
    fragmentShader: MIRROR_POOL_FRAGMENT_SHADER,
  };

  const reflector = new Reflector(geometry, {
    color: 0xffffff,
    textureWidth: initialDim,
    textureHeight: initialDim,
    clipBias: 0.004,
    multisample: 0,
    shader: customShader,
  });

  reflector.name = 'SanctuaryMirrorPool';
  reflector.rotation.x = -Math.PI / 2;
  reflector.position.y = y;

  // CRITICAL: Reflector clones shader.uniforms via UniformsUtils.clone(), so re-bind all shared
  // uniform containers and texture handles directly and enforce fog = false!
  const mat = reflector.material as THREE.ShaderMaterial;
  mat.fog = false;
  mat.uniforms.uFrostPoolMask = { value: textures.frostPoolMask };
  mat.uniforms.uCracksMask = { value: textures.glacialIceCracksMask };
  mat.uniforms.uIceNormal = { value: textures.glacialIceNormal };
  mat.uniforms.uPoolPhase = poolPhaseUniform;
  mat.uniforms.uReflectionEnabled = reflectionEnabledUniform;
  mat.uniforms.uTime = shared.uTime;
  mat.uniforms.uThemeMix = shared.uThemeMix;
  mat.uniforms.uNovaOrigin = shared.uNovaOrigin;
  mat.uniforms.uNovaRadius = shared.uNovaRadius;
  mat.uniforms.uNovaIntensity = shared.uNovaIntensity;
  mat.uniforms.uNovaColor = shared.uNovaColor;
  mat.uniforms.uHeroPos = shared.uHeroPos;
  mat.uniforms.uSunDir = shared.uSunDir;
  mat.uniforms.uAuroraTint = shared.uAuroraTint;
  mat.uniforms.uPoolRadius = { value: radius };

  let lastWidth = initialDim;
  let lastHeight = initialDim;
  let reflectionEnabled = true;
  let updateInterval = 1;
  let frameCounter = 0;
  let hasRenderedOnce = false;
  let beforeReflectCb: (() => void) | null = opts?.onBeforeReflect ?? null;
  let afterReflectCb: (() => void) | null = opts?.onAfterReflect ?? null;
  let disposed = false;

  // Wrap Reflector's internal reflection pass for VFX culling, interval throttling, and performance fallback
  const originalOnBeforeRender = reflector.onBeforeRender;
  reflector.onBeforeRender = function (renderer, scene, camera, geom, material, group) {
    if (disposed || !reflectionEnabled) return;

    frameCounter++;
    if (updateInterval > 1 && hasRenderedOnce && (frameCounter - 1) % updateInterval !== 0) {
      return;
    }

    hasRenderedOnce = true;
    if (beforeReflectCb) beforeReflectCb();
    try {
      originalOnBeforeRender.call(this, renderer, scene, camera, geom, material, group);
    } finally {
      if (afterReflectCb) afterReflectCb();
    }
  };

  const setResolutionScale = (
    scale: number,
    width: number,
    height: number,
    dpr: number,
    maxDim?: number,
  ): void => {
    if (disposed) return;
    if (width <= 0 || height <= 0 || dpr <= 0) return;

    if (maxDim !== undefined) {
      currentMaxDim = Math.max(64, Math.min(2048, Math.round(maxDim)));
    }
    const clampedScale = Math.max(0.15, Math.min(1.0, scale));
    const targetW = Math.max(64, Math.min(currentMaxDim, Math.round(width * dpr * clampedScale)));
    const targetH = Math.max(64, Math.min(currentMaxDim, Math.round(height * dpr * clampedScale)));

    if (targetW === lastWidth && targetH === lastHeight) return;

    lastWidth = targetW;
    lastHeight = targetH;
    reflector.getRenderTarget().setSize(targetW, targetH);
    hasRenderedOnce = false;
  };

  const setReflectionEnabled = (enabled: boolean): void => {
    if (disposed) return;
    if (reflectionEnabled === enabled) return;
    reflectionEnabled = enabled;
    reflectionEnabledUniform.value = enabled ? 1.0 : 0.0;
    if (enabled) {
      hasRenderedOnce = false;
    }
  };

  const setUpdateInterval = (interval: number): void => {
    updateInterval = Math.max(1, Math.min(8, Math.round(interval)));
  };

  const setReflectionCallbacks = (
    onBefore?: (() => void) | null,
    onAfter?: (() => void) | null,
  ): void => {
    beforeReflectCb = onBefore ?? null;
    afterReflectCb = onAfter ?? null;
  };

  const update = (dt: number): void => {
    if (disposed) return;
    const clampedDt = Math.min(Math.max(dt, 0), 0.1);
    poolPhaseUniform.value += clampedDt;
  };

  const dispose = (): void => {
    if (disposed) return;
    disposed = true;
    beforeReflectCb = null;
    afterReflectCb = null;
    reflector.dispose();
    geometry.dispose();
  };

  return {
    object: reflector,
    setResolutionScale,
    setReflectionEnabled,
    setUpdateInterval,
    setReflectionCallbacks,
    update,
    dispose,
  };
}
