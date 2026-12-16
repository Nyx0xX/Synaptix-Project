<script lang="ts">
  import Icon from './Icon.svelte';
  import { createStudioLicense, updateStudioLicense } from '../lib/api';
  import { confirmAction } from '../lib/confirm.svelte';
  import {
    computePresetExpiry,
    copyToClipboard,
    errorText,
    expiryCountdown,
    formatUnixDate,
    isExpired,
    shortHash,
    unixToDateInput,
    type ExpiryPreset,
  } from '../lib/format';
  import type { AppStateDto, LicenseStatus, StudioLicenseViewDto } from '../lib/types';

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: 'info' | 'ok' | 'error') => void;
  }

  let { appState, onStateChange, onNotify }: Props = $props();

  const TIER_PRESETS = ['standard', 'pro', 'enterprise'] as const;
  const FEATURE_PRESETS = [
    'edf-editor',
    'bsp-viewer',
    'batch-export',
    'map-tools',
    'plugin-sdk',
  ] as const;

  let searchQuery = $state('');
  let statusFilter = $state<'all' | LicenseStatus>('all');
  let busyId = $state<string | null>(null);

  // New License Modal State
  let newDialog = $state<HTMLDialogElement>();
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

  // Edit / Extend Modal State
  let editDialog = $state<HTMLDialogElement>();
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

  const filteredEntries = $derived.by(() => {
    const q = searchQuery.trim().toLowerCase();
    return appState.studio_entries.filter((entry) => {
      if (statusFilter !== 'all' && entry.status !== statusFilter) return false;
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

  const activeCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'active' && !isExpired(e.expires_at)).length
  );
  const suspendedCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'suspended').length
  );
  const revokedCount = $derived(
    appState.studio_entries.filter((e) => e.status === 'revoked').length
  );

  $effect(() => {
    if (showNewModal && newDialog && !newDialog.open) {
      newDialog.showModal();
    }
  });

  $effect(() => {
    if (editingEntry && editDialog && !editDialog.open) {
      editDialog.showModal();
    }
  });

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
    showNewModal = true;
  }

  function closeNewModal() {
    newDialog?.close();
    showNewModal = false;
    createdEntry = null;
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
    const label = newLabel.trim();
    const hwid = newHwid.trim();
    const tier = newTierChoice === '__custom__' ? newCustomTier.trim() : newTierChoice;
    if (!label) {
      onNotify('Enter a license label (e.g., buyer name or studio handle).', 'error');
      return;
    }
    if (!hwid) {
      onNotify('Paste the buyer HWID before generating a license.', 'error');
      return;
    }
    if (!tier) {
      onNotify('Enter a license tier.', 'error');
      return;
    }
    const expires_at = computePresetExpiry(newExpiryPreset, newCustomDate);
    if (newExpiryPreset === 'custom' && expires_at === 0) {
      onNotify('Choose a valid custom expiration date.', 'error');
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
      onNotify(`Studio license issued for "${label}" and staged for signing.`, 'ok');
    } catch (err) {
      onNotify(errorText(err), 'error');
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
  }

  function closeEditModal() {
    editDialog?.close();
    editingEntry = null;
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
    const expires_at = computePresetExpiry(
      editExpiryPreset,
      editCustomDate,
      editingEntry.expires_at
    );
    if (editExpiryPreset === 'custom' && expires_at === 0) {
      onNotify('Select a valid expiration date or choose Lifetime.', 'error');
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
      onNotify(`Updated license "${editLabel.trim() || editingEntry.label}".`, 'ok');
      closeEditModal();
    } catch (err) {
      onNotify(errorText(err), 'error');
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
      onNotify(`Extended "${entry.label}" to ${desc}.`, 'ok');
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
      onNotify(
        targetStatus === 'suspended'
          ? `Suspended "${entry.label}".`
          : `Reactivated "${entry.label}".`,
        'ok'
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
        'Revoking marks this Studio license as permanently denied once signed and published. Clients will reject it immediately on next online check and will not fall back to cache.',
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
      onNotify(`Revoked "${entry.label}". Publish changes to push revocation live.`, 'info');
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      busyId = null;
    }
  }

  async function handleCopyKey(key: string | null, label: string) {
    if (!key) {
      onNotify('Plaintext key is not available in the local vault for this entry.', 'error');
      return;
    }
    const ok = await copyToClipboard(key);
    onNotify(
      ok ? `Copied Studio key for "${label}" to clipboard.` : 'Failed to access clipboard.',
      ok ? 'ok' : 'error'
    );
  }

  function statusBadgeClass(entry: StudioLicenseViewDto): string {
    if (entry.status === 'revoked') return 'badge badge-danger';
    if (entry.status === 'suspended') return 'badge badge-warn';
    if (isExpired(entry.expires_at)) return 'badge badge-warn';
    return 'badge badge-ok';
  }

  function statusBadgeLabel(entry: StudioLicenseViewDto): string {
    if (entry.status === 'active' && isExpired(entry.expires_at)) return 'expired';
    return entry.status;
  }
</script>

<div class="stack-lg">
  <div class="kpi-grid">
    <div class="kpi-card">
      <div class="eyebrow">Total Studio Keys</div>
      <div class="stat-value">{appState.studio_entries.length}</div>
      <div class="text-caption text-muted">v1/studio/licenses.json</div>
    </div>
    <div class="kpi-card">
      <div class="eyebrow">Active Valid</div>
      <div class="stat-value text-ok">{activeCount}</div>
      <div class="text-caption text-muted">Unexpired &amp; permitted</div>
    </div>
    <div class="kpi-card">
      <div class="eyebrow">Suspended / Revoked</div>
      <div class="stat-value text-warn">{suspendedCount} / <span class="text-danger">{revokedCount}</span></div>
      <div class="text-caption text-muted">Blocked on next verify</div>
    </div>
    <div class="kpi-card">
      <div class="eyebrow">Registry Revision</div>
      <div class="stat-value text-accent">rev {appState.studio_revision}</div>
      <div class="text-caption text-muted">Offline grace: {appState.studio_offline_grace_hours}h</div>
    </div>
  </div>

  <section class="card stack">
    <div class="section-bar section-divider">
      <div class="row grow">
        <div style="position: relative; flex: 1; min-width: 220px; max-width: 380px;">
          <input
            class="input"
            type="search"
            placeholder="Search by label, tier, feature, HWID, or notes…"
            bind:value={searchQuery}
          />
        </div>
        <select
          class="select"
          style="width: 150px;"
          aria-label="Filter by status"
          bind:value={statusFilter}
        >
          <option value="all">All Statuses</option>
          <option value="active">Active</option>
          <option value="suspended">Suspended</option>
          <option value="revoked">Revoked</option>
        </select>
      </div>
      <button class="btn btn-accent" type="button" onclick={openNewModal}>
        <Icon name="plus" />
        New License
      </button>
    </div>

    <div class="table-wrap">
      <table>
        <thead>
          <tr>
            <th>Label &amp; ID</th>
            <th>Tier</th>
            <th>Status</th>
            <th>Expiry</th>
            <th>Features</th>
            <th>HWID &amp; Vault</th>
            <th style="text-align: right;">Quick Actions</th>
          </tr>
        </thead>
        <tbody>
          {#if filteredEntries.length === 0}
            <tr>
              <td colspan="7" class="empty-state">
                {#if appState.studio_entries.length === 0}
                  No Studio licenses issued yet. Click <strong>New License</strong> to generate a signed key.
                {:else}
                  No licenses match your current search and status filter.
                {/if}
              </td>
            </tr>
          {:else}
            {#each filteredEntries as entry (entry.id)}
              <tr>
                <td>
                  <div style="font-weight: 600;">{entry.label}</div>
                  <div class="mono text-caption text-muted">{entry.id}</div>
                  {#if entry.notes}
                    <div class="text-caption text-secondary" style="max-width: 220px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;" title={entry.notes}>
                      {entry.notes}
                    </div>
                  {/if}
                </td>
                <td>
                  <span class="badge badge-accent">{entry.tier}</span>
                </td>
                <td>
                  <span class={statusBadgeClass(entry)}>{statusBadgeLabel(entry)}</span>
                </td>
                <td>
                  <div class="mono">{formatUnixDate(entry.expires_at)}</div>
                  <div class="text-caption {isExpired(entry.expires_at) ? 'text-danger' : 'text-muted'}">
                    {expiryCountdown(entry.expires_at)}
                  </div>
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
                  <div style="margin-top: 3px;">
                    {#if entry.plaintext_key}
                      <span class="badge badge-info" title="Plaintext key stored strictly in local operator vault">
                        <Icon name="lock" size={11} /> Vault Key
                      </span>
                    {:else}
                      <span class="badge" title="Loaded from repository JSON without a matching local vault record">
                        Hash Only
                      </span>
                    {/if}
                  </div>
                </td>
                <td style="text-align: right; white-space: nowrap;">
                  <div class="actions" style="justify-content: flex-end; gap: 5px;">
                    <button
                      class="btn btn-sm btn-info"
                      type="button"
                      disabled={!entry.plaintext_key || busyId === entry.id}
                      title={entry.plaintext_key ? 'Copy plaintext key from local vault' : 'Key not found in local vault'}
                      onclick={() => void handleCopyKey(entry.plaintext_key, entry.label)}
                    >
                      <Icon name="copy" size={13} />
                      Key
                    </button>
                    <button
                      class="btn btn-sm"
                      type="button"
                      disabled={busyId === entry.id}
                      title="Extend expiry or edit details"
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
                        onclick={() => void toggleSuspend(entry)}
                      >
                        <Icon name={entry.status === 'suspended' ? 'play' : 'pause'} size={13} />
                        {entry.status === 'suspended' ? 'Reactivate' : 'Suspend'}
                      </button>
                      <button
                        class="btn btn-sm btn-danger"
                        type="button"
                        disabled={busyId === entry.id}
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

<!-- New Studio License Modal -->
{#if showNewModal}
  <dialog
    bind:this={newDialog}
    class="modal modal-wide"
    oncancel={(e) => {
      e.preventDefault();
      closeNewModal();
    }}
    onclick={(e) => {
      if (e.target === e.currentTarget) closeNewModal();
    }}
  >
    <div class="modal-inner">
      {#if createdEntry}
        <header>
          <p class="eyebrow text-ok">License Issued &amp; Staged</p>
          <h2 class="modal-heading">{createdEntry.label}</h2>
        </header>

        <div class="key-reveal">
          <div class="eyebrow">Generated Studio License Key</div>
          <div class="row section-bar">
            <div class="key-reveal-value">{createdEntry.plaintext_key ?? 'Unavailable'}</div>
            <button
              class="btn btn-accent"
              type="button"
              onclick={() => void handleCopyKey(createdEntry?.plaintext_key ?? null, createdEntry?.label ?? '')}
            >
              <Icon name="copy" />
              Copy Key
            </button>
          </div>
          <p class="text-caption text-secondary">
            Stored strictly in your local vault (<span class="mono">{appState.config.vault_path}</span>).
            Only salted SHA-256 hashes are staged in <span class="mono">v1/studio/licenses.json</span>.
          </p>
        </div>

        <div class="inset-box stack-tight text-small">
          <div class="section-bar">
            <span class="text-muted">Entry ID</span>
            <span class="mono">{createdEntry.id}</span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Tier / Expiry</span>
            <span class="mono">{createdEntry.tier} · {formatUnixDate(createdEntry.expires_at)}</span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Masked HWID</span>
            <span class="mono">{createdEntry.masked_hwid ?? '—'}</span>
          </div>
          <div class="section-bar">
            <span class="text-muted">Key Hash (Salted SHA-256)</span>
            <span class="mono text-caption">{shortHash(createdEntry.key_hash, 14, 10)}</span>
          </div>
        </div>

        <div class="modal-actions">
          <button class="btn" type="button" onclick={openNewModal}>Issue Another</button>
          <button class="btn btn-accent" type="button" onclick={closeNewModal}>Done</button>
        </div>
      {:else}
        <header>
          <p class="eyebrow">Synaptix Studio Registry</p>
          <h2 class="modal-heading">Issue New Studio License</h2>
        </header>

        <form class="stack" onsubmit={(e) => void submitNewLicense(e)}>
          <div class="split-2">
            <div class="field">
              <label for="new-label">Buyer / Operator Label</label>
              <input
                id="new-label"
                class="input"
                placeholder="e.g., AlphaDev Studio"
                bind:value={newLabel}
                required
              />
            </div>

            <div class="field">
              <label for="new-tier">License Tier</label>
              <div class="row" style="flex-wrap: nowrap;">
                <select id="new-tier" class="select" bind:value={newTierChoice}>
                  {#each TIER_PRESETS as t (t)}
                    <option value={t}>{t}</option>
                  {/each}
                  <option value="__custom__">Custom tier…</option>
                </select>
                {#if newTierChoice === '__custom__'}
                  <input
                    class="input"
                    placeholder="custom-tier"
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
              class="input mono"
              placeholder="Paste canonical Win32_BaseBoard / MachineGuid HWID"
              bind:value={newHwid}
              autocomplete="off"
              spellcheck={false}
              required
            />
            <span class="field-hint">
              Normalized to uppercase and salted with SHA-256 before staging. Plaintext stays strictly in local vault.
            </span>
          </div>

          <div class="field">
            <span class="field-label">Expiration</span>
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
                  class={`btn btn-sm ${newExpiryPreset === val ? 'btn-accent' : ''}`}
                  onclick={() => (newExpiryPreset = val)}
                >
                  {text}
                </button>
              {/each}
            </div>
            {#if newExpiryPreset === 'custom'}
              <input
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
                {#if !newFeatures.includes(preset)}
                  <button
                    type="button"
                    class="btn btn-sm"
                    onclick={() => addNewFeature(preset)}
                  >
                    + {preset}
                  </button>
                {/if}
              {/each}
            </div>
            <div class="row" style="margin-top: 4px; flex-wrap: nowrap;">
              <input
                class="input mono"
                placeholder="Add custom feature tag…"
                bind:value={newFeatureInput}
                onkeydown={(e) => {
                  if (e.key === 'Enter') {
                    e.preventDefault();
                    addNewFeature();
                  }
                }}
              />
              <button class="btn" type="button" onclick={() => addNewFeature()}>Add</button>
            </div>
            {#if newFeatures.length > 0}
              <div class="chip-list" style="margin-top: 4px;">
                {#each newFeatures as tag (tag)}
                  <span class="chip mono">
                    {tag}
                    <button
                      type="button"
                      class="chip-remove"
                      aria-label={`Remove ${tag}`}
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
              <Icon name="key" />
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
    oncancel={(e) => {
      e.preventDefault();
      closeEditModal();
    }}
    onclick={(e) => {
      if (e.target === e.currentTarget) closeEditModal();
    }}
  >
    <div class="modal-inner">
      <header>
        <p class="eyebrow">Modify Studio License · {editingEntry.id}</p>
        <h2 class="modal-heading">{editingEntry.label}</h2>
      </header>

      <div class="inset-box stack-tight">
        <div class="eyebrow">1-Click Quick Extend</div>
        <div class="row">
          <button
            class="btn btn-sm btn-ok"
            type="button"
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
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, '1y').then(closeEditModal);
            }}
          >
            +1 Year
          </button>
          <button
            class="btn btn-sm btn-accent"
            type="button"
            onclick={() => {
              if (!editingEntry) return;
              void quickExtend(editingEntry, 'lifetime').then(closeEditModal);
            }}
          >
            Set Lifetime
          </button>
        </div>
        <span class="text-caption text-muted">
          Current expiry: <span class="mono">{formatUnixDate(editingEntry.expires_at)}</span> ({expiryCountdown(editingEntry.expires_at)})
        </span>
      </div>

      <form class="stack" onsubmit={(e) => void submitEditLicense(e)}>
        <div class="split-2">
          <div class="field">
            <label for="edit-label">Label</label>
            <input id="edit-label" class="input" bind:value={editLabel} required />
          </div>
          <div class="field">
            <label for="edit-tier">Tier</label>
            <input id="edit-tier" class="input" bind:value={editTier} required />
          </div>
        </div>

        <div class="field">
          <span class="field-label">Custom Expiry Override</span>
          <div class="row">
            <button
              type="button"
              class={`btn btn-sm ${editExpiryPreset === 'lifetime' ? 'btn-accent' : ''}`}
              onclick={() => (editExpiryPreset = 'lifetime')}
            >
              Lifetime
            </button>
            <button
              type="button"
              class={`btn btn-sm ${editExpiryPreset === 'custom' ? 'btn-accent' : ''}`}
              onclick={() => (editExpiryPreset = 'custom')}
            >
              Specific Date
            </button>
            {#if editExpiryPreset === 'custom'}
              <input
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
            class="input mono"
            placeholder="Leave blank to keep existing HWID binding"
            bind:value={editRebindHwid}
            autocomplete="off"
            spellcheck={false}
          />
          <span class="field-hint">
            Current HWID: <span class="mono">{editingEntry.masked_hwid ?? shortHash(editingEntry.hwid_hash, 10, 8)}</span>
          </span>
        </div>

        <div class="field">
          <span class="field-label">Features</span>
          <div class="row" style="flex-wrap: nowrap;">
            <input
              class="input mono"
              placeholder="Add feature tag…"
              bind:value={editFeatureInput}
              onkeydown={(e) => {
                if (e.key === 'Enter') {
                  e.preventDefault();
                  addEditFeature();
                }
              }}
            />
            <button class="btn" type="button" onclick={() => addEditFeature()}>Add</button>
          </div>
          <div class="chip-list" style="margin-top: 4px;">
            {#each editFeatures as tag (tag)}
              <span class="chip mono">
                {tag}
                <button
                  type="button"
                  class="chip-remove"
                  aria-label={`Remove ${tag}`}
                  onclick={() => removeEditFeature(tag)}
                >
                  ×
                </button>
              </span>
            {/each}
          </div>
        </div>

        <div class="field">
          <label for="edit-notes">Operator Notes (Local Vault Only)</label>
          <textarea id="edit-notes" class="textarea" bind:value={editNotes}></textarea>
        </div>

        <div class="modal-actions">
          <button class="btn" type="button" onclick={closeEditModal} disabled={savingEdit}>
            Cancel
          </button>
          <button class="btn btn-accent" type="submit" disabled={savingEdit}>
            {savingEdit ? 'Saving…' : 'Save Changes'}
          </button>
        </div>
      </form>
    </div>
  </dialog>
{/if}
