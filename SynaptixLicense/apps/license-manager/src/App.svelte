<script lang="ts">
  import { onMount } from 'svelte';
  import Icon, { type IconName } from './components/Icon.svelte';
  import StudioTab from './components/StudioTab.svelte';
  import CustomersTab from './components/CustomersTab.svelte';
  import PublishTab from './components/PublishTab.svelte';
  import ConfirmHost from './components/ConfirmHost.svelte';
  import { getAppState, isTauri } from './lib/api';
  import { errorText } from './lib/format';
  import type { AppStateDto } from './lib/types';

  type TabId = 'studio' | 'customers' | 'publish';

  const TABS: ReadonlyArray<{
    id: TabId;
    label: string;
    icon: IconName;
    title: string;
    subtitle: string;
  }> = [
    {
      id: 'studio',
      label: 'Studio Licenses',
      icon: 'studio',
      title: 'Studio License Registry',
      subtitle: 'Issue, extend, suspend, and revoke SynaptixStudio keys with salted HWID binding.',
    },
    {
      id: 'customers',
      label: 'Customer Deployments',
      icon: 'customers',
      title: 'Customer Deployments',
      subtitle: 'Configure per-realm entitlements across Launcher, AuthServer, Guard Server, and Website.',
    },
    {
      id: 'publish',
      label: 'Publish & Keys',
      icon: 'publish',
      title: 'Signing Keys & GitHub Publishing',
      subtitle: 'Manage the offline Ed25519 root key, inspect staged JSON diffs, verify signatures, and push.',
    },
  ];

  let activeTab = $state<TabId>('studio');
  let desktop = $state(false);
  let loading = $state(true);
  let loadError = $state<string | null>(null);
  let appState = $state<AppStateDto | null>(null);
  let workspaceEl = $state<HTMLElement>();

  let toast = $state<{ text: string; tone: 'info' | 'ok' | 'error' } | null>(null);
  let toastTimer: ReturnType<typeof setTimeout> | null = null;

  const currentTab = $derived(TABS.find((t) => t.id === activeTab) ?? TABS[0]);

  function notify(text: string, tone: 'info' | 'ok' | 'error' = 'info') {
    if (toastTimer) clearTimeout(toastTimer);
    toast = { text, tone };
    toastTimer = setTimeout(
      () => {
        if (toast?.text === text) toast = null;
      },
      tone === 'error' ? 10000 : 4200
    );
  }

  function navigate(id: TabId) {
    activeTab = id;
    workspaceEl?.scrollTo(0, 0);
  }

  async function refreshState(silent = false) {
    loading = !appState;
    loadError = null;
    try {
      appState = await getAppState();
      if (!silent) notify('Reloaded license manager state.', 'ok');
    } catch (err) {
      loadError = errorText(err);
      notify(loadError, 'error');
    } finally {
      loading = false;
    }
  }

  async function winMinimize() {
    if (!desktop) return;
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().minimize();
  }

  async function winMaximize() {
    if (!desktop) return;
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().toggleMaximize();
  }

  async function winClose() {
    if (!desktop) return;
    const { getCurrentWindow } = await import('@tauri-apps/api/window');
    await getCurrentWindow().close();
  }

  onMount(() => {
    desktop = isTauri();
    void refreshState(true);
  });
</script>

