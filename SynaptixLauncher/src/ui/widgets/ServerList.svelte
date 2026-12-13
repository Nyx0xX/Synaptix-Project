<script lang="ts">
  import StatusBadge from './StatusBadge.svelte';
  import { factions } from '../../core/stores/factions.svelte';
  import { gates } from '../../core/stores/gates.svelte';
  import { servers } from '../../core/stores/servers.svelte';
  import { t } from '../../core/stores/theme.svelte';

  let refreshing = $state(false);
  async function refreshAll() {
    if (refreshing) return;
    refreshing = true;
    try {
      await Promise.all([
        servers.worlds.length ? servers.load() : Promise.resolve(),
        gates.load(),
        factions.load(),
      ]);
    } finally {
      refreshing = false;
    }
  }
</script>

<section>
  <div class="head">
    <h3>{t('servers.title')}</h3>
    <button type="button" class="refresh" disabled={refreshing} onclick={refreshAll} title={t('servers.refresh')}>
      {refreshing ? '…' : '↻'}
    </button>
  </div>
  {#if servers.worlds.length === 0}
    <p class="empty">{t('servers.empty')}</p>
  {:else}
    <ul role="radiogroup" aria-label={t('servers.title')}>
      {#each servers.worlds as w (w.id)}
        <li>
          <button type="button" role="radio" aria-checked={servers.selectedId === w.id}
                  class:on={servers.selectedId === w.id} disabled={w.status !== 'online'}
                  onclick={() => (servers.selectedId = w.id)}>
            <span class="name">{w.name}</span>
            <span class="right">
              {#if w.status === 'online'}
                <span class="pop">{w.population} {t('servers.players')}</span>
              {/if}
              <StatusBadge status={w.status} />
            </span>
          </button>
        </li>
      {/each}
    </ul>
  {/if}
</section>

<style>
  .head { display: flex; align-items: center; justify-content: space-between; margin-bottom: 6px; }
  h3 { margin: 0; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  .refresh { background: none; border: 1px solid var(--rule); border-radius: 2px; color: var(--frost-400); cursor: pointer; font: 500 11px/1 var(--font-tech); padding: 2px 6px; }
  .refresh:hover:not(:disabled) { color: var(--gold-high); border-color: var(--gold-dim); }
  ul { list-style: none; margin: 0; padding: 0; display: grid; gap: 4px; }
  button[role="radio"] {
    display: flex; width: 100%; align-items: center; justify-content: space-between; gap: 10px; box-sizing: border-box;
    padding: 10px 12px; cursor: pointer; text-align: left; color: var(--frost-200);
    background: color-mix(in srgb, var(--ink-900) 50%, transparent);
    border: 0; border-left: 2px solid transparent; border-radius: var(--radius);
    transition: background var(--dur-fast) var(--ease-out), border-color var(--dur-fast) var(--ease-out);
  }
  button[role="radio"]:hover:not(:disabled) { background: color-mix(in srgb, var(--ink-600) 70%, transparent); }
  button.on { border-left-color: var(--gold); background: color-mix(in srgb, var(--ink-600) 85%, transparent); }
  button:disabled { cursor: not-allowed; color: var(--frost-600); }
  .name { font: 600 13px/1.2 var(--font-display); letter-spacing: 0.08em; }
  .right { display: flex; align-items: center; gap: 8px; }
  .pop { font: 400 10.5px/1 var(--font-tech); color: var(--frost-400); }
  .empty { margin: 0; font: italic 400 15px/1.3 var(--font-lore); color: var(--frost-400); }
</style>
