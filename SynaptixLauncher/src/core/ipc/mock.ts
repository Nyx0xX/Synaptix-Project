// Phase 0 stand-in for the Rust backend. Same command names and payload shapes as the real
// thing, so swapping a command to native later changes no widget or store.
import fallbackCopy from '../../../crates/synaptix-core/src/theme/fallback/copy.json';
import type { AuthMode, FactionCounts, Gate, IpcError, LicenseGateStatus, LoginReply, NewsItem, PatchProgress, World } from '../types/ipc';
import type { LoadedTheme, ThemeManifest, ThemeSummary } from '../types/theme';
import { themeBaseUrl } from './invoke';
import { startPatchSimulation } from './mock-patch';
import { mockV5 } from './mock-v5';

const bus = new EventTarget();
const wait = (ms: number) => new Promise((r) => setTimeout(r, ms));

export function mockEmit(event: string, payload: unknown): void {
  bus.dispatchEvent(new CustomEvent(event, { detail: payload }));
}

export async function mockListen<T>(event: string, handler: (p: T) => void): Promise<() => void> {
  const fn = (e: Event) => handler((e as CustomEvent<T>).detail);
  bus.addEventListener(event, fn);
  return () => bus.removeEventListener(event, fn);
}

const activeId = () => localStorage.getItem('theme') ?? 'ether-of-heaven';

async function readJson<T>(url: string): Promise<T> {
  const res = await fetch(url);
  if (!res.ok) throw { code: 'theme.notFound', message: url } satisfies IpcError;
  return res.json() as Promise<T>;
}

async function getTheme(id: string): Promise<LoadedTheme> {
  const base = themeBaseUrl(id);
  const manifest = await readJson<ThemeManifest>(`${base}theme.json`);
  const copy = await readJson<Record<string, string>>(`${base}${manifest.copy}`);
  return { manifest, copy: { ...fallbackCopy, ...copy }, bundled: false, inlineCss: null };
}

async function listThemes(): Promise<ThemeSummary[]> {
  const ids = await readJson<string[]>('/themes/index.json');
  return Promise.all(
    ids.map(async (id) => {
      const m = await readJson<ThemeManifest>(`${themeBaseUrl(id)}theme.json`);
      return { id, name: m.name, episode: m.episode, valid: true, error: null };
    }),
  );
}

const WORLDS: World[] = [
  { id: 0, name: 'Ether of Heaven', status: 'online', population: 412 },
  { id: 1, name: 'Proving Grounds', status: 'maintenance', population: 0 },
];
const GATES: Gate[] = [
  { id: 'alpha', name: 'Gate Alpha', pingMs: 38 },
  { id: 'beta', name: 'Gate Beta', pingMs: 112 },
  { id: 'gamma', name: 'Gate Gamma', pingMs: null },
];
const FACTIONS: FactionCounts = { bellato: 134, cora: 97, accretia: 181 };
const NEWS: NewsItem[] = [
  { id: 'n1', tag: 'EVENT', date: '2026-11-08', title: 'Episode I — Ether of Heaven', body: 'The ether gates are open. Review the release notes before your first descent.', url: '' },
  { id: 'n2', tag: 'SYSTEM', date: '2026-11-05', title: 'Gate maintenance window', body: 'Gamma gate rotates keys on Thursday; expect a short interruption.', url: '' },
  { id: 'n3', tag: 'UPDATE', date: '2026-10-30', title: 'Client build 0.9.4', body: 'Stability fixes for the Lobby and a refreshed ether palette in the HUD.', url: '' },
];

async function login(args?: Record<string, unknown>): Promise<LoginReply> {
  await wait(800);
  if (!args?.account || args.password === 'wrong') {
    throw { code: 'login.badCredentials', message: 'Mock rejection' } satisfies IpcError;
  }
  if (args.account === '2fa' && !args.totpCode) {
    throw { code: 'login.2fa_required', message: '2FA required' } satisfies IpcError;
  }
  if (args.remember) localStorage.setItem('mockSavedAccount', String(args.account));
  else localStorage.removeItem('mockSavedAccount');
  const auth = JSON.parse(localStorage.getItem('mockAuthMode') ?? '{"mode":"native"}') as { mode: AuthMode };
  const isSyn = auth.mode === 'synaptixAuth';
  return {
    name: String(args.account),
    authMode: isSyn ? 'synaptixAuth' : 'native',
    cashBalance: isSyn ? 12500 : 0,
    billingType: isSyn ? 1 : 0,
    isStaff: false,
  };
}

export async function mockInvoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  const out = await dispatch(cmd, args);
  return out as T;
}

