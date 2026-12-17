import * as THREE from 'three';

/**
 * Full seamless PBR + mask texture bundle for the Ether of Heaven / Cauldron of Ash sanctuary.
 * Albedo maps must use `THREE.SRGBColorSpace`; normal, roughness, mask, and cloud maps use `THREE.NoColorSpace`.
 */
export interface SanctuaryTextureSet {
  glacialIceAlbedo: THREE.Texture;
  glacialIceNormal: THREE.Texture;
  glacialIceCracksMask: THREE.Texture;
  snowNormal: THREE.Texture;
  snowSparkleMask: THREE.Texture;
  basaltNormal: THREE.Texture;
  obsidianNormal: THREE.Texture;
  /** Packed linear masks (NoColorSpace): R = glacialIceRoughness, G = brushedGoldRoughness, B = basaltMagmaMask */
  terrainMasks: THREE.Texture;
  /** Packed sRGB scalar albedo luminance (SRGBColorSpace): R = snowAlbedoLuma, G = basaltAlbedoLuma, B = obsidianAlbedoLuma */
  albedoLuma: THREE.Texture;
  frostPoolMask: THREE.Texture;
  cloudNoiseFbm: THREE.Texture;
}

/**
 * Shared frame-synchronized uniforms consumed across all sanctuary shaders
 * (iceberg, obsidian dais, brushed gold, frozen mirror pool, and atmosphere layers).
 */
export interface SharedSanctuaryUniforms {
  uTime: { value: number };
  /** 0.0 = v1 Ether of Heaven (glacier + snow), 1.0 = v2 Cauldron of Ash (basalt + ash + magma) */
  uThemeMix: { value: number };
  uNovaOrigin: { value: THREE.Vector3 };
  uNovaRadius: { value: number };
  uNovaIntensity: { value: number };
  uNovaColor: { value: THREE.Color };
  uHeroPos: { value: THREE.Vector3 };
  uSunDir: { value: THREE.Vector3 };
  uAuroraTint: { value: THREE.Color };
  uWalkableRadius: { value: number };
}

export interface IcebergMaterialOptions {
  isCrystal?: boolean;
  isInstanced?: boolean;
}

export function createSharedSanctuaryUniforms(): SharedSanctuaryUniforms {
  return {
    uTime: { value: 0 },
    uThemeMix: { value: 0 },
    uNovaOrigin: { value: new THREE.Vector3(0, 0.5, 0) },
    uNovaRadius: { value: 0 },
    uNovaIntensity: { value: 0 },
    uNovaColor: { value: new THREE.Color('#6ee4ff') },
    uHeroPos: { value: new THREE.Vector3(0, 0.5, 0) },
    uSunDir: { value: new THREE.Vector3(-0.46, 0.24, -0.85).normalize() },
    uAuroraTint: { value: new THREE.Color('#5bb8f5') },
    uWalkableRadius: { value: 15.8 },
  };
}

// Shared GLSL helpers: 2-tap seamless biplanar world sampling (zero dynamic indexing, ANGLE/D3D11 safe)
// plus UDN/whiteout world-space normal perturbation so vertical cliffs and icicles never stretch.
const RFO_WORLD_SAMPLING_GLSL = /* glsl */ `
struct RfoBiplanar {
  vec2 uvA;
  vec2 dAdx;
  vec2 dAdy;
  vec2 uvB;
  vec2 dBdx;
  vec2 dBdy;
  float wA;
  float wB;
  int axisA;
  int axisB;
};

RfoBiplanar rfoEmptyBiplanar() {
  RfoBiplanar bp;
  bp.uvA = vec2( 0.0 );
  bp.dAdx = vec2( 0.0 );
  bp.dAdy = vec2( 0.0 );
  bp.uvB = vec2( 0.0 );
  bp.dBdx = vec2( 0.0 );
  bp.dBdy = vec2( 0.0 );
  bp.wA = 1.0;
  bp.wB = 0.0;
  bp.axisA = 1;
  bp.axisB = 0;
  return bp;
}

RfoBiplanar rfoMakeBiplanar( vec3 worldPos, vec3 worldNormal, float scale ) {
  vec3 sp = worldPos * scale;
  vec3 dpdx = dFdx( sp );
  vec3 dpdy = dFdy( sp );
  vec3 an = abs( worldNormal );

  RfoBiplanar bp;
  float majW;
  float medW;

  if ( an.y >= an.x && an.y >= an.z ) {
    bp.uvA = sp.xz; bp.dAdx = dpdx.xz; bp.dAdy = dpdy.xz; bp.axisA = 1; majW = an.y;
    if ( an.x >= an.z ) {
      bp.uvB = sp.zy; bp.dBdx = dpdx.zy; bp.dBdy = dpdy.zy; bp.axisB = 0; medW = an.x;
    } else {
      bp.uvB = sp.xy; bp.dBdx = dpdx.xy; bp.dBdy = dpdy.xy; bp.axisB = 2; medW = an.z;
    }
  } else if ( an.x >= an.y && an.x >= an.z ) {
    bp.uvA = sp.zy; bp.dAdx = dpdx.zy; bp.dAdy = dpdy.zy; bp.axisA = 0; majW = an.x;
    if ( an.y >= an.z ) {
      bp.uvB = sp.xz; bp.dBdx = dpdx.xz; bp.dBdy = dpdy.xz; bp.axisB = 1; medW = an.y;
    } else {
      bp.uvB = sp.xy; bp.dBdx = dpdx.xy; bp.dBdy = dpdy.xy; bp.axisB = 2; medW = an.z;
    }
  } else {
    bp.uvA = sp.xy; bp.dAdx = dpdx.xy; bp.dAdy = dpdy.xy; bp.axisA = 2; majW = an.z;
    if ( an.y >= an.x ) {
      bp.uvB = sp.xz; bp.dBdx = dpdx.xz; bp.dBdy = dpdy.xz; bp.axisB = 1; medW = an.y;
    } else {
      bp.uvB = sp.zy; bp.dBdx = dpdx.zy; bp.dBdy = dpdy.zy; bp.axisB = 0; medW = an.x;
    }
  }

  vec2 w = clamp( ( vec2( majW, medW ) - 0.57735 ) / ( 1.0 - 0.57735 ), 0.0, 1.0 );
  w = pow( w, vec2( 3.5 ) );
  float invSum = 1.0 / max( w.x + w.y, 1e-4 );
  bp.wA = w.x * invSum;
  bp.wB = w.y * invSum;
  return bp;
}

vec4 rfoSampleBiplanar( sampler2D sam, RfoBiplanar bp ) {
  vec4 cA = textureGrad( sam, bp.uvA, bp.dAdx, bp.dAdy );
  vec4 cB = textureGrad( sam, bp.uvB, bp.dBdx, bp.dBdy );
  return cA * bp.wA + cB * bp.wB;
}

vec3 rfoPerturbAxisNormal( vec3 baseN, vec2 tn, int axis, float strength ) {
  vec2 t = tn * strength;
  if ( axis == 1 ) {
    return vec3( baseN.x + t.x, baseN.y, baseN.z + t.y );
  } else if ( axis == 0 ) {
    return vec3( baseN.x, baseN.y + t.y, baseN.z + t.x );
  }
  return vec3( baseN.x + t.x, baseN.y + t.y, baseN.z );
}

vec3 rfoSampleBiplanarNormal( sampler2D sam, RfoBiplanar bp, vec3 baseN, float strength ) {
  vec2 tnA = textureGrad( sam, bp.uvA, bp.dAdx, bp.dAdy ).xy * 2.0 - 1.0;
  vec2 tnB = textureGrad( sam, bp.uvB, bp.dBdx, bp.dBdy ).xy * 2.0 - 1.0;
  vec3 nA = rfoPerturbAxisNormal( baseN, tnA, bp.axisA, strength );
  vec3 nB = rfoPerturbAxisNormal( baseN, tnB, bp.axisB, strength );
  return normalize( nA * bp.wA + nB * bp.wB );
}

vec3 rfoComputeWorldVfx(
  vec3 worldPos,
  float crackBoost,
  float uTime,
  float uThemeMix,
  vec3 uNovaOrigin,
  float uNovaRadius,
  float uNovaIntensity,
  vec3 uNovaColor,
  vec3 uHeroPos,
  float uWalkableRadius
) {
  vec3 vfx = vec3( 0.0 );

  // 1. Expanding Ether Nova shockwave ring illuminating fractures as it sweeps past
  if ( uNovaIntensity > 0.001 ) {
    float novaDist = length( worldPos.xz - uNovaOrigin.xz );
    float novaDelta = abs( novaDist - uNovaRadius );
    float ringCore = exp( -novaDelta * novaDelta * 2.2 );
    float ringTrail = smoothstep( uNovaRadius - 3.8, uNovaRadius, novaDist ) *
                      ( 1.0 - smoothstep( uNovaRadius, uNovaRadius + 0.55, novaDist ) );
    float fractureEcho = 0.55 + 1.45 * clamp( crackBoost, 0.0, 1.0 );
    vec3 novaTint = mix( mix( vec3( 0.08, 0.48, 0.96 ), uNovaColor, 0.55 ), vec3( 1.0, 0.44, 0.12 ), uThemeMix );
    vfx += novaTint * uNovaIntensity * ( ringCore * 2.35 + ringTrail * 0.58 ) * fractureEcho;
  }

  // 2. Cliff-edge rune barrier shimmer when hero approaches within 3.2m of walkable rim
  float heroRadial = length( uHeroPos.xz );
  float heroEdgeProx = smoothstep( uWalkableRadius - 3.2, uWalkableRadius - 0.1, heroRadial );
  if ( heroEdgeProx > 0.002 ) {
    float fragRadial = length( worldPos.xz );
    float edgeDelta = abs( fragRadial - uWalkableRadius );
    float edgeBand = exp( -edgeDelta * edgeDelta * 1.45 ) * smoothstep( -2.2, 0.9, worldPos.y );
    vec2 toHero = worldPos.xz - uHeroPos.xz;
    float localFalloff = exp( -dot( toHero, toHero ) * 0.065 );
    float angle = atan( worldPos.z, worldPos.x );
    float verticalBars = pow( 0.5 + 0.5 * sin( angle * 46.0 + uTime * 1.25 ), 4.0 );
    float hexWave = 0.5 + 0.5 * sin( worldPos.y * 7.8 - uTime * 2.4 + angle * 10.0 );
    vec3 barrierTint = mix( vec3( 0.14, 0.62, 0.98 ), vec3( 0.98, 0.36, 0.12 ), uThemeMix );
    vfx += barrierTint * heroEdgeProx * edgeBand * localFalloff * ( 0.32 + 0.68 * verticalBars * hexWave ) * 1.85;
  }

  return vfx;
}
`;

