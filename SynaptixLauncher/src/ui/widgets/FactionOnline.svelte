<script lang="ts">
  import { factions } from '../../core/stores/factions.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const rows = ['bellato', 'cora', 'accretia'] as const;
</script>

<section>
  <h3>{t('faction.title')}</h3>
  {#each rows as f (f)}
    <div class="row" style:--c="var(--faction-{f})">
      <span class="name">{t(`faction.${f}`)}</span>
      <span class="n">{factions.counts[f]}</span>
      <span class="bar"><span style:width="{factions.total ? (factions.counts[f] / factions.total) * 100 : 0}%"></span></span>
    </div>
  {/each}
</section>

<style>
  h3 { margin: 0 0 6px; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  .row { display: grid; grid-template-columns: 1fr auto; column-gap: 8px; margin-bottom: 7px; }
  .name { font: 400 12px/1.2 var(--font-tech); color: var(--c); }
  .n { font: 500 12px/1.2 var(--font-tech); color: var(--frost-200); font-variant-numeric: tabular-nums; }
  .bar { grid-column: 1 / -1; height: 2px; margin-top: 4px; background: var(--rule); }
  @media (max-height: 640px) { .bar { display: none; } .row { margin-bottom: 4px; } }
  .bar span { display: block; height: 100%; background: var(--c); transition: width var(--dur-slow) var(--ease-out); }
</style>
