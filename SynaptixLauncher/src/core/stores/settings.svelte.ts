import { invoke } from '../ipc/invoke';
import type { AuthModeSettings, Detail, R3Settings, SettingsData } from '../types/ipc';

export type SettingsTab = 'theme' | 'auth' | 'graphics' | 'audio' | 'mods' | 'doctor';

/** Overlay state plus the editable copy of renderer & auth-mode settings. */
class SettingsStore {
  open = $state(false);
  tab = $state<SettingsTab>('theme');
  data = $state<SettingsData | null>(null);
  draft = $state<R3Settings | null>(null);
  authSaved = $state<AuthModeSettings>({ mode: 'native', apiUrl: 'http://127.0.0.1:28080', clientEngine: 'classic', afterLaunch: 'close' });
  authDraft = $state<AuthModeSettings>({ mode: 'native', apiUrl: 'http://127.0.0.1:28080', clientEngine: 'classic', afterLaunch: 'close' });
  saving = $state(false);
  savedOnce = $state(false);
  errorCode = $state<string | null>(null);

  async initAuthMode(): Promise<void> {
    try {
      const cfg = await invoke<AuthModeSettings>('load_auth_settings');
      this.authSaved = cfg;
      this.authDraft = { ...cfg };
    } catch {
      // Keep default native mode in mock or early startup
    }
  }

  async show(): Promise<void> {
    this.open = true;
    this.errorCode = null;
    this.savedOnce = false;
    try {
      const [rendererData, authCfg] = await Promise.all([
        invoke<SettingsData>('load_settings'),
        invoke<AuthModeSettings>('load_auth_settings'),
      ]);
      this.data = rendererData;
      this.draft = structuredClone($state.snapshot(rendererData.settings)) as R3Settings;
      this.authSaved = authCfg;
      this.authDraft = { ...authCfg };
    } catch (e) {
      this.errorCode = (e as { code?: string }).code ?? 'error.generic';
    }
  }

  get dirty(): boolean {
    if (this.tab === 'auth') {
      return (
        this.authDraft.mode !== this.authSaved.mode ||
        this.authDraft.apiUrl.trim() !== this.authSaved.apiUrl.trim() ||
        (this.authDraft.clientEngine ?? 'classic') !== (this.authSaved.clientEngine ?? 'classic') ||
        (this.authDraft.afterLaunch ?? 'close') !== (this.authSaved.afterLaunch ?? 'close') ||
        (this.authDraft.preferredBin ?? '') !== (this.authSaved.preferredBin ?? '')
      );
    }
    return !!this.data && JSON.stringify($state.snapshot(this.draft)) !== JSON.stringify($state.snapshot(this.data.settings));
  }

  /** Name of the preset matching the draft's detail values, or `custom`. */
  get preset(): string {
    const d = this.draft?.detail;
    const same = (p: Detail) => !!d && (Object.keys(p) as (keyof Detail)[]).every((k) => p[k] === d[k]);
    return this.data?.presets.find((p) => same(p.detail))?.id ?? 'custom';
  }

  applyPreset(id: string): void {
    const p = this.data?.presets.find((x) => x.id === id);
    if (p && this.draft) this.draft.detail = { ...p.detail };
  }

  async save(): Promise<void> {
    if (this.saving) return;
    if (this.tab === 'auth') {
      this.saving = true;
      this.errorCode = null;
      try {
        const saved = await invoke<AuthModeSettings>('save_auth_settings', { authIn: $state.snapshot(this.authDraft) });
        this.authSaved = saved;
        this.authDraft = { ...saved };
        this.savedOnce = true;
      } catch (e) {
        this.errorCode = (e as { code?: string }).code ?? 'error.generic';
      } finally {
        this.saving = false;
      }
      return;
    }
    if (!this.draft) return;
    this.saving = true;
    this.errorCode = null;
    try {
      await invoke('save_settings', { settingsIn: $state.snapshot(this.draft) });
      if (this.data) this.data.settings = structuredClone($state.snapshot(this.draft)) as R3Settings;
      this.savedOnce = true;
    } catch (e) {
      this.errorCode = (e as { code?: string }).code ?? 'error.generic';
    } finally {
      this.saving = false;
    }
  }
}

export const settings = new SettingsStore();
