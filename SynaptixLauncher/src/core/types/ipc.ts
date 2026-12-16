export type WorldStatus = 'online' | 'offline' | 'maintenance';

export interface World {
  id: number;
  name: string;
  status: WorldStatus;
  population: number;
}

export interface Gate {
  id: string;
  name: string;
  pingMs: number | null;
}

export interface FactionCounts {
  bellato: number;
  cora: number;
  accretia: number;
}

export interface NewsItem {
  id: string;
  tag?: string;
  date: string;
  title: string;
  body: string;
  url?: string;
}

export type PatchPhase = 'idle' | 'checking' | 'downloading' | 'offline' | 'failed';

export interface PatchProgress {
  phase: PatchPhase;
  percent: number;
  file: string;
  done: number;
  total: number;
  speedBps: number;
  etaSec: number;
  error?: string;
  blocking?: boolean;
}

export interface IpcError {
  code: string;
  message?: string;
}

export interface Detail { texture: number; light: number; glow: number; shadow: number; detailTexture: boolean }
export interface R3Settings {
  width: number; height: number; displayMode: 'windowed' | 'borderless' | 'fullscreen'; detail: Detail;
  gammaStep: number; adapter: string; sound: boolean; music: boolean; mouseAccel: boolean; vsync: boolean;
  renderScale: number; uiScale: number;
}
export type AuthMode = 'native' | 'synaptixAuth';
export type ClientEngine = 'classic' | 'nextGenX64';
export type AfterLaunch = 'close' | 'tray' | 'keep';

export interface AuthModeSettings {
  mode: AuthMode;
  apiUrl: string;
  clientEngine?: ClientEngine;
  afterLaunch?: AfterLaunch;
  preferredBin?: string | null;
}

export interface ClientBin {
  name: string;
  arch: string;
  isX64: boolean;
}

export interface LoginReply {
  name: string;
  authMode: AuthMode;
  cashBalance: number;
  billingType: number;
  isStaff: boolean;
}

export interface SavedAccountsDto {
  active: string | null;
  accounts: string[];
}

export interface ClientProfile {
  accountSerial: number;
  accountId: string;
  email: string | null;
  emailVerified: boolean;
  birthDate: string | null;
  totpEnabled: boolean;
  billingType: number;
  cashBalance: number;
}

export interface TotpSetupReply {
  secret: string;
  otpauthUri: string;
  qrSvg: string;
}

export interface ModFlags {
  skipUpgradeAnim: boolean;
  viewRangeDots: boolean;
  fontFix: boolean;
  windowResize: boolean;
  d3d11Renderer: boolean;
  warMulticore: boolean;
}

export interface DoctorReport {
  rfBinPresent: boolean;
  rfBinLaa: boolean;
  detectedBins?: string[];
  laaMissingBins?: string[];
  synaptixDllPresent: boolean;
  avQuarantineSuspected: boolean;
  nextgenX64Present: boolean;
  serverReachable: boolean;
  cleanableFiles: number;
  cleanableBytes: number;
}

export interface CleanReport {
  deletedFiles: number;
  freedBytes: number;
}

export interface SettingsData {
  found: boolean;
  hasNextgenX64: boolean;
  settings: R3Settings;
  resolutions: { width: number; height: number; label?: string }[];
  adapters: { value: string; label: string }[];
  presets: { id: string; detail: Detail }[];
}

export interface LicenseGateStatus {
  allowed: boolean;
  outcome: string;
  customer_id: string | null;
  display_name: string | null;
  message: string;
  cached: boolean;
  expires_at: number | null;
  revision: number | null;
}