/**
 * Photorealistic Glacier Ice / Volcanic Basalt & Magma Sanctuary Material.
 * Features 3-layer refracted parallax internal fractures & trapped bubbles, backlit SSS,
 * true FBM-driven wind-carved sastrugi snow with exposed icy patches & diamond sparkle (v1),
 * neutral pitch-charcoal fractured volcanic basalt with drifted ash pockets & sharp branching molten magma veins (v2),
 * plus Ether Nova & cliff-edge rune barrier VFX. Uses `fog: false` with subtle deep twilight/charcoal distance haze.
 */
export function createIcebergMaterial(
  textures: SanctuaryTextureSet,
  shared: SharedSanctuaryUniforms,
  opts?: IcebergMaterialOptions,
): THREE.MeshPhysicalMaterial {
  const isCrystal = opts?.isCrystal === true;

  const material = new THREE.MeshPhysicalMaterial({
    color: 0xffffff,
    vertexColors: true,
    fog: false,
    ior: 1.31,
    roughness: 1.0,
    metalness: 0.02,
    clearcoat: isCrystal ? 0.68 : 0.24,
    clearcoatRoughness: isCrystal ? 0.09 : 0.18,
    envMapIntensity: isCrystal ? 1.35 : 0.96,
    map: textures.glacialIceAlbedo,
    normalMap: textures.glacialIceNormal,
  });

  material.customProgramCacheKey = () => (isCrystal ? 'rfo-crystal-v4' : 'rfo-iceberg-v4');

  material.onBeforeCompile = (shader) => {
    shader.uniforms.uTime = shared.uTime;
    shader.uniforms.uThemeMix = shared.uThemeMix;
    shader.uniforms.uNovaOrigin = shared.uNovaOrigin;
    shader.uniforms.uNovaRadius = shared.uNovaRadius;
    shader.uniforms.uNovaIntensity = shared.uNovaIntensity;
    shader.uniforms.uNovaColor = shared.uNovaColor;
    shader.uniforms.uHeroPos = shared.uHeroPos;
    shader.uniforms.uSunDir = shared.uSunDir;
    shader.uniforms.uAuroraTint = shared.uAuroraTint;
    shader.uniforms.uWalkableRadius = shared.uWalkableRadius;

    shader.uniforms.uIceCracksMask = { value: textures.glacialIceCracksMask };
    shader.uniforms.uSnowNormal = { value: textures.snowNormal };
    shader.uniforms.uSnowSparkleMask = { value: textures.snowSparkleMask };
    shader.uniforms.uBasaltNormal = { value: textures.basaltNormal };
    shader.uniforms.uTerrainMasks = { value: textures.terrainMasks };
    shader.uniforms.uAlbedoLuma = { value: textures.albedoLuma };
    shader.uniforms.uCloudNoise = { value: textures.cloudNoiseFbm };
    shader.uniforms.uIsCrystal = { value: isCrystal ? 1.0 : 0.0 };

    // --- Vertex Shader Patches (Three.js r187 meshphysical) ---
    shader.vertexShader = shader.vertexShader
      .replace(
        '#include <common>',
        /* glsl */ `
        #include <common>
        varying vec3 vRfoWorldPos;
        varying vec3 vRfoWorldNormal;
        varying vec3 vRfoViewPos;
        varying vec4 vMask;
        `,
      )
      .replace(
        '#include <color_vertex>',
        /* glsl */ `
        #include <color_vertex>
        #ifdef USE_COLOR_ALPHA
          vMask = color;
        #elif defined( USE_COLOR )
          vMask = vec4( color, 1.0 );
        #else
          vMask = vec4( 0.0, 0.5, 0.35, 1.0 );
        #endif
        `,
      )
      .replace(
        '#include <worldpos_vertex>',
        /* glsl */ `
        #include <worldpos_vertex>
        vec4 rfoWp = vec4( transformed, 1.0 );
        vec3 rfoWn = objectNormal;
        #ifdef USE_BATCHING
          rfoWp = batchingMatrix * rfoWp;
          mat3 rfoBm = mat3( batchingMatrix );
          rfoWn /= max( vec3( dot( rfoBm[0], rfoBm[0] ), dot( rfoBm[1], rfoBm[1] ), dot( rfoBm[2], rfoBm[2] ) ), vec3( 1e-6 ) );
          rfoWn = rfoBm * rfoWn;
        #endif
        #ifdef USE_INSTANCING
          rfoWp = instanceMatrix * rfoWp;
          mat3 rfoIm = mat3( instanceMatrix );
          rfoWn /= max( vec3( dot( rfoIm[0], rfoIm[0] ), dot( rfoIm[1], rfoIm[1] ), dot( rfoIm[2], rfoIm[2] ) ), vec3( 1e-6 ) );
          rfoWn = rfoIm * rfoWn;
        #endif
        rfoWp = modelMatrix * rfoWp;
        mat3 rfoMm = mat3( modelMatrix );
        rfoWn /= max( vec3( dot( rfoMm[0], rfoMm[0] ), dot( rfoMm[1], rfoMm[1] ), dot( rfoMm[2], rfoMm[2] ) ), vec3( 1e-6 ) );
        rfoWn = normalize( rfoMm * rfoWn );
        vRfoWorldPos = rfoWp.xyz;
        vRfoWorldNormal = rfoWn;
        vRfoViewPos = -mvPosition.xyz;
        `,
      );

    // --- Fragment Shader Patches (Three.js r187 meshphysical) ---
    shader.fragmentShader = shader.fragmentShader
      .replace(
        '#include <common>',
        /* glsl */ `
        #include <common>
        uniform float uTime;
        uniform float uThemeMix;
        uniform vec3 uNovaOrigin;
        uniform float uNovaRadius;
        uniform float uNovaIntensity;
        uniform vec3 uNovaColor;
        uniform vec3 uHeroPos;
        uniform vec3 uSunDir;
        uniform vec3 uAuroraTint;
        uniform float uWalkableRadius;
        uniform float uIsCrystal;

        uniform sampler2D uIceCracksMask;
        uniform sampler2D uSnowNormal;
        uniform sampler2D uSnowSparkleMask;
        uniform sampler2D uBasaltNormal;
        uniform sampler2D uTerrainMasks;
        uniform sampler2D uAlbedoLuma;
        uniform sampler2D uCloudNoise;

        varying vec3 vRfoWorldPos;
        varying vec3 vRfoWorldNormal;
        varying vec3 vRfoViewPos;
        varying vec4 vMask;

        ${RFO_WORLD_SAMPLING_GLSL}
        `,
      )
      .replace(
        '#include <map_fragment>',
        /* glsl */ `
        vec3 rfoWorldN = length( vRfoWorldNormal ) > 1e-5 ? normalize( vRfoWorldNormal ) : vec3( 0.0, 1.0, 0.0 );
        vec3 rfoVw = normalize( cameraPosition - vRfoWorldPos );
        vec3 rfoSunL = normalize( uSunDir );

        float rfoTheme = clamp( uThemeMix, 0.0, 1.0 );
        float rfoCrystal = uIsCrystal;

        // Shared biplanar crack frame (used by v1 parallax layer 0 & v2 magma vein break)
        float crackScale = mix( 0.21, 0.32, rfoCrystal );
        RfoBiplanar bpCrack0 = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, crackScale );

        // True high-contrast multi-octave FBM wind-drift field warped diagonally along the prevailing wind axis
        vec2 windUvA = vec2( vRfoWorldPos.x * 0.045 + vRfoWorldPos.z * 0.018, vRfoWorldPos.z * 0.036 - vRfoWorldPos.x * 0.014 );
        vec2 windUvB = vec2( vRfoWorldPos.x * 0.115 - vRfoWorldPos.z * 0.042, vRfoWorldPos.z * 0.098 + vRfoWorldPos.x * 0.035 );
        vec3 fbmDriftA = texture2D( uCloudNoise, windUvA ).rgb;
        vec3 fbmDriftB = texture2D( uCloudNoise, windUvB ).rgb;

        vec2 snowMacroUv = vRfoWorldPos.xz * 0.075 + vec2( vRfoWorldPos.z * 0.026, -vRfoWorldPos.x * 0.020 );
        vec2 snowMicroUv = vRfoWorldPos.xz * 0.36;
        vec3 snowMacroN = texture2D( uSnowNormal, snowMacroUv ).rgb;

        float macroDrift = clamp( fbmDriftA.r * 0.56 + fbmDriftB.g * 0.32 + ( snowMacroN.r - 0.5 ) * 0.30 + fbmDriftB.b * 0.12, 0.0, 1.0 );

        // Slope-aware snow ledge weight — sharply cleared inside vMask.r canyons so sapphire crevices & magma veins cut deep
        float canyonCut = smoothstep( 0.14, 0.58, vMask.r );

        // Theme-branched state (cleanly initialized so steady-state frames skip unused theme texture fetches)
        RfoBiplanar bpIce = rfoEmptyBiplanar();
        RfoBiplanar bpBasaltMacro = rfoEmptyBiplanar();
        RfoBiplanar bpBasaltMicro = rfoEmptyBiplanar();

        float rfoIcePatch = 0.0;
        float rfoSnowWeight = 0.0;
        float shallowCrack = 0.0;
        float midHairline = 0.0;
        float deepFissure = 0.0;
        float rfoCrackCombined = 0.0;

        vec3 deepSapphire = vec3( 0.0018, 0.0155, 0.0420 ); // #041c30 linear
        vec3 glacialCyan  = vec3( 0.0140, 0.4750, 0.8250 ); // #1bb8eb linear
        vec3 v1Albedo = vec3( 0.0 );

        // --- v1 Ether of Heaven: Glacial Ice, 3-Layer Refracted Parallax Cracks & Sastrugi Snow ---
        // Warp-coherent uniform branch skips all v1 glacial/snow/parallax fetches when uThemeMix == 1.0
        if ( rfoTheme < 0.999 ) {
          float baseScale = mix( 0.16, 0.24, rfoCrystal );
          bpIce = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, baseScale );

          float rawSnowWeight = smoothstep( 0.54, 0.82, rfoWorldN.y + ( vMask.g - 0.5 ) * 0.62 ) * ( 1.0 - canyonCut * 0.94 );
          // Wind-scoured exposed glistening ice patches peek cleanly through snow across the plateau
          rfoIcePatch = smoothstep( 0.68, 0.86, macroDrift ) * ( 1.0 - vMask.r * 0.65 ) * rawSnowWeight;
          rfoSnowWeight = rawSnowWeight * mix( 1.0, 0.20, rfoCrystal ) * ( 1.0 - rfoIcePatch * 0.72 );

          // --- 3-layer refracted parallax internal glacier fracture depth (ior = 1.31) ---
          vec3 rfoRefracted = refract( -rfoVw, rfoWorldN, 1.0 / 1.31 );
          if ( dot( rfoRefracted, rfoRefracted ) < 1e-4 ) {
            rfoRefracted = -rfoVw;
          }
          RfoBiplanar bpCrack1 = rfoMakeBiplanar( vRfoWorldPos + rfoRefracted * 0.18, rfoWorldN, crackScale );
          RfoBiplanar bpCrack2 = rfoMakeBiplanar( vRfoWorldPos + rfoRefracted * 0.38, rfoWorldN, crackScale );

          vec3 crackSample0 = rfoSampleBiplanar( uIceCracksMask, bpCrack0 ).rgb;
          vec3 crackSample1 = rfoSampleBiplanar( uIceCracksMask, bpCrack1 ).rgb;
          vec3 crackSample2 = rfoSampleBiplanar( uIceCracksMask, bpCrack2 ).rgb;

          shallowCrack = crackSample0.r;
          midHairline = crackSample1.g;
          deepFissure = crackSample2.r;
          float trappedBubbles = clamp( crackSample1.b * 0.65 + crackSample2.b * 0.55, 0.0, 1.0 );
          rfoCrackCombined = clamp( shallowCrack * 0.62 + midHairline * 0.45 + deepFissure * 0.38, 0.0, 1.0 );

          // --- v1 Glacial Ice Albedo (deep translucent sapphire #041c30 -> glowing cyan #1bb8eb) ---
          #ifdef USE_MAP
            vec3 iceTex = rfoSampleBiplanar( map, bpIce ).rgb;
          #else
            vec3 iceTex = vec3( 0.20, 0.46, 0.64 );
          #endif
          vec3 frostCrackTint = vec3( 0.34, 0.72, 0.90 );

          vec3 iceBase = mix( deepSapphire, iceTex * vec3( 0.58, 0.84, 1.00 ), 0.72 );
          iceBase = mix( iceBase, deepSapphire * 0.45, clamp( deepFissure * 0.60 + canyonCut * 0.52, 0.0, 0.88 ) );
          iceBase += glacialCyan * ( midHairline * 0.28 + deepFissure * 0.16 + canyonCut * 0.12 );
          iceBase = mix( iceBase, frostCrackTint, shallowCrack * 0.42 );
          iceBase += vec3( 0.18, 0.42, 0.58 ) * trappedBubbles * ( 0.24 + 0.26 * rfoCrystal );

          if ( rfoCrystal > 0.5 ) {
            iceBase = mix( iceBase, vec3( 0.10, 0.48, 0.76 ), 0.32 );
          }

          // --- v1 Dramatic Wind-Carved Sastrugi Snow (#88a7c7 troughs vs #e6f0fa sunlit crests, < 0.89 luma) ---
          float snowLuma = texture2D( uAlbedoLuma, vRfoWorldPos.xz * 0.22 ).r;
          vec3 snowTroughBlue = vec3( 0.235, 0.375, 0.555 ); // #88a7c7 linear
          vec3 snowCrestWhite = vec3( 0.765, 0.840, 0.885 ); // #e6f0fa linear-safe (< 0.89, zero bloom blowout)
          float driftShade = smoothstep( 0.24, 0.78, macroDrift );
          float microGrain = 0.88 + 0.18 * smoothstep( 0.52, 0.96, snowLuma ) + ( fbmDriftB.b - 0.5 ) * 0.08;
          vec3 snowColor = mix( snowTroughBlue, snowCrestWhite, driftShade ) * microGrain;
          // Sculpted lip shading along canyon walls
          snowColor = mix( snowColor, snowTroughBlue * 0.76, smoothstep( 0.04, 0.24, vMask.r ) * 0.62 );

          v1Albedo = mix( iceBase, snowColor, rfoSnowWeight );
        }

        // --- v2 Neutral Pitch-Charcoal Fractured Volcanic Basalt + Drifted Organic Ash Pockets (~30-40%) ---
        // Warp-coherent uniform branch skips all v2 basalt/ash fetches when uThemeMix == 0.0
        float basaltStrata = 0.0;
        float rfoAshWeight = 0.0;
        vec3 v2Albedo = vec3( 0.0 );
        if ( rfoTheme > 0.001 ) {
          bpBasaltMacro = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, 0.14 );
          bpBasaltMicro = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, 0.36 );
          RfoBiplanar bpRockFbm = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, 0.16 );

          float basaltMacroLuma = rfoSampleBiplanar( uAlbedoLuma, bpBasaltMacro ).g;
          float basaltMicroLuma = rfoSampleBiplanar( uAlbedoLuma, bpBasaltMicro ).g;
          vec3 rockFbmTex = rfoSampleBiplanar( uCloudNoise, bpRockFbm ).rgb;

          // Remap dark basalt textures to full contrast so rugged stone grain reads crisply on plateau AND cliffs!
          float macroGrain = smoothstep( 0.03, 0.36, basaltMacroLuma );
          float microGrainB = smoothstep( 0.03, 0.38, basaltMicroLuma );
          basaltStrata = clamp( macroGrain * 0.45 + microGrainB * 0.35 + rockFbmTex.r * 0.20, 0.0, 1.0 );

          // Cold neutral pitch-charcoal obsidian-basalt (ZERO warm brown/rust clay tint!)
          vec3 basaltDark = vec3( 0.0022, 0.0022, 0.0024 );
          vec3 basaltMid  = vec3( 0.0150, 0.0145, 0.0140 );
          vec3 basaltLight = vec3( 0.0300, 0.0290, 0.0285 );
          vec3 basaltRock = mix( basaltDark, basaltMid, smoothstep( 0.12, 0.72, basaltStrata ) );
          basaltRock = mix( basaltRock, basaltLight, smoothstep( 0.70, 0.96, basaltStrata ) * 0.65 );
          // Keep v2 crystal spires dark cold smoky volcanic basalt-obsidian (zero rust-orange wash)
          basaltRock *= mix( 1.0, 0.74, rfoCrystal );
          // Charred black volcanic soot lining deep canyons
          basaltRock *= mix( 1.0, 0.32, canyonCut * 0.78 );

          // Restrict pale-neutral volcanic ash strictly to drifted organic wind pockets (~30-40% of flat upper ledges)
          rfoAshWeight = smoothstep( 0.56, 0.82, macroDrift )
                       * smoothstep( 0.76, 0.92, rfoWorldN.y )
                       * ( 1.0 - canyonCut )
                       * mix( 0.62, 0.0, rfoCrystal );
          vec3 paleNeutralAsh = vec3( 0.095, 0.090, 0.086 ) * ( 0.78 + 0.44 * basaltStrata );
          v2Albedo = mix( basaltRock, paleNeutralAsh, rfoAshWeight );
        }

        vec3 finalAlbedo = mix( v1Albedo, v2Albedo, rfoTheme );
        diffuseColor.rgb = min( finalAlbedo, vec3( 0.89 ) );
        `,
      )
      .replace(
        '#include <color_fragment>',
        /* glsl */ `
        // Bypass default diffuseColor *= vColor because vertex color stores (canyon, snow, SSS, AO) data masks.
        `,
      )
      .replace(
        '#include <roughnessmap_fragment>',
        /* glsl */ `
        float roughnessFactor = roughness;
        float v1Rough = 0.28;
        if ( rfoTheme < 0.999 ) {
          float iceRoughTex = rfoSampleBiplanar( uTerrainMasks, bpIce ).r;
          // Floor non-crystal ice roughness at 0.18 to eliminate blown-out single-corner specular hotspots
          float iceRough = mix( clamp( iceRoughTex * 0.68 + shallowCrack * 0.18, 0.18, 0.62 ), 0.12, rfoCrystal );
          float snowRough = mix( 0.86, 0.24, rfoIcePatch * 0.82 );
          v1Rough = mix( iceRough, snowRough, rfoSnowWeight );
        }

        float v2Rough = 0.72;
        if ( rfoTheme > 0.001 ) {
          // Rugged high-contrast stone roughness (0.56..0.92) on basalt plateau, cliffs, and v2 basalt-obsidian spires
          float basaltRough = mix( clamp( 0.56 + ( 1.0 - basaltStrata ) * 0.36, 0.56, 0.92 ), clamp( 0.48 + ( 1.0 - basaltStrata ) * 0.30, 0.48, 0.78 ), rfoCrystal );
          v2Rough = mix( basaltRough, 0.94, rfoAshWeight );
        }
        roughnessFactor = mix( v1Rough, v2Rough, rfoTheme );
        `,
      )
      .replace(
        '#include <normal_fragment_maps>',
        /* glsl */ `
        // Sculpted macro + micro wind-carved sastrugi normal relief (skipped on bare v2 basalt cliffs)
        vec3 rfoSnowNormW = rfoWorldN;
        if ( rfoTheme < 0.999 || rfoAshWeight > 0.001 ) {
          vec3 snowMicroN = texture2D( uSnowNormal, snowMicroUv ).rgb;
          vec2 snMacroTn = ( snowMacroN.xy * 2.0 - 1.0 ) * 1.85;
          vec2 snMicroTn = ( snowMicroN.xy * 2.0 - 1.0 ) * 0.95;
          vec2 fbmSlope = vec2( fbmDriftA.g - 0.5, fbmDriftA.b - 0.5 ) * 0.65;
          vec2 snCombined = snMacroTn + snMicroTn + fbmSlope;
          rfoSnowNormW = normalize( vec3( rfoWorldN.x + snCombined.x, rfoWorldN.y, rfoWorldN.z + snCombined.y ) );
        }

        vec3 rfoV1NormW = rfoWorldN;
        if ( rfoTheme < 0.999 ) {
          vec3 rfoIceNormW = rfoWorldN;
          #ifdef USE_NORMALMAP
            rfoIceNormW = rfoSampleBiplanarNormal( normalMap, bpIce, rfoWorldN, mix( 0.95, 0.58, rfoCrystal ) );
          #endif
          rfoV1NormW = normalize( mix( rfoIceNormW, rfoSnowNormW, rfoSnowWeight ) );
        }

        vec3 rfoV2NormW = rfoWorldN;
        if ( rfoTheme > 0.001 ) {
          // Rugged multi-scale fractured volcanic basalt normal relief across plateau, cliffs, and spires
          vec3 rfoBasaltMacroN = rfoSampleBiplanarNormal( uBasaltNormal, bpBasaltMacro, rfoWorldN, mix( 1.75, 1.15, rfoCrystal ) );
          vec3 rfoBasaltMicroN = rfoSampleBiplanarNormal( uBasaltNormal, bpBasaltMicro, rfoBasaltMacroN, mix( 0.95, 0.62, rfoCrystal ) );
          rfoV2NormW = normalize( mix( rfoBasaltMicroN, rfoSnowNormW, rfoAshWeight * 0.32 ) );
        }

        vec3 rfoFinalNormW = normalize( mix( rfoV1NormW, rfoV2NormW, rfoTheme ) );
        normal = normalize( ( viewMatrix * vec4( rfoFinalNormW, 0.0 ) ).xyz );
        `,
      )
      .replace(
        '#include <emissivemap_fragment>',
        /* glsl */ `
        #include <emissivemap_fragment>

        float rfoNdotV = saturate( dot( rfoFinalNormW, rfoVw ) );
        float rfoFresnel = pow( 1.0 - rfoNdotV, 4.0 );

        // --- 1 & 2. v1 Deep Translucent Sapphire-to-Cyan SSS, Fresnel & Snow Diamond Micro-Sparkle ---
        vec3 v1Sss = vec3( 0.0 );
        vec3 v1FresnelGlow = vec3( 0.0 );
        vec3 snowGlitter = vec3( 0.0 );
        if ( rfoTheme < 0.999 ) {
          float wrapDiff = saturate( ( dot( rfoFinalNormW, rfoSunL ) + 0.55 ) / 1.55 );
          float backScatter = pow( clamp( dot( -rfoVw, rfoSunL + rfoFinalNormW * 0.35 ), 0.0, 1.0 ), 3.0 );
          float edgeThinness = clamp( vMask.b * 0.88 + canyonCut * 0.55 + rfoFresnel * 0.42 + rfoCrystal * 0.48, 0.0, 1.45 );
          vec3 sssTint = mix( deepSapphire * 2.4, glacialCyan, saturate( backScatter * 0.85 + edgeThinness * 0.58 ) );
          float sssMask = ( 1.0 - rfoSnowWeight * 0.90 ) * ( 1.0 - rfoTheme );
          float sssPower = ( wrapDiff * 0.24 + backScatter * 0.72 + canyonCut * 0.28 ) * edgeThinness * mix( 0.68, 1.05, rfoCrystal );
          v1Sss = sssTint * sssPower * sssMask;
          v1Sss += glacialCyan * ( midHairline * 0.18 + deepFissure * 0.16 + canyonCut * 0.14 ) * ( 0.38 + 0.62 * backScatter ) * sssMask;
          vec3 prismTint = mix( uAuroraTint, vec3( 0.26, 0.82, 1.0 ), rfoCrystal * 0.55 );
          v1FresnelGlow = prismTint * rfoFresnel * mix( 0.18, 0.62, rfoCrystal ) * ( 1.0 - rfoSnowWeight * 0.80 ) * ( 1.0 - rfoTheme );

          float rfoSparkle = 0.0;
          if ( rfoSnowWeight > 0.05 && rfoTheme < 0.98 ) {
            vec3 halfV = normalize( rfoVw + rfoSunL );
            vec3 spN1 = normalize( texture2D( uSnowSparkleMask, vRfoWorldPos.xz * 2.35 ).rgb * 2.0 - 1.0 );
            vec3 spN2 = normalize( texture2D( uSnowSparkleMask, vRfoWorldPos.xz * 4.60 + vec2( 0.37, 0.61 ) ).rgb * 2.0 - 1.0 );
            float gl1 = pow( saturate( dot( spN1, halfV ) ), 56.0 );
            float gl2 = pow( saturate( dot( spN2, halfV ) ), 72.0 );
            float camDist = length( vRfoViewPos );
            float distFade = exp( -camDist * 0.032 );
            float sunGate = saturate( dot( rfoFinalNormW, rfoSunL ) + 0.35 );
            rfoSparkle = ( gl1 * 0.78 + gl2 * 1.18 ) * rfoSnowWeight * ( 1.0 - rfoTheme ) * sunGate * distFade;
          }
          snowGlitter = vec3( 0.78, 0.92, 1.0 ) * min( rfoSparkle, 1.12 );
        }

        // --- 3. v2 Sharp Branching Molten Magma Cracks & Canyon Veins (Zero Cream-White Blowout!) ---
        vec3 v2Magma = vec3( 0.0 );
        float rfoNovaCrack = rfoCrackCombined;
        if ( rfoTheme > 0.001 ) {
          float magmaMacro = rfoSampleBiplanar( uTerrainMasks, bpBasaltMacro ).b;
          float magmaMicro = rfoSampleBiplanar( uTerrainMasks, bpBasaltMicro ).b;
          float magmaVein = max( magmaMacro, magmaMicro * 0.88 );
          float veinBreak = rfoTheme < 0.999 ? shallowCrack : rfoSampleBiplanar( uIceCracksMask, bpCrack0 ).r;
          float crackField = max( magmaVein, veinBreak * 0.82 );
          rfoNovaCrack = mix( rfoCrackCombined, crackField, rfoTheme );

          float radialD = length( vRfoWorldPos.xz );
          float flowWave = 0.78 + 0.22 * sin( uTime * 1.35 - radialD * 0.42 + magmaMacro * 5.8 + vRfoWorldPos.y * 0.6 );

          // Gate strictly through sharp branching crack veins so dark cooled basalt crust covers ~60-70% of canyon floors!
          float canyonDeep = smoothstep( 0.46, 0.94, vMask.r );
          float peakGate = 1.0 - smoothstep( 0.35, 2.2, vRfoWorldPos.y ) * 0.88;
          float canyonFloorRiver = canyonDeep * smoothstep( 0.38, 0.78, crackField ) * peakGate;

          // Razor-thin glowing hairline veins along vertical cliffs & peak bases (no wide blotches!)
          float verticalCliff = 1.0 - abs( rfoWorldN.y );
          float cliffVeins = smoothstep( 0.66, 0.92, crackField )
                           * smoothstep( 0.18, 0.58, verticalCliff + canyonDeep * 0.55 )
                           * ( 1.0 - rfoAshWeight * 0.92 )
                           * mix( 1.0, 0.45, rfoCrystal );

          float lavaMask = clamp( canyonFloorRiver + cliffVeins * 0.85, 0.0, 1.0 );
          float coreHeat = saturate( max( canyonFloorRiver, cliffVeins ) * smoothstep( 0.36, 0.92, crackField ) );

          // Saturated fiery crimson-orange-gold ramp (low blue channel keeps AgX blazing orange-gold, NEVER pastel white!)
          vec3 magmaCrimson = vec3( 0.42, 0.012, 0.002 );
          vec3 magmaOrange  = vec3( 1.00, 0.130, 0.006 );
          vec3 magmaGold    = vec3( 1.00, 0.440, 0.032 );

          vec3 lavaCol = mix( magmaCrimson, magmaOrange, smoothstep( 0.14, 0.58, coreHeat ) );
          lavaCol = mix( lavaCol, magmaGold, smoothstep( 0.58, 0.95, coreHeat ) );

          float hdrStrength = mix( 0.85, 2.25, pow( coreHeat, 1.9 ) ) * flowWave;
          v2Magma = lavaCol * lavaMask * hdrStrength * rfoTheme;

          // Subtle fiery orange-red bounce on steep canyon walls flanking the molten veins
          float wallBounce = smoothstep( 0.14, 0.52, vMask.r ) * ( 1.0 - lavaMask ) * verticalCliff * peakGate;
          v2Magma += vec3( 0.55, 0.08, 0.01 ) * wallBounce * 0.35 * flowWave * rfoTheme;

          // Whisper-subtle steep grazing highlight on v2 dark basalt-obsidian spires (zero orange face wash!)
          if ( rfoCrystal > 0.5 ) {
            float steepRim = pow( 1.0 - rfoNdotV, 5.5 );
            v2Magma += magmaOrange * steepRim * 0.24 * rfoTheme;
          }
        }

        // --- 4. Shared World VFX (Ether Nova Sweep & Cliff-Edge Rune Barrier) ---
        vec3 worldVfx = rfoComputeWorldVfx(
          vRfoWorldPos,
          rfoNovaCrack + vMask.r * 0.65,
          uTime,
          uThemeMix,
          uNovaOrigin,
          uNovaRadius,
          uNovaIntensity,
          uNovaColor,
          uHeroPos,
          uWalkableRadius
        );

        totalEmissiveRadiance += v1Sss + v1FresnelGlow + snowGlitter + v2Magma + worldVfx;
        `,
      )
      .replace(
        '#include <lights_physical_fragment>',
        /* glsl */ `
        #include <lights_physical_fragment>
        #ifdef USE_CLEARCOAT
          float v1Cc = mix( mix( 0.24, 0.68, rfoCrystal ), rfoIcePatch * 0.36, rfoSnowWeight );
          float v2Cc = mix( mix( 0.04, 0.06, rfoCrystal ), 0.0, rfoAshWeight );
          material.clearcoat = saturate( mix( v1Cc, v2Cc, rfoTheme ) );
          float v1CcRough = mix( 0.18, 0.09, rfoCrystal );
          float v2CcRough = mix( 0.34, 0.28, rfoCrystal );
          material.clearcoatRoughness = clamp( mix( v1CcRough, v2CcRough, rfoTheme ) + geometryRoughness, 0.045, 1.0 );
        #endif
        `,
      )
      .replace(
        '#include <aomap_fragment>',
        /* glsl */ `
        #include <aomap_fragment>
        float rfoVertexAo = mix( 0.48, 1.0, saturate( vMask.a ) );
        reflectedLight.indirectDiffuse *= rfoVertexAo;
        reflectedLight.indirectSpecular *= mix( 0.68, 1.0, rfoVertexAo );
        `,
      )
      .replace(
        '#include <dithering_fragment>',
        /* glsl */ `
        // Subtle art-directed deep twilight (#0a1a2e) / charcoal (#110805) aerial perspective strictly on far cliffs (>72m)
        float rfoFarDist = length( vRfoViewPos );
        float rfoAerial = smoothstep( 72.0, 260.0, rfoFarDist ) * 0.32;
        vec3 rfoFarCol = mix( vec3( 0.0045, 0.0145, 0.0360 ), vec3( 0.0068, 0.0028, 0.0018 ), rfoTheme );
        gl_FragColor.rgb = mix( gl_FragColor.rgb, rfoFarCol, rfoAerial );
        #include <dithering_fragment>
        `,
      );
  };

  return material;
}

