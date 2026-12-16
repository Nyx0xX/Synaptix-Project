<script lang="ts">
  import Icon from './Icon.svelte';
  import { deleteCustomerLicense, upsertCustomerLicense } from '../lib/api';
  import { confirmAction } from '../lib/confirm.svelte';
  import {
    computePresetExpiry,
    copyToClipboard,
    CUSTOMER_SLUG_PATTERN,
    errorText,
    expiryCountdown,
    formatUnixDate,
    isExpired,
    MAX_AUTH_SERVER_USERS,
    shortHash,
    unixToDateInput,
  } from '../lib/format';
  import type { AppStateDto, CustomerLicenseViewDto, LicenseStatus } from '../lib/types';

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: 'info' | 'ok' | 'error') => void;
  }

  let { appState, onStateChange, onNotify }: Props = $props();

  let searchQuery = $state('');
  let selectedId = $state<string | null>(null);
  let creatingNew = $state(false);
  let saving = $state(false);
  let deleting = $state(false);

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
      return `Cannot exceed protocol ceiling of ${maxUsersCap} concurrent users.`;
    }
    return null;
  });

  const canSave = $derived(!slugError && !maxUsersError && !saving);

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
      onNotify(
        'Pre-hashed override must be a 64-character hex SHA-256 digest. Paste plaintext HWIDs in Server HWIDs above.',
        'error'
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
      onNotify(slugError, 'error');
      return;
    }
    if (maxUsersError) {
      onNotify(maxUsersError, 'error');
      return;
    }

    let expires_at = 0;
    if (!isLifetime) {
      expires_at = computePresetExpiry('custom', customExpiryDate);
      if (expires_at === 0) {
        onNotify('Pick a valid expiration date or select Lifetime.', 'error');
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
      onNotify(`Saved deployment license for "${slug}" to staged changes.`, 'ok');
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
      onNotify(`Staged deletion of customer "${target.customer_id}".`, 'info');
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

  async function copyHash(h: string) {
    const ok = await copyToClipboard(h);
    onNotify(ok ? 'Copied salted HWID hash.' : 'Failed to access clipboard.', ok ? 'ok' : 'error');
  }

  function customerBadgeClass(c: CustomerLicenseViewDto): string {
    if (c.status === 'revoked') return 'badge badge-danger';
    if (c.status === 'suspended' || isExpired(c.expires_at)) return 'badge badge-warn';
    return 'badge badge-ok';
  }
</script>

<div class="split-customers">
  <!-- Left Column: Customer List -->
  <aside class="card stack">
    <div class="section-bar section-divider">
      <div>
        <div class="card-title">Deployments</div>
        <div class="text-caption text-muted">{appState.customers.length} customer file(s)</div>
      </div>
      <button class="btn btn-sm btn-accent" type="button" onclick={startNewCustomer}>
        <Icon name="plus" size={13} />
        New
      </button>
    </div>

    <input
      class="input"
      type="search"
      placeholder="Filter customers…"
      bind:value={searchQuery}
    />

    <div class="stack-tight" style="max-height: 540px; overflow: auto;">
      {#if filteredCustomers.length === 0}
        <div class="empty-state">
          No customer deployments found.
        </div>
      {:else}
        {#each filteredCustomers as c (c.customer_id)}
          <button
            type="button"
            class="customer-list-item"
            class:selected={!creatingNew && selectedId === c.customer_id}
            onclick={() => loadCustomerIntoForm(c)}
          >
            <div class="section-bar">
              <strong style="overflow: hidden; text-overflow: ellipsis; white-space: nowrap;">
                {c.display_name}
              </strong>
              <span class={customerBadgeClass(c)}>{c.status}</span>
            </div>
            <div class="section-bar text-caption text-muted" style="margin-top: 4px;">
              <span class="mono">{c.customer_id}</span>
              <span class="mono">rev {c.revision}</span>
            </div>
            <div class="chip-list" style="margin-top: 6px;">
              {#if c.launcher_enabled}<span class="chip">Launcher</span>{/if}
              {#if c.auth_enabled}<span class="chip">Auth ({c.auth_max_users})</span>{/if}
              {#if c.guard_enabled}<span class="chip">Guard</span>{/if}
              {#if c.website_enabled}<span class="chip">Web</span>{/if}
            </div>
          </button>
        {/each}
      {/if}
    </div>
  </aside>

  <!-- Right Column: Detail Editor -->
  <section class="card stack-lg">
    <div class="section-bar section-divider">
      <div>
        <div class="eyebrow">
          {creatingNew ? 'New Customer Deployment' : `v1/customers/${customerId}.json`}
        </div>
        <h2 style="font-size: 18px; margin-top: 2px;">
          {creatingNew ? 'Create Customer License' : displayName || customerId}
        </h2>
      </div>
      <div class="actions">
        {#if selectedCustomer}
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
      <div class="split-2">
        <div class="field">
          <label for="cust-slug">Customer ID Slug</label>
          <input
            id="cust-slug"
            class="input mono"
            class:invalid={Boolean(slugError)}
            placeholder="e.g., novus-realm"
            bind:value={customerId}
            disabled={!creatingNew}
            autocomplete="off"
            spellcheck={false}
          />
          {#if slugError}
            <span class="field-error">{slugError}</span>
          {:else}
            <span class="field-hint">
              Published as <span class="mono">v1/customers/{customerId || '<slug>'}.json</span>
            </span>
          {/if}
        </div>

        <div class="field">
          <label for="cust-name">Display Name</label>
          <input
            id="cust-name"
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
          <select id="cust-status" class="select" bind:value={status}>
            <option value="active">Active (Permitted)</option>
            <option value="suspended">Suspended (Temporarily Blocked)</option>
            <option value="revoked">Revoked (Permanently Denied)</option>
          </select>
        </div>

        <div class="field">
          <label for="cust-grace">Offline Grace Window (Hours)</label>
          <div class="row" style="flex-wrap: nowrap;">
            <input
              id="cust-grace"
              class="input mono"
              type="number"
              min="1"
              max="720"
              bind:value={offlineGraceHours}
            />
            <button type="button" class="btn btn-sm" onclick={() => (offlineGraceHours = 24)}>
              24h
            </button>
            <button type="button" class="btn btn-sm" onclick={() => (offlineGraceHours = 72)}>
              72h
            </button>
          </div>
          <span class="field-hint">Recommended: 24h for Launcher fleets, 72h for Server hosts.</span>
        </div>
      </div>

      <!-- Expiration -->
      <div class="inset-box stack-tight">
        <div class="section-bar">
          <span class="field-label">Expiration Schedule</span>
          {#if selectedCustomer}
            <span class="text-caption mono text-muted">
              Current: {formatUnixDate(selectedCustomer.expires_at)} ({expiryCountdown(selectedCustomer.expires_at)})
            </span>
          {/if}
        </div>
        <div class="row">
          <button
            type="button"
            class={`btn btn-sm ${isLifetime ? 'btn-accent' : ''}`}
            onclick={() => applyExpiryPreset('lifetime')}
          >
            Lifetime (0)
          </button>
          <button type="button" class="btn btn-sm" onclick={() => applyExpiryPreset('30d')}>
            +30 Days
          </button>
          <button type="button" class="btn btn-sm" onclick={() => applyExpiryPreset('90d')}>
            +90 Days
          </button>
          <button type="button" class="btn btn-sm" onclick={() => applyExpiryPreset('1y')}>
            +1 Year
          </button>
          {#if !isLifetime}
            <input
              class="input mono"
              style="max-width: 190px;"
              type="date"
              bind:value={customExpiryDate}
            />
          {/if}
        </div>
      </div>

      <!-- Product Entitlements -->
      <div class="stack-tight">
        <div class="eyebrow">Per-Product Entitlements</div>
        <div class="product-grid">
          <!-- Launcher Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div style="font-weight: 700;">Synaptix Launcher</div>
                <div class="text-caption text-muted">Kill-switch &amp; maintenance banner</div>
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
                class="textarea"
                placeholder="Optional message shown to players when Launcher is disabled or under maintenance"
                bind:value={launcherMessage}
              ></textarea>
            </div>
          </div>

          <!-- AuthServer Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div style="font-weight: 700;">Synaptix AuthServer</div>
                <div class="text-caption text-muted">Concurrent player slot cap</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={authEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <div class="field">
              <label for="auth-max">Max Concurrent Users (Protocol Ceiling: {maxUsersCap})</label>
              <input
                id="auth-max"
                class="input mono"
                class:invalid={Boolean(maxUsersError)}
                type="number"
                min="0"
                max={maxUsersCap}
                bind:value={authMaxUsers}
              />
              {#if maxUsersError}
                <span class="field-error">{maxUsersError}</span>
              {:else}
                <span class="field-hint">
                  Enforced ≤ {maxUsersCap} (RF Online AoP 4.15 ZoneServer protocol cap).
                </span>
              {/if}
            </div>
          </div>

          <!-- Guard Server Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div style="font-weight: 700;">SynaptixGuard Server</div>
                <div class="text-caption text-muted">Authorized client mod allowlist</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={guardEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <div class="field">
              <label for="guard-mod-input">Allowed Mods</label>
              <div class="row" style="flex-wrap: nowrap;">
                <input
                  id="guard-mod-input"
                  class="input mono"
                  placeholder="e.g., hd-textures"
                  bind:value={newModInput}
                  onkeydown={(e) => {
                    if (e.key === 'Enter') {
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
                    <span class="chip mono">
                      {mod}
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
              {:else}
                <span class="field-hint">No mods allowlisted.</span>
              {/if}
            </div>
          </div>

          <!-- Website Card -->
          <div class="inset-box stack">
            <label class="toggle-row">
              <div>
                <div style="font-weight: 700;">Synaptix Website</div>
                <div class="text-caption text-muted">GameCP &amp; public portal entitlement</div>
              </div>
              <span class="switch">
                <input type="checkbox" bind:checked={websiteEnabled} />
                <span class="switch-track"></span>
              </span>
            </label>
            <p class="text-caption text-muted">
              Controls whether the customer's SynaptixWebsite deployment is authorized to serve authenticated API traffic.
            </p>
          </div>
        </div>
      </div>

      <!-- Server HWIDs -->
      <div class="inset-box stack">
        <div class="section-bar">
          <div>
            <div style="font-weight: 700;">Authorized Server HWIDs</div>
            <div class="text-caption text-muted">
              Plaintext HWIDs are kept strictly in local vault and hashed with per-customer salt for GitHub Pages.
            </div>
          </div>
          {#if selectedCustomer}
            <span class="badge mono">salt {shortHash(selectedCustomer.salt, 8, 4)}</span>
          {/if}
        </div>

        <div class="row" style="flex-wrap: nowrap;">
          <input
            class="input mono"
            placeholder="Paste VPS / Dedicated Server HWID…"
            bind:value={newHwidInput}
            autocomplete="off"
            spellcheck={false}
            onkeydown={(e) => {
              if (e.key === 'Enter') {
                e.preventDefault();
                addServerHwid();
              }
            }}
          />
          <button class="btn" type="button" onclick={addServerHwid}>Add HWID</button>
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

        <details style="margin-top: 4px;">
          <summary class="text-caption text-secondary" style="cursor: pointer;">
            Salted Hashes in Published JSON ({selectedCustomer?.server_hwid_hashes.length ?? 0}) &amp; Pre-Hashed Overrides ({extraHwidHashes.length})
          </summary>
          <div class="stack-tight" style="margin-top: 8px;">
            {#if selectedCustomer && selectedCustomer.server_hwid_hashes.length > 0}
              <div class="stack-tight">
                {#each selectedCustomer.server_hwid_hashes as h (h)}
                  <div class="section-bar text-caption mono" style="padding: 4px 8px; background: var(--bg-panel); border: 1px solid var(--border); border-radius: 3px;">
                    <span class="break-all">{h}</span>
                    <button class="btn btn-sm" type="button" onclick={() => void copyHash(h)}>
                      <Icon name="copy" size={12} />
                    </button>
                  </div>
                {/each}
              </div>
            {/if}

            <div class="field" style="margin-top: 6px;">
              <label for="extra-hash-input">Additional Pre-Computed Salted Hashes (Optional)</label>
              <div class="row" style="flex-wrap: nowrap;">
                <input
                  id="extra-hash-input"
                  class="input mono"
                  placeholder="64-char hex SHA-256 salted hash"
                  bind:value={newExtraHashInput}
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
                        aria-label="Remove extra hash"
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
          class="textarea"
          placeholder="Contract details, contact info, VPS notes (never published to GitHub)"
          bind:value={notes}
        ></textarea>
      </div>

      <div class="modal-actions">
        {#if selectedCustomer}
          <button
            class="btn"
            type="button"
            onclick={() => loadCustomerIntoForm(selectedCustomer)}
            disabled={saving}
          >
            Reset Form
          </button>
        {/if}
        <button class="btn btn-accent" type="submit" disabled={!canSave}>
          <Icon name="check" />
          {saving ? 'Staging…' : creatingNew ? 'Create & Stage Customer' : 'Save Customer Changes'}
        </button>
      </div>
    </form>
  </section>
</div>

<style>
  .customer-list-item {
    width: 100%;
    text-align: left;
    padding: 10px 11px;
    border: 1px solid var(--border);
    border-radius: var(--radius);
    background: var(--bg-inset);
    color: var(--text-primary);
    transition: border-color var(--dur-fast) var(--ease-out), background var(--dur-fast) var(--ease-out);
  }
  .customer-list-item:hover {
    border-color: var(--border-hover);
    background: var(--bg-panel-alt);
  }
  .customer-list-item.selected {
    border-color: var(--border-accent);
    background: var(--bg-active);
  }
</style>