async function dispatch(cmd: string, args?: Record<string, unknown>): Promise<unknown> {
  switch (cmd) {
    case 'list_themes': return listThemes();
    case 'get_theme': return getTheme((args?.id as string | undefined) ?? activeId());
    case 'set_theme': {
      const id = args?.id as string;
      const loaded = await getTheme(id);
      localStorage.setItem('theme', id);
      return loaded;
    }
    case 'login': return login(args);
    case 'logout': return null;
    case 'register_synaptix_account':
      await wait(500);
      if (args?.account === 'taken') throw { code: 'account.exists', message: 'Mock taken' } satisfies IpcError;
      return null;
    case 'change_synaptix_password':
      await wait(500);
      if (args?.oldPassword === 'wrong') throw { code: 'account.wrong_password', message: 'Mock wrong' } satisfies IpcError;
      return null;
    case 'reset_synaptix_pin':
      await wait(500);
      if (args?.password === 'wrong') throw { code: 'account.wrong_password', message: 'Mock wrong' } satisfies IpcError;
      return null;
    case 'forgot_synaptix_password':
    case 'reset_synaptix_password':
    case 'verify_synaptix_email':
      await wait(500);
      return null;
    case 'load_settings': return MOCK_SETTINGS;
    case 'save_settings': MOCK_SETTINGS.settings = structuredClone(args?.settingsIn) as typeof MOCK_SETTINGS.settings; return null;
    case 'load_auth_settings': return JSON.parse(localStorage.getItem('mockAuthMode') ?? '{"mode":"native","apiUrl":"http://127.0.0.1:28080","clientEngine":"classic"}');
    case 'save_auth_settings': localStorage.setItem('mockAuthMode', JSON.stringify(args?.authIn)); return args?.authIn;
    case 'saved_account': return localStorage.getItem('mockSavedAccount');
    case 'get_links':
      return {
        website: 'https://reforged-faith.example/',
        discord: 'https://discord.example/reforged-faith',
        support: 'https://reforged-faith.example/support',
        register: 'https://reforged-faith.example/register',
        forgot: 'https://reforged-faith.example/forgot',
      };
    case 'list_worlds': return WORLDS;
    case 'list_gates': return GATES;
    case 'get_factions': return FACTIONS;
    case 'get_news': return NEWS;
    case 'start_patch':
    case 'repair_client':
      return startPatchSimulation((p: PatchProgress) => mockEmit('patch://progress', p));
    case 'enter_world': await wait(400); return null;
    case 'launch_game': await wait(400); return null;
    case 'check_license': {
      const blockedMsg = localStorage.getItem('mockLicenseBlocked');
      return {
        allowed: !blockedMsg,
        outcome: blockedMsg ? 'launcher_disabled' : 'valid_online',
        customer_id: 'mock-dev',
        display_name: 'Mock Dev Server',
        message: blockedMsg ?? 'License verified (mock).',
        cached: false,
        expires_at: null,
        revision: 1,
      } satisfies LicenseGateStatus;
    }
    case 'open_url': console.info('[mock] open_url', args?.url); return null;
    case 'window_minimize':
    case 'window_close': console.info(`[mock] ${cmd}`); return null;
    default: return mockV5(cmd, args);
  }
}

const MOCK_SETTINGS = {
  found: true,
  hasNextgenX64: false,
  settings: { width: 1366, height: 768, displayMode: 'windowed', detail: { texture: 2, light: 2, glow: 1, shadow: 1, detailTexture: true }, gammaStep: 10, adapter: 'Mock%GPU', sound: true, music: true, mouseAccel: true, vsync: false, renderScale: 1.0, uiScale: 1.0 },
  resolutions: [
    { width: 1280, height: 720, label: 'HD (720p)' },
    { width: 1366, height: 768 },
    { width: 1920, height: 1080, label: 'Full HD (1080p)' },
    { width: 2560, height: 1440, label: 'QHD (1440p)' },
    { width: 3440, height: 1440, label: 'UWQHD (21:9)' },
    { width: 3840, height: 2160, label: '4K UHD (2160p)' },
  ],
  adapters: [{ value: 'Mock%GPU', label: 'Mock GPU' }],
  presets: [
    { id: 'low', detail: { texture: 0, light: 0, glow: 0, shadow: 0, detailTexture: false } },
    { id: 'default', detail: { texture: 1, light: 1, glow: 1, shadow: 1, detailTexture: true } },
    { id: 'high', detail: { texture: 2, light: 2, glow: 2, shadow: 2, detailTexture: true } },
    { id: 'veryHigh', detail: { texture: 3, light: 3, glow: 2, shadow: 3, detailTexture: true } },
  ],
};
