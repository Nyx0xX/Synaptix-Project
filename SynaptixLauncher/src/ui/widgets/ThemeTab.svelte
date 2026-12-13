<script lang="ts">
  import { bgm } from '../../core/stores/bgm.svelte';
  import { theme, t } from '../../core/stores/theme.svelte';
  import Toggle from '../primitives/Toggle.svelte';

  const hasBgm = $derived(theme.asset('bgm') !== null);
</script>

<h3>{t('settings.theme')}</h3>
<ul role="radiogroup" aria-label={t('settings.theme')}>
  {#each theme.available as th (th.id)}
    <li>
      <button type="button" role="radio" aria-checked={theme.current?.manifest.id === th.id}
              class:on={theme.current?.manifest.id === th.id} disabled={!th.valid}
              onclick={() => theme.select(th.id)}>
        <span class="name">{th.name}</span>
        <span class="ep">{th.valid ? t('settings.episode', { n: th.episode }) : t('settings.invalid')}</span>
      </button>
    </li>
  {/each}
</ul>
<h3 class="sec">{t('settings.language')}</h3>
<div class="langs">
  <button type="button" class:on={theme.lang === 'en'} onclick={() => void theme.setLang('en')}>English (EN)</button>
  <button type="button" class:on={theme.lang === 'id'} onclick={() => void theme.setLang('id')}>Bahasa Indonesia (ID)</button>
</div>
{#if hasBgm}
  <div class="bgm"><Toggle label={t('settings.bgm')} checked={!bgm.muted} onchange={(e) => bgm.setMuted(!e.currentTarget.checked)} /></div>
{/if}
<p class="hint">{theme.error ? t(theme.error) : t('settings.themeHint')}</p>

<style>
  h3 { margin: 0 0 10px; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  h3.sec { margin-top: 14px; }
  ul { list-style: none; margin: 0; padding: 0; display: grid; gap: 6px; }
  ul button, .langs button {
    display: flex; width: 100%; box-sizing: border-box; align-items: center; justify-content: space-between; padding: 10px 14px; cursor: pointer;
    background: color-mix(in srgb, var(--ink-900) 55%, transparent); color: var(--frost-200);
    border: 0; border-left: 2px solid transparent; border-radius: var(--radius);
    transition: background var(--dur-fast) var(--ease-out), border-color var(--dur-fast) var(--ease-out);
  }
  .langs { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; }
  .langs button { justify-content: center; font: 500 12px/1.2 var(--font-tech); border: 1px solid var(--rule); }
  ul button:hover:not(:disabled), .langs button:hover { background: color-mix(in srgb, var(--ink-600) 75%, transparent); }
  ul button.on, .langs button.on { border-color: var(--gold); color: var(--gold-high); background: color-mix(in srgb, var(--ink-600) 90%, transparent); }
  ul button:disabled { cursor: not-allowed; color: var(--status-err); opacity: 0.8; }
  .name { font: 600 14px/1.2 var(--font-display); letter-spacing: 0.1em; }
  .ep { font: 500 10px/1 var(--font-tech); letter-spacing: 0.16em; text-transform: uppercase; color: var(--frost-400); }
  .bgm { margin-top: 14px; }
  .hint { margin: 14px 0 0; font: italic 400 14px/1.3 var(--font-lore); color: var(--frost-400); }
</style>
