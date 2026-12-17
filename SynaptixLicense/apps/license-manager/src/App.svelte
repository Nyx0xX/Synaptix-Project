<script lang="ts">
  import { onMount } from 'svelte';
  import BrandEmblem from './components/BrandEmblem.svelte';
  import ConfirmHost from './components/ConfirmHost.svelte';
  import CustomersTab from './components/CustomersTab.svelte';
  import Icon, { type IconName } from './components/Icon.svelte';
  import PublishTab from './components/PublishTab.svelte';
  import StudioTab from './components/StudioTab.svelte';
  import { getAppState, isTauri } from './lib/api';
  import { copyToClipboard, errorText, formatFingerprint } from './lib/format';
  import { toast, toastState, type ToastTone } from './lib/toast.svelte';
  import type { AppStateDto, TabId } from './lib/types';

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
  let shellBusy = $state(false);

  let copiedPubkey = $state(false);
  let copiedPubkeyTimer: ReturnType<typeof setTimeout> | null = null;

  const currentTab = $derived(TABS.find((t) => t.id === activeTab) ?? TABS[0]);

  const masterFingerprint = $derived.by(() => {
    if (!appState?.key_status.exists) return null;
    return (
      appState.key_status.fingerprint ??
      formatFingerprint(appState.key_status.public_key_hex)
    );
  });

  const repoStatusLabel = $derived.by(() => {
    if (!appState) return 'Loading';
    const rs = appState.repo_status;
    if (!rs.exists) return 'Not Found';
    if (!rs.is_git_repo) return 'Not Initialized';
    const branch = rs.git_branch || 'detached';
    return rs.git_dirty ? `${branch} · Dirty` : `${branch} · Clean`;
  });

  const repoStatusTone = $derived.by<'ok' | 'warn' | 'danger'>(() => {
    if (!appState) return 'warn';
    const rs = appState.repo_status;
    if (rs.error) return 'danger';
    if (!rs.exists || !rs.is_git_repo || !rs.gitattributes_valid || rs.git_dirty) return 'warn';
    return 'ok';
  });

  function notify(text: string, tone: 'info' | 'ok' | 'success' | 'warn' | 'error' = 'info') {
    if (tone === 'ok' || tone === 'success') {
      toast.success(text);
    } else if (tone === 'warn') {
      toast.warn(text);
    } else if (tone === 'error') {
      toast.error(text);
    } else {
      toast.info(text);
    }
  }

  function toastIcon(tone: ToastTone): IconName {
    if (tone === 'success') return 'check-circle';
    if (tone === 'warn') return 'alert';
    if (tone === 'error') return 'x-circle';
    return 'info';
  }

  function navigate(id: TabId) {
    activeTab = id;
    workspaceEl?.scrollTo(0, 0);
  }

  async function handleCopyMasterPubkey() {
    const hex = appState?.key_status.public_key_hex;
    if (!hex) {
      navigate('publish');
      toast.warn('Generate or configure an Ed25519 master key first.');
      return;
    }
    const ok = await copyToClipboard(hex);
    if (ok) {
      copiedPubkey = true;
      if (copiedPubkeyTimer) clearTimeout(copiedPubkeyTimer);
      copiedPubkeyTimer = setTimeout(() => {
        copiedPubkey = false;
      }, 1800);
      toast.success('Copied 64-hex Ed25519 public key to clipboard.');
    } else {
      toast.error('Failed to access system clipboard.');
    }
  }

  async function refreshState(silent = false) {
    loading = !appState;
    loadError = null;
    try {
      appState = await getAppState();
      if (!silent) toast.success('Reloaded license manager state.');
    } catch (err) {
      loadError = errorText(err);
      toast.error(loadError);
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
    return () => {
      if (copiedPubkeyTimer) clearTimeout(copiedPubkeyTimer);
    };
  });
</script>

