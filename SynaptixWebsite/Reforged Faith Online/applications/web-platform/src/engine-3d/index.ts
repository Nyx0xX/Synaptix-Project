export {
  EtherAudioEngine,
  SUMMON_CHORD_ROOTS,
  type AnimusAudioKey,
  type AudioCameraMode,
  type AudioThemeId,
} from './audio-synthesizer/EtherAudioEngine';

export { EtherStageCanvas } from './ether-stage/EtherStageCanvas';
export { EtherStageEngine } from './ether-stage/EtherStageEngine';
export {
  ANIMUS_KEYS,
  ANIMUS_REGISTRY,
  type AnimusDefinition,
  type AnimusKey,
  type CameraMode,
  type EtherStageCanvasProps,
  type EtherStageEngineCallbacks,
  type EtherStageHandle,
  type ExploreHudSnapshot,
  type ExplorePortalPrompt,
  type GradeAniEmitterProfile,
  type GradeAniKeyframe,
  type GradeAniManifest,
  type GradeAniOverlayBinding,
  type PhotoModeSettings,
  type PhotoPresetId,
  type PortalNavigateEvent,
  type QualityMode,
  type ShardCollectedEvent,
  type StageMode,
  type StageThemeId,
} from './ether-stage/etherTypes';

export { CharacterStudioCanvas } from './character-viewer/CharacterStudioCanvas';
export {
  CharacterStudioEngine,
  type ArchetypeCode,
  type BaseAppearance,
  type CharacterStudioCanvasProps,
  type StudioCameraPreset,
} from './character-viewer/CharacterStudioEngine';

export { IdleRig, type IdleRigProfile } from './shared/IdleRig';
export {
  applyThemeRimFresnel,
  clearWebGLMetrics,
  conditionMaterial,
  conditionModel,
  createConfiguredGLTFLoader,
  createProceduralIBL,
  createSoftContactShadow,
  disposeMaterial,
  disposeObject3D,
  isWebGLAvailable,
  publishWebGLMetrics,
  SURFACE_PRESETS,
  type GlobalWebGLMetricsSnapshot,
  type ProceduralIBLPreset,
  type SurfaceOptions,
  type WebGLEngineTelemetry,
} from './shared/modelConditioning';
