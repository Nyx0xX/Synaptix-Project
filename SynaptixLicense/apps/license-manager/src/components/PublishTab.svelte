<script lang="ts">
  import { onMount } from 'svelte';
  import Icon from './Icon.svelte';
  import {
    discardStagedChanges,
    dryRunVerify,
    generateMasterKey,
    getAppState,
    initLicenseRepo,
    previewPublish,
    saveConfig,
    signAndPublish,
  } from '../lib/api';
  import { confirmAction } from '../lib/confirm.svelte';
  import {
    buildUnifiedDiff,
    copyToClipboard,
    errorText,
    formatFingerprint,
  } from '../lib/format';
  import type {
    AppStateDto,
    DryRunResultDto,
    PublishPreviewDto,
    StagedFileDiffDto,
  } from '../lib/types';

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: 'info' | 'ok' | 'error') => void;
  }

  let { appState, onStateChange, onNotify }: Props = $props();

  let repoPathInput = $state('');
  let keyPathInput = $state('');
  let pathsDirty = $state(false);

  let savingConfig = $state(false);
  let generatingKey = $state(false);
  let initializingRepo = $state(false);
  let loadingPreview = $state(false);
  let runningDryRun = $state(false);
  let publishing = $state(false);
  let discarding = $state(false);

  let preview = $state<PublishPreviewDto | null>(null);
  let selectedFilePath = $state<string | null>(null);
  let diffViewMode = $state<'unified' | 'split'>('unified');
  let dryRun = $state<DryRunResultDto | null>(null);
  let commitMessage = $state('Update Synaptix licenses');
  let logs = $state<string[]>([]);

  // Sync editable path inputs whenever config updates from backend (unless user is mid-edit)
  $effect(() => {
    if (!pathsDirty) {
      repoPathInput = appState.config.repo_path;
      keyPathInput = appState.config.signing_key_path;
    }
  });

  // Auto-refresh staged diff preview whenever staged change count or repo path changes
  $effect(() => {
    const _trigger = `${appState.staged_change_count}:${appState.repo_status.path}:${appState.studio_revision}:${appState.customers.length}`;
    void _trigger;
    void loadPreview();
  });

  const changedFilesCount = $derived(
    preview?.files.filter((f) => f.change_kind !== 'unchanged').length ?? 0
  );

  const selectedFile = $derived<StagedFileDiffDto | null>(
    preview?.files.find((f) => f.rel_path === selectedFilePath) ??
      preview?.files.find((f) => f.change_kind !== 'unchanged') ??
      preview?.files[0] ??
      null
  );

  function changeKindBadgeClass(kind: string): string {
    if (kind === 'created') return 'badge badge-ok';
    if (kind === 'modified') return 'badge badge-warn';
    if (kind === 'deleted') return 'badge badge-danger';
    return 'badge';
  }

  const unifiedLines = $derived(
    selectedFile ? buildUnifiedDiff(selectedFile.before_json, selectedFile.staged_json) : []
  );

  function appendLog(line: string) {
    const stamp = new Date().toISOString().slice(11, 19);
    logs = [...logs.slice(-149), `[${stamp}] ${line}`];
  }

  async function loadPreview() {
    loadingPreview = true;
    try {
      const res = await previewPublish();
      preview = res;
      if (res.files.length > 0 && !res.files.some((f) => f.rel_path === selectedFilePath)) {
        const firstChanged = res.files.find((f) => f.change_kind !== 'unchanged');
        selectedFilePath = (firstChanged ?? res.files[0]).rel_path;
      }
    } catch (err) {
      appendLog(`Preview failed: ${errorText(err)}`);
    } finally {
      loadingPreview = false;
    }
  }

  async function handleSavePaths(e: SubmitEvent) {
    e.preventDefault();
    savingConfig = true;
    try {
      const next = await saveConfig(repoPathInput.trim(), keyPathInput.trim());
      pathsDirty = false;
      onStateChange(next);
      dryRun = null;
      appendLog(`Saved workspace config (repo=${next.config.repo_path}).`);
      onNotify('Saved repository and signing key paths.', 'ok');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Config error: ${msg}`);
      onNotify(msg, 'error');
    } finally {
      savingConfig = false;
    }
  }

  async function handleGenerateKey() {
    const ok = await confirmAction({
      title: 'Generate Ed25519 Master Signing Key?',
      message: `A new 32-byte Ed25519 signing seed will be created at:\n${appState.key_status.path}\n\nExisting key files are never overwritten. Keep this key strictly offline and back it up securely.`,
      confirmLabel: 'Generate Master Key',
    });
    if (!ok) return;

    generatingKey = true;
    try {
      const status = await generateMasterKey();
      const refreshed = await getAppState();
      onStateChange(refreshed);
      appendLog(
        `Generated Ed25519 master key at ${status.path} (fingerprint ${status.fingerprint ?? formatFingerprint(status.public_key_hex)}).`
      );
      onNotify('Master signing key generated successfully.', 'ok');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Key generation failed: ${msg}`);
      onNotify(msg, 'error');
    } finally {
      generatingKey = false;
    }
  }

  async function handleCopyPubkey() {
    const hex = appState.key_status.public_key_hex;
    if (!hex) return;
    const ok = await copyToClipboard(hex);
    onNotify(
      ok ? 'Copied 64-hex Ed25519 public key to clipboard.' : 'Failed to access clipboard.',
      ok ? 'ok' : 'error'
    );
  }

  async function handleInitRepo() {
    const target = repoPathInput.trim() || appState.config.repo_path;
    if (!target) {
      onNotify('Enter a local repository directory path first.', 'error');
      return;
    }
    const ok = await confirmAction({
      title: 'Initialize License Repository Template?',
      message: `This writes .gitattributes (*.json -text, *.sig -text), v1/customers/.gitkeep, README.md, and an empty v1/studio/licenses.json (if absent) into:\n${target}`,
      confirmLabel: 'Initialize Template',
    });
    if (!ok) return;

    initializingRepo = true;
    try {
      await initLicenseRepo(target);
      const refreshed = await saveConfig(target, keyPathInput.trim() || appState.config.signing_key_path);
      pathsDirty = false;
      onStateChange(refreshed);
      appendLog(`Initialized GitHub Pages license template in ${target}.`);
      onNotify('Repository template initialized.', 'ok');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Init repo failed: ${msg}`);
      onNotify(msg, 'error');
    } finally {
      initializingRepo = false;
    }
  }

  async function handleDryRun() {
    runningDryRun = true;
    appendLog('Running dry-run verification (in-memory Ed25519 sign + verify + leak scan)…');
    try {
      const res = await dryRunVerify();
      dryRun = res;
      if (res.passed) {
        appendLog(`Dry-run PASSED across ${res.files.length} file(s).`);
        onNotify('Dry-run verification passed with zero errors.', 'ok');
      } else {
        appendLog(`Dry-run FAILED: ${res.errors.join(' | ') || 'Check per-file errors.'}`);
        onNotify('Dry-run verification reported issues. Review details below.', 'error');
      }
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Dry-run error: ${msg}`);
      onNotify(msg, 'error');
    } finally {
      runningDryRun = false;
    }
  }

  async function handlePublish(push: boolean) {
    if (!appState.key_status.exists) {
      onNotify('Generate or configure a master signing key before publishing.', 'error');
      return;
    }
    if (!preview?.has_changes) {
      onNotify('No staged license changes to sign and publish.', 'info');
      return;
    }
    if (!preview.leak_check_passed) {
      onNotify('Plaintext leak check failed! Resolve findings before signing.', 'error');
      return;
    }

    const msg = commitMessage.trim() || 'Update Synaptix licenses';

    if (push) {
      const ok = await confirmAction({
        title: 'Sign, Commit & Push to GitHub?',
        message:
          `This will:\n` +
          `1. Bump monotonic revisions and write LF-canonical JSON + Ed25519 .sig files.\n` +
          `2. Re-verify every signature against your public key.\n` +
          `3. Commit as Nyx0xX with message: "${msg}"\n` +
          `4. Run git push to publish live to GitHub Pages.`,
        confirmLabel: 'Sign & Push Live',
      });
      if (!ok) return;
    }

    publishing = true;
    appendLog(push ? `Starting Sign, Commit & Push ("${msg}")…` : `Starting Sign & Commit Only ("${msg}")…`);
    try {
      const res = await signAndPublish(msg, push);
      for (const line of res.logs) {
        appendLog(line);
      }
      onStateChange(res.state);
      dryRun = null;
      await loadPreview();
      if (res.pushed) {
        onNotify(
          `Signed, committed (${res.commit_hash ?? 'HEAD'}), and pushed to GitHub.`,
          'ok'
        );
      } else if (res.committed) {
        onNotify(`Signed and committed locally (${res.commit_hash ?? 'HEAD'}).`, 'ok');
      } else {
        onNotify('Publish completed with warnings. Inspect execution log.', 'info');
      }
    } catch (err) {
      const errMsg = errorText(err);
      appendLog(`Publish FAILED: ${errMsg}`);
      onNotify(errMsg, 'error');
    } finally {
      publishing = false;
    }
  }

  async function handleDiscard() {
    const ok = await confirmAction({
      title: 'Discard All Staged Changes?',
      message:
        'Unpublished Studio and Customer edits in memory will be discarded and reloaded from the local repository on disk.',
      confirmLabel: 'Discard Changes',
      danger: true,
    });
    if (!ok) return;

    discarding = true;
    try {
      const next = await discardStagedChanges();
      onStateChange(next);
      dryRun = null;
      await loadPreview();
      appendLog('Discarded staged changes and reloaded from disk.');
      onNotify('Staged changes discarded.', 'info');
    } catch (err) {
      onNotify(errorText(err), 'error');
    } finally {
      discarding = false;
    }
  }

  onMount(() => {
    void loadPreview();
  });
