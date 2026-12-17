<script lang="ts">
  import Icon from './Icon.svelte';
  import { deleteCustomerLicense, upsertCustomerLicense } from '../lib/api';
  import { confirmAction } from '../lib/confirm.svelte';
  import {
    computePresetExpiry,
    copyToClipboard,
    customerEndpointUrl,
    CUSTOMER_SLUG_PATTERN,
    errorText,
    expiryCountdown,
    formatCountdown,
    formatUnixDate,
    isExpired,
    isExpiringSoon,
    MAX_AUTH_SERVER_USERS,
    shortHash,
    unixToDateInput,
  } from '../lib/format';
  import { toast } from '../lib/toast.svelte';
  import type { AppStateDto, CustomerLicenseViewDto, LicenseStatus } from '../lib/types';

  type SnippetProduct = 'launcher' | 'auth' | 'guard' | 'website';

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: 'info' | 'ok' | 'success' | 'warn' | 'error') => void;
    onNavigatePublish?: () => void;
  }

  let { appState, onStateChange, onNotify, onNavigatePublish }: Props = $props();

  const GUARD_MOD_PRESETS = [
    'AutoLoot',
    'MountSystem',
    'StatUncap',
    'ItemLock',
    'DiscordRPC',
    'UpgradeRate',
    '@UIConfig/1',
  ] as const;

  const AUTH_CAP_PRESETS = [250, 500, 1000, MAX_AUTH_SERVER_USERS] as const;

  let searchQuery = $state('');
  let selectedId = $state<string | null>(null);
  let creatingNew = $state(false);
  let saving = $state(false);
  let deleting = $state(false);

  // Snippet Helper & Copy Feedback State
  let activeSnippet = $state<SnippetProduct>('launcher');
  let showHelper = $state(true);
  let copiedTag = $state<string | null>(null);
  let copiedTimer: ReturnType<typeof setTimeout> | null = null;

  // Editor Form Fields
  let customerId = $state('');
  let displayName = $state('');
  let status = $state<LicenseStatus>('active');
  let isLifetime = $state(true);
  let customExpiryDate = $state('');
  let offlineGraceHours = $state(24);
  let serverHwids = $state<string[]>([]);
  let newHwidInput = $state('');
  let extraHwidHashes = $state<string[]>([]);
  let newExtraHashInput = $state('');
  let launcherEnabled = $state(true);
  let launcherMessage = $state('');
  let authEnabled = $state(true);
  let authMaxUsers = $state(1000);
  let guardEnabled = $state(true);
  let guardAllowedMods = $state<string[]>([]);
  let newModInput = $state('');
  let websiteEnabled = $state(true);
  let notes = $state('');

  const maxUsersCap = $derived(appState.max_auth_server_users || MAX_AUTH_SERVER_USERS);

  const filteredCustomers = $derived.by(() => {
    const q = searchQuery.trim().toLowerCase();
    return appState.customers.filter((c) => {
      if (!q) return true;
      return (
        c.customer_id.toLowerCase().includes(q) ||
        c.display_name.toLowerCase().includes(q) ||
        c.notes.toLowerCase().includes(q)
      );
    });
  });

  const selectedCustomer = $derived(
    creatingNew
      ? null
      : (appState.customers.find((c) => c.customer_id === selectedId) ?? null)
  );

  // Auto-select first customer on initial load if none selected
  $effect(() => {
    if (!creatingNew && !selectedId && appState.customers.length > 0) {
      loadCustomerIntoForm(appState.customers[0]);
    }
  });

  const slugError = $derived.by(() => {
    const val = customerId.trim();
    if (!val) return 'Customer ID slug is required.';
    if (!CUSTOMER_SLUG_PATTERN.test(val)) {
      return 'Use lowercase letters, digits, underscores, or hyphens ([a-z0-9_-]+).';
    }
    if (creatingNew && appState.customers.some((c) => c.customer_id === val)) {
      return `Customer "${val}" already exists.`;
    }
    return null;
  });

  const maxUsersError = $derived.by(() => {
    if (!Number.isFinite(authMaxUsers) || authMaxUsers < 0) {
      return 'Max users must be 0 or greater.';
    }
    if (authMaxUsers > maxUsersCap) {
      return `Exceeds RF Online AoP 4.15 ZoneServer protocol ceiling (${maxUsersCap} concurrent users).`;
    }
    return null;
  });

  const guardZeroModsWarning = $derived(guardEnabled && guardAllowedMods.length === 0);
  const hasWildcardMod = $derived(guardAllowedMods.includes('*'));
  const canSave = $derived(!slugError && !maxUsersError && !saving);

  const validSlug = $derived.by(() => {
    const val = customerId.trim();
    if (!val || !CUSTOMER_SLUG_PATTERN.test(val)) return null;
    return val;
  });

  const liveEndpointUrl = $derived(customerEndpointUrl(validSlug ?? ''));

  const publicKeyOrPlaceholder = $derived(
    appState.key_status.public_key_hex ?? '<GENERATE_MASTER_KEY_64_LOWERCASE_HEX>'
  );

  // Secret-free config snippets (NEVER include private keys, vault paths, or raw HWIDs)
  const activeSnippetText = $derived.by(() => {
    const slug = validSlug ?? '<customer-slug>';
    const url = customerEndpointUrl(slug);
    const pubkey = publicKeyOrPlaceholder;
    const grace = Math.max(1, Math.floor(offlineGraceHours || 24));
    const cappedUsers = Math.min(maxUsersCap, Math.max(0, Math.floor(authMaxUsers || 0)));
    const modsJson = JSON.stringify(guardAllowedMods);

    if (activeSnippet === 'launcher') {
      return JSON.stringify(
        {
          license_url: url,
          customer_id: slug,
          public_key_hex: pubkey,
          offline_grace_hours: grace,
        },
        null,
        2
      );
    }

    if (activeSnippet === 'auth') {
      return [
        '[license]',
        `url = "${url}"`,
        `customer_id = "${slug}"`,
        `public_key_hex = "${pubkey}"`,
        `max_users = ${cappedUsers} # protocol cap <= ${maxUsersCap}`,
        `offline_grace_hours = ${grace}`,
      ].join('\n');
    }

    if (activeSnippet === 'guard') {
      return [
        '[license]',
        `url = "${url}"`,
        `customer_id = "${slug}"`,
        `public_key_hex = "${pubkey}"`,
        `allowed_mods = ${modsJson}`,
        `offline_grace_hours = ${grace}`,
      ].join('\n');
    }

    return [
      '# Public License Verification Settings (No Secrets)',
      `SYNAPTIX_LICENSE_URL=${url}`,
      `SYNAPTIX_CUSTOMER_ID=${slug}`,
      `SYNAPTIX_LICENSE_PUBKEY_HEX=${pubkey}`,
      `SYNAPTIX_LICENSE_GRACE_HOURS=${grace}`,
    ].join('\n');
  });

  const activeSnippetFilename = $derived.by(() => {
    if (activeSnippet === 'launcher') return 'launcher.license.json';
    if (activeSnippet === 'auth') return 'authserver.toml';
    if (activeSnippet === 'guard') return 'guard_license.toml';
    return 'website .env (public)';
  });

  function markCopied(tag: string) {
    if (copiedTimer) clearTimeout(copiedTimer);
    copiedTag = tag;
    copiedTimer = setTimeout(() => {
      if (copiedTag === tag) copiedTag = null;
    }, 1800);
  }

  function loadCustomerIntoForm(c: CustomerLicenseViewDto) {
    creatingNew = false;
    selectedId = c.customer_id;
    customerId = c.customer_id;
    displayName = c.display_name;
    status = c.status;
    isLifetime = c.expires_at === 0;
    customExpiryDate = unixToDateInput(c.expires_at);
    offlineGraceHours = c.offline_grace_hours || 24;
    serverHwids = [...c.plaintext_server_hwids];
    extraHwidHashes = [...c.extra_hwid_hashes];
    launcherEnabled = c.launcher_enabled;
    launcherMessage = c.launcher_message;
    authEnabled = c.auth_enabled;
    authMaxUsers = c.auth_max_users;
    guardEnabled = c.guard_enabled;
    guardAllowedMods = [...c.guard_allowed_mods];
    websiteEnabled = c.website_enabled;
    notes = c.notes;
    newHwidInput = '';
    newExtraHashInput = '';
    newModInput = '';
  }

  function startNewCustomer() {
    creatingNew = true;
    selectedId = null;
    customerId = '';
    displayName = '';
    status = 'active';
    isLifetime = false;
    customExpiryDate = unixToDateInput(computePresetExpiry('90d', ''));
    offlineGraceHours = 24;
    serverHwids = [];
    extraHwidHashes = [];
    launcherEnabled = true;
    launcherMessage = '';
    authEnabled = true;
    authMaxUsers = 1000;
    guardEnabled = true;
    guardAllowedMods = [];
    websiteEnabled = true;
    notes = '';
    newHwidInput = '';
    newExtraHashInput = '';
    newModInput = '';
  }

  function applyExpiryPreset(preset: '30d' | '90d' | '1y' | 'lifetime') {
    if (preset === 'lifetime') {
      isLifetime = true;
      customExpiryDate = '';
      return;
    }
    isLifetime = false;
    const base = selectedCustomer?.expires_at ?? 0;
    customExpiryDate = unixToDateInput(computePresetExpiry(preset, '', base));
  }

  function addServerHwid() {
    const val = newHwidInput.trim().toUpperCase();
    if (!val) return;
    if (!serverHwids.includes(val)) {
      serverHwids = [...serverHwids, val];
    }
    newHwidInput = '';
  }

  function removeServerHwid(hwid: string) {
    serverHwids = serverHwids.filter((h) => h !== hwid);
  }

  function addExtraHash() {
    const val = newExtraHashInput.trim().toLowerCase();
    if (!val) return;
    if (!/^[0-9a-f]{64}$/.test(val)) {
      toast.error(
        'Pre-hashed override must be a 64-char hex SHA-256 digest. Paste plaintext HWIDs above.'
      );
      return;
    }
    if (!extraHwidHashes.includes(val)) {
      extraHwidHashes = [...extraHwidHashes, val];
    }
    newExtraHashInput = '';
  }

  function removeExtraHash(hash: string) {
    extraHwidHashes = extraHwidHashes.filter((h) => h !== hash);
  }

  function toggleMod(modId: string) {
    const val = modId.trim();
    if (!val) return;
    if (guardAllowedMods.includes(val)) {
      guardAllowedMods = guardAllowedMods.filter((m) => m !== val);
    } else {
      guardAllowedMods = [...guardAllowedMods, val];
    }
  }

  function addMod() {
    const val = newModInput.trim();
    if (!val) return;
    if (!guardAllowedMods.includes(val)) {
      guardAllowedMods = [...guardAllowedMods, val];
    }
    newModInput = '';
  }

  function removeMod(mod: string) {
    guardAllowedMods = guardAllowedMods.filter((m) => m !== mod);
  }

  async function handleSave(e: SubmitEvent) {
    e.preventDefault();
    if (slugError) {
      toast.error(slugError);
      return;
    }
    if (maxUsersError) {
      toast.error(maxUsersError);
      return;
    }

    let expires_at = 0;
    if (!isLifetime) {
      expires_at = computePresetExpiry('custom', customExpiryDate);
      if (expires_at === 0) {
        toast.error('Pick a valid expiration date or select Lifetime.');
        return;
      }
    }

    saving = true;
    try {
      const slug = customerId.trim();
      const next = await upsertCustomerLicense({
        customer_id: slug,
        display_name: displayName.trim() || slug,
        status,
        expires_at,
        offline_grace_hours: Math.max(1, Math.floor(offlineGraceHours)),
        server_hwids: serverHwids,
        extra_hwid_hashes: extraHwidHashes,
        launcher_enabled: launcherEnabled,
        launcher_message: launcherMessage,
        auth_enabled: authEnabled,
        auth_max_users: Math.floor(authMaxUsers),
        guard_enabled: guardEnabled,
        guard_allowed_mods: guardAllowedMods,
        website_enabled: websiteEnabled,
        notes: notes.trim(),
      });
      onStateChange(next);
      const saved = next.customers.find((c) => c.customer_id === slug);
      if (saved) loadCustomerIntoForm(saved);
      toast.success(`Staged customer deployment "${slug}".`);
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      saving = false;
    }
  }

  async function handleDelete() {
    if (!selectedCustomer) return;
    const target = selectedCustomer;
    const ok = await confirmAction({
      title: `Delete "${target.display_name}"?`,
      message: `This stages removal of v1/customers/${target.customer_id}.json and its detached .sig file. To deny access immediately with rollback protection, prefer setting status to "revoked" instead of deleting.`,
      confirmLabel: 'Stage Deletion',
      danger: true,
      typeToConfirm: target.customer_id,
    });
    if (!ok) return;

    deleting = true;
    try {
      const next = await deleteCustomerLicense(target.customer_id);
      onStateChange(next);
      toast.warn(`Staged deletion of "${target.customer_id}".`);
      if (next.customers.length > 0) {
        loadCustomerIntoForm(next.customers[0]);
      } else {
        startNewCustomer();
      }
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      deleting = false;
    }
  }

  async function handleCopyText(text: string, tag: string, successLabel: string) {
    const ok = await copyToClipboard(text);
    if (ok) {
      markCopied(tag);
      toast.success(successLabel);
    } else {
      toast.error('Failed to access clipboard.');
    }
  }

  function customerLedClass(c: CustomerLicenseViewDto): string {
    if (c.status === 'revoked') return 'led led-danger';
    if (c.status === 'suspended' || isExpired(c.expires_at)) return 'led led-warn';
    return 'led led-ok';
  }

  function customerBadgeClass(c: CustomerLicenseViewDto): string {
    if (c.status === 'revoked') return 'badge badge-danger';
    if (c.status === 'suspended' || isExpired(c.expires_at)) return 'badge badge-warn';
    return 'badge badge-ok';
  }
