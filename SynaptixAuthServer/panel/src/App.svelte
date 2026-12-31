<script lang="ts">
  import appIcon from '../src-tauri/icons/icon.png';
  import { onMount, onDestroy } from 'svelte';
  import {
    ApiError,
    AuthApiClient,
    errorText,
    fetchLicenseStatus,
    getBootstrap,
    isHostedWebMode,
    isTauri,
    redirectToHomepage,
    tauriInvoke,
  } from './lib/api';
  import type {
    EngineOverview,
    FirewallSnapshot,
    LicenseStatus,
    LogEntry,
    PanelBootstrap,
    SessionSnapshot,
    WorldSnapshot,
  } from './lib/types';

  import OverviewTab from './lib/tabs/OverviewTab.svelte';
  import WorldsTab from './lib/tabs/WorldsTab.svelte';
  import SessionsTab from './lib/tabs/SessionsTab.svelte';
  import AccountsTab from './lib/tabs/AccountsTab.svelte';
  import FirewallTab from './lib/tabs/FirewallTab.svelte';
  import LauncherHubTab from './lib/tabs/LauncherHubTab.svelte';
  import HistoryTab from './lib/tabs/HistoryTab.svelte';
  import LogsConfigTab from './lib/tabs/LogsConfigTab.svelte';
  import ConfirmHost from './lib/ConfirmHost.svelte';
  import Icon from './lib/Icon.svelte';
  import { confirmAction } from './lib/confirm.svelte';
  import { theme } from './lib/theme.svelte';

  const sections = [
    { label: 'Operations', pages: [
      { id: 'overview', label: 'Overview', title: 'Command Overview', subtitle: 'Stack control, gateway health, and population telemetry.' },
      { id: 'worlds', label: 'Worlds', title: 'World Operations', subtitle: 'Monitor connected worlds and manage service and announcements.' },
      { id: 'sessions', label: 'Active Sessions', title: 'Active Sessions', subtitle: 'Locate connected players and manage active sessions.' },
    ] },
    { label: 'Administration', pages: [
      { id: 'accounts', label: 'Accounts & Bans', title: 'Accounts & Bans', subtitle: 'Manage player identity, moderation, and billing.' },
      { id: 'firewall', label: 'Firewall', title: 'Firewall & Dev Guard', subtitle: 'Inspect traffic, IP rules, and trusted networks.' },
      { id: 'launcher', label: 'Launcher Hub', title: 'Launcher Hub', subtitle: 'Manage signed configuration, release assets, and updates.' },
    ] },
    { label: 'Diagnostics', pages: [
      { id: 'history', label: 'Audit & History', title: 'Audit & History', subtitle: 'Review historical sessions, moderation, population, and mail.' },
      { id: 'logs', label: 'Logs & Config', title: 'Logs & Config', subtitle: 'Inspect the live event stream and configure the daemon connection.' },
    ] },
  ] as const;
  const pages = sections.flatMap(({ pages }) => [...pages]);
  type TabId = typeof pages[number]['id'];

  let activeTab = $state<TabId>('overview');
  const page = $derived(pages.find(({ id }) => id === activeTab) ?? pages[0]);
  let workspace: HTMLElement;
  let desktop = $state(false);
  let hostedWeb = $state(false);
  let bootstrap = $state<PanelBootstrap | null>(null);
  let apiUrl = $state('http://127.0.0.1:28080');
  let apiToken = $state('');
  let connected = $state(false);
  // Set when the daemon answers but rejects the token; stops the reconnect loop.
  let authFailed = $state(false);

  let overview = $state<EngineOverview | null>(null);
  let worlds = $state<WorldSnapshot[]>([]);
  let sessions = $state<SessionSnapshot[]>([]);
  let firewall = $state<FirewallSnapshot | null>(null);
  let logs = $state<LogEntry[]>([]);
  let licenseStatus = $state<LicenseStatus | null>(null);
  let toast = $state<{ text: string; err: boolean } | null>(null);

  let api = $derived(new AuthApiClient(apiUrl, apiToken, hostedWeb));
  let ws: WebSocket | null = null;
  let reconnectTimer: ReturnType<typeof setTimeout> | null = null;
  let connectSeq = 0;

  function notify(text: string, isError = false) {
    toast = { text, err: isError };
    // Errors stay up longer so they can be read and copied.
    setTimeout(
      () => {
        if (toast?.text === text) toast = null;
      },
      isError ? 12000 : 4000
    );
  }

  function navigate(id: TabId) {
    activeTab = id;
    workspace?.scrollTo(0, 0);
    if (desktop && id === 'overview') void refreshBootstrap();
  }

  async function changeTheme(select: HTMLSelectElement) {
    const ok = await theme.select(select.value);
    if (!ok) {
      select.value = theme.current?.id ?? '';
      if (theme.error) notify(theme.error, true);
    }
  }

  async function connectWs() {
    const seq = ++connectSeq;
    if (ws) {
      ws.close();
      ws = null;
    }
    if (reconnectTimer) clearTimeout(reconnectTimer);
    authFailed = false;
    if (!hostedWeb && !apiToken) return;
    let url: string;
    try {
      url = await api.createWsUrl();
    } catch (e) {
      if (seq !== connectSeq) return;
      connected = false;
      if (e instanceof ApiError && (e.status === 401 || e.status === 403)) {
        if (hostedWeb) {
          redirectToHomepage();
          return;
        }
        authFailed = true;
        notify('The AuthServer rejected the API token. Check it under Logs & Config.', true);
        return;
      }
      reconnectTimer = setTimeout(connectWs, 2000);
      return;
    }
    if (seq !== connectSeq) return;
    try {
      const sock = new WebSocket(url);
      ws = sock;
      let opened = false;
      ws.onopen = async () => {
        opened = true;
        connected = true;
        if (desktop) void refreshBootstrap();
        void refreshLicenseStatus();
        try {
          logs = await api.request<LogEntry[]>('/api/v1/logs?limit=200');
        } catch {}
      };
      ws.onmessage = (ev) => {
        try {
          const msg = JSON.parse(ev.data);
          if (msg.type === 'Snapshot') {
            overview = msg.data.overview;
            worlds = msg.data.worlds;
            sessions = msg.data.sessions;
            firewall = msg.data.firewall;
            if (
              desktop &&
              bootstrap?.pg_running &&
              overview?.db_health.mode === 'postgresql' &&
              !overview.db_health.user_db_ok
            ) {
              void refreshBootstrap();
            }
          } else if (msg.type === 'Log') {
            logs = [...logs.slice(-299), msg.data];
          }
        } catch {}
      };
      ws.onclose = async () => {
        if (ws !== sock) return; // superseded by a newer connection
        connected = false;
        overview = null;
        licenseStatus = null;
        if (reconnectTimer) clearTimeout(reconnectTimer);
        if (!opened) {
          // The socket never opened: tell a wrong token apart from a stopped daemon.
          try {
            await api.request('/api/v1/overview');
          } catch (e) {
            if (e instanceof ApiError && (e.status === 401 || e.status === 403)) {
              if (hostedWeb) {
                redirectToHomepage();
                return;
              }
              authFailed = true;
              notify('The AuthServer rejected the API token. Check it under Logs & Config.', true);
              return;
            }
          }
        }
        reconnectTimer = setTimeout(connectWs, 2000);
      };
    } catch {
      connected = false;
    }
  }

  async function refreshBootstrap() {
    const b = await getBootstrap();
    if (b) {
      bootstrap = b;
      apiUrl = b.api_url;
      apiToken = b.api_token;
    }
  }

  async function refreshLicenseStatus() {
    if (!hostedWeb && !apiToken) {
      licenseStatus = null;
      return;
    }
    try {
      licenseStatus = await fetchLicenseStatus(api);
    } catch {
      // Non-fatal if license status endpoint is temporarily unreachable
    }
  }

  function formatExpiryDate(unixSecs: number): string {
    if (!unixSecs) return 'Lifetime';
    return new Date(unixSecs * 1000).toLocaleDateString(undefined, {
      year: 'numeric',
      month: 'short',
      day: 'numeric',
    });
  }

  async function handleStartDaemon(mockDb: boolean) {
    try {
      bootstrap = await tauriInvoke<PanelBootstrap>('start_daemon', { mockDb });
      apiUrl = bootstrap.api_url;
      apiToken = bootstrap.api_token;
      connectWs();
      notify('synaptix-authd started');
    } catch (e) {
      notify(errorText(e), true);
    }
  }

  async function handleStopDaemon() {
    const ok = await confirmAction({
      title: 'Stop synaptix-authd?',
      message:
        'Players in the login lobby are disconnected and nobody can sign in until the daemon is started again. Players already in a world stay connected to the ZoneServer.',
      confirmLabel: 'Stop Daemon',
      danger: true,
    });
    if (!ok) return;
    try {
      let stoppedViaApi = false;
      if (connected) {
        try {
          await api.request<{ ok: boolean; shutting_down: boolean }>('/api/v1/server/shutdown', {
            method: 'POST',
          });
          stoppedViaApi = true;
        } catch (e) {
          if (!desktop || !bootstrap?.managed_pid) {
            throw e;
          }
        }
      }
      if (desktop && bootstrap?.managed_pid) {
        if (stoppedViaApi) {
          await new Promise((r) => setTimeout(r, 250));
        }
        bootstrap = await tauriInvoke<PanelBootstrap>('stop_daemon');
      } else if (desktop) {
        if (stoppedViaApi) {
          await new Promise((r) => setTimeout(r, 250));
        }
        await refreshBootstrap();
      }
      connected = false;
      overview = null;
      licenseStatus = null;
      notify(stoppedViaApi ? 'Daemon shutdown requested cleanly' : 'Managed daemon stopped');
    } catch (e) {
      notify(errorText(e), true);
    }
  }

  async function handleRestartDaemon(mockDb: boolean) {
    try {
      if (connected) {
        try {
          await api.request<{ ok: boolean; shutting_down: boolean }>('/api/v1/server/shutdown', {
            method: 'POST',
          });
          await new Promise((r) => setTimeout(r, 300));
        } catch {}
      }
      bootstrap = await tauriInvoke<PanelBootstrap>('restart_daemon', { mockDb });
      apiUrl = bootstrap.api_url;
      apiToken = bootstrap.api_token;
      connectWs();
      notify('synaptix-authd restarted');
    } catch (e) {
      notify(errorText(e), true);
    }
  }

  async function handleStartAllStack(mockDb: boolean) {
    try {
      bootstrap = await tauriInvoke<PanelBootstrap>('start_all_stack', { mockDb });
      apiUrl = bootstrap.api_url;
      apiToken = bootstrap.api_token;
      connectWs();
      const missing: string[] = [];
      if (!mockDb && !bootstrap.pg_running) missing.push('PostgreSQL 17');
      if (!bootstrap.daemon_running) missing.push('synaptix-authd');
      if (!bootstrap.bot_running) missing.push('Discord Bot');
      if (missing.length > 0) {
        notify(`Partial stack start — still offline: ${missing.join(', ')}`, true);
      } else {
        notify('All Synaptix stack services started');
      }
    } catch (e) {
      if (desktop) await refreshBootstrap();
      notify(errorText(e), true);
    }
  }

  async function handleStopAllStack() {
    const ok = await confirmAction({
      title: 'Stop the whole stack?',
      message:
        'This stops the Discord bot, synaptix-authd and PostgreSQL 17. Nobody can sign in, and the website and ticket bridge lose their backend until the stack is started again.',
      confirmLabel: 'Stop All',
      danger: true,
    });
    if (!ok) return;
    try {
      if (connected) {
        try {
          await api.request<{ ok: boolean; shutting_down: boolean }>('/api/v1/server/shutdown', {
            method: 'POST',
          });
          await new Promise((r) => setTimeout(r, 400));
        } catch {}
      }
      bootstrap = await tauriInvoke<PanelBootstrap>('stop_all_stack');
      connected = false;
      overview = null;
      licenseStatus = null;
      notify('All Synaptix stack services stopped');
    } catch (e) {
      notify(errorText(e), true);
    }
  }

  async function winMinimize() {
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().minimize();
  }
  async function winMaximize() {
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().toggleMaximize();
  }
  async function winClose() {
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().close();
  }

  onMount(async () => {
    desktop = isTauri();
    hostedWeb = isHostedWebMode();
    if (hostedWeb) {
      apiUrl = window.location.origin;
      apiToken = '';
    }
    if (theme.error) notify(theme.error, true);
    if (desktop) {
      await refreshBootstrap();
    }
    connectWs();
  });

  $effect(() => {
    if (!desktop || activeTab !== 'overview') return;
    const id = setInterval(() => {
      void refreshBootstrap();
    }, 5000);
    return () => clearInterval(id);
  });

  $effect(() => {
    if (!connected) return;
    const id = setInterval(() => {
      void refreshLicenseStatus();
    }, 60_000);
    return () => clearInterval(id);
  });

  onDestroy(() => {
    if (reconnectTimer) clearTimeout(reconnectTimer);
    ws?.close();
  });