/**
 * Rich Velvety Dark Obsidian Dais & Bastion Stair Material (`#05070c`).
 * Zero clearcoat / low specularIntensity (0.24) / low envMapIntensity (0.18) prevents overhead PMREM zenith
 * grazing washout so horizontal dais rings & stairs stay pitch-charcoal obsidian matching `Obelisk_Body` in BOTH v1 & v2!
 */
export function createObsidianDaisMaterial(
  textures: SanctuaryTextureSet,
  shared: SharedSanctuaryUniforms,
): THREE.MeshPhysicalMaterial {
  const material = new THREE.MeshPhysicalMaterial({
    color: 0xffffff,
    fog: false,
    roughness: 0.56,
    metalness: 0.06,
    specularIntensity: 0.24,
    clearcoat: 0.0,
    envMapIntensity: 0.18,
    map: textures.albedoLuma,
    normalMap: textures.obsidianNormal,
  });

  material.customProgramCacheKey = () => 'rfo-obsidian-dais-v4';

  material.onBeforeCompile = (shader) => {
    shader.uniforms.uTime = shared.uTime;
    shader.uniforms.uThemeMix = shared.uThemeMix;
    shader.uniforms.uNovaOrigin = shared.uNovaOrigin;
    shader.uniforms.uNovaRadius = shared.uNovaRadius;
    shader.uniforms.uNovaIntensity = shared.uNovaIntensity;
    shader.uniforms.uNovaColor = shared.uNovaColor;
    shader.uniforms.uHeroPos = shared.uHeroPos;
    shader.uniforms.uAuroraTint = shared.uAuroraTint;
    shader.uniforms.uWalkableRadius = shared.uWalkableRadius;
    shader.uniforms.uTerrainMasks = { value: textures.terrainMasks };

    shader.vertexShader = shader.vertexShader
      .replace(
        '#include <common>',
        /* glsl */ `
        #include <common>
        varying vec3 vRfoWorldPos;
        varying vec3 vRfoWorldNormal;
        `,
      )
      .replace(
        '#include <worldpos_vertex>',
        /* glsl */ `
        #include <worldpos_vertex>
        vec4 rfoWp = vec4( transformed, 1.0 );
        vec3 rfoWn = objectNormal;
        #ifdef USE_BATCHING
          rfoWp = batchingMatrix * rfoWp;
          rfoWn = mat3( batchingMatrix ) * rfoWn;
        #endif
        #ifdef USE_INSTANCING
          rfoWp = instanceMatrix * rfoWp;
          rfoWn = mat3( instanceMatrix ) * rfoWn;
        #endif
        rfoWp = modelMatrix * rfoWp;
        mat3 rfoMm = mat3( modelMatrix );
        rfoWn /= max( vec3( dot( rfoMm[0], rfoMm[0] ), dot( rfoMm[1], rfoMm[1] ), dot( rfoMm[2], rfoMm[2] ) ), vec3( 1e-6 ) );
        rfoWn = normalize( rfoMm * rfoWn );
        vRfoWorldPos = rfoWp.xyz;
        vRfoWorldNormal = rfoWn;
        `,
      );

    shader.fragmentShader = shader.fragmentShader
      .replace(
        '#include <common>',
        /* glsl */ `
        #include <common>
        uniform float uTime;
        uniform float uThemeMix;
        uniform vec3 uNovaOrigin;
        uniform float uNovaRadius;
        uniform float uNovaIntensity;
        uniform vec3 uNovaColor;
        uniform vec3 uHeroPos;
        uniform vec3 uAuroraTint;
        uniform float uWalkableRadius;
        uniform sampler2D uTerrainMasks;

        varying vec3 vRfoWorldPos;
        varying vec3 vRfoWorldNormal;

        ${RFO_WORLD_SAMPLING_GLSL}
        `,
      )
      .replace(
        '#include <map_fragment>',
        /* glsl */ `
        vec3 rfoWorldN = length( vRfoWorldNormal ) > 1e-5 ? normalize( vRfoWorldNormal ) : vec3( 0.0, 1.0, 0.0 );
        float rfoTheme = clamp( uThemeMix, 0.0, 1.0 );
        RfoBiplanar bpObs = rfoMakeBiplanar( vRfoWorldPos, rfoWorldN, 0.38 );

        #ifdef USE_MAP
          float stoneLuma = rfoSampleBiplanar( map, bpObs ).b;
        #else
          float stoneLuma = 0.015;
        #endif

        // Velvety pitch charcoal-obsidian in BOTH v1 and v2 matching Obelisk_Body (zero concrete-grey or blue wash!)
        vec3 deepObsV1 = vec3( 0.0020, 0.0028, 0.0046 );
        vec3 deepObsV2 = vec3( 0.0022, 0.0020, 0.0020 );
        vec3 midObsV1  = vec3( 0.0095, 0.0120, 0.0170 );
        vec3 midObsV2  = vec3( 0.0110, 0.0102, 0.0098 );

        vec3 baseObs = mix(
          mix( deepObsV1, deepObsV2, rfoTheme ),
          mix( midObsV1, midObsV2, rfoTheme ),
          smoothstep( 0.02, 0.18, stoneLuma )
        );

        // Whisper-faint frost only on outermost v1 stair treads; zero blue dust in v2
        float radialOuter = smoothstep( 10.8, 15.6, length( vRfoWorldPos.xz ) );
        float topCatch = smoothstep( 0.80, 0.97, rfoWorldN.y );
        float rfoRimDust = radialOuter * topCatch * 0.04 * ( 1.0 - rfoTheme );
        diffuseColor.rgb = mix( baseObs, vec3( 0.12, 0.19, 0.28 ), rfoRimDust );
        `,
      )
      .replace(
        '#include <roughnessmap_fragment>',
        /* glsl */ `
        float roughnessFactor = mix( clamp( roughness + ( 0.08 - stoneLuma * 0.65 ), 0.46, 0.72 ), 0.82, rfoRimDust );
        `,
      )
      .replace(
        '#include <normal_fragment_maps>',
        /* glsl */ `
        vec3 rfoObsNormW = rfoWorldN;
        #ifdef USE_NORMALMAP
          rfoObsNormW = rfoSampleBiplanarNormal( normalMap, bpObs, rfoWorldN, 1.05 );
        #endif
        normal = normalize( ( viewMatrix * vec4( rfoObsNormW, 0.0 ) ).xyz );
        `,
      )
      .replace(
        '#include <emissivemap_fragment>',
        /* glsl */ `
        #include <emissivemap_fragment>
        vec3 rfoVw = normalize( cameraPosition - vRfoWorldPos );
        float rfoFresnel = pow( 1.0 - saturate( dot( rfoObsNormW, rfoVw ) ), 5.5 );

        // Whisper-subtle bevel edge gleam (no flat grey lift on horizontal surfaces)
        vec3 rimSheen = mix( uAuroraTint * 0.028, vec3( 0.76, 0.24, 0.05 ) * 0.045, rfoTheme ) * rfoFresnel * ( 1.0 - smoothstep( 0.65, 0.92, rfoWorldN.y ) * 0.75 );

        // Subtle molten hairline warmth on outermost basalt stairs in v2
        vec3 stairEmber = vec3( 0.0 );
        if ( rfoTheme > 0.001 ) {
          float mMask = rfoSampleBiplanar( uTerrainMasks, bpObs ).b;
          float edgeCrevice = smoothstep( 0.68, 0.94, mMask ) * smoothstep( 10.2, 14.8, length( vRfoWorldPos.xz ) );
          float pulse = 0.8 + 0.2 * sin( uTime * 1.3 + vRfoWorldPos.x * 0.5 );
          stairEmber = vec3( 0.94, 0.22, 0.03 ) * edgeCrevice * pulse * 1.15 * rfoTheme;
        }

        vec3 worldVfx = rfoComputeWorldVfx(
          vRfoWorldPos,
          rfoRimDust * 0.8 + 0.30,
          uTime,
          uThemeMix,
          uNovaOrigin,
          uNovaRadius,
          uNovaIntensity,
          uNovaColor,
          uHeroPos,
          uWalkableRadius
        );

        totalEmissiveRadiance += rimSheen + stairEmber + worldVfx;
        `,
      );
  };

  return material;
}