</script>

<div class="split-customers">
  <!-- Sticky Master List (Left Pane) -->
  <aside class="card sticky-pane customer-sidebar stack" aria-label="Customer deployments list">
    <div class="card-header">
      <div>
        <div class="row">
          <span class="card-title">Deployments</span>
          <span class="filter-pill-count">{appState.customers.length}</span>
        </div>
        <div class="text-caption text-muted">v1/customers/*.json</div>
      </div>
      <button class="btn btn-sm btn-accent" type="button" onclick={startNewCustomer}>
        <Icon name="plus" size={13} />
        New Deployment
      </button>
    </div>

    <search>
      <div class="search-wrap">
        <Icon name="search" size={14} class="search-icon" />
        <input
          class="input"
          type="search"
          aria-label="Filter customer deployments"
          placeholder="Search slug, name, or notes…"
          autocomplete="off"
          spellcheck={false}
          bind:value={searchQuery}
        />
      </div>
    </search>

    <div class="customer-list stack-tight">
      {#if filteredCustomers.length === 0}
        <div class="empty-state">
          {#if appState.customers.length === 0}
            No customer deployments staged yet.
          {:else}
            No deployments match "{searchQuery}".
          {/if}
        </div>
      {:else}
        {#each filteredCustomers as c (c.customer_id)}
          {@const cExpired = isExpired(c.expires_at)}
          {@const cExpiring = c.status === 'active' && isExpiringSoon(c.expires_at, 14)}
          {@const cGuardWarn = c.guard_enabled && c.guard_allowed_mods.length === 0}
          <button
            type="button"
            class="customer-list-item"
            class:selected={!creatingNew && selectedId === c.customer_id}
            aria-current={!creatingNew && selectedId === c.customer_id ? 'true' : undefined}
            onclick={() => loadCustomerIntoForm(c)}
          >
            <div class="section-bar item-head">
              <span class="item-name-wrap">
                <span class={customerLedClass(c)} aria-hidden="true"></span>
                <strong class="item-name">{c.display_name}</strong>
              </span>
              <span class={customerBadgeClass(c)}>{c.status}</span>
            </div>

            <div class="section-bar text-caption item-meta">
              <span class="mono text-muted">{c.customer_id}</span>
              <span
                class="mono {cExpired
                  ? 'text-danger'
                  : cExpiring
                    ? 'text-warn'
                    : 'text-muted'}"
              >
                {formatCountdown(c.expires_at)}
              </span>
            </div>

            <div class="chip-list item-products">
              {#if c.launcher_enabled}<span class="chip">Launcher</span>{/if}
              {#if c.auth_enabled}<span class="chip mono">Auth · {c.auth_max_users}</span>{/if}
              {#if c.guard_enabled}
                <span class={`chip ${cGuardWarn ? 'chip-warn' : ''}`}>
                  Guard{cGuardWarn ? ' (0 mods)' : ''}
                </span>
              {/if}
              {#if c.website_enabled}<span class="chip">Web</span>{/if}
            </div>
          </button>
        {/each}
      {/if}
    </div>
  </aside>

  <!-- Scrollable Structured Detail Editor (Right Pane) -->
  <section class="card card-accent stack-lg customer-editor" aria-label="Customer deployment editor">
    <div class="card-header editor-header">
      <div class="grow">
        <div class="eyebrow">
          {creatingNew ? 'New Customer Deployment' : `v1/customers/${customerId}.json`}
        </div>
        <h2 class="editor-title">
          {creatingNew ? 'Create Customer License' : displayName || customerId}
        </h2>
      </div>
      <div class="actions">
        {#if selectedCustomer}
          <span class={customerBadgeClass(selectedCustomer)}>
            <span class={customerLedClass(selectedCustomer)} aria-hidden="true"></span>
            {selectedCustomer.status}
          </span>
          <span class="badge badge-accent mono">rev {selectedCustomer.revision}</span>
          <button
            class="btn btn-sm btn-danger"
            type="button"
            disabled={deleting}
            onclick={() => void handleDelete()}
          >
            <Icon name="trash" size={13} />
            Delete
          </button>
        {/if}
      </div>
    </div>

    <form class="stack-lg" onsubmit={(e) => void handleSave(e)}>
      <!-- Identity & Lifecycle -->
      <div class="stack">
        <div class="split-2">
          <div class="field">
            <label for="cust-slug">Customer ID Slug</label>
            <input
              id="cust-slug"
              name="customer_id"
              class="input mono"
              class:invalid={Boolean(slugError)}
              aria-invalid={Boolean(slugError)}
              aria-describedby="cust-slug-feedback"
              placeholder="e.g., novus-realm"
              bind:value={customerId}
              disabled={!creatingNew}
              autocomplete="off"
              spellcheck={false}
            />
            {#if slugError}
              <span id="cust-slug-feedback" class="field-error" role="alert">{slugError}</span>
            {:else}
              <span id="cust-slug-feedback" class="field-hint">
                Published as <span class="mono">v1/customers/{customerId || '<slug>'}.json</span>
              </span>
            {/if}
          </div>

          <div class="field">
            <label for="cust-name">Display Name</label>
            <input
              id="cust-name"
              name="display_name"
              class="input"
              placeholder="e.g., Novus Realm Production"
              bind:value={displayName}
              required
            />
          </div>
        </div>

        <div class="split-2">
          <div class="field">
            <label for="cust-status">License Status</label>
            <select id="cust-status" name="status" class="select" bind:value={status}>
              <option value="active">Active (Permitted)</option>
              <option value="suspended">Suspended (Temporarily Blocked)</option>
              <option value="revoked">Revoked (Permanently Denied)</option>
            </select>
          </div>

          <div class="field">
            <label for="cust-grace">Offline Grace Window (Hours)</label>
            <div class="row-nowrap">
              <input
                id="cust-grace"
                name="offline_grace_hours"
                class="input mono"
                type="number"
                min="1"
                max="720"
                bind:value={offlineGraceHours}
              />
              <button
                type="button"
                class="quick-chip"
                class:active={offlineGraceHours === 24}
                onclick={() => (offlineGraceHours = 24)}
              >
                24h
              </button>
              <button
                type="button"
                class="quick-chip"
                class:active={offlineGraceHours === 72}
                onclick={() => (offlineGraceHours = 72)}
              >
                72h
              </button>
            </div>
            <span class="field-hint">
              Recommended: 24h for Launcher fleets, 72h for Server hosts.
            </span>
          </div>
        </div>
      </div>

      <!-- Expiration Schedule -->
      <div class="inset-box stack-tight">
        <div class="section-bar">
          <span class="field-label">Expiration Schedule</span>
          {#if selectedCustomer}
            <span class="text-caption mono text-secondary">
              Current: {formatUnixDate(selectedCustomer.expires_at)} ({expiryCountdown(selectedCustomer.expires_at)})
            </span>
          {/if}
        </div>
        <div class="row">
          <button
            type="button"
            class="quick-chip"
            class:active={isLifetime}
            aria-pressed={isLifetime}
            onclick={() => applyExpiryPreset('lifetime')}
          >
            Lifetime (0)
          </button>
          <button type="button" class="quick-chip" onclick={() => applyExpiryPreset('30d')}>
            +30 Days
          </button>
          <button type="button" class="quick-chip" onclick={() => applyExpiryPreset('90d')}>
            +90 Days
          </button>
          <button type="button" class="quick-chip" onclick={() => applyExpiryPreset('1y')}>
            +1 Year
          </button>
          {#if !isLifetime}
            <input
              aria-label="Custom expiration date"
              class="input mono"
              style="max-width: 190px;"
              type="date"
              bind:value={customExpiryDate}
            />
          {/if}
        </div>
      </div>

      <!-- Per-Product Entitlements -->
      <div class="stack-tight">
        <div class="section-bar">
          <span class="eyebrow">Per-Product Entitlements</span>
          <span class="text-caption text-muted">
            Embedded inside signed <span class="mono">products</span> block
          </span>
        </div>

        <div class="product-grid">
          <!-- Launcher Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div class="product-title">Synaptix Launcher</div>
                <div class="text-caption text-muted">Kill-switch &amp; maintenance notice</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={launcherEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <div class="field">
              <label for="launcher-msg">Kill-Switch / Maintenance Notice</label>
              <textarea
                id="launcher-msg"
                name="launcher_message"
                class="textarea"
                placeholder="Optional message shown to players when Launcher is disabled or in maintenance"
                bind:value={launcherMessage}
              ></textarea>
            </div>
          </div>

          <!-- AuthServer Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div class="product-title">Synaptix AuthServer</div>
                <div class="text-caption text-muted">Concurrent player slot ceiling</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={authEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <div class="field">
              <label for="auth-max">
                Max Concurrent Users <span class="mono text-muted">(Cap &le; {maxUsersCap})</span>
              </label>
              <input
                id="auth-max"
                name="auth_max_users"
                class="input mono"
                class:invalid={Boolean(maxUsersError)}
                aria-invalid={Boolean(maxUsersError)}
                aria-describedby="auth-max-feedback"
                type="number"
                min="0"
                max={maxUsersCap}
                bind:value={authMaxUsers}
              />
              <div class="chip-list" style="margin-top: 2px;">
                {#each AUTH_CAP_PRESETS as cap (cap)}
                  <button
                    type="button"
                    class="quick-chip"
                    class:active={authMaxUsers === cap}
                    onclick={() => (authMaxUsers = cap)}
                  >
                    {cap === maxUsersCap ? `${cap} (Max)` : cap}
                  </button>
                {/each}
              </div>
              {#if maxUsersError}
                <span id="auth-max-feedback" class="field-error" role="alert">
                  {maxUsersError}
                </span>
              {:else}
                <span id="auth-max-feedback" class="field-hint">
                  Protocol-enforced &le; {maxUsersCap} (RF Online AoP 4.15 ZoneServer limit).
                </span>
              {/if}
            </div>
          </div>

          <!-- Guard Server Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div class="product-title">SynaptixGuard Server</div>
                <div class="text-caption text-muted">Authorized client mod allowlist</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={guardEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>

            {#if guardZeroModsWarning}
              <div class="inline-alert inline-alert-warn" role="alert">
                <div class="inline-alert-body">
                  <Icon name="shield-alert" size={16} />
                  <span>
                    Guard Server is enabled with <strong>0 allowed mods</strong> — add
                    <code class="mono">*</code> to allow all mods or select specific mod identifiers.
                  </span>
                </div>
                <button
                  type="button"
                  class="btn btn-sm btn-warn"
                  onclick={() => toggleMod('*')}
                >
                  <Icon name="zap" size={12} />
                  Allow All (*)
                </button>
              </div>
            {/if}

            <div class="field">
              <span class="field-label">Quick Mod Presets</span>
              <div class="chip-list">
                <button
                  type="button"
                  class="quick-chip"
                  class:active={hasWildcardMod}
                  aria-pressed={hasWildcardMod}
                  onclick={() => toggleMod('*')}
                >
                  <Icon name={hasWildcardMod ? 'check' : 'plus'} size={11} />
                  * (Allow All Mods)
                </button>
                {#each GUARD_MOD_PRESETS as modPreset (modPreset)}
                  {@const selected = guardAllowedMods.includes(modPreset)}
                  <button
                    type="button"
                    class="quick-chip"
                    class:active={selected}
                    aria-pressed={selected}
                    onclick={() => toggleMod(modPreset)}
                  >
                    <Icon name={selected ? 'check' : 'plus'} size={11} />
                    {modPreset}
                  </button>
                {/each}
              </div>
            </div>

            <div class="field">
              <label for="guard-mod-input">Custom Mod Identifier</label>
              <div class="row-nowrap">
                <input
                  id="guard-mod-input"
                  class="input mono"
                  placeholder="e.g., CustomHud or @UIConfig/2"
                  autocomplete="off"
                  spellcheck={false}
                  bind:value={newModInput}
                  onkeydown={(e) => {
                    if (e.key === 'Enter' && !e.isComposing) {
                      e.preventDefault();
                      addMod();
                    }
                  }}
                />
                <button class="btn btn-sm" type="button" onclick={addMod}>Add</button>
              </div>

              {#if guardAllowedMods.length > 0}
                <div class="chip-list" style="margin-top: 4px;">
                  {#each guardAllowedMods as mod (mod)}
                    <span class={`chip mono ${mod === '*' ? 'chip-accent' : ''}`}>
                      {mod === '*' ? '* (All Mods)' : mod}
                      <button
                        type="button"
                        class="chip-remove"
                        aria-label={`Remove mod ${mod}`}
                        onclick={() => removeMod(mod)}
                      >
                        ×
                      </button>
                    </span>
                  {/each}
                </div>
              {/if}
            </div>
          </div>

          <!-- Website Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div class="product-title">Synaptix Website</div>
                <div class="text-caption text-muted">GameCP &amp; public portal entitlement</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={websiteEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <p class="text-caption text-secondary">
              Authorizes the customer's SynaptixWebsite deployment to serve authenticated GameCP
              and billing API routes.
            </p>
            <div class="inset-box surface-alt text-caption text-muted">
              <div class="row">
                <span class={`led ${websiteEnabled ? 'led-ok' : 'led-muted'}`} aria-hidden="true"></span>
                <span>
                  {websiteEnabled
                    ? 'Portal API routes enabled when license is active.'
                    : 'Portal API routes gated off on next manifest refresh.'}
                </span>
              </div>
            </div>
          </div>
        </div>
      </div>

      <!-- Live Endpoint & Secret-Free Product Config Helper -->
      <div class="inset-box stack helper-panel">
        <div class="section-bar">
          <div class="row">
            <Icon name="code" size={14} />
            <span class="product-title">Live Endpoint &amp; Integration Config Helper</span>
            <span class="badge badge-info">Secret-Free</span>
          </div>
          <button
            type="button"
            class="btn btn-sm btn-ghost"
            aria-expanded={showHelper}
            onclick={() => (showHelper = !showHelper)}
          >
            <Icon name={showHelper ? 'chevron-down' : 'chevron-right'} size={13} />
            {showHelper ? 'Collapse' : 'Expand'}
          </button>
        </div>

        {#if showHelper}
          <!-- Live GitHub Pages Endpoint Bar -->
          <div class="endpoint-bar">
            <div class="row-nowrap grow" style="min-width: 0;">
              <Icon name="globe" size={14} />
              <code class="mono text-small text-accent break-all">{liveEndpointUrl}</code>
            </div>
            <button
              type="button"
              class="btn btn-sm btn-info"
              disabled={!validSlug}
              onclick={() =>
                void handleCopyText(
                  liveEndpointUrl,
                  'endpoint-url',
                  'Copied live customer endpoint URL.'
                )}
            >
              <Icon name={copiedTag === 'endpoint-url' ? 'check' : 'copy'} size={12} />
              {copiedTag === 'endpoint-url' ? 'Copied URL' : 'Copy URL'}
            </button>
          </div>

          {#if !validSlug}
            <span class="field-hint">
              Enter a valid customer slug above to bind the live GitHub Pages URL and snippets.
            </span>
          {/if}

          <!-- Selectable Secret-Free Config Snippets -->
          <div class="stack-tight">
            <div class="section-bar snippet-tabs">
              <div class="row" role="tablist" aria-label="Product integration snippets">
                {#each [
                  ['launcher', 'Launcher'],
                  ['auth', 'AuthServer'],
                  ['guard', 'Guard Server'],
                  ['website', 'Website'],
                ] as const as [tabId, tabLabel] (tabId)}
                  <button
                    type="button"
                    role="tab"
                    aria-selected={activeSnippet === tabId}
                    class="snippet-tab"
                    class:active={activeSnippet === tabId}
                    onclick={() => (activeSnippet = tabId)}
                  >
                    {tabLabel}
                  </button>
                {/each}
              </div>

              <div class="row">
                <span class="text-caption mono text-muted">{activeSnippetFilename}</span>
                <button
                  type="button"
                  class="btn btn-sm"
                  onclick={() =>
                    void handleCopyText(
                      activeSnippetText,
                      `snippet-${activeSnippet}`,
                      `Copied ${activeSnippetFilename} config snippet.`
                    )}
                >
                  <Icon
                    name={copiedTag === `snippet-${activeSnippet}` ? 'check' : 'copy'}
                    size={12}
                  />
                  {copiedTag === `snippet-${activeSnippet}` ? 'Copied' : 'Copy Snippet'}
                </button>
              </div>
            </div>

            <pre class="code-block code-block-compact selectable"><code>{activeSnippetText}</code></pre>

            <span class="field-hint">
              Contains only the public Ed25519 verifying key, endpoint URL, and non-secret product
              entitlements — never embeds private signing keys or raw server HWIDs.
            </span>
          </div>
        {/if}
      </div>

      <!-- Multi-HWID Manager (Server HWIDs) -->
      <div class="inset-box stack">
        <div class="section-bar">
          <div>
            <div class="row">
              <Icon name="server" size={14} />
              <span class="product-title">Authorized Server HWIDs</span>
              <span class="badge mono">{serverHwids.length} Vault</span>
            </div>
            <div class="text-caption text-muted">
              Plaintext server HWIDs remain strictly in local vault; only salted SHA-256 hashes are
              published to GitHub Pages.
            </div>
          </div>
          {#if selectedCustomer}
            <span class="badge mono">salt {shortHash(selectedCustomer.salt, 8, 4)}</span>
          {/if}
        </div>

        <div class="row-nowrap">
          <input
            aria-label="Add authorized server HWID"
            class="input mono"
            placeholder="Paste VPS / Dedicated Server HWID…"
            bind:value={newHwidInput}
            autocomplete="off"
            spellcheck={false}
            onkeydown={(e) => {
              if (e.key === 'Enter' && !e.isComposing) {
                e.preventDefault();
                addServerHwid();
              }
            }}
          />
          <button class="btn btn-sm" type="button" onclick={addServerHwid}>
            <Icon name="plus" size={12} />
            Add HWID
          </button>
        </div>

        {#if serverHwids.length > 0}
          <div class="chip-list">
            {#each serverHwids as hwid (hwid)}
              <span class="chip mono">
                <Icon name="lock" size={11} />
                {hwid}
                <button
                  type="button"
                  class="chip-remove"
                  aria-label={`Remove HWID ${hwid}`}
                  onclick={() => removeServerHwid(hwid)}
                >
                  ×
                </button>
              </span>
            {/each}
          </div>
        {:else}
          <span class="text-caption text-muted">No plaintext server HWIDs in local vault.</span>
        {/if}

        <details class="hwid-details">
          <summary class="text-caption text-secondary hwid-summary">
            Published Salted SHA-256 Hashes ({selectedCustomer?.server_hwid_hashes.length ?? 0}) &amp;
            Raw 64-Hex Overrides ({extraHwidHashes.length})
          </summary>

          <div class="stack-tight" style="margin-top: 8px;">
            {#if selectedCustomer && selectedCustomer.server_hwid_hashes.length > 0}
              <div class="stack-tight">
                {#each selectedCustomer.server_hwid_hashes as h (h)}
                  <div class="section-bar hash-row text-caption mono">
                    <span class="break-all">{h}</span>
                    <button
                      class="btn btn-sm btn-ghost"
                      type="button"
                      aria-label={`Copy hash ${shortHash(h, 8, 6)}`}
                      onclick={() =>
                        void handleCopyText(h, `hash-${h}`, 'Copied salted HWID hash.')}
                    >
                      <Icon name={copiedTag === `hash-${h}` ? 'check' : 'copy'} size={12} />
                    </button>
                  </div>
                {/each}
              </div>
            {:else}
              <span class="text-caption text-muted">
                Save changes to generate salted SHA-256 digests for the published manifest.
              </span>
            {/if}

            <div class="field" style="margin-top: 6px;">
              <label for="extra-hash-input">Additional Pre-Computed Salted Hashes (Optional)</label>
              <div class="row-nowrap">
                <input
                  id="extra-hash-input"
                  class="input mono"
                  placeholder="64-char lowercase hex SHA-256 salted hash"
                  autocomplete="off"
                  spellcheck={false}
                  bind:value={newExtraHashInput}
                  onkeydown={(e) => {
                    if (e.key === 'Enter' && !e.isComposing) {
                      e.preventDefault();
                      addExtraHash();
                    }
                  }}
                />
                <button class="btn btn-sm" type="button" onclick={addExtraHash}>Add Hash</button>
              </div>
              {#if extraHwidHashes.length > 0}
                <div class="chip-list" style="margin-top: 4px;">
                  {#each extraHwidHashes as eh (eh)}
                    <span class="chip mono">
                      {shortHash(eh, 10, 8)}
                      <button
                        type="button"
                        class="chip-remove"
                        aria-label={`Remove override hash ${shortHash(eh, 6, 4)}`}
                        onclick={() => removeExtraHash(eh)}
                      >
                        ×
                      </button>
                    </span>
                  {/each}
                </div>
              {/if}
            </div>
          </div>
        </details>
      </div>

      <!-- Operator Notes -->
      <div class="field">
        <label for="cust-notes">Operator Notes (Local Vault Only)</label>
        <textarea
          id="cust-notes"
          name="notes"
          class="textarea"
          placeholder="Contract terms, operator Discord, VPS notes (never published to GitHub)"
          bind:value={notes}
        ></textarea>
      </div>

      <!-- Sticky/Footer Action Row -->
      <div class="modal-actions">
        {#if appState.has_staged_changes && onNavigatePublish}
          <button
            class="btn btn-warn"
            type="button"
            onclick={onNavigatePublish}
            style="margin-right: auto;"
          >
            <Icon name="publish" size={13} />
            Open Publish &amp; Keys ({appState.staged_change_count})
          </button>
        {/if}

        {#if selectedCustomer}
          <button
            class="btn"
            type="button"
            onclick={() => loadCustomerIntoForm(selectedCustomer)}
            disabled={saving}
          >
            <Icon name="rotate-ccw" size={13} />
            Reset Form
          </button>
        {/if}

        <button class="btn btn-accent" type="submit" disabled={!canSave}>
          <Icon name="check" size={14} />
          {saving
            ? 'Staging…'
            : creatingNew
              ? 'Create & Stage Deployment'
              : 'Save Deployment Changes'}
        </button>
      </div>
    </form>
  </section>
</div>

<style>
  .customer-sidebar {
    max-height: calc(100vh - 150px);
  }

  .customer-list {
    overflow: auto;
    max-height: calc(100vh - 280px);
    min-height: 180px;
    padding-right: 2px;
  }

  .customer-list-item {
    width: 100%;
    text-align: left;
    padding: 10px 11px;
    border: 1px solid var(--border);
    border-radius: var(--radius);
    background: var(--bg-inset);
    color: var(--text-primary);
    transition:
      border-color var(--dur-fast) var(--ease-out),
      background var(--dur-fast) var(--ease-out);
  }

  .customer-list-item:hover {
    border-color: var(--border-hover);
    background: var(--bg-panel-alt);
  }

  .customer-list-item.selected {
    border-color: var(--border-accent);
    background: var(--bg-active);
    box-shadow: var(--specular);
  }

  .item-head {
    flex-wrap: nowrap;
    gap: 6px;
  }

  .item-name-wrap {
    display: inline-flex;
    align-items: center;
    gap: 7px;
    min-width: 0;
  }

  .item-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    font-size: 12.5px;
  }

  .item-meta {
    margin-top: 4px;
  }

  .item-products {
    margin-top: 6px;
  }

  .editor-header {
    flex-wrap: wrap;
  }

  .editor-title {
    font: 700 17px/1.25 var(--font-display);
    margin-top: 2px;
    color: var(--text-primary);
  }

  .product-title {
    font-weight: 700;
    font-size: 13px;
    color: var(--text-primary);
  }

  .helper-panel {
    border-color: var(--border-hover);
  }

  .hwid-details {
    margin-top: 2px;
  }

  .hwid-summary {
    cursor: pointer;
    user-select: none;
  }

  .hash-row {
    padding: 4px 8px;
    background: var(--bg-panel);
    border: 1px solid var(--border);
    border-radius: 3px;
    flex-wrap: nowrap;
  }
</style>
