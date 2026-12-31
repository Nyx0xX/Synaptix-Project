<script lang="ts">
  import pkg from '../../../package.json';
  import { invoke } from '../../core/ipc/invoke';
  import { bgm } from '../../core/stores/bgm.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { theme, t } from '../../core/stores/theme.svelte';

  const hasBgm = $derived(theme.asset('bgm') !== null);
</script>

<div class="bar" data-tauri-drag-region>
  <span class="ver">v{pkg.version}</span>
  <div class="actions">
    <button type="button" class="pill" onclick={() => void theme.setLang(theme.lang === 'en' ? 'id' : 'en')}>
      {theme.lang.toUpperCase()}
    </button>
    {#if hasBgm}
      <button type="button" class="pill" aria-label={t('settings.bgm')} title={t('settings.bgm')} onclick={() => bgm.setMuted(!bgm.muted)}>
        {bgm.muted ? 'MUTE' : 'BGM'}
      </button>
    {/if}
    <button type="button" aria-label={t('titlebar.settings')} title={t('titlebar.settings')} onclick={() => settings.show()}>
      <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M2 4.5h12M2 8h12M2 11.5h12" /><circle cx="10.5" cy="4.5" r="1.6" /><circle cx="5" cy="8" r="1.6" /><circle cx="11" cy="11.5" r="1.6" /></svg>
    </button>
    <button type="button" aria-label={t('titlebar.minimize')} title={t('titlebar.minimize')} onclick={() => invoke('window_minimize')}>
      <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 11.5h10" /></svg>
    </button>
    <button type="button" class="close" aria-label={t('titlebar.close')} title={t('titlebar.close')} onclick={() => invoke('window_close')}>
      <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3.5 3.5l9 9M12.5 3.5l-9 9" /></svg>
    </button>
  </div>
</div>

<style>
  .bar { display: flex; justify-content: space-between; align-items: center; height: 40px; padding: 0 10px 0 18px; }
  .ver { font: 500 10px/1 var(--font-tech); letter-spacing: 0.16em; color: var(--frost-600); pointer-events: none; }
  .actions { display: flex; align-items: center; gap: 2px; }
  button {
    display: grid; place-items: center; width: 34px; height: 30px; cursor: pointer;
    background: transparent; border: 0; color: var(--frost-400);
    transition: color var(--dur-fast) var(--ease-out), background var(--dur-fast) var(--ease-out);
  }
  button.pill { width: auto; padding: 0 8px; font: 600 9.5px/1 var(--font-tech); letter-spacing: 0.14em; }
  button:hover { color: var(--gold-high); background: color-mix(in srgb, var(--frost-100) 7%, transparent); }
  .close:hover { color: var(--status-err); }
  svg { width: 15px; height: 15px; fill: none; stroke: currentColor; stroke-width: 1.3; stroke-linecap: round; }
  circle { fill: var(--ink-800); }
</style>