<div class="console">
  <!-- Custom Frameless Tauri Titlebar -->
  <header class="titlebar" data-tauri-drag-region>
    <div class="masthead" data-tauri-drag-region>
      <div class="masthead-crest" data-tauri-drag-region>
        <Icon name="shield" size={16} />
      </div>
      <strong data-tauri-drag-region>Synaptix</strong>
      <span class="subtitle" data-tauri-drag-region>License Manager · Offline Root</span>
    </div>

    <div class="title-controls">
      {#if !desktop}
        <span class="title-pill" title="Running outside Tauri desktop shell">
          <span class="dot"></span>
          Browser Preview
        </span>
      {/if}

      {#if appState}
        {#if appState.has_staged_changes}
          <button
            type="button"
            class="title-pill warn"
            style="cursor: pointer;"
            onclick={() => navigate('publish')}
          >
            <span class="dot"></span>
            {appState.staged_change_count} Staged
          </button>
        {:else}
          <span class="title-pill ok">
            <span class="dot"></span>
            Synced
          </span>
        {/if}
      {/if}

      {#if desktop}
        <div class="window-actions">
          <button type="button" onclick={() => void winMinimize()} aria-label="Minimize window">
            <Icon name="minimize" size={14} />
          </button>
          <button type="button" onclick={() => void winMaximize()} aria-label="Maximize or restore window">
            <Icon name="maximize" size={13} />
          </button>
          <button
            type="button"
            class="window-close"
            onclick={() => void winClose()}
            aria-label="Close window"
          >
            <Icon name="close" size={14} />
          </button>
        </div>
      {/if}
    </div>
  </header>

  <div class="console-body">
    <!-- Left Navigation Rail -->
    <aside class="command-rail">
      <nav aria-label="License manager sections">
        <div class="nav-group">
          <p class="eyebrow">Licensing</p>
          {#each TABS as tab (tab.id)}
            <button
              type="button"
              class="nav-item"
              aria-current={activeTab === tab.id ? 'page' : undefined}
              onclick={() => navigate(tab.id)}
            >
              <span class="nav-item-main">
                <Icon name={tab.icon} size={15} />
                <span>{tab.label}</span>
              </span>
              {#if appState}
                {#if tab.id === 'studio'}
                  <span class="nav-count">{appState.studio_entries.length}</span>
                {:else if tab.id === 'customers'}
                  <span class="nav-count">{appState.customers.length}</span>
                {:else if tab.id === 'publish' && appState.staged_change_count > 0}
                  <span class="nav-count dirty">{appState.staged_change_count}</span>
                {/if}
              {/if}
            </button>
          {/each}
        </div>
      </nav>

      {#if appState}
        <div class="rail-status-box">
          <div class="eyebrow">Trust Status</div>
          <div class="rail-status-row">
            <span class="text-muted">Signing Key</span>
            <span class={appState.key_status.exists ? 'text-ok' : 'text-warn'}>
              {appState.key_status.exists ? 'Ready' : 'Missing'}
            </span>
          </div>
          <div class="rail-status-row">
            <span class="text-muted">License Repo</span>
            <span class={appState.repo_status.exists ? 'text-ok' : 'text-warn'}>
              {appState.repo_status.exists ? 'Found' : 'Unset'}
            </span>
          </div>
          <div class="rail-status-row">
            <span class="text-muted">.gitattributes</span>
            <span class={appState.repo_status.gitattributes_valid ? 'text-ok' : 'text-warn'}>
              {appState.repo_status.gitattributes_valid ? 'Binary LF' : 'Check'}
            </span>
          </div>
        </div>
      {/if}

      <div class="rail-footer" aria-hidden="true">
        <Icon name="lock" size={13} />
        <span>Ed25519 · Schema v1</span>
      </div>
    </aside>

    <!-- Main Workspace -->
    <main class="workspace" bind:this={workspaceEl}>
      <header class="page-banner">
        <div class="page-identity">
          <p class="eyebrow">SynaptixLicense / {currentTab.label}</p>
          <h1>{currentTab.title}</h1>
          <p class="page-subtitle">{currentTab.subtitle}</p>
        </div>

        <div class="banner-telemetry">
          {#if appState}
            <div class="telemetry-box">
              <span class="eyebrow">Master Key</span>
              <span class="telemetry-val {appState.key_status.exists ? 'text-ok' : 'text-warn'}">
                {appState.key_status.exists ? (appState.key_status.fingerprint ?? 'Ready') : 'Not Generated'}
              </span>
            </div>
            <div class="telemetry-box">
              <span class="eyebrow">Staged Queue</span>
              <span class="telemetry-val {appState.has_staged_changes ? 'text-warn' : 'text-ok'}">
                {appState.has_staged_changes
                  ? `${appState.staged_change_count} Pending`
                  : 'Clean'}
              </span>
            </div>
          {/if}
          <button
            class="btn btn-sm"
            type="button"
            disabled={loading}
            onclick={() => void refreshState(false)}
          >
            <Icon name="refresh" size={13} />
            Reload
          </button>
        </div>
      </header>

      {#if loadError}
        <div class="notice-bar danger">
          <span>Failed to load license manager state: {loadError}</span>
          <button class="btn btn-sm" type="button" onclick={() => void refreshState(false)}>
            Retry
          </button>
        </div>
      {/if}

      {#if appState && appState.load_warnings.length > 0}
        <div class="notice-bar info">
          <div class="stack-tight">
            {#each appState.load_warnings as warning, idx (idx)}
              <span>{warning}</span>
            {/each}
          </div>
        </div>
      {/if}

      <div class="page-content">
        {#if loading && !appState}
          <div class="card empty-state">Loading Synaptix License Manager…</div>
        {:else if appState}
          {#if activeTab === 'studio'}
            <StudioTab
              {appState}
              onStateChange={(next) => (appState = next)}
              onNotify={notify}
            />
          {:else if activeTab === 'customers'}
            <CustomersTab
              {appState}
              onStateChange={(next) => (appState = next)}
              onNotify={notify}
            />
          {:else if activeTab === 'publish'}
            <PublishTab
              {appState}
              onStateChange={(next) => (appState = next)}
              onNotify={notify}
            />
          {/if}
        {/if}
      </div>
    </main>
  </div>

  <ConfirmHost />

  {#if toast}
    <div
      class="toast selectable"
      class:toast-error={toast.tone === 'error'}
      class:toast-ok={toast.tone === 'ok'}
      role={toast.tone === 'error' ? 'alert' : 'status'}
    >
      {toast.text}
    </div>
  {/if}
</div>
