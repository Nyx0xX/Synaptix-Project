import type { EtherAudioEngine } from '../audio-synthesizer/EtherAudioEngine';
import type {
  ExploreHudSnapshot,
  ExplorePortalPrompt,
  PhotoPresetId,
  StageMode,
} from './playable/sanctuaryController';

export type {
  ExploreHudSnapshot,
  ExplorePortalPrompt,
  PhotoPresetId,
  StageMode,
};

export type AnimusKey = 'isis' | 'paimon' | 'hecate' | 'inanna';
export type CameraMode = 'hero' | 'aerial';
export type QualityMode = 'auto' | 'performance' | 'high' | 'ultra';
export type StageThemeId = 'ether-of-heaven' | 'cauldron-of-ash';

export interface PhotoModeSettings {
  fov: number;
  auroraIntensity: number;
  bloomIntensity: number;
  frozen: boolean;
}

export interface ShardCollectedEvent {
  id: number;
  title: string;
  lore: string;
  totalCollected: number;
  totalShards: number;
}

export interface PortalNavigateEvent {
  id: string;
  label: string;
  route: string;
}

export interface EtherStageHandle {
  captureSnapshot(width?: number, height?: number): Promise<Blob | null>;
  setPhotoPreset(preset: PhotoPresetId): void;
  resetToShowcase(): void;
  requestPointerLock(): void;
  setVirtualMove(dx: number, dz: number): void;
  triggerVirtualJump(held: boolean): void;
  triggerVirtualDash(): void;
  triggerVirtualNova(): void;
  triggerVirtualInteract(): void;
}

export interface AnimusDefinition {
  index: string;
  name: string;
  role: string;
  epithet: string;
  level: string;
  accent: string;
  light: number;
  lore: string;
  skill: string;
  hover: number;
  hoverAmp: number;
  hoverSpeed: number;
  crest: string;
}

export const ANIMUS_KEYS: readonly AnimusKey[] = ['isis', 'paimon', 'hecate', 'inanna'];

export const ANIMUS_REGISTRY: Record<AnimusKey, AnimusDefinition> = {
  isis: {
    index: 'GRADE ANI · 01',
    name: 'ISIS',
    role: 'Winged Combat Animus',
    epithet: 'Executioner',
    level: 'LV. 81',
    accent: '#b49bdf',
    light: 0xb49bdf,
    lore: 'Blades held at her flanks, Isis keeps watch beside the Grazier above the frozen reaches of Ether.',
    skill: 'No named ability registered',
    hover: 0.55,
    hoverAmp: 0.065,
    hoverSpeed: 0.75,
    crest: 'M32 4 L40 20 L58 24 L44 36 L48 56 L32 46 L16 56 L20 36 L6 24 L24 20 Z',
  },
  paimon: {
    index: 'GRADE ANI · 02',
    name: 'PAIMON',
    role: 'Armored Guardian',
    epithet: 'Bulwark',
    level: 'LV. 81',
    accent: '#86a9dd',
    light: 0x86a9dd,
    lore: 'Paimon holds the exposed approaches to Ether, his greatsword raised before the Grazier and the covenant she serves.',
    skill: 'No named ability registered',
    hover: 0.0,
    hoverAmp: 0.022,
    hoverSpeed: 0.42,
    crest: 'M32 5 L52 15 L52 36 Q52 52 32 59 Q12 52 12 36 L12 15 Z',
  },
  hecate: {
    index: 'GRADE ANI · 03',
    name: 'HECATE',
    role: 'Ranged Combat Animus',
    epithet: 'Kindler',
    level: 'LV. 81',
    accent: '#e0a06a',
    light: 0xe0a06a,
    lore: 'Beyond the front line, Hecate carries her fan through the snow. Her broad wing panels mark a familiar silhouette among the faithful.',
    skill: 'No named ability registered',
    hover: 0.46,
    hoverAmp: 0.05,
    hoverSpeed: 0.62,
    crest: 'M32 4 Q40 20 32 28 Q24 20 32 4 Z M32 26 Q56 34 32 60 Q8 34 32 26 Z',
  },
  inanna: {
    index: 'GRADE ANI · 04',
    name: 'INANNA',
    role: 'Restorative Animus',
    epithet: 'Reprieve',
    level: 'LV. 81',
    accent: '#7fc8bd',
    light: 0x7fc8bd,
    lore: 'Inanna accompanies the Grazier through the storm, a quiet presence within the enduring covenant of the Holy Alliance Cora.',
    skill: 'No named ability registered',
    hover: 0.4,
    hoverAmp: 0.055,
    hoverSpeed: 0.5,
    crest: 'M32 6 L36 26 L56 30 L36 34 L32 58 L28 34 L8 30 L28 26 Z M32 18 A14 14 0 1 1 31.9 18',
  },
};

export interface GradeAniKeyframe {
  time: number;
  scale?: [number, number];
  alpha?: [number, number];
  angle?: [number, number];
  yaw?: [number, number];
  color?: [[number, number], [number, number], [number, number]];
  power?: [[number, number], [number, number], [number, number]];
}

export interface GradeAniEmitterProfile {
  bone: string;
  id: number;
  source: string;
  absaxis: number;
  count: number;
  life: number;
  speed: number;
  planar: boolean;
  pos: [[number, number], [number, number], [number, number]];
  gravity: [number, number, number];
  start: Omit<GradeAniKeyframe, 'time'> & { time?: number };
  keys: GradeAniKeyframe[];
  texture: string;
  extent: [number, number];
  geometry?: { position: number[]; uv: number[] };
}

export interface GradeAniOverlayBinding {
  mesh: string;
  texture: string;
}

export interface GradeAniManifest {
  effects: Record<AnimusKey, GradeAniEmitterProfile[]>;
  overlays: Record<AnimusKey, GradeAniOverlayBinding[]>;
  scaleRates: Record<AnimusKey, Record<'75' | '81', number>>;
}

export interface EtherStageEngineCallbacks {
  onProgress?: (percent: number, stage: string) => void;
  onReady?: () => void;
  onError?: (error: Error) => void;
  onSelectAnimus?: (animus: AnimusKey) => void;
  onRequestExitExplore?: () => void;
  onRequestTogglePhoto?: () => void;
  onExploreSnapshot?: (snapshot: ExploreHudSnapshot) => void;
  onPortalPromptUpdate?: (prompt: ExplorePortalPrompt | null) => void;
  onPortalNavigate?: (event: PortalNavigateEvent) => void;
  onShardCollected?: (event: ShardCollectedEvent) => void;
}

export interface EtherStageCanvasProps {
  activeAnimus?: AnimusKey | null;
  cameraMode?: CameraMode;
  stageMode?: StageMode;
  themeId?: StageThemeId;
  quality?: QualityMode;
  photoSettings?: PhotoModeSettings;
  entered?: boolean;
  backgroundMode?: boolean;
  audioEngine?: EtherAudioEngine | null;
  onProgress?: (percent: number, stage: string) => void;
  onReady?: () => void;
  onError?: (error: Error) => void;
  onSelectAnimus?: (animus: AnimusKey) => void;
  onRequestExitExplore?: () => void;
  onRequestTogglePhoto?: () => void;
  onExploreSnapshot?: (snapshot: ExploreHudSnapshot) => void;
  onPortalPromptUpdate?: (prompt: ExplorePortalPrompt | null) => void;
  onPortalNavigate?: (event: PortalNavigateEvent) => void;
  onShardCollected?: (event: ShardCollectedEvent) => void;
  className?: string;
}
