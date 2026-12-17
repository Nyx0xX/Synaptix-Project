<script lang="ts">
  import Icon from './Icon.svelte';
  import { createStudioLicense, updateStudioLicense } from '../lib/api';
  import { confirmAction } from '../lib/confirm.svelte';
  import {
    computePresetExpiry,
    copyToClipboard,
    errorText,
    expiryCountdown,
    formatCountdown,
    formatUnixDate,
    isExpired,
    isExpiringSoon,
    shortHash,
    studioEndpointUrl,
    unixToDateInput,
    type ExpiryPreset,
  } from '../lib/format';
  import { toast } from '../lib/toast.svelte';
  import type { AppStateDto, LicenseStatus, StudioLicenseViewDto } from '../lib/types';

  type StatusFilter = 'all' | 'active' | 'expiring' | 'inactive';

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: 'info' | 'ok' | 'success' | 'warn' | 'error') => void;
    onNavigatePublish?: () => void;
  }

  let { appState, onStateChange, onNotify, onNavigatePublish }: Props = $props();

  const TIER_PRESETS = ['standard', 'pro', 'enterprise'] as const;
  const FEATURE_PRESETS = [
    'edf-editor',
    'bsp-viewer',
    'batch-export',
    'map-tools',
    'plugin-sdk',
  ] as const;

  let searchQuery = $state('');
  let statusFilter = $state<StatusFilter>('all');
  let busyId = $state<string | null>(null);
  let copiedKeyId = $state<string | null>(null);
  let copiedTimer: ReturnType<typeof setTimeout> | null = null;

  // Persistent Post-Issue Key Handoff Banner (survives modal dismiss so key is never lost)
  let handoffBannerId = $state<string | null>(null);

  // New License Modal State
  let newDialog = $state<HTMLDialogElement>();
  let newLabelInput = $state<HTMLInputElement>();
  let showNewModal = $state(false);
  let creating = $state(false);
  let newLabel = $state('');
  let newTierChoice = $state<string>('pro');
  let newCustomTier = $state('');
  let newHwid = $state('');
  let newExpiryPreset = $state<ExpiryPreset>('90d');
  let newCustomDate = $state('');
  let newFeatures = $state<string[]>(['edf-editor']);
  let newFeatureInput = $state('');
  let newNotes = $state('');
  let createdEntry = $state<StudioLicenseViewDto | null>(null);
  let newFormError = $state<string | null>(null);

  // Edit / Extend Modal State
  let editDialog = $state<HTMLDialogElement>();
  let editLabelInput = $state<HTMLInputElement>();
  let editingEntry = $state<StudioLicenseViewDto | null>(null);
  let savingEdit = $state(false);
  let editLabel = $state('');
  let editTier = $state('');
  let editExpiryPreset = $state<ExpiryPreset>('custom');
  let editCustomDate = $state('');
  let editFeatures = $state<string[]>([]);
  let editFeatureInput = $state('');
  let editNotes = $state('');
  let editRebindHwid = $state('');
  let editFormError = $state<string | null>(null);

  // Pointer-outside tracking for Modern Web Guidance safe light-dismiss
  let newPointerOutside = false;
  let editPointerOutside = false;

  const totalCount = $derived(appState.studio_entries.length);
  const activeCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'active' && !isExpired(e.expires_at)).length
  );
  const expiringCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'active' && isExpiringSoon(e.expires_at, 14))
      .length
  );
  const inactiveCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'revoked' || e.status === 'suspended').length
  );

  const handoffEntry = $derived(
    handoffBannerId
      ? (appState.studio_entries.find((e) => e.id === handoffBannerId) ?? null)
      : null
  );

  const filteredEntries = $derived.by(() => {
    const q = searchQuery.trim().toLowerCase();
    return appState.studio_entries.filter((entry) => {
      if (statusFilter === 'active') {
        if (entry.status !== 'active' || isExpired(entry.expires_at)) return false;
      } else if (statusFilter === 'expiring') {
        if (entry.status !== 'active' || !isExpiringSoon(entry.expires_at, 14)) return false;
      } else if (statusFilter === 'inactive') {
        if (entry.status !== 'revoked' && entry.status !== 'suspended') return false;
      }
      if (!q) return true;
      return (
        entry.label.toLowerCase().includes(q) ||
        entry.id.toLowerCase().includes(q) ||
        entry.tier.toLowerCase().includes(q) ||
        entry.notes.toLowerCase().includes(q) ||
        (entry.masked_hwid?.toLowerCase().includes(q) ?? false) ||
        entry.features.some((f) => f.toLowerCase().includes(q))
      );
    });
  });

  const hasActiveFilters = $derived(statusFilter !== 'all' || searchQuery.trim().length > 0);

  $effect(() => {
    if (showNewModal && newDialog && !newDialog.open) {
      newDialog.showModal();
      queueMicrotask(() => newLabelInput?.focus());
    }
  });

  $effect(() => {
    if (editingEntry && editDialog && !editDialog.open) {
      editDialog.showModal();
      queueMicrotask(() => editLabelInput?.focus());
    }
  });

  function isPointerOutsideDialog(e: PointerEvent, dialog: HTMLDialogElement | undefined): boolean {
    if (!dialog) return false;
    const rect = dialog.getBoundingClientRect();
    return (
      e.clientX < rect.left ||
      e.clientX > rect.right ||
      e.clientY < rect.top ||
      e.clientY > rect.bottom
    );
  }

  function markCopied(keyId: string) {
    if (copiedTimer) clearTimeout(copiedTimer);
    copiedKeyId = keyId;
    copiedTimer = setTimeout(() => {
      if (copiedKeyId === keyId) copiedKeyId = null;
    }, 1800);
  }

  function openNewModal() {
    newLabel = '';
    newTierChoice = 'pro';
    newCustomTier = '';
    newHwid = '';
    newExpiryPreset = '90d';
    newCustomDate = '';
    newFeatures = ['edf-editor'];
    newFeatureInput = '';
    newNotes = '';
    createdEntry = null;
    newFormError = null;
    showNewModal = true;
  }

  function closeNewModal() {
    if (creating) return;
    newDialog?.close();
    showNewModal = false;
    createdEntry = null;
    newFormError = null;
  }

  function toggleNewFeature(tag: string) {
    const val = tag.trim().toLowerCase();
    if (!val) return;
    if (newFeatures.includes(val)) {
      newFeatures = newFeatures.filter((f) => f !== val);
    } else {
      newFeatures = [...newFeatures, val];
    }
  }

  function addNewFeature(tag?: string) {
    const val = (tag ?? newFeatureInput).trim().toLowerCase();
    if (!val) return;
    if (!newFeatures.includes(val)) {
      newFeatures = [...newFeatures, val];
    }
    if (!tag) newFeatureInput = '';
  }

  function removeNewFeature(tag: string) {
    newFeatures = newFeatures.filter((f) => f !== tag);
  }

  async function submitNewLicense(e: SubmitEvent) {
    e.preventDefault();
    newFormError = null;
    const label = newLabel.trim();
    const hwid = newHwid.trim();
    const tier = newTierChoice === '__custom__' ? newCustomTier.trim() : newTierChoice;
    if (!label) {
      newFormError = 'Enter a buyer or studio label before generating a license.';
      return;
    }
    if (!hwid) {
      newFormError = 'Paste the buyer machine HWID before generating a license.';
      return;
    }
    if (!tier) {
      newFormError = 'Specify a license tier.';
      return;
    }
    const expires_at = computePresetExpiry(newExpiryPreset, newCustomDate);
    if (newExpiryPreset === 'custom' && expires_at === 0) {
      newFormError = 'Choose a valid custom expiration date.';
      return;
    }

    creating = true;
    try {
      const next = await createStudioLicense({
        label,
        tier,
        hwid,
        expires_at,
        features: newFeatures,
        notes: newNotes.trim(),
      });
      onStateChange(next);
      const issued =
        next.studio_entries.find((item) => item.id === next.last_created_studio_id) ??
        next.studio_entries[0] ??
        null;
      createdEntry = issued;
      handoffBannerId = issued?.id ?? null;
      toast.success(`Issued Studio license for "${label}" and staged for signing.`);
    } catch (err) {
      const msg = errorText(err);
      newFormError = msg;
      onNotify(msg, 'error');
    } finally {
      creating = false;
    }
  }

  function openEditModal(entry: StudioLicenseViewDto) {
    editingEntry = entry;
    editLabel = entry.label;
    editTier = entry.tier;
    editExpiryPreset = entry.expires_at === 0 ? 'lifetime' : 'custom';
    editCustomDate = unixToDateInput(entry.expires_at);
    editFeatures = [...entry.features];
    editFeatureInput = '';
    editNotes = entry.notes;
    editRebindHwid = '';
    editFormError = null;
  }

  function closeEditModal() {
    if (savingEdit) return;
    editDialog?.close();
    editingEntry = null;
    editFormError = null;
  }

  function addEditFeature(tag?: string) {
    const val = (tag ?? editFeatureInput).trim().toLowerCase();
    if (!val) return;
    if (!editFeatures.includes(val)) {
      editFeatures = [...editFeatures, val];
    }
    if (!tag) editFeatureInput = '';
  }

  function removeEditFeature(tag: string) {
    editFeatures = editFeatures.filter((f) => f !== tag);
  }

  async function submitEditLicense(e: SubmitEvent) {
    e.preventDefault();
    if (!editingEntry) return;
    editFormError = null;
    const expires_at = computePresetExpiry(
      editExpiryPreset,
      editCustomDate,
      editingEntry.expires_at
    );
    if (editExpiryPreset === 'custom' && expires_at === 0) {
      editFormError = 'Select a valid expiration date or choose Lifetime.';
      return;
    }
    savingEdit = true;
    try {
      const next = await updateStudioLicense({
        id: editingEntry.id,
        label: editLabel.trim() || editingEntry.label,
        tier: editTier.trim() || editingEntry.tier,
        expires_at,
        features: editFeatures,
        notes: editNotes.trim(),
        hwid: editRebindHwid.trim() ? editRebindHwid.trim() : null,
      });
      onStateChange(next);
      toast.success(`Updated "${editLabel.trim() || editingEntry.label}" in staged registry.`);
      closeEditModal();
    } catch (err) {
      const msg = errorText(err);
      editFormError = msg;
      onNotify(msg, 'error');
    } finally {
      savingEdit = false;
    }
  }

  async function quickExtend(entry: StudioLicenseViewDto, preset: ExpiryPreset) {
    busyId = entry.id;
    try {
      const nextExpiry = computePresetExpiry(preset, '', entry.expires_at);
      const next = await updateStudioLicense({
        id: entry.id,
        expires_at: nextExpiry,
      });
      onStateChange(next);
      const desc = preset === 'lifetime' ? 'Lifetime' : formatUnixDate(nextExpiry);
      toast.success(`Extended "${entry.label}" to ${desc}.`);
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      busyId = null;
    }
  }

  async function toggleSuspend(entry: StudioLicenseViewDto) {
    const targetStatus: LicenseStatus = entry.status === 'suspended' ? 'active' : 'suspended';
    busyId = entry.id;
    try {
      const next = await updateStudioLicense({
        id: entry.id,
        status: targetStatus,
      });
      onStateChange(next);
      toast.success(
        targetStatus === 'suspended'
          ? `Suspended "${entry.label}".`
          : `Reactivated "${entry.label}".`
      );
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      busyId = null;
    }
  }

  async function handleRevoke(entry: StudioLicenseViewDto) {
    const ok = await confirmAction({
      title: `Revoke "${entry.label}"?`,
      message:
        'Revoking marks this Studio license as permanently denied once signed and published. Clients will reject it immediately on next online check and will not fall back to offline cache.',
      confirmLabel: 'Revoke License',
      danger: true,
    });
    if (!ok) return;

    busyId = entry.id;
    try {
      const next = await updateStudioLicense({
        id: entry.id,
        status: 'revoked',
      });
      onStateChange(next);
      toast.warn(`Revoked "${entry.label}". Sign & Push in Publish & Keys to enforce live.`);
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      busyId = null;
    }
  }

  async function handleCopyKey(key: string | null, label: string, feedbackId: string) {
    if (!key) {
      toast.error('Plaintext key is not stored in the local operator vault for this entry.');
      return;
    }
    const ok = await copyToClipboard(key);
    if (ok) {
      markCopied(feedbackId);
      toast.success(`Copied Studio key for "${label}".`);
    } else {
      toast.error('Failed to write key to clipboard.');
    }
  }

  function jumpToPublishFromModal() {
    closeNewModal();
    onNavigatePublish?.();
  }

  function resetFilters() {
    searchQuery = '';
    statusFilter = 'all';
  }

  function statusLedClass(entry: StudioLicenseViewDto): string {
    if (entry.status === 'revoked') return 'led led-danger';
    if (entry.status === 'suspended' || isExpired(entry.expires_at)) return 'led led-warn';
    return 'led led-ok';
  }

  function statusBadgeClass(entry: StudioLicenseViewDto): string {
    if (entry.status === 'revoked') return 'badge badge-danger';
    if (entry.status === 'suspended' || isExpired(entry.expires_at)) return 'badge badge-warn';
    return 'badge badge-ok';
  }

  function statusBadgeLabel(entry: StudioLicenseViewDto): string {
    if (entry.status === 'active' && isExpired(entry.expires_at)) return 'Expired';
    if (entry.status === 'active') return 'Active';
    if (entry.status === 'suspended') return 'Suspended';
    return 'Revoked';
  }
