<script lang="ts">
  import { onMount } from 'svelte';
  import { invoke } from '../../core/ipc/invoke';
  import { t } from '../../core/stores/theme.svelte';
  import type { CleanReport, DoctorReport } from '../../core/types/ipc';
  import Button from '../primitives/Button.svelte';

  let report = $state<DoctorReport | null>(null);
  let busy = $state(false);
  let note = $state('');

  async function scan() {
    busy = true; note = '';
    try { report = await invoke<DoctorReport>('run_client_doctor'); }
    finally { busy = false; }
  }

  async function cleanLogs() {
    if (busy) return;
    busy = true;
    try {
      const res = await invoke<CleanReport>('clean_client_logs');
      note = t('doctor.cleaned', { files: res.deletedFiles, kb: Math.round(res.freedBytes / 1024) });
      report = await invoke<DoctorReport>('run_client_doctor');
    } finally { busy = false; }
  }

  onMount(() => void scan());
</script>

<h3>{t('doctor.title')}</h3>
{#if report}
  <ul class="checks">
    <li class:ok={report.rfBinPresent}>
      <span>{report.detectedBins?.length ? report.detectedBins.join(', ') : t('doctor.rfBin')}</span>
      <strong>{report.rfBinPresent ? 'OK' : t('doctor.missing')}</strong>
    </li>
    <li class:ok={report.rfBinPresent && report.rfBinLaa} class:warn={report.rfBinPresent && !report.rfBinLaa}>
      <span>{t('doctor.laaCheck')}</span>
      <strong>{!report.rfBinPresent ? t('doctor.missing') : report.rfBinLaa ? t('doctor.laaOk') : t('doctor.laaMissing', { bins: report.laaMissingBins?.join(', ') || t('doctor.rfBin') })}</strong>
    </li>
    <li class:ok={report.synaptixDllPresent} class:warn={report.avQuarantineSuspected}>
      <span>{t('doctor.synaptixDll')}</span>
      <strong>{report.synaptixDllPresent ? 'OK' : t('doctor.avWarning')}</strong>
    </li>
    <li class:ok={report.nextgenX64Present}>
      <span>{t('doctor.nextgen')}</span>
      <strong>{report.nextgenX64Present ? 'OK' : t('doctor.optionalMissing')}</strong>
    </li>
    <li class:ok={report.serverReachable}>
      <span>{t('doctor.server')}</span>
      <strong>{report.serverReachable ? t('servers.online') : t('servers.offline')}</strong>
    </li>
    <li class:ok={report.cleanableFiles === 0}>
      <span>{t('doctor.clutter')}</span>
      <strong>{report.cleanableFiles} ({Math.round(report.cleanableBytes / 1024)} KB)</strong>
    </li>
  </ul>
  <div class="actions">
    <Button disabled={busy} onclick={scan}>{t('doctor.rescan')}</Button>
    <Button disabled={busy || report.cleanableFiles === 0} onclick={cleanLogs}>{t('doctor.cleanLogs')}</Button>
    <Button onclick={() => void invoke('open_game_folder', { subfolder: null })}>{t('doctor.openGame')}</Button>
    <Button onclick={() => void invoke('open_game_folder', { subfolder: 'ScreenShots' })}>{t('doctor.openShots')}</Button>
  </div>
{/if}
{#if note}<p class="note">{note}</p>{/if}

<style>
  h3 { margin: 0 0 10px; font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400); }
  .checks { list-style: none; margin: 0 0 14px; padding: 0; display: grid; gap: 6px; }
  .checks li {
    display: flex; justify-content: space-between; align-items: center; gap: 8px; padding: 8px 12px;
    background: color-mix(in srgb, var(--ink-900) 55%, transparent); border-left: 2px solid var(--status-err);
    font: 400 12px/1.2 var(--font-tech); color: var(--frost-200);
  }
  .checks li.ok { border-left-color: var(--status-ok, #6ee7b7); }
  .checks li.warn { border-left-color: var(--status-warn, #f59e0b); color: var(--status-warn, #f59e0b); }
  .actions { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; }
  .note { margin: 12px 0 0; font: italic 400 13px/1.3 var(--font-lore); color: var(--gold-high); }
</style>