<div class="console">
  <!-- Custom Frameless Desktop Titlebar -->
  <header class="titlebar" data-tauri-drag-region>
    <div class="masthead" data-tauri-drag-region>
      <div class="masthead-crest" data-tauri-drag-region>
        <BrandEmblem variant="hex-seal" size={28} scan={shellBusy} />
      </div>
      <div class="masthead-brand" data-tauri-drag-region>
        <strong data-tauri-drag-region>Synaptix</strong>
        <span class="subtitle" data-tauri-drag-region>License Manager · Ed25519 Signing Vault</span>
      </div>
    </div>

    <div class="title-controls">
      {#if !desktop}
        <span class="status-pill" title="Running outside Tauri desktop shell">
          <span class="led led-info"></span>
          Browser Preview
        </span>
      {/if}

      <div
        class="ambient-sigil"
        class:active={shellBusy}
        title={shellBusy ? 'Cryptographic verify / publish operation in progress' : 'Offline root signing engine idle'}
      >
        <BrandEmblem variant="ether-crest" size={20} active={shellBusy} />
        <span>{shellBusy ? 'Signing Pipeline Active' : 'Vault Idle'}</span>
      </div>

      {#if desktop}
        <div class="window-actions">
          <button type="button" onclick={() => void winMinimize()} aria-label="Minimize window">
            <Icon name="minimize" size={14} />
          </button>
          <button
            type="button"
            onclick={() => void winMaximize()}
            aria-label="Maximize or restore window"
          >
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

  <!-- Persistent Slim Operational Status Strip -->
  <div class="status-strip" aria-label="Vault operational status">
    <div class="status-strip-group">
      <!-- 1. Master Key Fingerprint + 1-Click Copy Public Key -->
      <div class="status-pill">
        <span
          class="led"
          class:led-ok={Boolean(appState?.key_status.exists && !appState?.key_status.error)}
          class:led-danger={Boolean(appState?.key_status.error)}
          class:led-warn={Boolean(appState && !appState.key_status.exists && !appState.key_status.error)}
          class:led-muted={!appState}
        ></span>
        <span class="status-pill-label">Master Key</span>
        <span class="status-pill-value mono">
          {masterFingerprint ?? (appState ? 'Not Generated' : '…')}
        </span>
        {#if appState?.key_status.public_key_hex}
          <button
            type="button"
            class="status-copy-btn"
            class:copied={copiedPubkey}
            title="Copy 64-hex Ed25519 public key"
            onclick={() => void handleCopyMasterPubkey()}
          >
            <Icon name={copiedPubkey ? 'check' : 'copy'} size={11} />
            {copiedPubkey ? 'Copied' : 'Copy Public Key'}
          </button>
        {:else if appState}
          <button
            type="button"
            class="status-copy-btn"
            onclick={() => navigate('publish')}
          >
            <Icon name="key" size={11} />
            Setup Key
          </button>
        {/if}
      </div>

      <!-- 2. Repo Branch & Sync Badge -->
      <button
        type="button"
        class="status-pill status-pill-btn"
        class:status-pill-ok={repoStatusTone === 'ok'}
        class:status-pill-warn={repoStatusTone === 'warn'}
        class:status-pill-danger={repoStatusTone === 'danger'}
        title={appState?.repo_status.path ?? 'Open Publish & Keys repository settings'}
        onclick={() => navigate('publish')}
      >
        <Icon name="git" size={12} />
        <span class="status-pill-label">Repo</span>
        <span class="mono">{repoStatusLabel}</span>
      </button>

      <!-- 3. Clickable Staged Queue Pill -->
      {#if appState}
        <button
          type="button"
          class="status-pill status-pill-btn"
          class:status-pill-warn={appState.has_staged_changes}
          class:status-pill-ok={!appState.has_staged_changes}
          onclick={() => navigate('publish')}
        >
          <span
            class="led"
            class:led-warn={appState.has_staged_changes}
            class:led-ok={!appState.has_staged_changes}
          ></span>
          <span>
            {appState.has_staged_changes
              ? `${appState.staged_change_count} Staged`
              : 'Queue Synced'}
          </span>
          {#if appState.has_staged_changes}
            <Icon name="arrow-right" size={11} />
          {/if}
        </button>
      {/if}
    </div>

    <div class="status-strip-group">
      <button
        class="btn btn-sm btn-ghost"
        type="button"
        disabled={loading}
        onclick={() => void refreshState(false)}
      >
        <Icon name="refresh" size={12} />
        Reload
      </button>
    </div>
  </div>

  <!-- Main Desktop Body -->
  <div class="console-body">
    <!-- Left Navigation Rail -->
    <aside class="command-rail">
      <nav aria-label="License manager sections">
        <div class="nav-group">
          <p class="eyebrow">Workspace</p>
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
          <div class="eyebrow">Trust Checks</div>
          <div class="rail-status-row">
            <span class="text-secondary">Signing Key</span>
            <span class="rail-status-val {appState.key_status.exists ? 'text-ok' : 'text-warn'}">
              <span class="led {appState.key_status.exists ? 'led-ok' : 'led-warn'}"></span>
              {appState.key_status.exists ? 'Ready' : 'Missing'}
            </span>
          </div>
          <div class="rail-status-row">
            <span class="text-secondary">License Repo</span>
            <span class="rail-status-val {appState.repo_status.exists ? 'text-ok' : 'text-warn'}">
              <span class="led {appState.repo_status.exists ? 'led-ok' : 'led-warn'}"></span>
              {appState.repo_status.exists ? 'Found' : 'Unset'}
            </span>
          </div>
          <div class="rail-status-row">
            <span class="text-secondary">.gitattributes</span>
            <span
              class="rail-status-val {appState.repo_status.gitattributes_valid
                ? 'text-ok'
                : 'text-warn'}"
            >
              <span
                class="led {appState.repo_status.gitattributes_valid ? 'led-ok' : 'led-warn'}"
              ></span>
              {appState.repo_status.gitattributes_valid ? 'Binary LF' : 'Check'}
            </span>
          </div>
        </div>
      {/if}

      <div class="rail-footer" aria-hidden="true">
        <Icon name="lock" size={12} />
        <span>Ed25519 · Schema v1</span>
      </div>
    </aside>

    <!-- Scrollable Workspace -->
    <main class="workspace" bind:this={workspaceEl}>
      <div class="workspace-inner">
        <header class="page-header">
          <div class="page-identity">
            <p class="eyebrow">SynaptixLicense / {currentTab.label}</p>
            <h1>{currentTab.title}</h1>
            <p class="page-subtitle">{currentTab.subtitle}</p>
          </div>
        </header>

        {#if loadError}
          <div class="notice-bar danger" role="alert">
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
                onNavigatePublish={() => navigate('publish')}
              />
            {:else if activeTab === 'customers'}
              <CustomersTab
                {appState}
                onStateChange={(next) => (appState = next)}
                onNotify={notify}
                onNavigatePublish={() => navigate('publish')}
              />
            {:else if activeTab === 'publish'}
              <PublishTab
                {appState}
                onStateChange={(next) => (appState = next)}
                onNotify={notify}
                onBusyChange={(busy: boolean) => (shellBusy = busy)}
              />
            {/if}
          {/if}
        </div>
      </div>
    </main>
  </div>

  <ConfirmHost />

  <!-- Corner Toast Notification Stack (always present in DOM for live-region announcements) -->
  <div
    class="toast-region"
    role="region"
    aria-label="Notifications"
    aria-live="polite"
    aria-atomic="false"
  >
    {#each toastState.items as item (item.id)}
      <div
        class={`toast-item toast-${item.tone}`}
        role={item.tone === 'error' ? 'alert' : 'status'}
        onmouseenter={() => toast.pause(item.id)}
        onmouseleave={() => toast.resume(item.id)}
        onfocusin={() => toast.pause(item.id)}
        onfocusout={() => toast.resume(item.id)}
      >
        <span class="toast-icon">
          <Icon name={toastIcon(item.tone)} size={15} />
        </span>
        <span class="toast-body">{item.text}</span>
        <button
          type="button"
          class="toast-close"
          aria-label="Dismiss notification"
          onclick={() => toast.dismiss(item.id)}
        >
          <Icon name="close" size={13} />
        </button>
      </div>
    {/each}
  </div>
</div>
