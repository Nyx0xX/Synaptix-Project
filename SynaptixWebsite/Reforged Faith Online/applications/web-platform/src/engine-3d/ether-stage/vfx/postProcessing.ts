import * as THREE from 'three';
import {
  BlendFunction,
  BloomEffect,
  ChromaticAberrationEffect,
  EffectComposer,
  EffectPass,
  NoiseEffect,
  RenderPass,
  SMAAEffect,
  SMAAPreset,
  ToneMappingEffect,
  ToneMappingMode,
  VignetteEffect,
  VignetteTechnique,
} from 'postprocessing';
import { N8AOPostPass } from 'n8ao';

export type PostFxTier = 'performance' | 'high' | 'ultra';

export interface PostFxConfig {
  tier: PostFxTier;
  width: number;
  height: number;
  dpr: number;
}

export interface PostFxHandle {
  composer: EffectComposer;
  render(dt?: number): void;
  setSize(width: number, height: number, dpr: number): void;
  setTier(tier: PostFxTier): void;
  setBloomIntensity(intensity: number): void;
  setThemeMix(mix: number): void;
  setChromaticAberration(amount: number): void;
  setAoEnabled(enabled: boolean): void;
  captureSnapshot(targetWidth?: number, targetHeight?: number): Promise<Blob | null>;
  dispose(): void;
}

// Pre-allocated theme & optical constants (zero per-frame allocations)
const AO_COLOR_V1 = new THREE.Color(0x06101c); // Cool sapphire-obsidian crevice AO (v1)
const AO_COLOR_V2 = new THREE.Color(0x100806); // Warm charcoal crevice AO (v2)

const DEFAULT_BLOOM_INTENSITY = 0.44;
const MAX_BLOOM_INTENSITY = 1.4;
const MAX_CHROMA_AMOUNT = 0.0045;
const NOISE_DITHER_OPACITY = 0.018;

const VIGNETTE_OFFSET_V1 = 0.24;
const VIGNETTE_OFFSET_V2 = 0.22;
const VIGNETTE_DARKNESS_V1 = 0.44;
const VIGNETTE_DARKNESS_V2 = 0.49;

const DEFAULT_SNAPSHOT_WIDTH = 3840;
const DEFAULT_SNAPSHOT_HEIGHT = 2160;

interface DisposableResource {
  dispose(): void;
}

interface QuadLike {
  material?: DisposableResource | null;
}

interface DepthMipAtlasLike {
  releaseTarget?: () => void;
  quad?: QuadLike | null;
}

/**
 * Internal GPU resource map of `n8ao@2.1.1` `N8AOPostPass`.
 * `N8AOPostPass` does not override `Pass.prototype.dispose()`, so we release its
 * per-instance targets, materials, and blue-noise texture explicitly on teardown
 * without disposing its module-singleton fullscreen triangle geometry.
 */
interface N8AOPostPassInternals {
  writeTargetInternal?: DisposableResource | null;
  readTargetInternal?: DisposableResource | null;
  outputTargetInternal?: DisposableResource | null;
  accumulationRenderTarget?: DisposableResource | null;
  depthDownsampleTarget?: DisposableResource | null;
  transparencyRenderTargetDWFalse?: DisposableResource | null;
  transparencyRenderTargetDWTrue?: DisposableResource | null;
  depthMipAtlas?: DepthMipAtlasLike | null;
  bluenoise?: DisposableResource | null;
  copyQuad?: QuadLike | null;
  accumulationQuad?: QuadLike | null;
  effectShaderQuad?: QuadLike | null;
  poissonBlurQuad?: QuadLike | null;
  effectCompositerQuad?: QuadLike | null;
  depthDownsampleQuad?: QuadLike | null;
  depthCopyPass?: QuadLike | null;
  standardDenoiseMaterial?: DisposableResource | null;
  neuralDenoiseMaterial?: DisposableResource | null;
  standardCompositerMaterial?: DisposableResource | null;
  neuralCompositerMaterial?: DisposableResource | null;
}

function clamp(value: number, min: number, max: number): number {
  if (!Number.isFinite(value)) return min;
  return value < min ? min : value > max ? max : value;
}

function getSmaaPreset(tier: PostFxTier): SMAAPreset {
  switch (tier) {
    case 'performance':
      return SMAAPreset.LOW;
    case 'high':
      return SMAAPreset.MEDIUM;
    case 'ultra':
      return SMAAPreset.HIGH;
  }
}

function supportsDepthTexture(renderer: THREE.WebGLRenderer): boolean {
  if (renderer.capabilities.isWebGL2) return true;
  return renderer.extensions.has('WEBGL_depth_texture');
}

