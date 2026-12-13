<script lang="ts">
  import Select from '../primitives/Select.svelte';
  import { gates } from '../../core/stores/gates.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const options = $derived(
    gates.list.map((g) => ({ value: g.id, label: `${g.name} · ${g.pingMs === null ? '—' : `${g.pingMs} ms`}` })),
  );
  const activeGate = $derived(gates.list.find((g) => g.id === gates.selectedId));
  const pingClass = $derived(
    activeGate?.pingMs == null
      ? 'dead'
      : activeGate.pingMs < 50
        ? 'good'
        : activeGate.pingMs <= 120
          ? 'warn'
          : 'bad',
  );
</script>

{#if options.length}
  <div class="gate-row">
    <div class="sel"><Select label={t('gate.title')} {options} bind:value={gates.selectedId} /></div>
    <span class="ping {pingClass}">
      <i class="dot"></i>
      {activeGate?.pingMs == null ? '—' : `${activeGate.pingMs} ms`}
    </span>
  </div>
{/if}

<style>
  .gate-row { display: flex; align-items: flex-end; gap: 8px; }
  .sel { flex: 1; min-width: 0; }
  .ping {
    display: inline-flex; align-items: center; gap: 5px; padding: 8px 9px;
    border: 1px solid var(--rule); border-radius: var(--radius);
    font: 600 10.5px/1 var(--font-tech); font-variant-numeric: tabular-nums; white-space: nowrap;
  }
  .dot { width: 6px; height: 6px; border-radius: 50%; background: currentColor; }
  .good { color: var(--status-ok, #6ee7b7); }
  .warn { color: var(--gold-high); }
  .bad { color: var(--status-err); }
  .dead { color: var(--frost-600); }
</style>
