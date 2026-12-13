<script lang="ts">
  import { onMount } from 'svelte';
  import { invoke } from '../../core/ipc/invoke';
  import Input from '../primitives/Input.svelte';
  import Select from '../primitives/Select.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';
  import type { AfterLaunch, AuthMode, ClientBin, ClientEngine } from '../../core/types/ipc';

  let bins = $state<ClientBin[]>([]);
  onMount(async () => {
    bins = await invoke<ClientBin[]>('list_client_bins');
  });

  const modes: { id: AuthMode; titleKey: string; descKey: string }[] = [
    { id: 'native', titleKey: 'auth.mode.native', descKey: 'auth.mode.nativeDesc' },
    { id: 'synaptixAuth', titleKey: 'auth.mode.synaptix', descKey: 'auth.mode.synaptixDesc' },
  ];
  const engines: { id: ClientEngine; titleKey: string; descKey: string }[] = [
    { id: 'classic', titleKey: 'engine.classic', descKey: 'engine.classicDesc' },
    { id: 'nextGenX64', titleKey: 'engine.nextGenX64', descKey: 'engine.nextGenX64Desc' },
  ];
  const afterOpts: { id: AfterLaunch; labelKey: string }[] = [
    { id: 'close', labelKey: 'auth.after.close' },
    { id: 'tray', labelKey: 'auth.after.tray' },
    { id: 'keep', labelKey: 'auth.after.keep' },
  ];
  const hasX64 = $derived(settings.data?.hasNextgenX64 ?? false);
  const currentEngine = $derived(settings.authDraft?.clientEngine ?? 'classic');
  const currentAfter = $derived(settings.authDraft?.afterLaunch ?? 'close');
  const binOpts = $derived([
    { value: '', label: t('auth.binAsk') },
    ...bins.map((b) => ({ value: b.name, label: `${b.name} (${b.arch})` })),
  ]);
</script>

{#if settings.authDraft}
  <h3>{t('auth.modeTitle')}</h3>
  <ul role="radiogroup" aria-label={t('auth.modeTitle')}>
    {#each modes as m (m.id)}
      <li>
        <button type="button" role="radio" aria-checked={settings.authDraft.mode === m.id} class:on={settings.authDraft.mode === m.id}
          onclick={() => { if (settings.authDraft) settings.authDraft.mode = m.id; }}>
          <span class="name">{t(m.titleKey)}</span>
          <span class="desc">{t(m.descKey)}</span>
        </button>
      </li>
    {/each}
  </ul>

  {#if settings.authDraft.mode === 'synaptixAuth'}
    <div class="api-box"><Input label={t('auth.apiUrl')} bind:value={settings.authDraft.apiUrl} autocomplete="off" /></div>
  {/if}

  <h3 class="sec">{t('engine.title')}</h3>
  <ul role="radiogroup" aria-label={t('engine.title')}>
    {#each engines as eng (eng.id)}
      {@const disabled = eng.id === 'nextGenX64' && !hasX64}
      <li>
        <button type="button" role="radio" aria-checked={currentEngine === eng.id} class:on={currentEngine === eng.id} {disabled}
          onclick={() => { if (settings.authDraft && !disabled) settings.authDraft.clientEngine = eng.id; }}>
          <span class="name">{t(eng.titleKey)}</span>
          <span class="desc">{disabled ? t('engine.notInstalled') : t(eng.descKey)}</span>
        </button>
      </li>
    {/each}
  </ul>

  <h3 class="sec">{t('auth.afterTitle')}</h3>
  <div class="pills" role="radiogroup" aria-label={t('auth.afterTitle')}>
    {#each afterOpts as opt (opt.id)}
      <button type="button" role="radio" aria-checked={currentAfter === opt.id} class:on={currentAfter === opt.id}
        onclick={() => { if (settings.authDraft) settings.authDraft.afterLaunch = opt.id; }}>
        {t(opt.labelKey)}
      </button>
    {/each}
  </div>
  {#if bins.length > 1 || settings.authDraft.preferredBin}
    <div class="api-box">
      <Select
        label={t('auth.binPrefTitle')}
        options={binOpts}
        value={settings.authDraft.preferredBin ?? ''}
        onchange={(v) => {
          if (settings.authDraft) settings.authDraft.preferredBin = v || null;
        }}
      />
    </div>
  {/if}
  <p class="hint">{t('auth.hint')}</p>
{/if}

<style>
  h3 { margin: 0 0 8px; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  h3.sec { margin-top: 14px; }
  ul { list-style: none; margin: 0; padding: 0; display: grid; gap: 6px; }
  ul button {
    display: grid; gap: 4px; width: 100%; box-sizing: border-box; text-align: left; padding: 10px 12px; cursor: pointer;
    background: color-mix(in srgb, var(--ink-900) 55%, transparent); color: var(--frost-200);
    border: 0; border-left: 2px solid transparent; border-radius: var(--radius);
  }
  ul button:hover:not(:disabled), .pills button:hover { background: color-mix(in srgb, var(--ink-600) 75%, transparent); }
  ul button:disabled { opacity: 0.5; cursor: not-allowed; }
  ul button.on, .pills button.on { border-color: var(--gold); background: color-mix(in srgb, var(--ink-600) 90%, transparent); color: var(--gold-high); }
  .name { font: 600 13.5px/1.2 var(--font-display); letter-spacing: 0.08em; }
  .desc { font: 400 11px/1.3 var(--font-tech); color: var(--frost-400); }
  .api-box { margin-top: 12px; }
  .pills { display: grid; grid-template-columns: repeat(3, 1fr); gap: 6px; }
  .pills button {
    padding: 8px; cursor: pointer; background: color-mix(in srgb, var(--ink-900) 55%, transparent);
    color: var(--frost-200); border: 1px solid var(--rule); border-radius: var(--radius);
    font: 500 11px/1.1 var(--font-tech);
  }
  .hint { margin: 12px 0 0; font: italic 400 13px/1.3 var(--font-lore); color: var(--frost-400); }
</style>