function disposeN8AOPostPassInternals(pass: N8AOPostPass): void {
  const internal = pass as unknown as N8AOPostPassInternals;
  const targets: Array<DisposableResource | null | undefined> = [
    internal.writeTargetInternal,
    internal.readTargetInternal,
    internal.outputTargetInternal,
    internal.accumulationRenderTarget,
    internal.depthDownsampleTarget,
    internal.transparencyRenderTargetDWFalse,
    internal.transparencyRenderTargetDWTrue,
    internal.bluenoise,
  ];
  for (const res of targets) {
    res?.dispose();
  }

  internal.depthMipAtlas?.releaseTarget?.();

  // Deduplicate materials shared between quad._mesh.material and cached material fields
  const materials = new Set<DisposableResource>();
  const maybeMats: Array<DisposableResource | null | undefined> = [
    internal.copyQuad?.material,
    internal.accumulationQuad?.material,
    internal.effectShaderQuad?.material,
    internal.poissonBlurQuad?.material,
    internal.effectCompositerQuad?.material,
    internal.depthDownsampleQuad?.material,
    internal.depthCopyPass?.material,
    internal.depthMipAtlas?.quad?.material,
    internal.standardDenoiseMaterial,
    internal.neuralDenoiseMaterial,
    internal.standardCompositerMaterial,
    internal.neuralCompositerMaterial,
  ];
  for (const mat of maybeMats) {
    if (mat) materials.add(mat);
  }
  for (const mat of materials) {
    mat.dispose();
  }
}

