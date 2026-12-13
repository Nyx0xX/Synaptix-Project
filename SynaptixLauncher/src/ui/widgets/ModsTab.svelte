<script lang="ts">
  import { onMount } from 'svelte';
  import { invoke } from '../../core/ipc/invoke';
  import { t } from '../../core/stores/theme.svelte';
  import type { ModFlags } from '../../core/types/ipc';
  import Toggle from '../primitives/Toggle.svelte';

  let flags = $state<ModFlags>({ skipUpgradeAnim: false, viewRangeDots: false, fontFix: false, windowResize: false, d3d11Renderer: false, warMulticore: false });
  let status = $state('');

  onMount(async () => {
    flags = await invoke<ModFlags>('load_mod_flags');
  });

  async function update(key: keyof ModFlags, val: boolean) {
    flags = { ...flags, [key]: val };
    status = '';
    try {
      flags = await invoke<ModFlags>('save_mod_flags', { flags });
      status = t('mods.saved');
    } catch {
      status = t('settings.writeFailed');
    }
  }
</script>

<h3>{t('mods.title')}</h3>
<div class="list">
  <div class="row">
    <Toggle label={t('mods.skipUpgrade')} checked={flags.skipUpgradeAnim} onchange={(e) => update('skipUpgradeAnim', e.currentTarget.checked)} />
    <p class="desc">{t('mods.skipUpgradeDesc')}</p>
  </div>
  <div class="row">
    <Toggle label={t('mods.viewRangeDots')} checked={flags.viewRangeDots} onchange={(e) => update('viewRangeDots', e.currentTarget.checked)} />
    <p class="desc">{t('mods.viewRangeDotsDesc')}</p>
  </div>
  <div class="row">
    <Toggle label={t('mods.fontFix')} checked={flags.fontFix} onchange={(e) => update('fontFix', e.currentTarget.checked)} />
    <p class="desc">{t('mods.fontFixDesc')}</p>
  </div>
  <div class="row">
    <Toggle label={t('mods.windowResize')} checked={flags.windowResize} onchange={(e) => update('windowResize', e.currentTarget.checked)} />
    <p class="desc">{t('mods.windowResizeDesc')}</p>
  </div>
  <div class="row">
    <Toggle label={t('mods.d3d11Renderer')} checked={flags.d3d11Renderer} onchange={(e) => update('d3d11Renderer', e.currentTarget.checked)} />
    <p class="desc">{t('mods.d3d11RendererDesc')}</p>
  </div>
  <div class="row">
    <Toggle label={t('mods.warMulticore')} checked={flags.warMulticore} onchange={(e) => update('warMulticore', e.currentTarget.checked)} />
    <p class="desc">{t('mods.warMulticoreDesc')}</p>
  </div>
</div>
{#if status}<p class="status">{status}</p>{/if}

<style>
  h3 { margin: 0 0 12px; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  .list { display: grid; gap: 12px; }
  .row { padding: 10px 12px; background: color-mix(in srgb, var(--ink-900) 50%, transparent); border: 1px solid var(--rule); border-radius: var(--radius); }
  .desc { margin: 5px 0 0; font: 400 11px/1.3 var(--font-tech); color: var(--frost-400); }
  .status { margin: 12px 0 0; font: italic 400 13px/1.3 var(--font-lore); color: var(--gold-high); }
</style>