</script>

<div class="stack-lg">
  <!-- Persistent Post-Issue Key Handoff Card (shown after closing modal so operator retains 1-click copy) -->
  {#if handoffEntry && !showNewModal}
    <section class="key-reveal" aria-label="Recently issued Studio license key">
      <div class="section-bar">
        <div class="row">
          <span class="led led-ok" aria-hidden="true"></span>
          <span class="eyebrow text-ok">Latest Issued Key Handoff</span>
          <span class="badge badge-accent">{handoffEntry.tier}</span>
          <span class="text-small text-primary" style="font-weight: 600;">{handoffEntry.label}</span>
        </div>
        <button
          type="button"
          class="btn-icon"
          aria-label="Dismiss key handoff banner"
          onclick={() => (handoffBannerId = null)}
        >
          <Icon name="close" size={14} />
        </button>
      </div>

      <div class="section-bar handoff-key-row">
        <div class="key-reveal-value mono">{handoffEntry.plaintext_key ?? 'Unavailable'}</div>
        <div class="actions">
          <button
            class="btn btn-info btn-sm"
            type="button"
            disabled={!handoffEntry.plaintext_key}
            onclick={() =>
              void handleCopyKey(
                handoffEntry.plaintext_key,
                handoffEntry.label,
                `banner-${handoffEntry.id}`
              )}
          >
            <Icon name={copiedKeyId === `banner-${handoffEntry.id}` ? 'check' : 'copy'} size={13} />
            {copiedKeyId === `banner-${handoffEntry.id}` ? 'Copied Key' : 'Copy Key'}
          </button>
          {#if onNavigatePublish}
            <button class="btn btn-sm btn-warn" type="button" onclick={onNavigatePublish}>
              <Icon name="publish" size={13} />
              Publish &amp; Keys
              <Icon name="arrow-right" size={13} />
            </button>
          {/if}
        </div>
      </div>

      <div class="section-bar text-caption text-secondary">
        <span>
          HWID: <span class="mono text-primary">{handoffEntry.masked_hwid ?? shortHash(handoffEntry.hwid_hash, 8, 6)}</span>
          · Expiry: <span class="mono text-primary">{formatUnixDate(handoffEntry.expires_at)}</span>
        </span>
        <span class="text-warn">
          Staged locally — open <strong>Publish &amp; Keys</strong> to Sign &amp; Push to GitHub Pages.
        </span>
      </div>
    </section>
  {/if}

  <!-- Main Studio Registry Precision Grid -->
  <section class="card card-accent stack">
    <div class="card-header studio-toolbar-top">
      <div class="row">
        <span class="card-title">Registry Entries</span>
        <span class="badge mono" title={studioEndpointUrl()}>v1/studio/licenses.json</span>
        <span class="badge badge-accent mono">rev {appState.studio_revision}</span>
        <span class="text-caption text-muted mono">
          Offline Grace: {appState.studio_offline_grace_hours}h
        </span>
      </div>

      <button class="btn btn-accent" type="button" onclick={openNewModal}>
        <Icon name="plus" size={14} />
        Issue New License
      </button>
    </div>

    <!-- Filter Pills + Instant Search -->
    <div class="section-bar studio-filter-row">
      <div class="filter-bar" role="group" aria-label="Filter Studio licenses by status">
        <button
          type="button"
          class="filter-pill"
          class:active={statusFilter === 'all'}
          aria-pressed={statusFilter === 'all'}
          onclick={() => (statusFilter = 'all')}
        >
          <span>All</span>
          <span class="filter-pill-count">{totalCount}</span>
        </button>

        <button
          type="button"
          class="filter-pill"
          class:active={statusFilter === 'active'}
          aria-pressed={statusFilter === 'active'}
          onclick={() => (statusFilter = 'active')}
        >
          <span class="led led-ok" aria-hidden="true"></span>
          <span>Active</span>
          <span class="filter-pill-count">{activeCount}</span>
        </button>

        <button
          type="button"
          class="filter-pill"
          class:active={statusFilter === 'expiring'}
          aria-pressed={statusFilter === 'expiring'}
          onclick={() => (statusFilter = 'expiring')}
        >
          <span class="led led-warn" aria-hidden="true"></span>
          <span>Expiring &le;14d</span>
          <span class="filter-pill-count">{expiringCount}</span>
        </button>

        <button
          type="button"
          class="filter-pill"
          class:active={statusFilter === 'inactive'}
          aria-pressed={statusFilter === 'inactive'}
          onclick={() => (statusFilter = 'inactive')}
        >
          <span class="led led-danger" aria-hidden="true"></span>
          <span>Revoked / Suspended</span>
          <span class="filter-pill-count">{inactiveCount}</span>
        </button>
      </div>

      <search class="studio-search">
        <div class="search-wrap">
          <Icon name="search" size={14} class="search-icon" />
          <input
            id="studio-search"
            class="input"
            type="search"
            aria-label="Search Studio licenses by label, tier, ID, or notes"
            placeholder="Search label, tier, ID, HWID, or notes…"
            autocomplete="off"
            spellcheck={false}
            bind:value={searchQuery}
          />
        </div>
      </search>
    </div>

    <!-- High-Density Tabular Inspector -->
    <div
      class="table-wrap studio-table-wrap"
      role="region"
      aria-label="Studio license registry table"
    >
      <table>
        <caption class="sr-only">Issued SynaptixStudio licenses</caption>
        <thead>
          <tr>
            <th scope="col">Label &amp; ID</th>
            <th scope="col">Status</th>
            <th scope="col">Tier</th>
            <th scope="col">Expiry</th>
            <th scope="col">Features</th>
            <th scope="col">HWID &amp; Vault</th>
            <th scope="col" class="col-actions">Actions</th>
          </tr>
        </thead>
        <tbody>
          {#if filteredEntries.length === 0}
            <tr>
              <td colspan="7" class="empty-state">
                <div class="empty-inner">
                  {#if appState.studio_entries.length === 0}
                    <Icon name="key" size={22} />
                    <p class="text-primary" style="font-weight: 600;">No Studio licenses issued yet</p>
                    <p class="text-caption text-muted">
                      Issue your first signed Ed25519 Studio key to bind a buyer HWID and stage
                      <span class="mono">v1/studio/licenses.json</span>.
                    </p>
                    <button class="btn btn-sm btn-accent" type="button" onclick={openNewModal}>
                      <Icon name="plus" size={13} />
                      Issue First License
                    </button>
                  {:else}
                    <Icon name="filter" size={20} />
                    <p class="text-primary" style="font-weight: 600;">No matching Studio licenses</p>
                    <p class="text-caption text-muted">
                      Adjust your status filter or search query to view all {totalCount} license(s).
                    </p>
                    {#if hasActiveFilters}
                      <button class="btn btn-sm" type="button" onclick={resetFilters}>
                        <Icon name="rotate-ccw" size={12} />
                        Reset Filters
                      </button>
                    {/if}
                  {/if}
                </div>
              </td>
            </tr>
          {:else}
            {#each filteredEntries as entry (entry.id)}
              {@const expired = isExpired(entry.expires_at)}
              {@const expiringSoon = entry.status === 'active' && isExpiringSoon(entry.expires_at, 14)}
              <tr>
                <td>
                  <div class="entry-label">{entry.label}</div>
                  <div class="mono text-caption text-muted">{entry.id}</div>
                  {#if entry.notes}
                    <div class="entry-notes text-caption text-secondary" title={entry.notes}>
                      {entry.notes}
                    </div>
                  {/if}
                </td>

                <td>
                  <span class={statusBadgeClass(entry)}>
                    <span class={statusLedClass(entry)} aria-hidden="true"></span>
                    {statusBadgeLabel(entry)}
                  </span>
                </td>

                <td>
                  <span class="badge badge-accent">{entry.tier}</span>
                </td>

                <td>
                  {#if entry.expires_at === 0}
                    <div class="mono text-muted">Lifetime</div>
                    <div class="text-caption text-muted">No expiry</div>
                  {:else}
                    <div class="mono">{formatUnixDate(entry.expires_at)}</div>
                    <div class="expiry-sub">
                      {#if expired}
                        <span class="badge badge-danger">{formatCountdown(entry.expires_at)}</span>
                      {:else if expiringSoon}
                        <span class="badge badge-warn">{formatCountdown(entry.expires_at)}</span>
                      {:else}
                        <span class="text-caption text-muted mono">
                          {formatCountdown(entry.expires_at)}
                        </span>
                      {/if}
                    </div>
                  {/if}
                </td>

                <td>
                  {#if entry.features.length > 0}
                    <div class="chip-list">
                      {#each entry.features as feat (feat)}
                        <span class="chip mono">{feat}</span>
                      {/each}
                    </div>
                  {:else}
                    <span class="text-muted text-caption">None</span>
                  {/if}
                </td>

                <td>
                  <div class="mono text-small">
                    {entry.masked_hwid ?? shortHash(entry.hwid_hash, 8, 6)}
                  </div>
                  <div class="vault-sub">
                    {#if entry.plaintext_key}
                      <span
                        class="badge badge-info"
                        title="Plaintext key stored strictly in local operator vault"
                      >
                        <Icon name="lock" size={11} />
                        Vault Key
                      </span>
                    {:else}
                      <span
                        class="badge"
                        title="Loaded from repository JSON without a matching local vault record"
                      >
                        Hash Only
                      </span>
                    {/if}
                  </div>
                </td>

                <td class="col-actions">
                  <div class="actions row-actions">
                    <button
                      class="btn btn-sm btn-info"
                      type="button"
                      disabled={!entry.plaintext_key || busyId === entry.id}
                      aria-label={`Copy key for ${entry.label}`}
                      title={entry.plaintext_key
                        ? 'Copy plaintext key from local vault'
                        : 'Key not found in local vault'}
                      onclick={() => void handleCopyKey(entry.plaintext_key, entry.label, entry.id)}
                    >
                      <Icon name={copiedKeyId === entry.id ? 'check' : 'copy'} size={13} />
                      {copiedKeyId === entry.id ? 'Copied' : 'Copy Key'}
                    </button>

                    <button
                      class="btn btn-sm"
                      type="button"
                      disabled={busyId === entry.id}
                      aria-label={`Extend / Edit ${entry.label}`}
                      title="Extend expiry, rebind HWID, or edit notes"
                      onclick={() => openEditModal(entry)}
                    >
                      <Icon name="clock" size={13} />
                      Extend / Edit
                    </button>

                    {#if entry.status !== 'revoked'}
                      <button
                        class={`btn btn-sm ${entry.status === 'suspended' ? 'btn-ok' : 'btn-warn'}`}
                        type="button"
                        disabled={busyId === entry.id}
                        aria-label={`${entry.status === 'suspended' ? 'Reactivate' : 'Suspend'} ${entry.label}`}
                        onclick={() => void toggleSuspend(entry)}
                      >
                        <Icon name={entry.status === 'suspended' ? 'play' : 'pause'} size={13} />
                        {entry.status === 'suspended' ? 'Reactivate' : 'Suspend'}
                      </button>
                      <button
                        class="btn btn-sm btn-danger"
                        type="button"
                        disabled={busyId === entry.id}
                        aria-label={`Revoke ${entry.label}`}
                        onclick={() => void handleRevoke(entry)}
                      >
                        <Icon name="ban" size={13} />
                        Revoke
                      </button>
                    {:else}
                      <button
                        class="btn btn-sm btn-ok"
                        type="button"
                        disabled={busyId === entry.id}
                        aria-label={`Restore ${entry.label}`}
                        onclick={() => void toggleSuspend(entry)}
                      >
                        <Icon name="play" size={13} />
                        Restore
                      </button>
                    {/if}
                  </div>
                </td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    </div>
  </section>
</div>

<!-- Issue New Studio License Modal + Dedicated Post-Issue Key Handoff Card -->
{#if showNewModal}
  <dialog
    bind:this={newDialog}
    class="modal modal-wide"
    aria-labelledby="new-studio-modal-title"
    oncancel={(e) => {
      e.preventDefault();
      closeNewModal();
    }}
    onpointerdown={(e) => {
      newPointerOutside = isPointerOutsideDialog(e, newDialog);
    }}
    onpointerup={(e) => {
      if (newPointerOutside && isPointerOutsideDialog(e, newDialog)) {
        closeNewModal();
      }
      newPointerOutside = false;
    }}
  >
    <div class="modal-inner">
      {#if createdEntry}
        <header class="modal-header">
          <div>
            <p class="eyebrow text-ok">License Issued &amp; Staged Locally</p>
            <h1 id="new-studio-modal-title" class="modal-heading">{createdEntry.label}</h1>
          </div>
          <button
            type="button"
            class="btn-icon"
            aria-label="Close modal"
            onclick={closeNewModal}
          >
            <Icon name="close" size={15} />
          </button>
        </header>

        <!-- Dedicated Post-Issue Key Handoff Card -->
        <div class="key-reveal">
          <div class="section-bar">
            <span class="eyebrow">Generated Studio License Key</span>
            <span class="badge badge-ok">
              <Icon name="lock" size={11} />
              Saved to Local Vault
            </span>
          </div>

          <div class="section-bar handoff-key-row">
            <div class="key-reveal-value mono" data-testid="issued-studio-key">
              {createdEntry.plaintext_key ?? 'Unavailable'}
            </div>
            <button
              class="btn btn-accent"
              type="button"
              disabled={!createdEntry.plaintext_key}
              onclick={() =>
                void handleCopyKey(
                  createdEntry?.plaintext_key ?? null,
                  createdEntry?.label ?? '',
                  `modal-${createdEntry?.id ?? ''}`
                )}
            >
              <Icon
                name={copiedKeyId === `modal-${createdEntry.id}` ? 'check' : 'copy'}
                size={14}
              />
              {copiedKeyId === `modal-${createdEntry.id}` ? 'Copied!' : 'Copy Key'}
            </button>
          </div>

          <p class="text-caption text-secondary">
            Plaintext key &amp; HWID are stored strictly in local vault
            (<span class="mono">{appState.config.vault_path}</span>). Only salted SHA-256 hashes
            are staged into <span class="mono">v1/studio/licenses.json</span>.
          </p>
        </div>

        <div class="inset-box stack-tight text-small">
          <div class="section-bar">
            <span class="text-muted">Entry ID</span>
            <span class="mono text-primary">{createdEntry.id}</span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Tier &amp; Expiration</span>
            <span class="mono text-primary">
              {createdEntry.tier} · {formatUnixDate(createdEntry.expires_at)} ({formatCountdown(createdEntry.expires_at)})
            </span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Masked Buyer HWID</span>
            <span class="mono text-primary">
              {createdEntry.masked_hwid ?? shortHash(createdEntry.hwid_hash, 10, 6)}
            </span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Salted Key Hash (SHA-256)</span>
            <span class="mono text-caption text-secondary">
              {shortHash(createdEntry.key_hash, 14, 10)}
            </span>
          </div>
        </div>

        <div class="inline-alert inline-alert-warn" role="status">
          <div class="inline-alert-body">
            <Icon name="alert" size={15} />
            <span>
              Staged locally — open <strong>Publish &amp; Keys</strong> to Sign &amp; Push to
              GitHub Pages before the buyer activates SynaptixStudio.
            </span>
          </div>
          {#if onNavigatePublish}
            <button class="btn btn-sm btn-warn" type="button" onclick={jumpToPublishFromModal}>
              <Icon name="publish" size={13} />
              Open Publish &amp; Keys
              <Icon name="arrow-right" size={13} />
            </button>
          {/if}
        </div>

        <div class="modal-actions">
          <button class="btn" type="button" onclick={openNewModal}>
            <Icon name="plus" size={13} />
            Issue Another
          </button>
          <button class="btn" type="button" onclick={closeNewModal}>Done</button>
        </div>
      {:else}
        <header class="modal-header">
          <div>
            <p class="eyebrow">Synaptix Studio Registry</p>
            <h1 id="new-studio-modal-title" class="modal-heading">Issue New Studio License</h1>
          </div>
          <button
            type="button"
            class="btn-icon"
            aria-label="Close modal"
            disabled={creating}
            onclick={closeNewModal}
          >
            <Icon name="close" size={15} />
          </button>
        </header>

        {#if newFormError}
          <div class="inline-alert inline-alert-danger" role="alert">
            <div class="inline-alert-body">
              <Icon name="x-circle" size={15} />
              <span>{newFormError}</span>
            </div>
          </div>
        {/if}

        <form class="stack" onsubmit={(e) => void submitNewLicense(e)}>
          <div class="split-2">
            <div class="field">
              <label for="new-label">Buyer / Operator Label</label>
              <input
                bind:this={newLabelInput}
                id="new-label"
                name="label"
                class="input"
                placeholder="e.g., AlphaDev Studio"
                bind:value={newLabel}
                oninput={() => (newFormError = null)}
                required
              />
            </div>

            <div class="field">
              <label for="new-tier">License Tier</label>
              <div class="row-nowrap">
                <select id="new-tier" name="tier" class="select" bind:value={newTierChoice}>
                  {#each TIER_PRESETS as t (t)}
                    <option value={t}>{t}</option>
                  {/each}
                  <option value="__custom__">Custom tier…</option>
                </select>
                {#if newTierChoice === '__custom__'}
                  <input
                    id="new-custom-tier"
                    name="custom_tier"
                    aria-label="Custom license tier"
                    class="input mono"
                    placeholder="custom-tier"
                    autocomplete="off"
                    spellcheck={false}
                    bind:value={newCustomTier}
                    required
                  />
                {/if}
              </div>
            </div>
          </div>

          <div class="field">
            <label for="new-hwid">Buyer Machine HWID</label>
            <input
              id="new-hwid"
              name="hwid"
              class="input mono"
              placeholder="Paste canonical Win32_BaseBoard / MachineGuid HWID"
              aria-describedby="new-hwid-hint"
              bind:value={newHwid}
              oninput={() => (newFormError = null)}
              autocomplete="off"
              spellcheck={false}
              required
            />
            <span id="new-hwid-hint" class="field-hint">
              Normalized to uppercase and salted with SHA-256 before staging. Plaintext stays
              strictly in your local vault.
            </span>
          </div>

          <div class="field">
            <span class="field-label">Expiration Schedule</span>
            <div class="row">
              {#each [
                ['30d', '30 Days'],
                ['90d', '90 Days'],
                ['1y', '1 Year'],
                ['lifetime', 'Lifetime'],
                ['custom', 'Custom Date'],
              ] as const as [val, text] (val)}
                <button
                  type="button"
                  class="quick-chip"
                  class:active={newExpiryPreset === val}
                  aria-pressed={newExpiryPreset === val}
                  onclick={() => (newExpiryPreset = val)}
                >
                  {text}
                </button>
              {/each}
            </div>
            {#if newExpiryPreset === 'custom'}
              <input
                aria-label="Custom expiration date"
                class="input mono"
                style="max-width: 220px; margin-top: 6px;"
                type="date"
                bind:value={newCustomDate}
                required
              />
            {/if}
          </div>

          <div class="field">
            <span class="field-label">Enabled Features</span>
            <div class="chip-list">
              {#each FEATURE_PRESETS as preset (preset)}
                {@const active = newFeatures.includes(preset)}
                <button
                  type="button"
                  class="quick-chip"
                  class:active
                  aria-pressed={active}
                  onclick={() => toggleNewFeature(preset)}
                >
                  <Icon name={active ? 'check' : 'plus'} size={11} />
                  {preset}
                </button>
              {/each}
            </div>
            <div class="row-nowrap" style="margin-top: 4px;">
              <input
                aria-label="Add custom feature tag"
                class="input mono"
                placeholder="Add custom feature tag…"
                autocomplete="off"
                spellcheck={false}
                bind:value={newFeatureInput}
                onkeydown={(e) => {
                  if (e.key === 'Enter' && !e.isComposing) {
                    e.preventDefault();
                    addNewFeature();
                  }
                }}
              />
              <button class="btn btn-sm" type="button" onclick={() => addNewFeature()}>Add</button>
            </div>
            {#if newFeatures.length > 0}
              <div class="chip-list" style="margin-top: 4px;">
                {#each newFeatures as tag (tag)}
                  <span class="chip chip-accent mono">
                    {tag}
                    <button
                      type="button"
                      class="chip-remove"
                      aria-label={`Remove feature ${tag}`}
                      onclick={() => removeNewFeature(tag)}
                    >
                      ×
                    </button>
                  </span>
                {/each}
              </div>
            {/if}
          </div>

          <div class="field">
            <label for="new-notes">Operator Notes (Local Vault Only)</label>
            <textarea
              id="new-notes"
              name="notes"
              class="textarea"
              placeholder="Order reference, Discord handle, or internal notes (never published to GitHub)"
              bind:value={newNotes}
            ></textarea>
          </div>

          <div class="modal-actions">
            <button class="btn" type="button" onclick={closeNewModal} disabled={creating}>
              Cancel
            </button>
            <button class="btn btn-accent" type="submit" disabled={creating}>
              <Icon name="key" size={14} />
              {creating ? 'Generating…' : 'Generate & Stage Key'}
            </button>
          </div>
        </form>
      {/if}
    </div>
  </dialog>
{/if}

<!-- Extend / Edit Studio License Modal -->
{#if editingEntry}
  <dialog
    bind:this={editDialog}
    class="modal modal-wide"
    aria-labelledby="edit-studio-modal-title"
    oncancel={(e) => {
      e.preventDefault();
      closeEditModal();
    }}
    onpointerdown={(e) => {
      editPointerOutside = isPointerOutsideDialog(e, editDialog);
    }}
    onpointerup={(e) => {
      if (editPointerOutside && isPointerOutsideDialog(e, editDialog)) {
        closeEditModal();
      }
      editPointerOutside = false;
    }}
  >
    <div class="modal-inner">
      <header class="modal-header">
        <div>
          <p class="eyebrow">Modify Studio License · <span class="mono">{editingEntry.id}</span></p>
          <h1 id="edit-studio-modal-title" class="modal-heading">{editingEntry.label}</h1>
        </div>
        <button
          type="button"
          class="btn-icon"
          aria-label="Close modal"
          disabled={savingEdit}
          onclick={closeEditModal}
        >
          <Icon name="close" size={15} />
        </button>
      </header>

      <div class="inset-box stack-tight">
        <div class="section-bar">
          <span class="eyebrow">1-Click Quick Extend</span>
          <span class="text-caption text-muted mono">
            Current: {formatUnixDate(editingEntry.expires_at)} ({expiryCountdown(editingEntry.expires_at)})
          </span>
        </div>
        <div class="row">
          <button
            class="btn btn-sm btn-ok"
            type="button"
            disabled={savingEdit}
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, '30d').then(closeEditModal);
            }}
          >
            +30 Days
          </button>
          <button
            class="btn btn-sm btn-ok"
            type="button"
            disabled={savingEdit}
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, '90d').then(closeEditModal);
            }}
          >
            +90 Days
          </button>
          <button
            class="btn btn-sm btn-ok"
            type="button"
            disabled={savingEdit}
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, '1y').then(closeEditModal);
            }}
          >
            +1 Year
          </button>
          <button
            class="btn btn-sm btn-info"
            type="button"
            disabled={savingEdit}
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, 'lifetime').then(closeEditModal);
            }}
          >
            Set Lifetime
          </button>
        </div>
      </div>

      {#if editFormError}
        <div class="inline-alert inline-alert-danger" role="alert">
          <div class="inline-alert-body">
            <Icon name="x-circle" size={15} />
            <span>{editFormError}</span>
          </div>
        </div>
      {/if}

      <form class="stack" onsubmit={(e) => void submitEditLicense(e)}>
        <div class="split-2">
          <div class="field">
            <label for="edit-label">Label</label>
            <input
              bind:this={editLabelInput}
              id="edit-label"
              name="label"
              class="input"
              bind:value={editLabel}
              required
            />
          </div>
          <div class="field">
            <label for="edit-tier">Tier</label>
            <input id="edit-tier" name="tier" class="input mono" bind:value={editTier} required />
          </div>
        </div>

        <div class="field">
          <span class="field-label">Custom Expiry Override</span>
          <div class="row">
            <button
              type="button"
              class="quick-chip"
              class:active={editExpiryPreset === 'lifetime'}
              aria-pressed={editExpiryPreset === 'lifetime'}
              onclick={() => (editExpiryPreset = 'lifetime')}
            >
              Lifetime
            </button>
            <button
              type="button"
              class="quick-chip"
              class:active={editExpiryPreset === 'custom'}
              aria-pressed={editExpiryPreset === 'custom'}
              onclick={() => (editExpiryPreset = 'custom')}
            >
              Specific Date
            </button>
            {#if editExpiryPreset === 'custom'}
              <input
                aria-label="Custom expiration date"
                class="input mono"
                style="max-width: 210px;"
                type="date"
                bind:value={editCustomDate}
              />
            {/if}
          </div>
        </div>

        <div class="field">
          <label for="edit-hwid">Rebind Machine HWID (Optional)</label>
          <input
            id="edit-hwid"
            name="rebind_hwid"
            class="input mono"
            aria-describedby="edit-hwid-hint"
            placeholder="Leave blank to keep existing HWID binding"
            bind:value={editRebindHwid}
            autocomplete="off"
            spellcheck={false}
          />
          <span id="edit-hwid-hint" class="field-hint">
            Current HWID:
            <span class="mono">
              {editingEntry.masked_hwid ?? shortHash(editingEntry.hwid_hash, 10, 8)}
            </span>
          </span>
        </div>

        <div class="field">
          <span class="field-label">Features</span>
          <div class="row-nowrap">
            <input
              aria-label="Add feature tag"
              class="input mono"
              placeholder="Add feature tag…"
              autocomplete="off"
              spellcheck={false}
              bind:value={editFeatureInput}
              onkeydown={(e) => {
                if (e.key === 'Enter' && !e.isComposing) {
                  e.preventDefault();
                  addEditFeature();
                }
              }}
            />
            <button class="btn btn-sm" type="button" onclick={() => addEditFeature()}>Add</button>
          </div>
          {#if editFeatures.length > 0}
            <div class="chip-list" style="margin-top: 4px;">
              {#each editFeatures as tag (tag)}
                <span class="chip chip-accent mono">
                  {tag}
                  <button
                    type="button"
                    class="chip-remove"
                    aria-label={`Remove feature ${tag}`}
                    onclick={() => removeEditFeature(tag)}
                  >
                    ×
                  </button>
                </span>
              {/each}
            </div>
          {/if}
        </div>

        <div class="field">
          <label for="edit-notes">Operator Notes (Local Vault Only)</label>
          <textarea id="edit-notes" name="notes" class="textarea" bind:value={editNotes}></textarea>
        </div>

        <div class="modal-actions">
          <button class="btn" type="button" onclick={closeEditModal} disabled={savingEdit}>
            Cancel
          </button>
          <button class="btn btn-accent" type="submit" disabled={savingEdit}>
            <Icon name="check" size={14} />
            {savingEdit ? 'Saving…' : 'Save Changes'}
          </button>
        </div>
      </form>
    </div>
  </dialog>
{/if}

<style>
  .sr-only {
    position: absolute;
    clip-path: inset(50%);
    overflow: hidden;
    width: 1px;
    height: 1px;
    margin: -1px;
    padding: 0;
    border: 0;
    white-space: nowrap;
  }

  .studio-toolbar-top {
    flex-wrap: wrap;
  }

  .studio-filter-row {
    gap: 10px;
  }

  .studio-search {
    flex: 1;
    min-width: 230px;
    max-width: 360px;
  }

  .studio-table-wrap {
    max-height: calc(100vh - 310px);
    min-height: 200px;
  }

  .entry-label {
    font-weight: 600;
    color: var(--text-primary);
  }

  .entry-notes {
    max-width: 230px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    margin-top: 2px;
  }

  .expiry-sub,
  .vault-sub {
    margin-top: 4px;
  }

  .col-actions {
    text-align: right;
    white-space: nowrap;
  }

  .row-actions {
    justify-content: flex-end;
    gap: 5px;
    flex-wrap: nowrap;
  }

  .handoff-key-row {
    gap: 12px;
  }

  .empty-inner {
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 8px;
    padding: 14px 8px;
    color: var(--text-muted);
  }
</style>
