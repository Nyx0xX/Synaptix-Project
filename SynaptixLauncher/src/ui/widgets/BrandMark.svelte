<script lang="ts">
  import Crest from '../../fx/Crest.svelte';
  import { t } from '../../core/stores/theme.svelte';
</script>

<div class="brand">
  <Crest size={76} />
  <div class="text">
    <h1>{t('brand.title')}</h1>
    <p>{t('brand.subtitle')}</p>
  </div>
</div>

<style>
  .brand { display: flex; align-items: center; gap: clamp(14px, 1.6vw, 22px); }
  h1 {
    margin: 0; font: 700 clamp(20px, 2.5vw, 30px)/1.1 var(--font-display);
    letter-spacing: var(--title-tracking, 0.12em); text-transform: var(--title-case, none);
    color: var(--frost-100); text-shadow: 0 2px 18px color-mix(in srgb, var(--ink-900) 80%, transparent);
  }
  p { margin: 6px 0 0; font: italic 400 clamp(15px, 1.5vw, 19px)/1.2 var(--font-lore); color: var(--gold-high); letter-spacing: 0.04em; }
</style>