</script>

<div class="stack-lg">
  <!-- Top Row: Signing Key + Local Repository Cards -->
  <div class="split-2">
    <!-- Master Signing Key Card -->
    <section class="card card-accent stack">
      <div class="section-bar section-divider">
        <div>
          <div class="eyebrow">Ed25519 Offline Root</div>
          <h2 class="card-title">Master Signing Key</h2>
        </div>
        {#if appState.key_status.exists && !appState.key_status.error}
          <span class="badge badge-ok">
            <Icon name="check" size={11} /> Key Ready
          </span>
        {:else if appState.key_status.error}
          <span class="badge badge-danger">Key Error</span>
        {:else}
          <span class="badge badge-warn">Not Found</span>
        {/if}
      </div>

      <div class="inset-box stack-tight">
        <div class="eyebrow">Key File Path (Never Committed)</div>
        <div class="mono text-small break-all">{appState.key_status.path}</div>
      </div>

      {#if appState.key_status.error}
        <div class="notice-bar danger" style="margin-bottom: 0;">
          <span>{appState.key_status.error}</span>
        </div>
      {/if}

      {#if appState.key_status.exists && appState.key_status.public_key_hex}
        <div class="inset-box stack-tight">
          <div class="section-bar">
            <span class="eyebrow">Embedded Public Key (64-Hex Ed25519)</span>
            <span class="badge badge-accent mono">
              FP {appState.key_status.fingerprint ?? formatFingerprint(appState.key_status.public_key_hex)}
            </span>
          </div>
          <div class="mono text-small break-all text-accent" style="user-select: all;">
            {appState.key_status.public_key_hex}
          </div>
          <div class="row" style="margin-top: 6px;">
            <button class="btn btn-sm btn-accent" type="button" onclick={() => void handleCopyPubkey()}>
              <Icon name="copy" size={13} />
              Copy Public Key
            </button>
            <span class="text-caption text-muted">
              Embed in Studio, Launcher, AuthServer &amp; Guard (<span class="mono">license_pubkey.hex</span>).
            </span>
          </div>
        </div>
      {:else}
        <div class="inset-box stack">
          <p class="text-small text-secondary">
            No Ed25519 master key found at the configured path. Generate a fresh 32-byte offline signing seed to sign Studio and Customer licenses.
          </p>
          <div>
            <button
              class="btn btn-accent"
              type="button"
              disabled={generatingKey}
              onclick={() => void handleGenerateKey()}
            >
              <Icon name="key" />
              {generatingKey ? 'Generating…' : '1-Click Generate Master Key'}
            </button>
          </div>
        </div>
      {/if}
    </section>

    <!-- Local Repository & Config Card -->
    <section class="card card-accent stack">
      <div class="section-bar section-divider">
        <div>
          <div class="eyebrow">GitHub Pages Target</div>
          <h2 class="card-title">Local License Repository</h2>
        </div>
        <div class="actions">
          {#if appState.repo_status.gitattributes_valid}
            <span class="badge badge-ok">.gitattributes OK</span>
          {:else}
            <span class="badge badge-warn">.gitattributes Missing</span>
          {/if}
          {#if appState.repo_status.is_git_repo}
            <span class="badge badge-info mono">
              <Icon name="git" size={11} />
              {appState.repo_status.git_branch ?? 'git'}
            </span>
          {:else}
            <span class="badge badge-warn">Not a Git Repo</span>
          {/if}
        </div>
      </div>

      <form class="stack" onsubmit={(e) => void handleSavePaths(e)}>
        <div class="field">
          <label for="cfg-repo">Local Checkout Path (<span class="mono">synaptix-licenses</span>)</label>
          <input
            id="cfg-repo"
            class="input mono"
            bind:value={repoPathInput}
            oninput={() => (pathsDirty = true)}
            placeholder="C:\Users\...\synaptix-licenses"
          />
        </div>
        <div class="field">
          <label for="cfg-key">Master Signing Key Path</label>
          <input
            id="cfg-key"
            class="input mono"
            bind:value={keyPathInput}
            oninput={() => (pathsDirty = true)}
            placeholder="%USERPROFILE%\.synaptix-keys\license-master.key"
          />
        </div>

        <div class="row section-bar">
          <div class="actions">
            <button class="btn btn-sm btn-accent" type="submit" disabled={savingConfig}>
              {savingConfig ? 'Saving…' : 'Save Paths'}
            </button>
            <button
              class="btn btn-sm"
              type="button"
              disabled={initializingRepo}
              onclick={() => void handleInitRepo()}
            >
              <Icon name="folder" size={13} />
              {initializingRepo ? 'Initializing…' : 'Initialize Repo Template'}
            </button>
          </div>
          <span class="text-caption text-muted">
            {appState.repo_status.git_dirty ? 'Git tree has uncommitted files' : 'Git tree clean'}
          </span>
        </div>
      </form>

      {#if appState.repo_status.git_remote_url}
        <div class="text-caption text-muted mono break-all">
          Remote: {appState.repo_status.git_remote_url}
        </div>
      {/if}
      {#if appState.repo_status.error}
        <div class="notice-bar danger" style="margin-bottom: 0;">
          <span>{appState.repo_status.error}</span>
        </div>
      {/if}
    </section>
  </div>

  <!-- Staged JSON Diff Preview -->
  <section class="card stack">
    <div class="section-bar section-divider">
      <div class="row">
        <div>
          <div class="eyebrow">Pre-Sign Diff Inspector</div>
          <h2 class="card-title">
            Staged JSON Changes ({changedFilesCount} pending · {preview?.files.length ?? 0} tracked)
          </h2>
        </div>
        {#if preview}
          {#if preview.leak_check_passed}
            <span class="badge badge-ok">
              <Icon name="shield" size={11} /> Plaintext Leak Check: Passed
            </span>
          {:else}
            <span class="badge badge-danger">
              <Icon name="alert" size={11} /> Plaintext Leak Detected
            </span>
          {/if}
        {/if}
      </div>

      <div class="actions">
        <button
          class={`btn btn-sm ${diffViewMode === 'unified' ? 'btn-accent' : ''}`}
          type="button"
          onclick={() => (diffViewMode = 'unified')}
        >
          Unified Diff
        </button>
        <button
          class={`btn btn-sm ${diffViewMode === 'split' ? 'btn-accent' : ''}`}
          type="button"
          onclick={() => (diffViewMode = 'split')}
        >
          Before vs Staged
        </button>
        <button
          class="btn btn-sm"
          type="button"
          disabled={loadingPreview}
          onclick={() => void loadPreview()}
        >
          <Icon name="refresh" size={13} />
          Refresh
        </button>
        {#if preview?.has_changes}
          <button
            class="btn btn-sm btn-danger"
            type="button"
            disabled={discarding}
            onclick={() => void handleDiscard()}
          >
            Discard Staged
          </button>
        {/if}
      </div>
    </div>

    {#if preview && preview.warnings.length > 0}
      <div class="notice-bar" style="margin-bottom: 0;">
        <div class="stack-tight">
          {#each preview.warnings as w, i (i)}
            <span>{w}</span>
          {/each}
        </div>
      </div>
    {/if}

    {#if !preview || preview.files.length === 0}
      <div class="empty-state">
        Working state matches disk repository. Edit Studio Licenses or Customer Deployments to stage new changes.
      </div>
    {:else}
      <!-- File Selector Strip -->
      <div class="row">
        {#each preview.files as file (file.rel_path)}
          <button
            type="button"
            class={`btn btn-sm mono file-pill ${selectedFile?.rel_path === file.rel_path ? 'active' : ''}`}
            onclick={() => (selectedFilePath = file.rel_path)}
          >
            <span>{file.rel_path}</span>
            <span class={changeKindBadgeClass(file.change_kind)} style="padding: 0 5px;">
              {file.change_kind}
            </span>
            {#if file.change_kind !== 'unchanged' && file.next_revision != null}
              <span class="text-caption">
                rev {file.disk_revision ?? 0} → {file.next_revision}
              </span>
            {:else if file.disk_revision != null}
              <span class="text-caption">rev {file.disk_revision}</span>
            {/if}
          </button>
        {/each}
      </div>

      {#if selectedFile}
        {#if selectedFile.leak_findings.length > 0}
          <div class="notice-bar danger" style="margin-bottom: 0;">
            <div class="stack-tight">
              <strong>Plaintext leak findings in {selectedFile.rel_path}:</strong>
              {#each selectedFile.leak_findings as finding, idx (idx)}
                <span class="mono">{finding}</span>
              {/each}
            </div>
          </div>
        {/if}

        {#if diffViewMode === 'unified'}
          <div class="code-block selectable" style="padding: 8px 0;">
            {#each unifiedLines as line, idx (idx)}
              <span
                class="diff-line"
                class:diff-add={line.kind === 'add'}
                class:diff-del={line.kind === 'del'}
                class:diff-ctx={line.kind === 'ctx'}
              >{line.kind === 'add' ? '+ ' : line.kind === 'del' ? '- ' : '  '}{line.text}</span>
            {/each}
          </div>
        {:else}
          <div class="diff-grid">
            <div>
              <div class="diff-pane-title">
                On Disk ({selectedFile.disk_revision != null ? `rev ${selectedFile.disk_revision}` : 'New File'})
              </div>
              <pre class="code-block selectable">{selectedFile.before_json || '(file does not exist yet)'}</pre>
            </div>
            <div>
              <div class="diff-pane-title">
                Staged LF-Canonical ({selectedFile.next_revision != null ? `rev ${selectedFile.next_revision}` : 'Deleted'})
              </div>
              <pre class="code-block selectable">{selectedFile.staged_json || '(file will be removed)'}</pre>
            </div>
          </div>
        {/if}
      {/if}
    {/if}
  </section>

  <!-- Verification & Publish Pipeline -->
  <section class="card stack">
    <div class="section-bar section-divider">
      <div>
        <div class="eyebrow">Cryptographic Release Gate</div>
        <h2 class="card-title">Verify, Sign &amp; Publish</h2>
      </div>
      <button
        class="btn btn-info"
        type="button"
        disabled={runningDryRun}
        onclick={() => void handleDryRun()}
      >
        <Icon name="shield" />
        {runningDryRun ? 'Verifying…' : 'Dry-Run Verify'}
      </button>
    </div>

    {#if dryRun}
      <div class="inset-box stack">
        <div class="section-bar">
          <div class="row">
            <span class={`badge ${dryRun.passed ? 'badge-ok' : 'badge-danger'}`}>
              {dryRun.passed ? 'Dry-Run Passed' : 'Dry-Run Failed'}
            </span>
            <span class={`badge ${dryRun.key_ok ? 'badge-ok' : 'badge-danger'}`}>
              Key: {dryRun.key_ok ? 'OK' : 'Missing'}
            </span>
            <span class={`badge ${dryRun.gitattributes_ok ? 'badge-ok' : 'badge-warn'}`}>
              .gitattributes: {dryRun.gitattributes_ok ? 'OK' : 'Check'}
            </span>
            <span class={`badge ${dryRun.leak_check_passed ? 'badge-ok' : 'badge-danger'}`}>
              Leak Scan: {dryRun.leak_check_passed ? 'Clean' : 'Failed'}
            </span>
          </div>
        </div>

        {#if dryRun.errors.length > 0}
          <div class="stack-tight text-danger text-small">
            {#each dryRun.errors as err, idx (idx)}
              <div>• {err}</div>
            {/each}
          </div>
        {/if}

        {#if dryRun.files.length > 0}
          <div class="table-wrap">
            <table>
              <thead>
                <tr>
                  <th>File</th>
                  <th>Status</th>
                  <th>Revision</th>
                  <th>Signature Prefix</th>
                  <th>Details</th>
                </tr>
              </thead>
              <tbody>
                {#each dryRun.files as f (f.rel_path)}
                  <tr>
                    <td class="mono">{f.rel_path}</td>
                    <td>
                      <span class={`badge ${f.ok ? 'badge-ok' : 'badge-danger'}`}>
                        {f.ok ? 'Verified' : 'Error'}
                      </span>
                    </td>
                    <td class="mono">rev {f.revision}</td>
                    <td class="mono text-caption">{f.signature_hex_prefix ? `${f.signature_hex_prefix}…` : '—'}</td>
                    <td class="text-small text-danger">{f.errors.join('; ') || 'Ed25519 signature verified'}</td>
                  </tr>
                {/each}
              </tbody>
            </table>
          </div>
        {/if}
      </div>
    {/if}

    <div class="field">
      <label for="commit-msg">Git Commit Message (Author: Nyx0xX)</label>
      <input
        id="commit-msg"
        class="input"
        placeholder="Update Synaptix licenses"
        bind:value={commitMessage}
      />
    </div>

    <div class="row section-bar">
      <span class="text-caption text-muted">
        Push runs strictly when clicking <strong>Sign &amp; Push to GitHub</strong> after confirmation.
      </span>
      <div class="actions">
        <button
          class="btn"
          type="button"
          disabled={publishing || !preview?.has_changes || !appState.key_status.exists}
          onclick={() => void handlePublish(false)}
        >
          <Icon name="git" />
          {publishing ? 'Signing…' : 'Sign & Commit Only'}
        </button>
        <button
          class="btn btn-accent"
          type="button"
          disabled={publishing || !preview?.has_changes || !appState.key_status.exists}
          onclick={() => void handlePublish(true)}
        >
          <Icon name="upload" />
          {publishing ? 'Publishing…' : 'Sign & Push to GitHub'}
        </button>
      </div>
    </div>

    <!-- Live Execution Log -->
    <div class="stack-tight">
      <div class="section-bar">
        <span class="eyebrow">Execution Log</span>
        {#if logs.length > 0}
          <button class="btn btn-sm" type="button" onclick={() => (logs = [])}>Clear Log</button>
        {/if}
      </div>
      <div class="log-box selectable">
        {#if logs.length === 0}
          <span class="text-muted">Ready. Run Dry-Run Verify or Sign &amp; Publish to inspect pipeline output.</span>
        {:else}
          {logs.join('\n')}
        {/if}
      </div>
    </div>
  </section>
</div>

<style>
  .file-pill.active {
    background: var(--bg-active);
    border-color: var(--border-accent);
    color: var(--text-primary);
  }
</style>
