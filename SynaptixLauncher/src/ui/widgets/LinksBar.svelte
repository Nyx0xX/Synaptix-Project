<script lang="ts">
  import { links } from '../../core/stores/links.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const items = ['website', 'discord', 'support'] as const;
</script>

<nav>
  {#each items as k (k)}
    <button type="button" onclick={() => links.open(links.urls[k])}>{t(`links.${k}`)}</button>
  {/each}
</nav>

<style>
  nav { display: flex; justify-content: center; gap: clamp(14px, 2vw, 26px); }
  button {
    padding: 4px 0; background: none; border: 0; cursor: pointer;
    font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400);
    transition: color var(--dur-fast) var(--ease-out);
  }
  button:hover { color: var(--gold-high); }
</style>
