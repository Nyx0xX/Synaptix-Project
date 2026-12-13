<script lang="ts">
  import AudioTab from './AudioTab.svelte';
  import AuthTab from './AuthTab.svelte';
  import DoctorTab from './DoctorTab.svelte';
  import GraphicsTab from './GraphicsTab.svelte';
  import ModsTab from './ModsTab.svelte';
  import ThemeTab from './ThemeTab.svelte';
  import Button from '../primitives/Button.svelte';
  import Modal from '../primitives/Modal.svelte';
  import { settings, type SettingsTab } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const tabs: SettingsTab[] = ['theme', 'auth', 'graphics', 'audio', 'mods', 'doctor'];
  const isRendererTab = $derived(settings.tab === 'graphics' || settings.tab === 'audio');
  const editable = $derived(settings.tab === 'auth' || isRendererTab);
  const missing = $derived(isRendererTab && settings.data !== null && !settings.data.found);
  const status = $derived(
    settings.errorCode
      ? t(settings.errorCode)
      : missing
        ? t('settings.notFound')
        : settings.savedOnce && !settings.dirty
          ? t(settings.tab === 'auth' ? 'auth.saved' : 'settings.saved')
          : '',
  );
</script>

<Modal open={settings.open} title={t('settings.title')} closeLabel={t('settings.close')} wide onclose={() => (settings.open = false)}>
  <div class="tabs" role="tablist">
    {#each tabs as id (id)}
      <button type="button" role="tab" aria-selected={settings.tab === id} class:on={settings.tab === id} onclick={() => (settings.tab = id)}>{t(`settings.tab.${id}`)}</button>
    {/each}
  </div>
  {#if settings.tab === 'theme'}
    <ThemeTab />
  {:else if settings.tab === 'auth'}
    <AuthTab />
  {:else if settings.tab === 'mods'}
    <ModsTab />
  {:else if settings.tab === 'doctor'}
    <DoctorTab />
  {:else if missing}
    <p class="status">{t('settings.notFound')}</p>
  {:else if settings.tab === 'graphics'}
    <GraphicsTab />
  {:else}
    <AudioTab />
  {/if}
  {#if editable && !missing}
    <div class="foot">
      <span class="status" role="status">{status}</span>
      <Button disabled={!settings.dirty || settings.saving} onclick={() => settings.save()}>{t('settings.save')}</Button>
    </div>
  {/if}
</Modal>

<style>
  .tabs { display: flex; flex-wrap: nowrap; justify-content: space-between; gap: 4px; margin-bottom: 16px; border-bottom: 1px solid var(--rule); }
  .tabs button {
    flex: 0 0 auto; white-space: nowrap;
    padding: 8px 9px; cursor: pointer; background: none; border: 0; border-bottom: 2px solid transparent;
    font: 600 10px/1 var(--font-display); letter-spacing: 0.12em; text-transform: uppercase; color: var(--frost-400);
    transition: color var(--dur-fast) var(--ease-out), border-color var(--dur-fast) var(--ease-out);
  }
  .tabs button:hover { color: var(--frost-100); }
  .tabs button.on { color: var(--gold-high); border-bottom-color: var(--gold); }
  .foot { display: flex; align-items: center; justify-content: space-between; gap: 12px; margin-top: 18px; }
  .status { margin: 0; font: italic 400 14px/1.3 var(--font-lore); color: var(--frost-400); }
</style>
