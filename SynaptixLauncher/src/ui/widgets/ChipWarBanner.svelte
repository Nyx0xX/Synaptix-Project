<script lang="ts">
  import { t } from '../../core/stores/theme.svelte';

  const WAR_HOURS = [6, 14, 22];
  let nowMs = $state(Date.now());

  $effect(() => {
    const id = setInterval(() => (nowMs = Date.now()), 1000);
    return () => clearInterval(id);
  });

  const cw = $derived.by(() => {
    const utc7 = new Date(nowMs + 7 * 3600_000);
    const secOfDay = utc7.getUTCHours() * 3600 + utc7.getUTCMinutes() * 60 + utc7.getUTCSeconds();
    for (const h of WAR_HOURS) {
      const start = h * 3600;
      if (secOfDay >= start && secOfDay < start + 3600) {
        return { active: true, clock: formatDur(start + 3600 - secOfDay) };
      }
    }
    const nextStart = WAR_HOURS.map((h) => h * 3600).find((s) => s > secOfDay) ?? (WAR_HOURS[0] + 24) * 3600;
    return { active: false, clock: formatDur(nextStart - secOfDay) };
  });

  function formatDur(total: number): string {
    const h = Math.floor(total / 3600);
    const m = Math.floor((total % 3600) / 60);
    const s = total % 60;
    return `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
  }
</script>

<div class="cw" class:active={cw.active}>
  <span class="lbl">{cw.active ? t('chipwar.active') : t('chipwar.next')}</span>
  <span class="time">{cw.clock}</span>
</div>

<style>
  .cw {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 7px 11px; border: 1px solid var(--rule); border-radius: var(--radius);
    background: color-mix(in srgb, var(--ink-900) 55%, transparent);
  }
  .cw.active { border-color: var(--gold-dim); background: color-mix(in srgb, var(--gold-dim) 18%, transparent); }
  .lbl { font: 600 9.5px/1 var(--font-tech); letter-spacing: 0.16em; text-transform: uppercase; color: var(--frost-400); }
  .cw.active .lbl { color: var(--gold-high); }
  .time { font: 600 13px/1 var(--font-display); font-variant-numeric: tabular-nums; color: var(--gold-high); letter-spacing: 0.1em; }
</style>
