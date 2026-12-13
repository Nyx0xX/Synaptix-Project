<script lang="ts">
  import { patcher } from '../../core/stores/patcher.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const p = $derived(patcher.progress);
  const label = $derived(t(`patcher.${p.phase}`));
  const problem = $derived(p.phase === 'offline' || p.phase === 'failed');
  const busy = $derived(p.phase === 'checking' || p.phase === 'downloading');
  const mbps = $derived((p.speedBps / 1_000_000).toFixed(1));
  const eta = $derived(`${Math.floor(p.etaSec / 60)}:${String(p.etaSec % 60).padStart(2, '0')}`);
</script>

<div class="patcher" class:idle={p.phase === 'idle'} class:problem>
  <div class="head">
    <span class="label">{label}</span>
    <div class="right">
      {#if p.phase === 'idle'}
        <button type="button" class="act" onclick={() => patcher.repair()}>{t('patcher.repair')}</button>
      {:else if busy}
        <button type="button" class="act warn" onclick={() => patcher.cancel()}>{t('patcher.cancel')}</button>
      {:else if problem}
        {#if p.error === 'patch.gameRunning'}
          <button type="button" class="act warn" onclick={() => patcher.closeGameAndRetry()}>{t('patcher.closeGameRetry')}</button>
        {/if}
        <button type="button" class="act" onclick={() => patcher.retry()}>{t('patcher.retry')}</button>
        <button type="button" class="act" onclick={() => patcher.repair()}>{t('patcher.repair')}</button>
      {/if}
      <span class="pct">{Math.round(p.percent)}<small>%</small></span>
    </div>
  </div>
  <div class="track" role="progressbar" aria-valuemin="0" aria-valuemax="100" aria-valuenow={Math.round(p.percent)}>
    <div class="fill" style:width="{p.percent}%"></div>
  </div>
  <div class="meta">
    <span class="file">{p.phase === 'downloading' ? p.file : ''}</span>
    {#if problem && p.error}
      <span class="why">{t(p.error)}</span>
    {:else if p.phase === 'downloading'}
      <span>{t('patcher.summary', { done: p.done, total: p.total })} · {mbps} MB/s · {eta}</span>
    {/if}
  </div>
</div>

<style>
  .patcher { padding: 12px 16px 10px; background: var(--glass); border: 1px solid var(--rule); backdrop-filter: blur(var(--blur)); border-radius: var(--radius); }
  .head { display: flex; align-items: center; justify-content: space-between; gap: 8px; }
  .right { display: flex; align-items: center; gap: 8px; }
  .label { font: 600 11px/1 var(--font-display); letter-spacing: 0.26em; text-transform: uppercase; color: var(--frost-200); }
  .pct { font: 600 22px/1 var(--font-display); color: var(--gold-high); font-variant-numeric: tabular-nums; }
  small { font-size: 12px; margin-left: 2px; color: var(--gold); }
  .act {
    padding: 3px 8px; background: transparent; border: 1px solid var(--rule); border-radius: 2px; cursor: pointer;
    font: 500 9.5px/1.1 var(--font-tech); letter-spacing: 0.14em; text-transform: uppercase; color: var(--frost-400);
    transition: color var(--dur-fast) var(--ease-out), border-color var(--dur-fast) var(--ease-out);
  }
  .act:hover { color: var(--gold-high); border-color: var(--gold-dim); }
  .act.warn:hover { color: var(--status-err); border-color: var(--status-err); }
  .track { height: 4px; margin: 10px 0 8px; background: var(--rule); overflow: hidden; }
  .fill { height: 100%; background: linear-gradient(90deg, var(--gold-dim), var(--gold), var(--gold-high)); box-shadow: 0 0 12px var(--gold); transition: width var(--dur-base) var(--ease-out); }
  .idle .fill { background: var(--status-ok); box-shadow: 0 0 10px var(--status-ok); }
  .meta { display: flex; justify-content: space-between; gap: 12px; min-height: 12px; font: 400 10.5px/1 var(--font-tech); color: var(--frost-400); }
  .problem .fill { background: var(--status-warn); box-shadow: none; width: 0; }
  .problem .pct { display: none; }
  .why { color: var(--status-warn); }
  .file { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; color: var(--frost-600); }
</style>