const _GOLD_V1 = new THREE.Color('#b88b3f');
const _BRONZE_V2 = new THREE.Color('#b67834');

/**
 * Rich Burnished Antique Gold Trim Material (`#b88b3f`, metallic 0.90, roughness 0.26..0.36, zero fake cream emissive)
 * shifting smoothly to forged bronze (`#b67834`) in v2.
 */
export function createBrushedGoldMaterial(
  textures: SanctuaryTextureSet,
  shared?: SharedSanctuaryUniforms,
): THREE.MeshPhysicalMaterial {
  const material = new THREE.MeshPhysicalMaterial({
    color: _GOLD_V1.clone(),
    fog: false,
    metalness: 0.90,
    roughness: 1.0,
    // Green channel of packed sanctuary_terrain_masks.webp holds brushed_gold_roughness for native Three.js roughnessMap sampling
    roughnessMap: textures.terrainMasks,
    clearcoat: 0.04,
    clearcoatRoughness: 0.28,
    envMapIntensity: 1.05,
  });

  if (shared) {
    material.customProgramCacheKey = () => 'rfo-brushed-gold-v4';
    material.onBeforeCompile = (shader) => {
      shader.uniforms.uThemeMix = shared.uThemeMix;
      shader.uniforms.uNovaOrigin = shared.uNovaOrigin;
      shader.uniforms.uNovaRadius = shared.uNovaRadius;
      shader.uniforms.uNovaIntensity = shared.uNovaIntensity;
      shader.uniforms.uNovaColor = shared.uNovaColor;

      shader.vertexShader = shader.vertexShader
        .replace(
          '#include <common>',
          /* glsl */ `
          #include <common>
          varying vec3 vRfoGoldWorldPos;
          `,
        )
        .replace(
          '#include <worldpos_vertex>',
          /* glsl */ `
          #include <worldpos_vertex>
          vec4 rfoGoldWp = vec4( transformed, 1.0 );
          #ifdef USE_BATCHING
            rfoGoldWp = batchingMatrix * rfoGoldWp;
          #endif
          #ifdef USE_INSTANCING
            rfoGoldWp = instanceMatrix * rfoGoldWp;
          #endif
          vRfoGoldWorldPos = ( modelMatrix * rfoGoldWp ).xyz;
          `,
        );

      shader.fragmentShader = shader.fragmentShader
        .replace(
          '#include <common>',
          /* glsl */ `
          #include <common>
          uniform float uThemeMix;
          uniform vec3 uNovaOrigin;
          uniform float uNovaRadius;
          uniform float uNovaIntensity;
          uniform vec3 uNovaColor;
          varying vec3 vRfoGoldWorldPos;
          `,
        )
        .replace(
          '#include <color_fragment>',
          /* glsl */ `
          #include <color_fragment>
          // Rich burnished antique gold (#b88b3f linear) -> forged bronze (#b67834 linear)
          vec3 goldV1   = vec3( 0.478, 0.258, 0.050 );
          vec3 bronzeV2 = vec3( 0.465, 0.188, 0.034 );
          diffuseColor.rgb = mix( goldV1, bronzeV2, clamp( uThemeMix, 0.0, 1.0 ) );
          `,
        )
        .replace(
          '#include <roughnessmap_fragment>',
          /* glsl */ `
          #include <roughnessmap_fragment>
          roughnessFactor = mix( 0.26, 0.36, clamp( ( roughnessFactor - 0.15 ) / 0.25, 0.0, 1.0 ) );
          `,
        )
        .replace(
          '#include <emissivemap_fragment>',
          /* glsl */ `
          #include <emissivemap_fragment>
          if ( uNovaIntensity > 0.001 ) {
            float d = abs( length( vRfoGoldWorldPos.xz - uNovaOrigin.xz ) - uNovaRadius );
            float ring = exp( -d * d * 2.5 ) * uNovaIntensity;
            totalEmissiveRadiance += uNovaColor * ring * 1.25;
          }
          `,
        );
    };
  }

  material.userData.setThemeMix = (mix: number): void => {
    const t = Math.max(0, Math.min(1, mix));
    material.color.copy(_GOLD_V1).lerp(_BRONZE_V2, t);
  };

  return material;
}

export function updateBrushedGoldTheme(material: THREE.MeshPhysicalMaterial, themeMix: number): void {
  const fn = material.userData?.setThemeMix as ((mix: number) => void) | undefined;
  if (fn) {
    fn(themeMix);
  } else {
    const t = Math.max(0, Math.min(1, themeMix));
    material.color.copy(_GOLD_V1).lerp(_BRONZE_V2, t);
  }
}