</script>

<div class="console">
  <header class="titlebar" data-tauri-drag-region>
    <div class="masthead" data-tauri-drag-region>
      <img src={appIcon} alt="" draggable="false" data-tauri-drag-region />
      <strong data-tauri-drag-region>Synaptix</strong>
      <span data-tauri-drag-region>AuthServer Control</span>
    </div>

    <div class="title-controls">
      <label class="appearance">
        <span>Appearance</span>
        <select class="select" aria-label="Appearance" value={theme.current?.id ?? ''}
          aria-busy={theme.busy} onchange={(e) => void changeTheme(e.currentTarget)}>
          {#if !theme.current}<option value="" disabled>Select a theme</option>{/if}
          {#each theme.available as pack (pack.id)}
            <option value={pack.id} title={pack.description}>{pack.name} · Ep. {pack.episode} · v{pack.version}</option>
          {/each}
        </select>
      </label>
      {#if desktop}
        <div class="window-actions">
          <button onclick={winMinimize} aria-label="Minimize window"><Icon name="minimize" /></button>
          <button onclick={winMaximize} aria-label="Maximize or restore window"><Icon name="maximize" /></button>
          <button class="window-close" onclick={winClose} aria-label="Close window"><Icon name="close" /></button>
        </div>
      {/if}
    </div>
  </header>

  <div class="console-body">
    <aside class="command-rail">
      <nav aria-label="Control panel">
        {#each sections as section}
          <div class="nav-group">
            <p class="eyebrow">{section.label}</p>
            {#each section.pages as item}
              <button class="nav-item" aria-current={activeTab === item.id ? 'page' : undefined}
                onclick={() => navigate(item.id)}>
                <Icon name={item.id} /><span>{item.label}</span>
              </button>
            {/each}
          </div>
        {/each}
      </nav>
      <div class="rail-footer" aria-hidden="true">
        {#if theme.crest}<img src={theme.crest} alt="" draggable="false" />
        {:else}<Icon name="compass" />{/if}
        <span>Synaptix Operations</span>
      </div>
    </aside>

    <main class="workspace" bind:this={workspace}>
      <header class="page-banner">
        <div class="page-identity">
          <p class="eyebrow">AuthServer / {sections.find(({ pages }) => pages.some(({ id }) => id === activeTab))?.label}</p>
          <h1>{page.title}</h1>
          <p class="page-subtitle">{page.subtitle}</p>
        </div>
        <div class="link-telemetry">
          <span class="eyebrow">Daemon link</span>
          <span class="link-state" class:online={connected} class:rejected={authFailed} role="status">
            <i aria-hidden="true"></i>{connected ? 'Connected' : authFailed ? 'Invalid token' : 'Disconnected'}
          </span>
          {#if overview?.maintenance_mode}<span class="badge badge-warn">Maintenance</span>{/if}
        </div>
      </header>

      {#if !connected}
        <div class="connection-notice" class:rejected={authFailed}>
          <span>{authFailed ? 'The daemon rejected the API token.' : hostedWeb || apiToken ? 'Live data is unavailable. Check that the daemon is running.' : 'Configure the daemon connection to receive live telemetry.'}</span>
          {#if !hostedWeb && activeTab !== 'logs'}<button class="btn" onclick={() => navigate('logs')}>Connection settings</button>{/if}
        </div>
      {/if}
      {#if connected && licenseStatus && !licenseStatus.allowed}
        <div class="license-banner license-danger" role="alert">
          <div class="license-banner-main">
            <span class="badge badge-danger">License Blocked · {licenseStatus.outcome}</span>
            <span class="emphasis">New player logins are blocked.</span>
            <span class="license-banner-msg">{licenseStatus.message}</span>
          </div>
          <span class="mono text-caption text-muted">HWID: {licenseStatus.masked_hwid}</span>
        </div>
      {/if}
      {#if connected && licenseStatus && licenseStatus.allowed && licenseStatus.expiry_warning}
        <div class="license-banner license-warn" role="status">
          <div class="license-banner-main">
            <span class="badge badge-warn">License Expiring</span>
            <span class="emphasis">
              {licenseStatus.days_remaining ?? 0} day{licenseStatus.days_remaining === 1 ? '' : 's'} remaining{licenseStatus.expires_at > 0 ? ` (${formatExpiryDate(licenseStatus.expires_at)})` : ''}
            </span>
            <span class="license-banner-msg">Renew your SynaptixLicense before expiry to avoid login interruption.</span>
          </div>
          <span class="mono text-caption text-muted">Cap: {licenseStatus.effective_max_users} users</span>
        </div>
      {/if}
      {#if connected && licenseStatus && licenseStatus.allowed && licenseStatus.grace_cached}
        <div class="license-banner license-grace" role="status">
          <div class="license-banner-main">
            <span class="badge badge-info">Offline Grace (72h)</span>
            <span class="license-banner-msg">72-hour offline grace cache active — {licenseStatus.message}</span>
          </div>
          <span class="mono text-caption text-muted">HWID: {licenseStatus.masked_hwid}</span>
        </div>
      {/if}
      <div class="page-content">
    {#if activeTab === 'overview'}
      <OverviewTab
        {overview}
        {bootstrap}
        {licenseStatus}
        {api}
        {connected}
        isDesktop={desktop}
        onStartDaemon={handleStartDaemon}
        onStopDaemon={handleStopDaemon}
        onRestartDaemon={handleRestartDaemon}
        onStartAllStack={handleStartAllStack}
        onStopAllStack={handleStopAllStack}
        onBootstrapUpdate={(b) => (bootstrap = b)}
        onRefreshLicense={refreshLicenseStatus}
        onNotify={notify}
      />
    {:else if activeTab === 'worlds'}
      <WorldsTab {worlds} {api} {connected} onNotify={notify} />
    {:else if activeTab === 'sessions'}
      <SessionsTab {sessions} {api} onNotify={notify} />
    {:else if activeTab === 'accounts'}
      <AccountsTab {api} onNotify={notify} />
    {:else if activeTab === 'firewall'}
      <FirewallTab {firewall} {api} onNotify={notify} />
    {:else if activeTab === 'launcher'}
      <LauncherHubTab {api} onNotify={notify} />
    {:else if activeTab === 'history'}
      <HistoryTab {api} onNotify={notify} />
    {:else if activeTab === 'logs'}
      <LogsConfigTab
        {logs}
        {apiUrl}
        {apiToken}
        {hostedWeb}
        onUpdateConnection={(u, t) => {
          apiUrl = hostedWeb ? window.location.origin : u;
          apiToken = hostedWeb ? '' : t;
          connectWs();
        }}
      />
    {/if}
      </div>
    </main>
  </div>

  <ConfirmHost />

  {#if toast}
    <div
      class="toast selectable"
      class:toast-error={toast.err}
      role={toast.err ? 'alert' : 'status'}
    >
      {toast.text}
    </div>
  {/if}
</div>
