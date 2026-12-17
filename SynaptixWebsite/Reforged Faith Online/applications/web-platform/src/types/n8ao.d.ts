declare module 'n8ao' {
  import type * as THREE from 'three';
  import type { Pass as PostProcessingPass } from 'postprocessing';
  import type { Pass as ThreeExamplePass } from 'three/examples/jsm/postprocessing/Pass.js';

  export const DepthType: {
    readonly Default: 1;
    readonly Log: 2;
    readonly Reverse: 3;
  };

  export type DepthTypeValue = (typeof DepthType)[keyof typeof DepthType];

  export type N8AORenderMode = 0 | 1 | 2 | 3 | 4;

  export type N8AODisplayMode = 'Combined' | 'AO' | 'No AO' | 'Split' | 'Split AO';

  export type N8AOQualityMode =
    | 'Performance'
    | 'Low'
    | 'Medium'
    | 'High'
    | 'Ultra'
    | 'Neural-Performance'
    | 'Neural-Low'
    | 'Neural-Medium'
    | 'Neural-High';

  export interface N8AOConfiguration {
    aoSamples: number;
    aoRadius: number;
    aoTones: number;
    denoiseSamples: number;
    denoiseRadius: number;
    distanceFalloff: number;
    intensity: number;
    denoiseIterations: number;
    renderMode: N8AORenderMode;
    biasOffset: number;
    biasMultiplier: number;
    color: THREE.Color;
    gammaCorrection: boolean;
    depthBufferType: DepthTypeValue;
    screenSpaceRadius: boolean;
    halfRes: boolean;
    depthAwareUpsampling: boolean;
    colorMultiply: boolean;
    transparencyAware: boolean;
    accumulate: boolean;
    neuralDenoise: boolean;
    depthMips: boolean;
  }

  export interface N8AOPassConfiguration extends N8AOConfiguration {
    autoRenderBeauty: boolean;
    stencil: boolean;
  }

  export interface N8AOEffectiveConfiguration {
    readonly aoSamples: number;
    readonly resolution: 'half' | 'full';
    readonly denoiser: 'none' | 'neural' | 'bilateral';
    readonly neuralModel: string | null;
    readonly denoiseSamples: number;
    readonly denoiseIterations: number;
    readonly denoiseRadius: number;
    readonly upsampling: 'none' | 'learned' | 'depth-aware';
    readonly depthMips: boolean;
  }

  /**
   * N8AO pass for pmndrs `postprocessing` (`EffectComposer`).
   */
  export class N8AOPostPass extends PostProcessingPass {
    constructor(
      scene: THREE.Scene,
      camera: THREE.Camera,
      width?: number,
      height?: number,
    );

    width: number;
    height: number;
    clear: boolean;
    autosetGamma: boolean;
    autoDetectTransparency: boolean;
    depthMipsSupported: boolean;
    debugMode: boolean;
    lastTime: number;
    timeRollingAverage: number;
    configuration: N8AOConfiguration;

    readonly effectiveConfiguration: N8AOEffectiveConfiguration;

    override setSize(width: number, height: number): void;
    override setDepthTexture(
      depthTexture: THREE.Texture,
      depthPacking?: THREE.DepthPackingStrategies,
    ): void;
    firstFrame(): void;
    override render(
      renderer: THREE.WebGLRenderer,
      inputBuffer: THREE.WebGLRenderTarget | null,
      outputBuffer: THREE.WebGLRenderTarget | null,
      deltaTime?: number,
      stencilTest?: boolean,
    ): void;

    enableDebugMode(): void;
    disableDebugMode(): void;
    setDisplayMode(mode: N8AODisplayMode): void;
    setQualityMode(mode: N8AOQualityMode): void;
  }

  /**
   * N8AO pass for Three.js `examples/jsm/postprocessing/EffectComposer`.
   */
  export class N8AOPass extends ThreeExamplePass {
    constructor(
      scene: THREE.Scene,
      camera: THREE.Camera,
      width?: number,
      height?: number,
    );

    scene: THREE.Scene;
    camera: THREE.Camera;
    width: number;
    height: number;
    autoDetectTransparency: boolean;
    depthMipsSupported: boolean;
    debugMode: boolean;
    lastTime: number;
    timeRollingAverage: number;
    beautyRenderTarget: THREE.WebGLRenderTarget;
    configuration: N8AOPassConfiguration;

    readonly effectiveConfiguration: N8AOEffectiveConfiguration;

    override setSize(width: number, height: number): void;
    firstFrame(): void;
    override render(
      renderer: THREE.WebGLRenderer,
      writeBuffer: THREE.WebGLRenderTarget,
      readBuffer: THREE.WebGLRenderTarget,
      deltaTime?: number,
      maskActive?: boolean,
    ): void;

    enableDebugMode(): void;
    disableDebugMode(): void;
    setDisplayMode(mode: N8AODisplayMode): void;
    setQualityMode(mode: N8AOQualityMode): void;
  }
}
