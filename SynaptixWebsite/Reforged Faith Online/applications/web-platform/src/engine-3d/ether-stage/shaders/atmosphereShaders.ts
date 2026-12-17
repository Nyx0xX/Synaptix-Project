import * as THREE from 'three';

import type { SanctuaryTextureSet, SharedSanctuaryUniforms } from './icebergShader';

export interface AtmosphereSystem {
  group: THREE.Group;
  setAuroraIntensity(v: number): void;
  update(elapsed: number, cameraPos: THREE.Vector3, heroPos: THREE.Vector3, reducedMotion: boolean): void;
  dispose(): void;
}

// Module-level zero-GC scratch math for frame updates
const _upAxis = new THREE.Vector3(0, 1, 0);
const _sunAxis = new THREE.Vector3();
const _v2SunBreakAxis = new THREE.Vector3(0.58, 0.38, -0.72).normalize();
const _blendedAxis = new THREE.Vector3();
const _rayQuat = new THREE.Quaternion();

// ============================================================================
// 1. Stratospheric Sky Dome Shader (v1 Velvety Starry Pitch-Indigo + Curved Planet Novus
//    Horizon Limb <-> v2 Brooding Pitch-Charcoal Storm Clouds + Tight Upper-Right Sunbreak)
// ============================================================================
const SKY_DOME_VERTEX = /* glsl */ `
varying vec3 vWorldDir;

void main() {
  vec4 wp = modelMatrix * vec4( position, 1.0 );
  vWorldDir = normalize( position );
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

const SKY_DOME_FRAGMENT = /* glsl */ `
uniform sampler2D uCloudNoise;
uniform float uTime;
uniform float uMotionTime;
uniform float uThemeMix;
uniform vec3 uSunDir;
uniform float uReducedMotion;

varying vec3 vWorldDir;

// Crisp 3D hashed starfield without polar UV pinching
float hash31( vec3 p ) {
  p = fract( p * vec3( 443.897, 441.423, 437.195 ) );
  p += dot( p, p.yzx + 19.19 );
  return fract( ( p.x + p.y ) * p.z );
}

vec3 hash33( vec3 p ) {
  p = fract( p * vec3( 443.897, 441.423, 437.195 ) );
  p += dot( p, p.yxz + 19.19 );
  return fract( ( p.xxy + p.yxx ) * p.zyx );
}

vec3 starLayer( vec3 dir, float scale, float density, float twinkleTime ) {
  vec3 grid = dir * scale;
  vec3 id = floor( grid );
  vec3 f = fract( grid ) - 0.5;
  vec3 rnd = hash33( id );
  float spawn = step( density, rnd.x );
  vec3 jitter = ( rnd - 0.5 ) * 0.62;
  float dist = length( f - jitter );
  float core = smoothstep( 0.095, 0.009, dist ) * spawn;
  float twinkle = 0.72 + 0.28 * sin( twinkleTime * ( 1.8 + rnd.y * 3.6 ) + rnd.z * 62.8318 );
  vec3 tint = mix( vec3( 0.66, 0.84, 1.0 ), vec3( 1.0, 0.90, 0.74 ), rnd.y );
  return tint * core * twinkle * ( 0.60 + 0.95 * rnd.z );
}