export function createPostProcessing(
  renderer: THREE.WebGLRenderer,
  scene: THREE.Scene,
  camera: THREE.PerspectiveCamera,
  config: PostFxConfig,
): PostFxHandle {
  // CRITICAL: Disable renderer tone mapping so ToneMappingEffect (AgX) is the sole tone mapper.
  renderer.toneMapping = THREE.NoToneMapping;
  renderer.outputColorSpace = THREE.SRGBColorSpace;

  let logicalWidth = Math.max(1, Math.round(config.width));
  let logicalHeight = Math.max(1, Math.round(config.height));
  let logicalDpr = clamp(config.dpr, 0.5, 4);

  renderer.setPixelRatio(logicalDpr);
  renderer.setSize(logicalWidth, logicalHeight, false);

  const physicalWidth = Math.max(1, Math.round(logicalWidth * logicalDpr));
  const physicalHeight = Math.max(1, Math.round(logicalHeight * logicalDpr));

  // Half-float linear HDR composer; multisampling: 0 keeps depth clean for N8AO + SMAA handles AA.
  const composer = new EffectComposer(renderer, {
    frameBufferType: THREE.HalfFloatType,
    multisampling: 0,
  });

  // Pass 1: Scene beauty + depth render into HalfFloat HDR buffer
  const renderPass = new RenderPass(scene, camera);
  composer.addPass(renderPass);

  // Pass 2: Screen-space crevice ambient occlusion in linear HDR (before tone mapping)
  let n8aoPass: N8AOPostPass | null = null;
  if (supportsDepthTexture(renderer)) {
    try {
      const aoPass = new N8AOPostPass(scene, camera, physicalWidth, physicalHeight);
      // Prevent automatic 3x scene re-renders on scenes with transparent VFX (auroras, beams, mist)
      aoPass.autoDetectTransparency = false;
      aoPass.configuration.transparencyAware = false;
      // Stay in linear HDR before ToneMappingEffect
      aoPass.configuration.gammaCorrection = false;
      aoPass.configuration.aoRadius = 1.6;
      aoPass.configuration.distanceFalloff = 0.85;
      aoPass.configuration.intensity = 1.65;
      aoPass.configuration.color = AO_COLOR_V1.clone();
      n8aoPass = aoPass;
      composer.addPass(aoPass);
    } catch {
      n8aoPass = null;
    }
  }

  // Pass 3: HDR optical & filmic grading pass
  // Note: pmndrs/postprocessing v6 forbids merging two CONVOLUTION effects in one EffectPass
  // (`ChromaticAberrationEffect` and `SMAAEffect` are both CONVOLUTION). Splitting into:
  //   Pass 3 (HDR -> AgX LDR linear): ChromaticAberration + Bloom + Vignette + ToneMapping(AGX)
  //   Pass 4 (LDR linear -> sRGB screen): SMAA + Subtle Soft-Light Dither Noise
  // also ensures SMAA edge detection runs cleanly on tone-mapped LDR values without HDR fireflies,
  // and dither grain runs after SMAA to break 8-bit sky/aurora banding without being antialiased away.
  const bloomEffect = new BloomEffect({
    mipmapBlur: true,
    luminanceThreshold: 1.2,
    luminanceSmoothing: 0.18,
    intensity: DEFAULT_BLOOM_INTENSITY,
    radius: 0.72,
    levels: 6,
  });

  const chromaOffset = new THREE.Vector2(0, 0);
  const chromaEffect = new ChromaticAberrationEffect({
    offset: chromaOffset,
    radialModulation: true,
    modulationOffset: 0.42,
  });

  const vignetteEffect = new VignetteEffect({
    technique: VignetteTechnique.DEFAULT,
    eskil: false,
    offset: VIGNETTE_OFFSET_V1,
    darkness: VIGNETTE_DARKNESS_V1,
  });

  const toneMappingEffect = new ToneMappingEffect({
    mode: ToneMappingMode.AGX,
  });

  const hdrGradePass = new EffectPass(
    camera,
    bloomEffect,
    chromaEffect,
    vignetteEffect,
    toneMappingEffect,
  );
  composer.addPass(hdrGradePass);

  // Pass 4: Post-tonemap SMAA + subtle anti-banding noise (renders to screen with sRGB OETF)
  const smaaEffect = new SMAAEffect({
    preset: getSmaaPreset(config.tier),
  });

  const noiseEffect = new NoiseEffect({
    premultiply: true,
    blendFunction: BlendFunction.SOFT_LIGHT,
  });
  noiseEffect.blendMode.opacity.value = NOISE_DITHER_OPACITY;

  const aaFinalPass = new EffectPass(camera, smaaEffect, noiseEffect);
  composer.addPass(aaFinalPass);

  let currentTier: PostFxTier = config.tier;
  let aoUserEnabled = true;
  let disposed = false;
  let snapshotInFlight = false;

  const applyAoProfile = (tier: PostFxTier): void => {
    if (!n8aoPass) return;
    if (tier === 'performance') {
      n8aoPass.configuration.halfRes = true;
      n8aoPass.configuration.aoSamples = 8;
      n8aoPass.configuration.denoiseSamples = 4;
      n8aoPass.configuration.denoiseRadius = 8;
      n8aoPass.enabled = false;
      return;
    }
    if (tier === 'high') {
      n8aoPass.configuration.halfRes = true;
      n8aoPass.configuration.aoSamples = 8;
      n8aoPass.configuration.denoiseSamples = 4;
      n8aoPass.configuration.denoiseRadius = 8;
      n8aoPass.enabled = aoUserEnabled;
      return;
    }
    // ultra: use halfRes at >=2560px (full 1080p AO at 4K -> 4x faster, visually crisp)
    const isUltra4k = logicalWidth * logicalDpr >= 2560;
    n8aoPass.configuration.halfRes = isUltra4k;
    n8aoPass.configuration.aoSamples = 12;
    n8aoPass.configuration.denoiseSamples = 6;
    n8aoPass.configuration.denoiseRadius = 10;
    n8aoPass.enabled = aoUserEnabled;
  };

  // Apply initial tier configuration
  applyAoProfile(currentTier);

  const render = (dt?: number): void => {
    if (disposed || snapshotInFlight) return;
    composer.render(dt);
  };

  const setSize = (width: number, height: number, dpr: number): void => {
    if (disposed) return;
    const nextWidth = Math.max(1, Math.round(Number.isFinite(width) ? width : logicalWidth));
    const nextHeight = Math.max(1, Math.round(Number.isFinite(height) ? height : logicalHeight));
    const nextDpr = clamp(dpr, 0.5, 4);

    if (
      nextWidth === logicalWidth &&
      nextHeight === logicalHeight &&
      nextDpr === logicalDpr
    ) {
      return;
    }

    const dprChanged = nextDpr !== logicalDpr;
    logicalWidth = nextWidth;
    logicalHeight = nextHeight;
    logicalDpr = nextDpr;

    // Defer GPU buffer reallocation if a snapshot capture is currently active;
    // captureSnapshot() restores to the latest logical dimensions in its finally block.
    if (snapshotInFlight) return;

    if (dprChanged) {
      renderer.setPixelRatio(logicalDpr);
    }
    if (currentTier === 'ultra') {
      applyAoProfile(currentTier);
    }
    composer.setSize(logicalWidth, logicalHeight, false);
  };

  const setTier = (tier: PostFxTier): void => {
    if (disposed) return;
    if (tier === currentTier) return;
    currentTier = tier;
    smaaEffect.applyPreset(getSmaaPreset(tier));
    applyAoProfile(tier);
  };

  const setBloomIntensity = (intensity: number): void => {
    if (disposed) return;
    bloomEffect.intensity = clamp(intensity, 0, MAX_BLOOM_INTENSITY);
  };

  const setThemeMix = (mix: number): void => {
    if (disposed) return;
    const t = clamp(mix, 0, 1);
    vignetteEffect.offset = VIGNETTE_OFFSET_V1 + (VIGNETTE_OFFSET_V2 - VIGNETTE_OFFSET_V1) * t;
    vignetteEffect.darkness =
      VIGNETTE_DARKNESS_V1 + (VIGNETTE_DARKNESS_V2 - VIGNETTE_DARKNESS_V1) * t;
    if (n8aoPass) {
      n8aoPass.configuration.color.lerpColors(AO_COLOR_V1, AO_COLOR_V2, t);
    }
  };

  const setChromaticAberration = (amount: number): void => {
    if (disposed) return;
    const clamped = clamp(amount, 0, MAX_CHROMA_AMOUNT);
    // Mutate pre-allocated Vector2 in place (zero allocations; (0,0) short-circuits in shader)
    chromaOffset.set(clamped, clamped * 0.55);
  };

  const setAoEnabled = (enabled: boolean): void => {
    if (disposed) return;
    aoUserEnabled = enabled;
    if (!n8aoPass) return;
    n8aoPass.enabled = enabled;
  };

  const captureSnapshot = async (
    targetWidth = DEFAULT_SNAPSHOT_WIDTH,
    targetHeight = DEFAULT_SNAPSHOT_HEIGHT,
  ): Promise<Blob | null> => {
    if (disposed || snapshotInFlight) return null;

    const canvas = renderer.domElement;
    if (!canvas || typeof canvas.toBlob !== 'function') return null;

    snapshotInFlight = true;

    const prevLogicalWidth = logicalWidth;
    const prevLogicalHeight = logicalHeight;
    const prevAspect = camera.aspect;

    try {
      const gl = renderer.getContext();
      const maxTextureSize = Math.max(1, renderer.capabilities.maxTextureSize || 4096);
      const maxRenderbufferSize =
        (gl.getParameter(gl.MAX_RENDERBUFFER_SIZE) as number | null) || maxTextureSize;
      const maxViewportDims = gl.getParameter(gl.MAX_VIEWPORT_DIMS) as
        | Int32Array
        | number[]
        | null;
      const maxViewportW = maxViewportDims?.[0] ?? maxTextureSize;
      const maxViewportH = maxViewportDims?.[1] ?? maxTextureSize;

      const capW = Math.max(1, Math.min(maxTextureSize, maxRenderbufferSize, maxViewportW));
      const capH = Math.max(1, Math.min(maxTextureSize, maxRenderbufferSize, maxViewportH));

      let snapW = Math.max(
        1,
        Math.round(Number.isFinite(targetWidth) ? targetWidth : DEFAULT_SNAPSHOT_WIDTH),
      );
      let snapH = Math.max(
        1,
        Math.round(Number.isFinite(targetHeight) ? targetHeight : DEFAULT_SNAPSHOT_HEIGHT),
      );

      if (snapW > capW || snapH > capH) {
        const scale = Math.min(capW / snapW, capH / snapH);
        snapW = Math.max(1, Math.floor(snapW * scale));
        snapH = Math.max(1, Math.floor(snapH * scale));
      }

      // Render crisp 1:1 physical-pixel snapshot without mutating canvas CSS layout
      renderer.setPixelRatio(1);
      composer.setSize(snapW, snapH, false);
      camera.aspect = snapW / snapH;
      camera.updateProjectionMatrix();

      composer.render(0);

      if (canvas.width <= 0 || canvas.height <= 0) {
        return null;
      }

      gl.flush();

      // Invoke canvas.toBlob synchronously in the exact same turn right after composer.render()
      // so the WebGL drawing buffer is captured before browser compositing even without preserveDrawingBuffer.
      return await new Promise<Blob | null>((resolve) => {
        try {
          canvas.toBlob((blob) => resolve(blob), 'image/png');
        } catch {
          resolve(null);
        }
      });
    } catch {
      return null;
    } finally {
      snapshotInFlight = false;
      if (!disposed) {
        renderer.setPixelRatio(logicalDpr);
        composer.setSize(logicalWidth, logicalHeight, false);
        camera.aspect =
          logicalWidth === prevLogicalWidth && logicalHeight === prevLogicalHeight
            ? prevAspect
            : logicalWidth / logicalHeight;
        camera.updateProjectionMatrix();
        composer.render(0);
      }
    }
  };

  const dispose = (): void => {
    if (disposed) return;
    disposed = true;

    if (n8aoPass) {
      disposeN8AOPostPassInternals(n8aoPass);
    }

    // EffectComposer.dispose() disposes every registered pass (RenderPass, N8AOPostPass,
    // hdrGradePass, aaFinalPass), all attached Effects (Bloom, ChromaticAberration, Vignette,
    // ToneMapping, SMAA, Noise), depth texture, input/output buffers, copyPass, and timer.
    composer.dispose();
  };

  return {
    composer,
    render,
    setSize,
    setTier,
    setBloomIntensity,
    setThemeMix,
    setChromaticAberration,
    setAoEnabled,
    captureSnapshot,
    dispose,
  };
}
