<script lang="ts">
  import Button from '../primitives/Button.svelte';
  import BinPickerModal from './BinPickerModal.svelte';
  import { invoke } from '../../core/ipc/invoke';
  import { license } from '../../core/stores/license.svelte';
  import { servers } from '../../core/stores/servers.svelte';
  import { patcher } from '../../core/stores/patcher.svelte';
  import { session } from '../../core/stores/session.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';
  import type { AuthModeSettings, ClientBin } from '../../core/types/ipc';

  let busy = $state(false);
  let errorCode = $state<string | null>(null);
  let errorMessage = $state<string | null>(null);
  let pickerOpen = $state(false);
  let availableBins = $state<ClientBin[]>([]);
  const ready = $derived(license.allowed && session.state === 'signedIn' && servers.selected?.status === 'online' && !patcher.blocking);
  const licenseText = $derived(license.message || t('license.blocked'));
  const hint = $derived(
    errorCode
      ? (errorCode === 'license.blocked' && errorMessage ? errorMessage : t(errorCode))
      : license.checking
        ? t('license.checking')
        : license.blocked
          ? ''
          : patcher.blocking
            ? t('start.patching')
            : session.state !== 'signedIn'
              ? t('start.needLogin')
              : servers.selected
                ? ''
                : t('start.needWorld'),
  );

  async function doLaunch(binName: string | null) {
    busy = true;
    errorCode = null;
    errorMessage = null;
    try {
      await invoke('enter_world', { worldId: servers.selectedId });
      await invoke('launch_game', { binName });
      const after = settings.authSaved.afterLaunch ?? 'close';
      if (after === 'tray') {
        await invoke('window_hide_to_tray');
        busy = false;
      } else if (after === 'keep') {
        busy = false;
      } else {
        await invoke('window_close');
      }
    } catch (e) {
      const err = e as { code?: string; message?: string };
      errorCode = err.code ?? 'error.generic';
      errorMessage = err.message?.trim() || null;
      busy = false;
    }
  }

  async function start() {
    if (!ready || busy) return;
    errorCode = null;
    if ((settings.authSaved.clientEngine ?? 'classic') === 'nextGenX64') {
      await doLaunch(null);
      return;
    }
    const bins = await invoke<ClientBin[]>('list_client_bins');
    if (bins.length === 0) {
      errorCode = 'launch.missingFile';
      return;
    }
    if (bins.length === 1) {
      await doLaunch(bins[0].name);
      return;
    }
    const pref = settings.authSaved.preferredBin;
    if (pref && bins.some((b) => b.name.toLowerCase() === pref.toLowerCase())) {
      await doLaunch(pref);
      return;
    }
    availableBins = bins;
    pickerOpen = true;
  }

  async function onPickBin(binName: string, remember: boolean) {
    pickerOpen = false;
    if (remember) {
      try {
        const saved = await invoke<AuthModeSettings>('save_auth_settings', {
          authIn: { ...$state.snapshot(settings.authSaved), preferredBin: binName },
        });
        settings.authSaved = saved;
        settings.authDraft = { ...saved };
      } catch {
        // Launch still proceeds even if preference persistence fails
      }
    }
    await doLaunch(binName);
  }

  function onKey(e: KeyboardEvent) {
    if (e.key !== 'Enter' || !ready || busy || settings.open || pickerOpen) return;
    const tag = (e.target as HTMLElement | null)?.tagName;
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || tag === 'BUTTON') return;
    if (document.querySelector('[role="dialog"]')) return;
    void start();
  }
</script>

<svelte:window onkeydown={onKey} />

<div class="launch">
  {#if license.blocked}
    <div class="license-banner" role="alert">
      <span class="license-msg">{licenseText}</span>
      <button type="button" class="license-retry" onclick={() => license.check(true)}>{t('license.retry')}</button>
    </div>
  {/if}
  <Button variant="gold" disabled={!ready || busy} onclick={start}>{t('start.label')}</Button>
  <p class="hint">{hint}</p>
</div>
<BinPickerModal open={pickerOpen} bins={availableBins} onPick={onPickBin} onclose={() => (pickerOpen = false)} />

<style>
  .hint { min-height: 12px; margin: 6px 0 0; text-align: center; font: italic 400 14px/1 var(--font-lore); color: var(--frost-400); }
  .license-banner {
    display: flex; align-items: center; justify-content: space-between; gap: 10px;
    margin-bottom: 8px; padding: 8px 10px;
    background: color-mix(in srgb, var(--status-err) 14%, var(--glass));
    border: 1px solid color-mix(in srgb, var(--status-err) 55%, transparent);
    border-radius: var(--radius);
  }
  .license-msg { font: 500 11px/1.35 var(--font-tech); color: var(--frost-100); word-break: break-word; }
  .license-retry {
    flex-shrink: 0; padding: 3px 8px; background: transparent;
    border: 1px solid color-mix(in srgb, var(--status-err) 60%, transparent); border-radius: 2px;
    cursor: pointer; font: 500 9.5px/1.1 var(--font-tech); letter-spacing: 0.14em;
    text-transform: uppercase; color: var(--frost-200);
  }
  .license-retry:hover { color: var(--gold-high); border-color: var(--gold-dim); }
</style>