void main() {
  vec3 dir = normalize( vWorldDir );
  float theme = clamp( uThemeMix, 0.0, 1.0 );

  // --- Steeper Curved Planet Novus Horizon Geometry ---
  // Sweeps unmistakably across both Stratosphere and Hero views (matching lookdev_v1 / lookdev_v2!)
  float frontArc = clamp( -dir.z, 0.0, 1.0 );
  float limbArch = 0.068 - 0.145 * ( dir.x * dir.x ) * ( 0.4 + 0.6 * frontArc );
  float elevFromLimb = dir.y - limbArch;

  float h = clamp( elevFromLimb, 0.0, 1.0 );
  float belowH = clamp( -elevFromLimb, 0.0, 1.0 );

  float limbGlowCore = exp( -pow( elevFromLimb / 0.016, 2.0 ) );

  // =========================================================================
  // v1 ETHER OF HEAVEN: Crisp tight horizon band -> crystal-clear velvety starry pitch-indigo
  // Warp-coherent uniform branch skips all v1 sky/cirrus fetches when uThemeMix == 1.0
  // =========================================================================
  vec3 skyV1 = vec3( 0.0 );
  if ( theme < 0.999 ) {
    vec3 v1Zenith  = vec3( 0.0007, 0.0019, 0.0058 ); // near-black midnight indigo
    vec3 v1Upper   = vec3( 0.0024, 0.0090, 0.0260 ); // deep sapphire
    vec3 v1Band    = vec3( 0.0100, 0.0380, 0.0950 ); // tight twilight transition
    vec3 v1Horizon = vec3( 0.2000, 0.3600, 0.5600 ); // crisp sunlit arctic horizon
    vec3 v1Lower   = vec3( 0.1400, 0.2400, 0.3800 ); // sunlit cloud-sea mist below limb

    skyV1 = mix( v1Horizon, v1Band, smoothstep( 0.0, 0.058, h ) );
    skyV1 = mix( skyV1, v1Upper, smoothstep( 0.042, 0.135, h ) );
    skyV1 = mix( skyV1, v1Zenith, smoothstep( 0.125, 0.32, h ) );
    skyV1 = mix( skyV1, v1Lower, smoothstep( 0.0, 0.12, belowH ) );

    // Sleek low central sunrise glow tucked right along the -Z horizon (NO fuzzy giant white orb!)
    vec3 centralSunriseDir = normalize( vec3( 0.0, 0.05, -1.0 ) );
    float sunriseCos = max( dot( dir, centralSunriseDir ), 0.0 );
    float centralHorizonGlow = pow( sunriseCos, 10.0 ) * exp( -pow( elevFromLimb / 0.048, 2.0 ) );
    float centralHorizonCore = pow( sunriseCos, 42.0 ) * exp( -pow( elevFromLimb / 0.022, 2.0 ) );
    skyV1 += vec3( 0.42, 0.62, 0.80 ) * centralHorizonGlow * 0.42
           + vec3( 0.82, 0.88, 0.94 ) * centralHorizonCore * 0.52;

    // Razor-crisp luminous curved Planet Novus Rayleigh atmospheric halo along limbArch
    float limbGlowSoft = exp( -pow( max( elevFromLimb, 0.0 ) / 0.052, 2.0 ) ) * smoothstep( -0.028, 0.008, elevFromLimb );
    float centralAzBoost = 0.58 + 0.55 * pow( max( -dir.z, 0.0 ), 2.5 );
    vec3 novusLimbV1 = vec3( 0.34, 0.70, 0.98 ) * limbGlowCore * 0.72 * centralAzBoost
                     + vec3( 0.12, 0.40, 0.78 ) * limbGlowSoft * 0.32;
    skyV1 += novusLimbV1;

    // Whisper-delicate backlit stratospheric cirrus wisps (restrained 0.08 alpha so starry indigo stays crystal-clear)
    if ( elevFromLimb > -0.01 && elevFromLimb < 0.28 ) {
      vec2 wispUv = dir.xz / max( elevFromLimb + 0.24, 0.14 ) * 0.32 + vec2( uMotionTime * 0.0022, -uMotionTime * 0.0012 );
      vec3 wispN = texture2D( uCloudNoise, wispUv ).rgb;
      float wispBand = smoothstep( 0.01, 0.07, elevFromLimb ) * ( 1.0 - smoothstep( 0.12, 0.26, elevFromLimb ) );
      float wispMask = smoothstep( 0.56, 0.88, wispN.g * 0.65 + wispN.b * 0.35 ) * wispBand;
      skyV1 += vec3( 0.24, 0.42, 0.62 ) * wispMask * 0.08;
    }
  }

  // =========================================================================
  // v2 CAULDRON OF ASH: 82% brooding pitch-charcoal storm clouds + tight upper-right amber-gold break
  // Warp-coherent uniform branch skips all v2 storm cloud fetches & lightning when uThemeMix == 0.0
  // =========================================================================
  vec3 skyV2 = vec3( 0.0 );
  if ( theme > 0.001 ) {
    vec3 v2Zenith   = vec3( 0.0010, 0.0007, 0.0006 );
    vec3 v2Upper    = vec3( 0.0055, 0.0034, 0.0024 );
    vec3 v2Horizon  = vec3( 0.1700, 0.1180, 0.0740 );
    vec3 v2Lower    = vec3( 0.1100, 0.0880, 0.0680 );

    skyV2 = mix( v2Horizon, v2Upper, smoothstep( 0.0, 0.075, h ) );
    skyV2 = mix( skyV2, v2Zenith, smoothstep( 0.07, 0.26, h ) );
    skyV2 = mix( skyV2, v2Lower, smoothstep( 0.0, 0.12, belowH ) );

    // Tight dramatic warm amber-gold crepuscular sunbreak in the upper-right corner (matches lookdev_v2!)
    vec3 sunBreakDir = normalize( vec3( 0.58, 0.25, -0.77 ) );
    float breakCos = max( dot( dir, sunBreakDir ), 0.0 );
    float breakCore = pow( breakCos, 72.0 );
    float breakWide = pow( breakCos, 22.0 );

    // Brooding pitch-charcoal billowing volcanic storm clouds descending right down to the horizon!
    if ( dir.y > -0.05 ) {
      float projY = max( dir.y + 0.16, 0.12 );
      vec2 stormUvA = dir.xz / projY * 0.44 + vec2( uMotionTime * 0.0042, uMotionTime * 0.0020 );
      vec2 stormUvB = dir.xz / projY * 0.92 + vec2( -uMotionTime * 0.0030, uMotionTime * 0.0044 );
      vec3 sA = texture2D( uCloudNoise, stormUvA ).rgb;
      vec3 sB = texture2D( uCloudNoise, stormUvB ).rgb;

      float stormDensity = clamp( sA.r * 0.54 + sB.g * 0.30 + sB.b * 0.16, 0.0, 1.0 );
      float stormCover = smoothstep( 0.005, 0.082, elevFromLimb );

      float breakCarve = smoothstep( 0.22, 0.85, breakCore * 1.45 + ( 1.0 - stormDensity ) * breakWide * 0.78 );
      vec3 darkStormCol = mix( vec3( 0.0012, 0.0008, 0.0007 ), vec3( 0.0150, 0.0095, 0.0068 ), smoothstep( 0.20, 0.80, stormDensity ) );

      float cloudRim = smoothstep( 0.34, 0.68, stormDensity ) * ( 1.0 - smoothstep( 0.66, 0.92, stormDensity ) );
      vec3 amberGold = vec3( 0.96, 0.52, 0.14 );
      vec3 hotCore   = vec3( 1.00, 0.74, 0.34 );

      vec3 stormLit = darkStormCol
                    + amberGold * ( cloudRim * ( 0.04 + 0.72 * breakWide ) + breakWide * 0.07 )
                    + hotCore * breakCarve * 0.86;

      skyV2 = mix( skyV2, stormLit, stormCover * ( 0.88 + 0.12 * stormDensity ) );

      // Subtle pulsing distant orange sheet-lightning flicker in the upper-left storm bank
      vec3 lightningDir = normalize( vec3( -0.46, 0.19, -0.86 ) );
      float lSpot = pow( max( dot( dir, lightningDir ), 0.0 ), 24.0 );
      float lGlowBase = lSpot * smoothstep( 0.34, 0.82, sB.r ) * 0.34;
      float lFlicker = 0.0;
      if ( uReducedMotion < 0.5 ) {
        float cell = floor( uTime * 0.52 );
        float fracT = fract( uTime * 0.52 );
        float trig = step( 0.58, hash31( vec3( cell, 4.7, 9.2 ) ) );
        float pulseEnv = trig * exp( -fracT * 11.0 ) * ( 0.6 + 0.4 * sin( fracT * 38.0 ) );
        lFlicker = lSpot * ( 0.45 + 0.55 * sB.g ) * pulseEnv * 1.15;
      }
      skyV2 += vec3( 0.96, 0.34, 0.08 ) * ( lGlowBase + lFlicker ) * stormCover;
    }

    // Subtle smoky warm horizon rim in v2
    skyV2 += vec3( 0.48, 0.26, 0.12 ) * limbGlowCore * 0.24;
  }

  vec3 skyColor = mix( skyV1, skyV2, theme );

  // --- Crisp Twinkling Pinpoint Starfield (crystal-clear in Hero & Stratosphere views in v1!) ---
  float starFade = smoothstep( 0.045, 0.145, elevFromLimb ) * ( 1.0 - theme * 0.96 );
  if ( starFade > 0.002 ) {
    vec3 stars = starLayer( dir, 145.0, 0.960, uMotionTime )
               + starLayer( dir, 255.0, 0.970, uMotionTime * 1.25 ) * 0.78;
    skyColor += stars * starFade;
  }

  gl_FragColor = vec4( skyColor, 1.0 );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

// ============================================================================
// 2. Curved Planet Novus Limb Sphere (visible below cloud sea in aerial/free-cam)
// ============================================================================
const PLANET_NOVUS_VERTEX = /* glsl */ `
varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec3 vSphereDir;

void main() {
  vec4 wp = modelMatrix * vec4( position, 1.0 );
  vWorldPos = wp.xyz;
  vWorldNormal = normalize( mat3( modelMatrix ) * normal );
  vSphereDir = normalize( position );
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

const PLANET_NOVUS_FRAGMENT = /* glsl */ `
uniform sampler2D uCloudNoise;
uniform float uMotionTime;
uniform float uThemeMix;
uniform vec3 uSunDir;

varying vec3 vWorldPos;
varying vec3 vWorldNormal;
varying vec3 vSphereDir;

void main() {
  vec3 N = normalize( vWorldNormal );
  vec3 V = normalize( cameraPosition - vWorldPos );
  vec3 L = normalize( uSunDir );
  float theme = clamp( uThemeMix, 0.0, 1.0 );

  float NdotV = clamp( dot( N, V ), 0.0, 1.0 );
  float terminator = smoothstep( -0.20, 0.55, dot( N, L ) );

  vec2 planetUv1 = vSphereDir.xz * 2.15 + vec2( uMotionTime * 0.0024, -uMotionTime * 0.0011 );
  vec2 planetUv2 = vSphereDir.xz * 4.40 + vec2( -uMotionTime * 0.0018, uMotionTime * 0.0021 );
  vec3 n1 = texture2D( uCloudNoise, planetUv1 ).rgb;
  vec3 n2 = texture2D( uCloudNoise, planetUv2 ).rgb;

  float cloudBand = smoothstep( 0.30, 0.78, n1.r * 0.62 + n2.g * 0.38 );

  vec3 surfaceV1 = vec3( 0.0 );
  if ( theme < 0.999 ) {
    vec3 oceanCol = mix( vec3( 0.015, 0.052, 0.115 ), vec3( 0.065, 0.165, 0.310 ), terminator );
    vec3 cloudColV1 = mix( vec3( 0.14, 0.25, 0.39 ), vec3( 0.60, 0.72, 0.84 ), terminator );
    surfaceV1 = mix( oceanCol, cloudColV1, cloudBand * 0.82 );
  }

  vec3 surfaceV2 = vec3( 0.0 );
  if ( theme > 0.001 ) {
    vec3 crustCol = mix( vec3( 0.014, 0.010, 0.009 ), vec3( 0.055, 0.036, 0.025 ), terminator );
    vec3 ashCloud = mix( vec3( 0.038, 0.028, 0.022 ), vec3( 0.18, 0.13, 0.095 ), terminator );
    surfaceV2 = mix( crustCol, ashCloud, cloudBand * 0.76 );
  }

  vec3 surfaceCol = mix( surfaceV1, surfaceV2, theme );

  float fresnel = pow( 1.0 - NdotV, 3.2 );
  float razorLimb = pow( 1.0 - NdotV, 6.8 );
  vec3 haloV1 = vec3( 0.22, 0.58, 0.94 );
  vec3 haloV2 = vec3( 0.56, 0.28, 0.12 );
  vec3 limbGlow = mix( haloV1, haloV2, theme ) * ( fresnel * 0.58 + razorLimb * 1.15 );

  float alpha = smoothstep( -0.02, 0.14, NdotV );
  gl_FragColor = vec4( surfaceCol + limbGlow, alpha );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

// ============================================================================
// 3. Backlit Stratospheric Cloud Sea Shader (Luminous Volumetric Cloud Banks, ZERO zebra marbling)
// ============================================================================
const CLOUD_SEA_VERTEX = /* glsl */ `
varying vec3 vWorldPos;
varying vec2 vUv;

void main() {
  vUv = uv;
  vec4 wp = modelMatrix * vec4( position, 1.0 );
  vWorldPos = wp.xyz;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

const CLOUD_SEA_FRAGMENT = /* glsl */ `
uniform sampler2D uCloudNoise;
uniform float uMotionTime;
uniform float uThemeMix;
uniform vec3 uSunDir;
uniform float uLayerIndex; // 0.0 = upper volumetric puffs (y=-34), 1.0 = continuous sunlit base blanket (y=-48)

varying vec3 vWorldPos;
varying vec2 vUv;

void main() {
  float theme = clamp( uThemeMix, 0.0, 1.0 );
  vec3 L = normalize( mix( normalize( uSunDir ), normalize( vec3( 0.58, 0.25, -0.77 ) ), theme ) );
  vec3 V = normalize( cameraPosition - vWorldPos );

  float radialDist = length( vWorldPos.xz );
  float outerFade = 1.0 - smoothstep( 360.0, 860.0, radialDist );
  if ( outerFade <= 0.002 ) discard;

  float layerSign = mix( 1.0, -0.65, uLayerIndex );
  float scaleBase = mix( 0.0026, 0.0018, uLayerIndex );
  vec2 driftA = vec2( uMotionTime * 0.0038 * layerSign, uMotionTime * 0.0018 );
  vec2 driftB = vec2( -uMotionTime * 0.0022, uMotionTime * 0.0032 * layerSign );

  vec3 nA = texture2D( uCloudNoise, vWorldPos.xz * scaleBase + driftA ).rgb;
  vec3 nB = texture2D( uCloudNoise, vWorldPos.xz * ( scaleBase * 2.1 ) + driftB ).rgb;

  float billow = nA.r * 0.52 + nB.g * 0.34 + nB.b * 0.14;
  float puff = smoothstep( mix( 0.28, 0.12, uLayerIndex ), 0.84, billow );

  float sunOffsetSample = texture2D( uCloudNoise, ( vWorldPos.xz + L.xz * 34.0 ) * scaleBase + driftA ).r;
  float litTop = clamp( ( billow - sunOffsetSample ) * 2.6 + 0.56, 0.0, 1.0 );
  float topHighlight = smoothstep( 0.32, 0.88, litTop * 0.65 + puff * 0.35 );

  float cosTheta = clamp( dot( -V, L ), -1.0, 1.0 );
  float forwardScatter = pow( max( cosTheta, 0.0 ), 4.5 );

  // --- v1 Luminous Arctic Cloud Banks merging cleanly into crisp horizon ---
  vec3 v1Horizon = vec3( 0.240, 0.400, 0.580 );
  vec3 colV1 = vec3( 0.0 );
  if ( theme < 0.999 ) {
    vec3 v1Shadow = vec3( 0.135, 0.240, 0.385 );
    vec3 v1Mid    = vec3( 0.360, 0.500, 0.650 );
    vec3 v1Top    = vec3( 0.680, 0.780, 0.880 );

    colV1 = mix( v1Shadow, v1Mid, smoothstep( 0.10, 0.58, topHighlight ) );
    colV1 = mix( colV1, v1Top, smoothstep( 0.52, 0.94, topHighlight ) );
    colV1 += vec3( 0.30, 0.38, 0.46 ) * forwardScatter * ( 0.28 + 0.40 * puff );
  }

  // --- v2 Sunlit Volcanic Cloud Sea: smoky taupe shadows -> warm silver-cream crests ---
  vec3 v2Horizon = vec3( 0.200, 0.145, 0.100 );
  vec3 colV2 = vec3( 0.0 );
  if ( theme > 0.001 ) {
    vec3 v2Shadow = vec3( 0.032, 0.024, 0.020 );
    vec3 v2Mid    = vec3( 0.145, 0.115, 0.092 );
    vec3 v2Top    = vec3( 0.480, 0.415, 0.335 );

    colV2 = mix( v2Shadow, v2Mid, smoothstep( 0.12, 0.58, topHighlight ) );
    colV2 = mix( colV2, v2Top, smoothstep( 0.50, 0.94, topHighlight ) );
    colV2 += vec3( 0.40, 0.24, 0.10 ) * forwardScatter * ( 0.30 + 0.42 * puff );
  }

  vec3 cloudColor = mix( colV1, colV2, theme );
  vec3 horizonBlendCol = mix( v1Horizon, v2Horizon, theme );

  float horizonBlend = smoothstep( 180.0, 620.0, radialDist );
  cloudColor = mix( cloudColor, horizonBlendCol, horizonBlend * 0.78 );

  float baseAlpha = mix( puff * 0.70, mix( 0.86, 0.98, puff ), uLayerIndex );
  float alpha = baseAlpha * outerFade;

  gl_FragColor = vec4( cloudColor, alpha );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

// ============================================================================
// 4. Multi-Ribbon Volumetric Aurora Borealis Shader (Tall Silky Vertical Silk Curtains
//    with Dark Starry Sky Gaps & Zero Hard Geometry Borders -> Reflects in Mirror Pool!)
// ============================================================================
const AURORA_RIBBON_VERTEX = /* glsl */ `
uniform float uMotionTime;
uniform float uRibbonSeed;

varying vec2 vUv;
varying vec3 vWorldPos;

void main() {
  vUv = uv;
  vec3 pos = position;

  // Graceful sweeping serpentine ribbon folds across the northern sky
  float waveA = sin( uv.x * 12.56637 + uMotionTime * 0.22 + uRibbonSeed * 2.3 );
  float waveB = cos( uv.x * 25.13274 - uMotionTime * 0.15 + uRibbonSeed * 4.1 );
  float radialPush = ( waveA * 22.0 + waveB * 9.5 ) * ( 0.35 + 0.65 * uv.y );

  vec2 radDir = normalize( pos.xz );
  pos.xz += radDir * radialPush;
  // Undulating lower hem curve so curtains arch organically across the horizon
  pos.y += sin( uv.x * 9.42477 + uMotionTime * 0.18 + uRibbonSeed ) * 9.0
         + cos( uv.x * 18.84955 - uMotionTime * 0.12 + uRibbonSeed * 1.7 ) * 4.5;

  vec4 wp = modelMatrix * vec4( pos, 1.0 );
  vWorldPos = wp.xyz;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

const AURORA_RIBBON_FRAGMENT = /* glsl */ `
uniform sampler2D uCloudNoise;
uniform float uMotionTime;
uniform float uThemeMix;
uniform float uAuroraIntensity;
uniform float uRibbonSeed;

varying vec2 vUv;
varying vec3 vWorldPos;

void main() {
  float theme = clamp( uThemeMix, 0.0, 1.0 );

  // STRICT ZERO well inside all 4 geometry edges (completely eliminates any straight horizontal cutoff line!)
  float edgeX = pow( smoothstep( 0.05, 0.22, vUv.x ) * smoothstep( 0.95, 0.78, vUv.x ), 1.8 );
  float edgeY = pow( smoothstep( 0.06, 0.30, vUv.y ), 2.2 ) * pow( smoothstep( 0.92, 0.24, vUv.y ), 2.8 );
  if ( edgeX * edgeY <= 0.0005 ) discard;

  // Tall silky vertical harmonic streaks (10x sleeker vertically than isotropic clouds -> true silk rays!)
  vec2 rayUvA = vec2( vUv.x * 5.2 + uMotionTime * 0.015 + uRibbonSeed * 0.37, vUv.y * 0.032 - uMotionTime * 0.010 );
  vec2 rayUvB = vec2( vUv.x * 16.5 - uMotionTime * 0.022 + uRibbonSeed * 0.71, vUv.y * 0.048 - uMotionTime * 0.016 );
  vec3 nA = texture2D( uCloudNoise, rayUvA ).rgb;
  vec3 nB = texture2D( uCloudNoise, rayUvB ).rgb;

  // Dramatic dark starry sky gaps separating 3-4 graceful swaying curtains (matching lookdev_v1!)
  float curtainGap = smoothstep( 0.46, 0.80, 0.5 + 0.5 * sin( vUv.x * 7.2 + uRibbonSeed * 2.3 + nA.r * 1.1 ) );

  // Fine silky vertical flutes shimmering upward
  float harmonicRay = 0.5 + 0.5 * sin( vUv.x * 46.0 + nA.g * 6.4 + uMotionTime * 0.34 + uRibbonSeed * 3.1 );
  float microSilk = smoothstep( 0.20, 0.88, nB.g * 0.65 + nB.b * 0.35 );
  float verticalSilk = ( 0.20 + 0.80 * pow( harmonicRay, 2.2 ) ) * ( 0.38 + 0.62 * microSilk );

  // Crisp jewel-like luminous lower hem tapering smoothly upward into diaphanous plumes
  float coreBand = smoothstep( 0.08, 0.26, vUv.y ) * smoothstep( 0.68, 0.22, vUv.y );

  // Ethereal jewel-like v1 Aurora palette (linear RGB): crisp emerald-teal hem -> glacial-cyan -> subtle Decem-violet tips
  float v1Energy = 0.0;
  vec3 v1Final = vec3( 0.0 );
  if ( theme < 0.999 ) {
    vec3 emeraldHem   = vec3( 0.055, 0.760, 0.420 );
    vec3 glacialCyan  = vec3( 0.080, 0.520, 0.920 );
    vec3 decemViolet  = vec3( 0.320, 0.145, 0.680 );

    vec3 auroraCol = mix( emeraldHem, glacialCyan, smoothstep( 0.22, 0.56, vUv.y + ( nA.g - 0.5 ) * 0.18 ) );
    auroraCol = mix( auroraCol, decemViolet, smoothstep( 0.48, 0.84, vUv.y ) );

    // Ethereal jewel-like radiance (0.38..1.40 core — crisp & glowing, zero neon green fog!)
    v1Energy = ( 0.38 + 1.02 * coreBand ) * verticalSilk * curtainGap * edgeX * edgeY * max( uAuroraIntensity, 0.0 );
    v1Final = auroraCol * v1Energy * ( 1.0 - theme );
  }

  // v2 Smooth morph into ultra-subtle ember wisps (keeps v2 pitch-charcoal storm sky clean)
  float v2Energy = 0.0;
  vec3 v2Final = vec3( 0.0 );
  if ( theme > 0.001 ) {
    vec3 emberWispCol = mix( vec3( 0.58, 0.12, 0.02 ), vec3( 0.88, 0.36, 0.08 ), coreBand );
    v2Energy = ( 0.06 + 0.14 * coreBand ) * verticalSilk * curtainGap * edgeX * edgeY * 0.22 * theme;
    v2Final = emberWispCol * v2Energy;
  }

  vec3 finalColor = v1Final + v2Final;
  float alpha = clamp( ( v1Energy * ( 1.0 - theme ) + v2Energy ) * 0.68, 0.0, 1.0 );

  gl_FragColor = vec4( finalColor, alpha );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

// ============================================================================
// 5. Volumetric God Rays / Crepuscular Light Shafts Shader
// ============================================================================
const GOD_RAY_VERTEX = /* glsl */ `
varying vec2 vUv;
varying vec3 vWorldPos;
varying vec3 vWorldNormal;

void main() {
  vUv = uv;
  vec4 wp = modelMatrix * vec4( position, 1.0 );
  vWorldPos = wp.xyz;
  vWorldNormal = normalize( mat3( modelMatrix ) * normal );
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

const GOD_RAY_FRAGMENT = /* glsl */ `
uniform sampler2D uCloudNoise;
uniform float uMotionTime;
uniform float uThemeMix;
uniform float uShaftSeed;

varying vec2 vUv;
varying vec3 vWorldPos;
varying vec3 vWorldNormal;

void main() {
  float theme = clamp( uThemeMix, 0.0, 1.0 );

  vec3 N = normalize( vWorldNormal );
  vec3 V = normalize( cameraPosition - vWorldPos );

  // Dissolve cylinder silhouette cleanly from every camera angle
  float facing = abs( dot( N, V ) );
  float edgeSoft = pow( clamp( facing, 0.0, 1.0 ), 2.35 );

  // Strict zero inset at both top and bottom caps (zero visible shaft cap edge)
  float lengthFade = smoothstep( 0.05, 0.30, vUv.y ) * smoothstep( 0.95, 0.18, vUv.y );

  vec2 streakUv = vec2( vUv.x * 2.6 + uMotionTime * 0.012 + uShaftSeed, vUv.y * 0.55 - uMotionTime * 0.020 );
  float streak = texture2D( uCloudNoise, streakUv ).g;
  float rayMod = 0.48 + 0.52 * smoothstep( 0.20, 0.82, streak );

  // v1: subtle icy-gold arctic shafts; v2: dramatic warm amber-gold storm-break shafts
  vec3 v1ShaftCol = mix( vec3( 0.52, 0.74, 0.94 ), vec3( 0.88, 0.80, 0.62 ), 0.34 );
  vec3 v2ShaftCol = mix( vec3( 0.96, 0.50, 0.14 ), vec3( 1.00, 0.72, 0.30 ), 0.52 );
  vec3 shaftCol = mix( v1ShaftCol, v2ShaftCol, theme );

  float camDist = length( cameraPosition - vWorldPos );
  float nearFade = smoothstep( 5.0, 18.0, camDist );

  float intensity = edgeSoft * lengthFade * rayMod * nearFade * mix( 0.09, 0.20, theme );
  gl_FragColor = vec4( shaftCol * intensity, intensity );

  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;

export function createAtmosphereSystem(
  textures: SanctuaryTextureSet,
  shared: SharedSanctuaryUniforms,
): AtmosphereSystem {
  const group = new THREE.Group();
  group.name = 'SanctuaryAtmosphereGroup';

  const geometries: THREE.BufferGeometry[] = [];
  const materials: THREE.Material[] = [];

  const motionTimeUniform = { value: 0 };
  const reducedMotionUniform = { value: 0 };
  const auroraIntensityUniform = { value: 1.0 };

  // --- 1. Stratospheric Sky Dome ---
  const skyGeo = new THREE.SphereGeometry(1400, 48, 32);
  const skyMat = new THREE.ShaderMaterial({
    name: 'SanctuarySkyDomeMaterial',
    uniforms: {
      uCloudNoise: { value: textures.cloudNoiseFbm },
      uTime: shared.uTime,
      uMotionTime: motionTimeUniform,
      uThemeMix: shared.uThemeMix,
      uSunDir: shared.uSunDir,
      uReducedMotion: reducedMotionUniform,
    },
    vertexShader: SKY_DOME_VERTEX,
    fragmentShader: SKY_DOME_FRAGMENT,
    side: THREE.BackSide,
    depthWrite: false,
    fog: false,
  });
  const skyMesh = new THREE.Mesh(skyGeo, skyMat);
  skyMesh.name = 'StratosphericSkyDome';
  skyMesh.renderOrder = -100;
  skyMesh.frustumCulled = false;
  group.add(skyMesh);
  geometries.push(skyGeo);
  materials.push(skyMat);

  // --- 2. Curved Planet Novus Limb Sphere (below cloud sea) ---
  const planetGeo = new THREE.SphereGeometry(860, 64, 40);
  const planetMat = new THREE.ShaderMaterial({
    name: 'PlanetNovusLimbMaterial',
    uniforms: {
      uCloudNoise: { value: textures.cloudNoiseFbm },
      uMotionTime: motionTimeUniform,
      uThemeMix: shared.uThemeMix,
      uSunDir: shared.uSunDir,
    },
    vertexShader: PLANET_NOVUS_VERTEX,
    fragmentShader: PLANET_NOVUS_FRAGMENT,
    transparent: true,
    depthWrite: false,
    fog: false,
  });
  const planetMesh = new THREE.Mesh(planetGeo, planetMat);
  planetMesh.name = 'PlanetNovusLimb';
  planetMesh.position.set(0, -908, 0);
  planetMesh.renderOrder = -90;
  planetMesh.frustumCulled = false;
  group.add(planetMesh);
  geometries.push(planetGeo);
  materials.push(planetMat);

  // --- 3. Backlit Stratospheric Cloud Sea (2 layered discs at y = -34 and y = -48) ---
  const cloudHeights = [-34, -48] as const;
  const cloudGeo = new THREE.PlaneGeometry(1800, 1800, 1, 1);
  geometries.push(cloudGeo);

  cloudHeights.forEach((yPos, idx) => {
    const cloudMat = new THREE.ShaderMaterial({
      name: `StratosphericCloudSeaMaterial_${idx}`,
      uniforms: {
        uCloudNoise: { value: textures.cloudNoiseFbm },
        uMotionTime: motionTimeUniform,
        uThemeMix: shared.uThemeMix,
        uSunDir: shared.uSunDir,
        uLayerIndex: { value: idx },
      },
      vertexShader: CLOUD_SEA_VERTEX,
      fragmentShader: CLOUD_SEA_FRAGMENT,
      transparent: true,
      depthWrite: false,
      fog: false,
    });
    const cloudMesh = new THREE.Mesh(cloudGeo, cloudMat);
    cloudMesh.name = `StratosphericCloudSea_${idx}`;
    cloudMesh.rotation.x = -Math.PI / 2;
    cloudMesh.position.set(0, yPos, 0);
    cloudMesh.renderOrder = -80 - idx * 2;
    cloudMesh.frustumCulled = false;
    group.add(cloudMesh);
    materials.push(cloudMat);
  });

  // --- 4. Multi-Ribbon Volumetric Aurora Borealis (Tall graceful silky curtains towering above curved horizon) ---
  const auroraSpecs = [
    { radius: 235, height: 108, y: 74, thetaStart: Math.PI * 0.56, thetaLength: Math.PI * 0.88, seed: 1.1 },
    { radius: 292, height: 128, y: 92, thetaStart: Math.PI * 0.46, thetaLength: Math.PI * 1.08, seed: 2.9 },
    { radius: 348, height: 140, y: 106, thetaStart: Math.PI * 0.60, thetaLength: Math.PI * 0.86, seed: 4.7 },
  ] as const;

  auroraSpecs.forEach((spec, idx) => {
    const ribbonGeo = new THREE.CylinderGeometry(
      spec.radius,
      spec.radius * 1.04,
      spec.height,
      80,
      10,
      true,
      spec.thetaStart,
      spec.thetaLength,
    );
    const ribbonMat = new THREE.ShaderMaterial({
      name: `AuroraRibbonMaterial_${idx}`,
      uniforms: {
        uCloudNoise: { value: textures.cloudNoiseFbm },
        uMotionTime: motionTimeUniform,
        uThemeMix: shared.uThemeMix,
        uAuroraIntensity: auroraIntensityUniform,
        uRibbonSeed: { value: spec.seed },
      },
      vertexShader: AURORA_RIBBON_VERTEX,
      fragmentShader: AURORA_RIBBON_FRAGMENT,
      side: THREE.DoubleSide,
      transparent: true,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
      fog: false,
    });
    const ribbonMesh = new THREE.Mesh(ribbonGeo, ribbonMat);
    ribbonMesh.name = `AuroraRibbon_${idx}`;
    ribbonMesh.position.set(0, spec.y, 0);
    ribbonMesh.renderOrder = -70 + idx;
    ribbonMesh.frustumCulled = false;
    group.add(ribbonMesh);
    geometries.push(ribbonGeo);
    materials.push(ribbonMat);
  });

  // --- 5. Volumetric God Rays / Light Shafts (4 slanted frustums; tight upper-right storm-break angle in v2) ---
  const godRayGroup = new THREE.Group();
  godRayGroup.name = 'VolumetricGodRaysGroup';
  group.add(godRayGroup);

  const shaftSpecs = [
    { posV1: new THREE.Vector3(-18, 28, -22), posV2: new THREE.Vector3(26, 30, -24), topR: 3.6, bottomR: 12.2, length: 96, seed: 0.4 },
    { posV1: new THREE.Vector3(14, 30, -28), posV2: new THREE.Vector3(42, 34, -32), topR: 4.4, bottomR: 14.5, length: 104, seed: 1.9 },
    { posV1: new THREE.Vector3(-4, 24, -14), posV2: new THREE.Vector3(14, 26, -18), topR: 3.0, bottomR: 10.4, length: 88, seed: 3.3 },
    { posV1: new THREE.Vector3(28, 32, -12), posV2: new THREE.Vector3(52, 36, -16), topR: 4.0, bottomR: 13.0, length: 96, seed: 5.1 },
  ];

  const shaftMeshes: THREE.Mesh[] = [];

  shaftSpecs.forEach((spec, idx) => {
    const shaftGeo = new THREE.CylinderGeometry(spec.topR, spec.bottomR, spec.length, 24, 1, true);
    const shaftMat = new THREE.ShaderMaterial({
      name: `VolumetricGodRayMaterial_${idx}`,
      uniforms: {
        uCloudNoise: { value: textures.cloudNoiseFbm },
        uMotionTime: motionTimeUniform,
        uThemeMix: shared.uThemeMix,
        uShaftSeed: { value: spec.seed },
      },
      vertexShader: GOD_RAY_VERTEX,
      fragmentShader: GOD_RAY_FRAGMENT,
      side: THREE.DoubleSide,
      transparent: true,
      blending: THREE.AdditiveBlending,
      depthWrite: false,
      fog: false,
    });
    const shaftMesh = new THREE.Mesh(shaftGeo, shaftMat);
    shaftMesh.name = `VolumetricGodRay_${idx}`;
    shaftMesh.position.copy(spec.posV1);
    shaftMesh.renderOrder = -60 + idx;
    godRayGroup.add(shaftMesh);
    shaftMeshes.push(shaftMesh);
    geometries.push(shaftGeo);
    materials.push(shaftMat);
  });

  const alignGodRaysToSun = (): void => {
    const t = Math.max(0, Math.min(1, shared.uThemeMix.value));
    _sunAxis.copy(shared.uSunDir.value);
    if (_sunAxis.lengthSq() < 1e-6) {
      _sunAxis.set(-0.46, 0.34, -0.82);
    }
    _sunAxis.normalize();
    if (_sunAxis.y < 0.34) {
      _sunAxis.y = 0.34;
      _sunAxis.normalize();
    }

    _blendedAxis.copy(_sunAxis).lerp(_v2SunBreakAxis, t).normalize();
    _rayQuat.setFromUnitVectors(_upAxis, _blendedAxis);

    for (let i = 0; i < shaftMeshes.length; i++) {
      const shaft = shaftMeshes[i];
      const spec = shaftSpecs[i];
      if (!shaft || !spec) continue;
      shaft.quaternion.copy(_rayQuat);
      shaft.position.copy(spec.posV1).lerp(spec.posV2, t);
    }
  };

  alignGodRaysToSun();

  let lastElapsed = 0;
  let initializedElapsed = false;
  let disposed = false;

  const setAuroraIntensity = (v: number): void => {
    auroraIntensityUniform.value = Math.max(0, Math.min(2.5, v));
  };

  const update = (
    elapsed: number,
    cameraPos: THREE.Vector3,
    _heroPos: THREE.Vector3,
    reducedMotion: boolean,
  ): void => {
    if (disposed) return;

    if (!initializedElapsed) {
      lastElapsed = elapsed;
      initializedElapsed = true;
    }
    const dt = Math.max(0, Math.min(0.1, elapsed - lastElapsed));
    lastElapsed = elapsed;

    reducedMotionUniform.value = reducedMotion ? 1.0 : 0.0;
    motionTimeUniform.value += reducedMotion ? dt * 0.08 : dt;

    skyMesh.position.set(cameraPos.x, 0, cameraPos.z);

    alignGodRaysToSun();
  };

  const dispose = (): void => {
    if (disposed) return;
    disposed = true;
    for (const geo of geometries) {
      geo.dispose();
    }
    for (const mat of materials) {
      mat.dispose();
    }
    geometries.length = 0;
    materials.length = 0;
  };

  return {
    group,
    setAuroraIntensity,
    update,
    dispose,
  };
}
