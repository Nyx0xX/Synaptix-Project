<script lang="ts">
  import Toggle from '../primitives/Toggle.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';
</script>

{#if settings.draft}
  <div class="grid">
    <Toggle label={t('aud.sound')} bind:checked={settings.draft.sound} />
    <Toggle label={t('aud.music')} bind:checked={settings.draft.music} />
    <Toggle label={t('aud.mouseAccel')} bind:checked={settings.draft.mouseAccel} />
  </div>
{/if}

<style>
  .grid { display: grid; gap: 16px; }
</style>
