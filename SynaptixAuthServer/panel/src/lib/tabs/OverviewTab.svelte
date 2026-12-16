<script lang="ts">
  import type {
    BackupResult,
    EngineOverview,
    LicenseStatus,
    PanelBootstrap,
    PopulationLogRecord,
    WorldBackupResult,
  } from '../types';
  import { errorText, tauriInvoke, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';

  interface Props {
    overview: EngineOverview | null;
    bootstrap: PanelBootstrap | null;
    licenseStatus: LicenseStatus | null;
    api: AuthApiClient;
    connected: boolean;
    isDesktop: boolean;
    onStartDaemon: (mockDb: boolean) => void;
    onStopDaemon: () => void;
    onRestartDaemon: (mockDb: boolean) => void;
    onStartAllStack: (mockDb: boolean) => Promise<void>;
    onStopAllStack: () => Promise<void>;
    onBootstrapUpdate: (b: PanelBootstrap) => void;
    onRefreshLicense: () => Promise<void>;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let {
    overview,
    bootstrap,
    licenseStatus,
    api,
    connected,
    isDesktop,
    onStartDaemon,
    onStopDaemon,
    onRestartDaemon,
    onStartAllStack,
    onStopAllStack,
    onBootstrapUpdate,
    onRefreshLicense,
    onNotify,
  }: Props = $props();

  let mockDbMode = $state(false);
  let broadcastText = $state('');
  let busy = $state(false);
  let pgBusy = $state(false);
  let botBusy = $state(false);
  let stackBusy = $state(false);
  let worldBackupBusy = $state(false);
  let popHistory = $state<PopulationLogRecord[]>([]);
  let popLoading = $state(false);
  let licenseBusy = $state(false);

  function licenseBadgeClass(lic: LicenseStatus | null): string {
    if (!lic) return 'badge-muted';
    if (!lic.allowed) return 'badge-danger';
    if (lic.expiry_warning) return 'badge-warn';
    return 'badge-ok';
  }

  function licenseBadgeLabel(lic: LicenseStatus | null): string {
    if (!lic) return connected ? 'LOADING' : 'OFFLINE';
    if (!lic.allowed) return `BLOCKED (${lic.outcome})`;
    if (lic.expiry_warning) return `EXPIRING (${lic.days_remaining ?? 0}d)`;
    if (lic.outcome === 'mock_bypass') return 'MOCK BYPASS';
    return 'ACTIVE';
  }

  function fmtLicenseExpiry(lic: LicenseStatus): string {
    if (lic.expires_at === 0) return 'Lifetime';
    const d = new Date(lic.expires_at * 1000).toLocaleDateString(undefined, {
      year: 'numeric',
      month: 'short',
      day: 'numeric',
    });
    if (lic.days_remaining !== null) {
      return `${d} (${lic.days_remaining}d left)`;
    }
    return d;
  }

  async function copyMaskedHwid() {
    if (!licenseStatus?.masked_hwid) return;
    try {
      await navigator.clipboard.writeText(licenseStatus.masked_hwid);
      onNotify('Masked HWID copied to clipboard');
    } catch {
      onNotify('Could not copy masked HWID to clipboard', true);
    }
  }

  async function handleRefreshLicense() {
    if (!connected || licenseBusy) return;
    licenseBusy = true;
    try {
      await onRefreshLicense();
    } finally {
      licenseBusy = false;
    }
  }

  async function loadPopHistory() {
    if (!connected) return;
    popLoading = true;
    try {
      const rows = await api.request<PopulationLogRecord[]>('/api/v1/history/population?limit=48');
      popHistory = [...rows].sort((a, b) => a.id - b.id);
    } catch {
      // Non-fatal if history endpoint is temporarily unavailable
    } finally {
      popLoading = false;
    }
  }

  $effect(() => {
    if (connected) {
      loadPopHistory();
    }
  });

  function fmtBytes(bytes: number): string {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  async function handleStartPostgres() {
    pgBusy = true;
    try {
      const updated = await tauriInvoke<PanelBootstrap>('start_postgres');
      onBootstrapUpdate(updated);
      onNotify('PostgreSQL 17 started');
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      pgBusy = false;
    }
  }

  async function handleStopPostgres() {
    if (!(await confirmAction({
      title: 'Stop PostgreSQL 17?',
      message: 'synaptix-authd loses its database: logins, registration and the website backend fail until PostgreSQL is started again.',
      confirmLabel: 'Stop PostgreSQL',
      danger: true,
    }))) return;
    pgBusy = true;
    try {
      const updated = await tauriInvoke<PanelBootstrap>('stop_postgres');
      onBootstrapUpdate(updated);
      onNotify('PostgreSQL 17 stopped');
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      pgBusy = false;
    }
  }

  async function handleStartBot() {
    botBusy = true;
    try {
      const updated = await tauriInvoke<PanelBootstrap>('start_discord_bot');
      onBootstrapUpdate(updated);
      onNotify('Reforged Faith Discord Bot started');
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      botBusy = false;
    }
  }

  async function handleStopBot() {
    if (!(await confirmAction({
      title: 'Stop the Discord bot?',
      message: 'Slash commands, Chip War announcements and the web ticket bridge stop until the bot is started again.',
      confirmLabel: 'Stop bot',
      danger: true,
    }))) return;
    botBusy = true;
    try {
      const updated = await tauriInvoke<PanelBootstrap>('stop_discord_bot');
      onBootstrapUpdate(updated);
      onNotify('Reforged Faith Discord Bot stopped');
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      botBusy = false;
    }
  }

  async function handleStartStack() {
    stackBusy = true;
    try {
      await onStartAllStack(mockDbMode);
    } finally {
      stackBusy = false;
    }
  }

  async function handleStopStack() {
    stackBusy = true;
    try {
      await onStopAllStack();
    } finally {
      stackBusy = false;
    }
  }

  async function handleBackupDatabase() {
    pgBusy = true;
    try {
      const res = await tauriInvoke<BackupResult>('backup_database');
      onNotify(`Backup saved: ${res.file_path} (${fmtBytes(res.size_bytes)})`);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      pgBusy = false;
    }
  }

  async function handleBackupWorldDatabase() {
    worldBackupBusy = true;
    try {
      const res = await tauriInvoke<WorldBackupResult>('backup_world_database');
      onNotify(
        `RF_World backup saved: ${res.file_path} (${fmtBytes(res.size_bytes)}, SHA-256 ${res.sha256.slice(0, 12)}...)`
      );
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      worldBackupBusy = false;
    }
  }

  function fmtUptime(s: number): string {
    const h = Math.floor(s / 3600);
    const m = Math.floor((s % 3600) / 60);
    const sec = s % 60;
    return `${h}h ${m}m ${sec}s`;
  }

  async function toggleGate(field: 'external_login_open' | 'maintenance_mode', value: boolean) {
    busy = true;
    try {
      await api.request('/api/v1/server/gate', {
        method: 'POST',
        body: JSON.stringify({ [field]: value }),
      });
      onNotify(`Updated ${field} -> ${value}`);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  async function sendGlobalBroadcast() {
    if (!broadcastText.trim()) return;
    busy = true;
    try {
      const res = await api.request<{ sent_to: number }>('/api/v1/worlds/broadcast', {
        method: 'POST',
        body: JSON.stringify({ world_code: null, message: broadcastText.trim() }),
      });
      onNotify(`Broadcast sent to ${res.sent_to} open world(s)`);
      broadcastText = '';
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  let totalRace = $derived(
    overview ? overview.race_counts.bellato + overview.race_counts.cora + overview.race_counts.accretia : 0
  );

  let chartMax = $derived.by(() => {
    let m = 10;
    for (const p of popHistory) {
      m = Math.max(m, p.bellato, p.cora, p.accretia);
    }
    return m;
  });

  function buildPolyline(selector: (p: PopulationLogRecord) => number): string {
    if (popHistory.length === 0) return '';
    const w = 620;
    const h = 120;
    const padX = 10;
    const padY = 10;
    const maxVal = Math.max(1, chartMax);
    return popHistory
      .map((p, idx) => {
        const x = popHistory.length === 1 ? padX + w / 2 : padX + (idx / (popHistory.length - 1)) * w;
        const y = padY + h - (selector(p) / maxVal) * h;
        return `${x.toFixed(1)},${y.toFixed(1)}`;
      })
      .join(' ');
  }
</script>

<div class="stack">
  <div class="kpi-grid" aria-label="Server telemetry">
    <div class="card">
      <div class="label-caps">Active Sessions</div>
      <div class="stat-value">{overview?.total_sessions ?? '—'}</div>
      <div class="text-caption text-secondary hint-spacing">
        Lobby {overview?.lobby_sessions ?? 0} · Handover {overview?.handover_sessions ?? 0} · InWorld {overview?.in_world_sessions ?? 0}
      </div>
    </div>

    <div class="card">
      <div class="label-caps">Connected Worlds</div>
      <div class="stat-value text-accent">
        {overview ? `${overview.connected_worlds} / ${overview.total_worlds}` : '—'}
      </div>
      <div class="text-caption text-secondary hint-spacing">
        Uptime: {overview ? fmtUptime(overview.uptime_secs) : 'Offline'}
      </div>
    </div>

    <div class="card">
      <div class="label-caps">PostgreSQL Health</div>
      <div class="actions hint-spacing">
        <span class={`badge ${overview?.db_health.user_db_ok ? 'badge-ok' : 'badge-danger'}`}>
          Auth DB: {overview?.db_health.user_db_ok ? 'OK' : 'DOWN'}
        </span>
        <span class={`badge ${overview?.db_health.billing_db_ok ? 'badge-ok' : 'badge-warn'}`}>
          Billing: {overview?.db_health.billing_db_ok ? 'OK' : 'DOWN'}
        </span>
      </div>
      <div class="mono text-caption text-muted hint-spacing">
        Mode: {overview?.db_health.mode ?? 'disconnected'}
      </div>
    </div>

    <div class="card">
      <div class="label-caps">TrafficGuard & Dev-Guard</div>
      <div class="stat-value text-warn">
        {overview ? overview.firewall_rejected_accepts + overview.firewall_malformed_drops : '—'}
      </div>
      <div class="text-caption text-secondary hint-spacing">
        Malformed: {overview?.firewall_malformed_drops ?? 0} · Dev-IP Blocked: {overview?.firewall_dev_blocks ?? 0}
      </div>
    </div>
  </div>

  <div class="card section-bar">
    <div>
      <div class="actions">
        <span class="card-title">SynaptixLicense</span>
        <span class={`badge ${licenseBadgeClass(licenseStatus)}`}>
          {licenseBadgeLabel(licenseStatus)}
        </span>
        {#if licenseStatus?.grace_cached && licenseStatus.allowed}
          <span class="badge badge-info">72h Grace Cache</span>
        {/if}
        {#if licenseStatus?.display_name || licenseStatus?.customer_id}
          <span class="text-caption text-secondary">
            {licenseStatus.display_name ?? licenseStatus.customer_id}
          </span>
        {/if}
      </div>
      {#if licenseStatus}
        <div class="mono text-caption text-muted hint-spacing">
          Max Users Cap: {licenseStatus.effective_max_users} · Expiry: {fmtLicenseExpiry(licenseStatus)} · HWID: {licenseStatus.masked_hwid}
        </div>
        {#if licenseStatus.message}
          <div class="text-caption text-secondary hint-spacing">{licenseStatus.message}</div>
        {/if}
      {:else}
        <div class="text-caption text-muted hint-spacing">
          {connected ? 'Fetching license status from synaptix-authd...' : 'Connect to synaptix-authd to inspect license status.'}
        </div>
      {/if}
    </div>
    <div class="actions">
      <button
        class="btn btn-compact"
        disabled={!licenseStatus?.masked_hwid}
        onclick={copyMaskedHwid}
      >
        Copy Masked HWID
      </button>
      <button
        class="btn btn-compact"
        disabled={!connected || licenseBusy}
        onclick={handleRefreshLicense}
      >
        {licenseBusy ? 'Refreshing...' : 'Refresh'}
      </button>
    </div>
  </div>

  {#if isDesktop && bootstrap}
    <div class="card section-bar stack-banner">
      <div>
        <div class="actions">
          <h2 class="card-title">Server Stack</h2>
          <span class={`badge ${bootstrap.pg_running ? 'badge-ok' : 'badge-danger'}`}>
            PG17: {bootstrap.pg_running ? 'ON' : 'OFF'}
          </span>
          <span class={`badge ${connected || bootstrap.daemon_running ? 'badge-ok' : 'badge-danger'}`}>
            AuthD: {connected || bootstrap.daemon_running ? 'ON' : 'OFF'}
          </span>
          <span class={`badge ${bootstrap.bot_running ? 'badge-ok' : 'badge-danger'}`}>
            Discord Bot: {bootstrap.bot_running ? 'ON' : 'OFF'}
          </span>
        </div>
        <div class="text-caption text-muted hint-spacing">
          Starts PostgreSQL 17, synaptix-authd, and Reforged Faith Discord Bot in order (MSSQL & ZoneServer remain independent).
        </div>
      </div>
      <div class="actions">
        <button
          class="btn btn-ok"
          disabled={stackBusy || (bootstrap.pg_running && (connected || bootstrap.daemon_running) && bootstrap.bot_running)}
          onclick={handleStartStack}
        >
          {stackBusy ? 'Starting...' : 'Start All Stack'}
        </button>
        <button
          class="btn btn-danger"
          disabled={stackBusy || (!bootstrap.pg_running && !connected && !bootstrap.daemon_running && !bootstrap.bot_running)}
          onclick={handleStopStack}
        >
          {stackBusy ? 'Stopping...' : 'Stop All Stack'}
        </button>
      </div>
    </div>

    <div class="card section-bar">
      <div>
        <div class="card-title">Headless Daemon Supervisor (`synaptix-authd`)</div>
        <div class="mono text-caption text-muted">{bootstrap.daemon_exe}</div>
        <div class="text-caption text-muted hint-spacing">
          Automatically ensures PostgreSQL 17 is running before launch when Mock DB is unchecked.
        </div>
      </div>
      <div class="actions">
        <label class="actions text-small text-secondary">
          <input type="checkbox" bind:checked={mockDbMode} />
          Mock DB
        </label>
        {#if mockDbMode}
          <span class="hint-warn" role="note">Test mode: in-memory data with seeded test accounts. Never use on a live server.</span>
        {/if}
        <button class="btn btn-ok" disabled={connected || bootstrap.daemon_running} onclick={() => onStartDaemon(mockDbMode)}>Start Daemon</button>
        <button class="btn" disabled={!connected && !bootstrap.daemon_running} onclick={() => onRestartDaemon(mockDbMode)}>Restart</button>
        <button class="btn btn-danger" disabled={!connected && !bootstrap.managed_pid} onclick={onStopDaemon}>Stop Daemon</button>
      </div>
    </div>

    <div class="card section-bar">
      <div>
        <div class="actions">
          <span class="card-title">PostgreSQL 17 Supervisor & Backup</span>
          <span class={`badge ${bootstrap.pg_running ? 'badge-ok' : 'badge-danger'}`}>
            {bootstrap.pg_running ? 'RUNNING' : 'STOPPED'}
          </span>
        </div>
        <div class="mono text-caption text-muted hint-spacing">
          Bin: {bootstrap.pg_bin_dir || 'Not detected'} · Data: {bootstrap.pg_data_dir || 'Not detected'}
        </div>
      </div>
      <div class="actions">
        <button
          class="btn btn-ok"
          disabled={pgBusy || bootstrap.pg_running || !bootstrap.pg_bin_dir || !bootstrap.pg_data_dir}
          onclick={handleStartPostgres}
        >
          Start PostgreSQL
        </button>
        <button
          class="btn btn-danger"
          disabled={pgBusy || !bootstrap.pg_running || !bootstrap.pg_bin_dir || !bootstrap.pg_data_dir}
          onclick={handleStopPostgres}
        >
          Stop PostgreSQL
        </button>
        <button
          class="btn btn-accent"
          disabled={pgBusy || !bootstrap.pg_running || !bootstrap.pg_bin_dir}
          onclick={handleBackupDatabase}
        >
          1-Click Backup (pg_dump)
        </button>
        <button
          class="btn btn-accent"
          disabled={worldBackupBusy}
          onclick={handleBackupWorldDatabase}
        >
          {worldBackupBusy ? 'Backing up RF_World...' : '1-Click Backup RF_World (MSSQL)'}
        </button>
      </div>
    </div>

    <div class="card section-bar">
      <div>
        <div class="actions">
          <span class="card-title">Discord Bot Supervisor (`bot.mjs`)</span>
          <span class={`badge ${bootstrap.bot_running ? 'badge-ok' : 'badge-danger'}`}>
            {bootstrap.bot_running ? `RUNNING${bootstrap.bot_pid ? ` (PID ${bootstrap.bot_pid})` : ''}` : 'STOPPED'}
          </span>
        </div>
        <div class="mono text-caption text-muted hint-spacing">
          {bootstrap.bot_script || 'discord-bot/bot.mjs'}
        </div>
      </div>
      <div class="actions">
        <button
          class="btn btn-ok"
          disabled={botBusy || bootstrap.bot_running || !bootstrap.bot_script}
          onclick={handleStartBot}
        >
          Start Bot
        </button>
        <button
          class="btn btn-danger"
          disabled={botBusy || !bootstrap.bot_running}
          onclick={handleStopBot}
        >
          Stop Bot
        </button>
      </div>
    </div>
  {:else if connected}
    <div class="card section-bar">
      <div>
        <div class="card-title">Remote Daemon Control (`synaptix-authd`)</div>
        <div class="mono text-caption text-muted">Connected via Control API</div>
      </div>
      <button class="btn btn-danger" onclick={onStopDaemon}>Stop Daemon</button>
    </div>
  {/if}

  <div class="split-primary">
    <div class="card stack">
      <div class="emphasis">Gateway & Maintenance Controls</div>
      <div class="actions">
        <button
          class={`btn ${overview?.external_login_open ? 'btn-danger' : 'btn-ok'}`}
          disabled={!overview || busy}
          onclick={() => toggleGate('external_login_open', !overview?.external_login_open)}
        >
          {overview?.external_login_open ? 'Close External Login Port (10001)' : 'Open External Login Port (10001)'}
        </button>

        <button
          class={`btn ${overview?.maintenance_mode ? 'btn-ok' : 'btn-accent'}`}
          disabled={!overview || busy}
          onclick={() => toggleGate('maintenance_mode', !overview?.maintenance_mode)}
        >
          {overview?.maintenance_mode ? 'Disable Maintenance Mode' : 'Enable Maintenance Mode (GM-Only)'}
        </button>
      </div>
      <div class="text-caption text-muted">
        Maintenance mode rejects standard players on port 10001 while allowing whitelisted `!` GM/Staff accounts to enter.
      </div>
    </div>

    <div class="card stack">
      <div class="section-bar">
        <span class="emphasis">Live Race Population</span>
        <span class="mono text-caption text-secondary">Total: {totalRace}</span>
      </div>
      <div class="population-meter" aria-hidden="true">
        {#if totalRace > 0 && overview}
          <div class="faction-bellato" style:width={`${(overview.race_counts.bellato / totalRace) * 100}%`}></div>
          <div class="faction-cora" style:width={`${(overview.race_counts.cora / totalRace) * 100}%`}></div>
          <div class="faction-accretia" style:width={`${(overview.race_counts.accretia / totalRace) * 100}%`}></div>
        {/if}
      </div>
      <div class="detail-row">
        <span class="faction-bellato">Bellato: <b>{overview?.race_counts.bellato ?? 0}</b></span>
        <span class="faction-cora">Cora: <b>{overview?.race_counts.cora ?? 0}</b></span>
        <span class="faction-accretia">Accretia: <b>{overview?.race_counts.accretia ?? 0}</b></span>
      </div>
    </div>
  </div>

  <div class="card actions">
    <span class="emphasis nowrap">In-Game Broadcast:</span>
    <input
      class="input grow"
      aria-label="Server-wide announcement" placeholder="Send a server-wide announcement to all connected worlds..."
      bind:value={broadcastText}
      onkeydown={(e) => e.key === 'Enter' && sendGlobalBroadcast()}
    />
    <button class="btn btn-accent" disabled={!overview || busy || !broadcastText.trim()} onclick={sendGlobalBroadcast}>
      Broadcast All
    </button>
  </div>

  <!-- Pure-SVG Population History Chart -->
  <div class="card stack">
    <div class="section-bar">
      <div class="actions">
        <span class="emphasis">Population History (Last 48 Samples)</span>
        <span class="text-caption faction-bellato">● Bellato</span>
        <span class="text-caption faction-cora">● Cora</span>
        <span class="text-caption faction-accretia">● Accretia</span>
      </div>
      <div class="actions">
        <span class="mono text-caption text-muted">
          Peak: {chartMax} · Samples: {popHistory.length}
        </span>
        <button class="btn" disabled={!connected || popLoading} onclick={loadPopHistory}>
          {popLoading ? 'Loading...' : 'Refresh Chart'}
        </button>
      </div>
    </div>

    {#if popHistory.length === 0}
      <div class="empty-state">
        No population history samples recorded yet.
      </div>
    {:else}
      <svg viewBox="0 0 640 140" class="population-chart" role="img" aria-label="Population history by faction">
        <line x1="10" y1="10" x2="630" y2="10" stroke="var(--divider)" stroke-dasharray="3,3" />
        <line x1="10" y1="70" x2="630" y2="70" stroke="var(--divider)" stroke-dasharray="3,3" />
        <line x1="10" y1="130" x2="630" y2="130" stroke="var(--border)" />
        <polyline fill="none" stroke="var(--bellato)" stroke-width="2" points={buildPolyline((p) => p.bellato)} />
        <polyline fill="none" stroke="var(--cora)" stroke-width="2" points={buildPolyline((p) => p.cora)} />
        <polyline fill="none" stroke="var(--accretia)" stroke-width="2" points={buildPolyline((p) => p.accretia)} />
      </svg>
    {/if}
  </div>
</div>
