<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import BrandEmblem from './BrandEmblem.svelte';
  import Icon from './Icon.svelte';
  import {
    discardStagedChanges,
    dryRunVerify,
    generateMasterKey,
    getAppState,
    initLicenseRepo,
    previewPublish,
    saveConfig,
    setupGitRepository,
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
    PublishResultDto,
    StagedFileDiffDto,
  } from '../lib/types';

  type NotifyTone = 'info' | 'ok' | 'success' | 'warn' | 'error';
  type StepState = 'done' | 'active' | 'pending' | 'error';

  interface LogEntry {
    id: number;
    time: string;
    text: string;
    tone: 'neutral' | 'ok' | 'warn' | 'error' | 'info';
  }

  interface Props {
    appState: AppStateDto;
    onStateChange: (next: AppStateDto) => void;
    onNotify: (msg: string, tone?: NotifyTone) => void;
    onBusyChange?: (busy: boolean) => void;
  }

  let { appState, onStateChange, onNotify, onBusyChange }: Props = $props();

  let repoPathInput = $state('');
  let keyPathInput = $state('');
  let pathsDirty = $state(false);

  // Git Init & Remote Setup panel state
  let gitSetupOpen = $state(false);
  let gitSetupTouched = $state(false);
  let gitBranchInput = $state('main');
  let gitRemoteInput = $state('');
  let gitInputsDirty = $state(false);
  let settingUpGit = $state(false);

  let savingConfig = $state(false);
  let generatingKey = $state(false);
  let initializingRepo = $state(false);
  let loadingPreview = $state(false);
  let runningDryRun = $state(false);
  let publishing = $state(false);
  let discarding = $state(false);

  let copiedPubkey = $state(false);
  let copyStatusMsg = $state('');
  let copyTimer: ReturnType<typeof setTimeout> | null = null;

  let preview = $state<PublishPreviewDto | null>(null);
  let selectedFilePath = $state<string | null>(null);
  let diffViewMode = $state<'unified' | 'split'>('unified');
  let dryRun = $state<DryRunResultDto | null>(null);
  let lastPublish = $state<PublishResultDto | null>(null);
  let commitMessage = $state('Update Synaptix licenses');
  let logs = $state<LogEntry[]>([]);
  let logSeq = 0;

  // Drive live Ether Crest busy spinner in App.svelte titlebar
  $effect(() => {
    onBusyChange?.(runningDryRun || publishing);
  });

  onDestroy(() => {
    onBusyChange?.(false);
    if (copyTimer) clearTimeout(copyTimer);
  });

  // Sync editable path inputs whenever config updates from backend (unless user is mid-edit)
  $effect(() => {
    if (!pathsDirty) {
      repoPathInput = appState.config.repo_path;
      keyPathInput = appState.config.signing_key_path;
    }
  });

  // Sync Git setup branch & remote defaults (unless user is mid-edit)
  $effect(() => {
    if (!gitInputsDirty) {
      gitBranchInput = appState.repo_status.git_branch || 'main';
      gitRemoteInput = appState.repo_status.git_remote_url || '';
    }
    if (!gitSetupTouched) {
      gitSetupOpen = !appState.repo_status.is_git_repo || !appState.repo_status.git_remote_url;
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

  const unifiedLines = $derived(
    selectedFile ? buildUnifiedDiff(selectedFile.before_json, selectedFile.staged_json) : []
  );

  const unifiedStats = $derived.by(() => {
    let added = 0;
    let removed = 0;
    for (const line of unifiedLines) {
      if (line.kind === 'add') added++;
      else if (line.kind === 'del') removed++;
    }
    return { added, removed };
  });

  const beforeLines = $derived(
    selectedFile?.before_json
      ? selectedFile.before_json.replace(/\r\n/g, '\n').split('\n')
      : []
  );

  const stagedLines = $derived(
    selectedFile?.staged_json
      ? selectedFile.staged_json.replace(/\r\n/g, '\n').split('\n')
      : []
  );

  // Client-side validation for Git remote URL (mirrors backend PAT/credential guard)
  const remoteUrlError = $derived.by(() => {
    const trimmed = gitRemoteInput.trim();
    if (!trimmed) return null;
    const lower = trimmed.toLowerCase();
    if (lower.includes('ghp_') || lower.includes('github_pat_')) {
      return 'Never paste a GitHub Personal Access Token (ghp_ / github_pat_) into the remote URL.';
    }
    if (/^https?:\/\/[^/\s@]+@/i.test(trimmed)) {
      return 'Embedded credentials in HTTPS URLs are forbidden. Use a clean HTTPS or SSH URL instead.';
    }
    if (!/^https?:\/\/\S+$/i.test(trimmed) && !/^git@[^:\s]+:\S+$/i.test(trimmed)) {
      return 'Use a clean HTTPS URL (https://github.com/...) or SSH URL (git@github.com:...).';
    }
    return null;
  });

  // 5-Step Release Pipeline derived states
  const keyReady = $derived(appState.key_status.exists && !appState.key_status.error);
  const repoReady = $derived(
    appState.repo_status.exists &&
      appState.repo_status.is_git_repo &&
      appState.repo_status.gitattributes_valid &&
      !appState.repo_status.error
  );

  const pipelineSteps = $derived.by((): Array<{
    num: number;
    label: string;
    meta: string;
    state: StepState;
    spinning?: boolean;
  }> => {
    const s1: StepState = appState.key_status.error
      ? 'error'
      : keyReady
        ? 'done'
        : 'active';

    const s2: StepState = appState.repo_status.error
      ? 'error'
      : repoReady
        ? 'done'
        : s1 === 'done'
          ? 'active'
          : 'pending';

    const justPushedClean = Boolean(lastPublish?.pushed && !preview?.has_changes);
    const hasLeak = Boolean(preview && !preview.leak_check_passed);

    const s3: StepState = hasLeak
      ? 'error'
      : changedFilesCount > 0 || justPushedClean
        ? 'done'
        : s1 === 'done' && s2 === 'done'
          ? 'active'
          : 'pending';

    const s4: StepState = runningDryRun
      ? 'active'
      : dryRun
        ? dryRun.passed
          ? 'done'
          : 'error'
        : justPushedClean
          ? 'done'
          : s1 === 'done' && s2 === 'done' && changedFilesCount > 0 && !hasLeak
            ? 'active'
            : 'pending';

    const s5: StepState = publishing
      ? 'active'
      : justPushedClean
        ? 'done'
        : (lastPublish?.committed && !lastPublish.pushed) ||
            (s4 === 'done' && changedFilesCount > 0 && !hasLeak)
          ? 'active'
          : 'pending';

    return [
      {
        num: 1,
        label: 'Master Key',
        meta: appState.key_status.error
          ? 'Key error'
          : keyReady
            ? (appState.key_status.fingerprint ?? formatFingerprint(appState.key_status.public_key_hex))
            : 'Generate offline root',
        state: s1,
      },
      {
        num: 2,
        label: 'Local Repo',
        meta: appState.repo_status.error
          ? 'Repo error'
          : repoReady
            ? `${appState.repo_status.git_branch ?? 'main'} · binary LF`
            : !appState.repo_status.is_git_repo
              ? 'Git init required'
              : 'Init .gitattributes',
        state: s2,
      },
      {
        num: 3,
        label: 'Staged Changes',
        meta: hasLeak
          ? 'Plaintext leak!'
          : changedFilesCount > 0
            ? `${changedFilesCount} file${changedFilesCount === 1 ? '' : 's'} queued`
            : justPushedClean
              ? 'Tree synced'
              : 'No pending edits',
        state: s3,
      },
      {
        num: 4,
        label: 'Dry-Run Verify',
        meta: runningDryRun
          ? 'Verifying signatures…'
          : dryRun
            ? dryRun.passed
              ? `${dryRun.files.length} file${dryRun.files.length === 1 ? '' : 's'} verified`
              : 'Verification failed'
            : justPushedClean
              ? 'Verified'
              : 'Ready to verify',
        state: s4,
        spinning: runningDryRun,
      },
      {
        num: 5,
        label: 'Signed & Pushed',
        meta: publishing
          ? 'Signing & pushing…'
          : justPushedClean
            ? `Pushed ${lastPublish?.commit_hash ?? 'HEAD'}`
            : lastPublish?.committed && !lastPublish.pushed
              ? `Committed ${lastPublish.commit_hash ?? 'HEAD'}`
              : 'Awaiting release',
        state: s5,
        spinning: publishing,
      },
    ];
  });

  function stepLedClass(state: StepState): string {
    if (state === 'done') return 'led led-ok';
    if (state === 'active') return 'led led-accent';
    if (state === 'error') return 'led led-danger';
    return 'led led-muted';
  }

  function changeKindBadgeClass(kind: string): string {
    if (kind === 'created') return 'badge badge-ok';
    if (kind === 'modified') return 'badge badge-warn';
    if (kind === 'deleted') return 'badge badge-danger';
    return 'badge';
  }

  function changeKindLabel(kind: string): string {
    if (kind === 'created') return 'CREATED';
    if (kind === 'modified') return 'MODIFIED';
    if (kind === 'deleted') return 'DELETED';
    return 'UNCHANGED';
  }

  function nowTimestamp(): string {
    const d = new Date();
    const hh = String(d.getHours()).padStart(2, '0');
    const mm = String(d.getMinutes()).padStart(2, '0');
    const ss = String(d.getSeconds()).padStart(2, '0');
    return `${hh}:${mm}:${ss}`;
  }

  function inferLogTone(text: string): LogEntry['tone'] {
    const lower = text.toLowerCase();
    if (lower.includes('failed') || lower.includes('error') || lower.includes('leak detected')) {
      return 'error';
    }
    if (lower.includes('passed') || lower.includes('verified') || lower.includes('pushed') || lower.includes('-> ok')) {
      return 'ok';
    }
    if (lower.includes('upstream') || lower.includes('retrying') || lower.includes('warning')) {
      return 'warn';
    }
    if (lower.includes('running') || lower.includes('starting') || lower.includes('git ')) {
      return 'info';
    }
    return 'neutral';
  }

  function appendLog(line: string, tone?: LogEntry['tone']) {
    const entry: LogEntry = {
      id: ++logSeq,
      time: nowTimestamp(),
      text: line,
      tone: tone ?? inferLogTone(line),
    };
    logs = [...logs.slice(-199), entry];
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
      appendLog(`Preview failed: ${errorText(err)}`, 'error');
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
      appendLog(`Saved workspace config (repo=${next.config.repo_path}).`, 'ok');
      onNotify('Saved repository and signing key paths.', 'success');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Config error: ${msg}`, 'error');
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
        `Generated Ed25519 master key at ${status.path} (fingerprint ${status.fingerprint ?? formatFingerprint(status.public_key_hex)}).`,
        'ok'
      );
      onNotify('Master signing key generated successfully.', 'success');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Key generation failed: ${msg}`, 'error');
      onNotify(msg, 'error');
    } finally {
      generatingKey = false;
    }
  }

  async function handleCopyPubkey() {
    const hex = appState.key_status.public_key_hex;
    if (!hex) return;
    const ok = await copyToClipboard(hex);
    if (copyTimer) clearTimeout(copyTimer);
    copiedPubkey = ok;
    copyStatusMsg = ok ? 'Copied' : 'Copy failed';
    copyTimer = setTimeout(() => {
      copiedPubkey = false;
      copyStatusMsg = '';
    }, 2000);
    onNotify(
      ok ? 'Copied 64-hex Ed25519 public key to clipboard.' : 'Failed to access clipboard.',
      ok ? 'success' : 'error'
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
      const refreshed = await saveConfig(
        target,
        keyPathInput.trim() || appState.config.signing_key_path
      );
      pathsDirty = false;
      onStateChange(refreshed);
      appendLog(`Initialized GitHub Pages license template in ${target}.`, 'ok');
      onNotify('Repository template initialized.', 'success');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Init repo failed: ${msg}`, 'error');
      onNotify(msg, 'error');
    } finally {
      initializingRepo = false;
    }
  }

  async function handleSetupGitRepo(e: SubmitEvent) {
    e.preventDefault();
    const target = repoPathInput.trim() || appState.config.repo_path;
    if (!target) {
      onNotify('Enter a local repository directory path first.', 'error');
      return;
    }
    if (remoteUrlError) {
      onNotify(remoteUrlError, 'error');
      return;
    }

    const branch = gitBranchInput.trim() || 'main';
    const remote = gitRemoteInput.trim();

    settingUpGit = true;
    appendLog(
      `Configuring Git repository at ${target} (branch=${branch}${remote ? `, origin=${remote}` : ''})…`,
      'info'
    );
    try {
      const next = await setupGitRepository(target, branch, remote);
      pathsDirty = false;
      gitInputsDirty = false;
      onStateChange(next);
      dryRun = null;
      appendLog(
        `Git repository ready on branch "${next.repo_status.git_branch ?? branch}"${
          next.repo_status.git_remote_url ? ` (origin -> ${next.repo_status.git_remote_url})` : ''
        }.`,
        'ok'
      );
      onNotify('Git repository and remote configured.', 'success');
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Git setup failed: ${msg}`, 'error');
      onNotify(msg, 'error');
    } finally {
      settingUpGit = false;
    }
  }

  async function handleDryRun() {
    runningDryRun = true;
    appendLog('Running dry-run verification (in-memory Ed25519 sign + verify + leak scan)…', 'info');
    try {
      const res = await dryRunVerify();
      dryRun = res;
      if (res.passed) {
        appendLog(`Dry-run PASSED across ${res.files.length} file(s).`, 'ok');
        onNotify('Dry-run verification passed with zero errors.', 'success');
      } else {
        appendLog(`Dry-run FAILED: ${res.errors.join(' | ') || 'Check per-file errors.'}`, 'error');
        onNotify('Dry-run verification reported issues. Review checklist below.', 'error');
      }
    } catch (err) {
      const msg = errorText(err);
      appendLog(`Dry-run error: ${msg}`, 'error');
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
          `4. Run git push (auto-setting upstream origin/<branch> on first push) to publish live to GitHub Pages.`,
        confirmLabel: 'Sign & Push Live',
      });
      if (!ok) return;
    }

    publishing = true;
    appendLog(
      push ? `Starting Sign, Commit & Push ("${msg}")…` : `Starting Sign & Commit Only ("${msg}")…`,
      'info'
    );
    try {
      const res = await signAndPublish(msg, push);
      lastPublish = res;
      for (const line of res.logs) {
        appendLog(line);
      }
      onStateChange(res.state);
      dryRun = null;
      await loadPreview();
      if (res.pushed) {
        appendLog(
          `Release complete: commit ${res.commit_hash ?? 'HEAD'} pushed (${res.written_files.length} written, ${res.deleted_files.length} deleted).`,
          'ok'
        );
        onNotify(
          `Signed, committed (${res.commit_hash ?? 'HEAD'}), and pushed to GitHub.`,
          'success'
        );
      } else if (res.committed) {
        appendLog(
          `Local commit complete: ${res.commit_hash ?? 'HEAD'} (${res.written_files.length} written, ${res.deleted_files.length} deleted; push skipped).`,
          'ok'
        );
        onNotify(`Signed and committed locally (${res.commit_hash ?? 'HEAD'}).`, 'success');
      } else {
        appendLog('Publish completed with warnings. Inspect console output above.', 'warn');
        onNotify('Publish completed with warnings. Inspect publish console.', 'warn');
      }
    } catch (err) {
      const errMsg = errorText(err);
      appendLog(`Publish FAILED: ${errMsg}`, 'error');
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
      appendLog('Discarded staged changes and reloaded from disk.', 'warn');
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
  <!-- 1. 5-Step Cryptographic Release Pipeline Bar -->
  <ol class="pipeline-bar" role="list" aria-label="Cryptographic release pipeline">
    {#each pipelineSteps as step (step.num)}
      <li
        class={`pipeline-step ${step.state}`}
        aria-current={step.state === 'active' ? 'step' : undefined}
      >
        <div class="pipeline-step-num" aria-hidden="true">
          {#if step.spinning}
            <BrandEmblem variant="ether-crest" size={18} active={true} />
          {:else if step.state === 'done'}
            <Icon name="check" size={12} />
          {:else if step.state === 'error'}
            <Icon name="alert" size={12} />
          {:else}
            {step.num}
          {/if}
        </div>
        <div class="pipeline-step-body">
          <div class="pipeline-step-title-row">
            <span class={stepLedClass(step.state)} aria-hidden="true"></span>
            <span class="pipeline-step-label">{step.num}. {step.label}</span>
          </div>
          <span class="pipeline-step-meta mono">{step.meta}</span>
        </div>
      </li>
    {/each}
  </ol>

  <!-- 2. Master Signing Key & Local Repository Configuration Cards -->
  <div class="split-2">
    <!-- Master Signing Key Card -->
    <section class="card card-accent stack">
      <div class="section-bar section-divider">
        <div>
          <div class="eyebrow">Ed25519 Offline Root</div>
          <h2 class="card-title">Master Signing Key</h2>
        </div>
        {#if keyReady}
          <span class="badge badge-ok">
            <span class="led led-ok" aria-hidden="true"></span>
            Key Ready
          </span>
        {:else if appState.key_status.error}
          <span class="badge badge-danger">
            <span class="led led-danger" aria-hidden="true"></span>
            Key Error
          </span>
        {:else}
          <span class="badge badge-warn">
            <span class="led led-warn" aria-hidden="true"></span>
            Not Found
          </span>
        {/if}
      </div>

      <div class="inset-box stack-tight">
        <div class="eyebrow">Key File Path (Strictly Offline · Never Committed)</div>
        <div class="mono text-small break-all selectable">{appState.key_status.path}</div>
      </div>

      {#if appState.key_status.error}
        <div class="inline-alert inline-alert-danger" role="alert">
          <Icon name="shield-alert" size={15} />
          <div class="inline-alert-body">{appState.key_status.error}</div>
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
          <div
            id="master-pubkey-hex"
            class="mono text-small break-all text-accent selectable"
            style="user-select: all;"
          >
            {appState.key_status.public_key_hex}
          </div>
          <div class="row" style="margin-top: 6px;">
            <button
              class={`btn btn-sm ${copiedPubkey ? 'btn-ok' : ''}`}
              type="button"
              onclick={() => void handleCopyPubkey()}
            >
              <Icon name={copiedPubkey ? 'check' : 'copy'} size={13} />
              {copiedPubkey ? 'Copied' : 'Copy Public Key'}
            </button>
            <span class="sr-only" role="status" aria-live="polite">{copyStatusMsg}</span>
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
              <Icon name="key" size={14} />
              {generatingKey ? 'Generating…' : 'Generate Master Key'}
            </button>
          </div>
        </div>
      {/if}
    </section>

    <!-- Local Repository & Git Remote Setup Card -->
    <section class="card card-accent stack">
      <div class="section-bar section-divider">
        <div>
          <div class="eyebrow">GitHub Pages Target</div>
          <h2 class="card-title">Local License Repository</h2>
        </div>
        <div class="actions">
          {#if appState.repo_status.gitattributes_valid}
            <span class="badge badge-ok">
              <span class="led led-ok" aria-hidden="true"></span>
              .gitattributes OK
            </span>
          {:else}
            <span class="badge badge-warn">
              <span class="led led-warn" aria-hidden="true"></span>
              .gitattributes Missing
            </span>
          {/if}
          {#if appState.repo_status.is_git_repo}
            <span class="badge badge-info mono">
              <Icon name="git" size={11} />
              {appState.repo_status.git_branch ?? 'main'}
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
            <button class="btn btn-sm" type="submit" disabled={savingConfig}>
              <Icon name="check" size={13} />
              {savingConfig ? 'Saving…' : 'Save Config'}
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
        <div class="inset-box row section-bar">
          <span class="text-caption text-muted mono break-all selectable">
            <Icon name="link" size={11} />
            Remote: <span class="text-secondary">{appState.repo_status.git_remote_url}</span>
          </span>
        </div>
      {/if}

      {#if appState.repo_status.error}
        <div class="inline-alert inline-alert-danger" role="alert">
          <Icon name="alert" size={15} />
          <div class="inline-alert-body">{appState.repo_status.error}</div>
        </div>
      {/if}

      <!-- Collapsible Git Init & Remote Setup Panel -->
      <div class="inset-box stack-tight">
        <button
          type="button"
          class="disclosure-trigger"
          aria-expanded={gitSetupOpen}
          aria-controls="git-setup-panel"
          onclick={() => {
            gitSetupTouched = true;
            gitSetupOpen = !gitSetupOpen;
          }}
        >
          <span class="row">
            <Icon name={gitSetupOpen ? 'chevron-down' : 'chevron-right'} size={14} />
            <Icon name="git" size={13} />
            <span class="disclosure-title">Git Init &amp; Remote Setup</span>
          </span>
          <span class="badge">
            {appState.repo_status.is_git_repo && appState.repo_status.git_remote_url
              ? 'Configured'
              : 'Setup'}
          </span>
        </button>

        {#if gitSetupOpen}
          <form
            id="git-setup-panel"
            class="stack"
            style="margin-top: 8px; padding-top: 8px; border-top: 1px solid var(--divider);"
            onsubmit={(e) => void handleSetupGitRepo(e)}
          >
            <div class="git-setup-grid">
              <div class="field">
                <label for="git-setup-branch">Default Branch</label>
                <input
                  id="git-setup-branch"
                  class="input mono"
                  bind:value={gitBranchInput}
                  oninput={() => (gitInputsDirty = true)}
                  placeholder="main"
                />
              </div>
              <div class="field">
                <label for="git-setup-remote">GitHub Remote URL (<span class="mono">origin</span>)</label>
                <input
                  id="git-setup-remote"
                  class="input mono"
                  class:invalid={Boolean(remoteUrlError)}
                  aria-invalid={remoteUrlError ? 'true' : undefined}
                  aria-describedby="git-remote-hint"
                  bind:value={gitRemoteInput}
                  oninput={() => (gitInputsDirty = true)}
                  placeholder="https://github.com/Nyx0xX/synaptix-licenses.git"
                />
              </div>
            </div>

            {#if remoteUrlError}
              <div class="inline-alert inline-alert-danger" role="alert">
                <Icon name="shield-alert" size={14} />
                <div class="inline-alert-body">{remoteUrlError}</div>
              </div>
            {:else}
              <div id="git-remote-hint" class="inline-alert inline-alert-warn">
                <Icon name="lock" size={14} />
                <div class="inline-alert-body">
                  Never paste a GitHub Personal Access Token (<span class="mono">ghp_</span> / <span class="mono">github_pat_</span>) or credentials into the remote URL. Use a clean HTTPS or SSH URL and authenticate via Git Credential Manager or SSH keys.
                </div>
              </div>
            {/if}

            <div class="row section-bar">
              <span class="text-caption text-muted">
                Runs <span class="mono">git init</span> (if absent) and configures <span class="mono">origin</span>.
              </span>
              <button
                class="btn btn-sm btn-info"
                type="submit"
                disabled={settingUpGit || Boolean(remoteUrlError)}
              >
                <Icon name="git" size={13} />
                {settingUpGit ? 'Configuring Git…' : 'Initialize Git & Set Remote'}
              </button>
            </div>
          </form>
        {/if}
      </div>
    </section>
  </div>

  <!-- 3. Syntax-Tinted Diff Inspector (Unified + Before-vs-Staged) -->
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
              <Icon name="shield" size={11} />
              LEAK CHECK PASSED
            </span>
          {:else}
            <span class="badge badge-danger" role="alert">
              <Icon name="shield-alert" size={11} />
              LEAK DETECTED
            </span>
          {/if}
        {/if}
      </div>

      <div class="actions">
        <div class="filter-bar" role="group" aria-label="Diff display mode">
          <button
            class={`filter-pill ${diffViewMode === 'unified' ? 'active' : ''}`}
            type="button"
            aria-pressed={diffViewMode === 'unified'}
            onclick={() => (diffViewMode = 'unified')}
          >
            <Icon name="file-diff" size={12} />
            Unified Diff
          </button>
          <button
            class={`filter-pill ${diffViewMode === 'split' ? 'active' : ''}`}
            type="button"
            aria-pressed={diffViewMode === 'split'}
            onclick={() => (diffViewMode = 'split')}
          >
            <Icon name="code" size={12} />
            Before vs Staged
          </button>
        </div>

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
            <Icon name="rotate-ccw" size={13} />
            Discard Staged Changes
          </button>
        {/if}
      </div>
    </div>

    {#if preview && preview.warnings.length > 0}
      <div class="inline-alert inline-alert-warn">
        <Icon name="alert" size={15} />
        <div class="inline-alert-body stack-tight">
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
      <!-- High-Contrast File Selector Strip (Obsidian Active Surface + Gold Hairline, Zero Yellow-on-Yellow) -->
      <div class="row" role="group" aria-label="Staged files">
        {#each preview.files as file (file.rel_path)}
          <button
            type="button"
            class={`file-pill ${selectedFile?.rel_path === file.rel_path ? 'active' : ''}`}
            aria-pressed={selectedFile?.rel_path === file.rel_path}
            onclick={() => (selectedFilePath = file.rel_path)}
          >
            <span>{file.rel_path}</span>
            <span class={changeKindBadgeClass(file.change_kind)}>
              {changeKindLabel(file.change_kind)}
            </span>
            {#if file.change_kind !== 'unchanged' && file.next_revision != null}
              <span class="rev-bump mono">
                rev {file.disk_revision ?? 0} → rev {file.next_revision}
              </span>
            {:else if file.disk_revision != null}
              <span class="text-caption text-muted mono">rev {file.disk_revision}</span>
            {/if}
          </button>
        {/each}
      </div>

      {#if selectedFile}
        {#if selectedFile.leak_findings.length > 0}
          <div class="inline-alert inline-alert-danger" role="alert">
            <Icon name="shield-alert" size={15} />
            <div class="inline-alert-body stack-tight">
              <strong>Plaintext leak findings in {selectedFile.rel_path}:</strong>
              {#each selectedFile.leak_findings as finding, idx (idx)}
                <span class="mono">{finding}</span>
              {/each}
            </div>
          </div>
        {/if}

        {#if diffViewMode === 'unified'}
          <div class="diff-pane">
            <div class="diff-pane-header">
              <div class="row">
                <span class="diff-pane-title mono">{selectedFile.rel_path}</span>
                {#if selectedFile.change_kind !== 'unchanged' && selectedFile.next_revision != null}
                  <span class="badge badge-accent mono">
                    rev {selectedFile.disk_revision ?? 0} → rev {selectedFile.next_revision}
                  </span>
                {/if}
              </div>
              <div class="row mono text-caption">
                <span class="text-ok">+{unifiedStats.added}</span>
                <span class="text-danger">-{unifiedStats.removed}</span>
              </div>
            </div>
            <div class="diff-viewer selectable" style="border: 0; border-radius: 0;">
              {#if unifiedLines.length === 0}
                <div class="empty-state">No lines to display.</div>
              {:else}
                {#each unifiedLines as line, idx (idx)}
                  <div
                    class="diff-row"
                    class:diff-add={line.kind === 'add'}
                    class:diff-del={line.kind === 'del'}
                    class:diff-ctx={line.kind === 'ctx'}
                  >
                    <span class="diff-gutter">{line.oldLine ?? ''}</span>
                    <span class="diff-gutter">{line.newLine ?? ''}</span>
                    <span class="diff-sign">
                      {line.kind === 'add' ? '+' : line.kind === 'del' ? '-' : ' '}
                    </span>
                    <span class="diff-code">{line.text}</span>
                  </div>
                {/each}
              {/if}
            </div>
          </div>
        {:else}
          <div class="diff-grid">
            <div class="diff-pane">
              <div class="diff-pane-header">
                <span class="diff-pane-title">On Disk</span>
                <span class="badge mono">
                  {selectedFile.disk_revision != null ? `rev ${selectedFile.disk_revision}` : 'New File'}
                </span>
              </div>
              <div class="diff-viewer selectable" style="border: 0; border-radius: 0;">
                {#if beforeLines.length === 0}
                  <div class="empty-state mono">(file does not exist on disk yet)</div>
                {:else}
                  {#each beforeLines as line, idx (idx)}
                    <div
                      class="diff-row-single"
                      class:diff-del={selectedFile.change_kind === 'deleted'}
                      class:diff-ctx={selectedFile.change_kind !== 'deleted'}
                    >
                      <span class="diff-gutter">{idx + 1}</span>
                      <span class="diff-code">{line}</span>
                    </div>
                  {/each}
                {/if}
              </div>
            </div>

            <div class="diff-pane">
              <div class="diff-pane-header">
                <span class="diff-pane-title">Staged LF-Canonical</span>
                <span class="badge badge-accent mono">
                  {selectedFile.next_revision != null ? `rev ${selectedFile.next_revision}` : 'Deleted'}
                </span>
              </div>
              <div class="diff-viewer selectable" style="border: 0; border-radius: 0;">
                {#if stagedLines.length === 0}
                  <div class="empty-state mono">(file will be removed on publish)</div>
                {:else}
                  {#each stagedLines as line, idx (idx)}
                    <div
                      class="diff-row-single"
                      class:diff-add={selectedFile.change_kind === 'created'}
                      class:diff-ctx={selectedFile.change_kind !== 'created'}
                    >
                      <span class="diff-gutter">{idx + 1}</span>
                      <span class="diff-code">{line}</span>
                    </div>
                  {/each}
                {/if}
              </div>
            </div>
          </div>
        {/if}
      {/if}
    {/if}
  </section>

  <!-- 4. Dry-Run Verify Checklist & Timestamped Publish Console -->
  <section class="card card-accent stack">
    <div class="section-bar section-divider">
      <div class="row">
        <BrandEmblem
          variant="ether-crest"
          size={24}
          active={runningDryRun || publishing}
        />
        <div>
          <div class="eyebrow">Cryptographic Release Gate</div>
          <h2 class="card-title">Verify, Sign &amp; Publish</h2>
        </div>
      </div>
      <div class="actions">
        {#if runningDryRun || publishing}
          <span class="badge badge-accent">
            {runningDryRun ? 'Verifying Signatures…' : 'Executing Release…'}
          </span>
        {/if}
        <button
          class="btn btn-info"
          type="button"
          disabled={runningDryRun || publishing}
          onclick={() => void handleDryRun()}
        >
          <Icon name="shield" size={14} />
          {runningDryRun ? 'Verifying…' : 'Dry-Run Verify'}
        </button>
      </div>
    </div>

    {#if dryRun}
      <div class="inset-box stack">
        <div class="section-bar">
          <div class="row">
            <span class={`badge ${dryRun.passed ? 'badge-ok' : 'badge-danger'}`}>
              <Icon name={dryRun.passed ? 'check-circle' : 'x-circle'} size={12} />
              {dryRun.passed ? 'Dry-Run Passed' : 'Dry-Run Failed'}
            </span>
            <span class="text-caption text-muted">
              In-memory Ed25519 sign + verify across {dryRun.files.length} file(s)
            </span>
          </div>
        </div>

        <!-- Structured Gate Checklist -->
        <div class="checklist-grid">
          <div class={`checklist-item ${dryRun.key_ok ? 'ok' : 'fail'}`}>
            <span class={`led ${dryRun.key_ok ? 'led-ok' : 'led-danger'}`} aria-hidden="true"></span>
            <div class="stack-tight" style="gap: 1px;">
              <span class="checklist-title">Key Ready</span>
              <span class="text-caption text-muted">
                {dryRun.key_ok ? 'Ed25519 seed loaded' : 'Master key missing'}
              </span>
            </div>
          </div>

          <div class={`checklist-item ${dryRun.gitattributes_ok ? 'ok' : 'warn'}`}>
            <span
              class={`led ${dryRun.gitattributes_ok ? 'led-ok' : 'led-warn'}`}
              aria-hidden="true"
            ></span>
            <div class="stack-tight" style="gap: 1px;">
              <span class="checklist-title">.gitattributes Binary-Exact</span>
              <span class="text-caption text-muted">
                {dryRun.gitattributes_ok ? '*.json -text, *.sig -text' : 'Initialize repo template'}
              </span>
            </div>
          </div>

          <div class={`checklist-item ${dryRun.leak_check_passed ? 'ok' : 'fail'}`}>
            <span
              class={`led ${dryRun.leak_check_passed ? 'led-ok' : 'led-danger'}`}
              aria-hidden="true"
            ></span>
            <div class="stack-tight" style="gap: 1px;">
              <span class="checklist-title">Plaintext Leak Scan</span>
              <span class="text-caption text-muted">
                {dryRun.leak_check_passed ? 'Zero plaintext secrets' : 'Leak findings detected'}
              </span>
            </div>
          </div>
        </div>

        {#if dryRun.errors.length > 0}
          <div class="inline-alert inline-alert-danger" role="alert">
            <Icon name="x-circle" size={15} />
            <div class="inline-alert-body stack-tight">
              {#each dryRun.errors as err, idx (idx)}
                <span>{err}</span>
              {/each}
            </div>
          </div>
        {/if}

        {#if dryRun.warnings.length > 0}
          <div class="inline-alert inline-alert-info">
            <Icon name="info" size={14} />
            <div class="inline-alert-body stack-tight">
              {#each dryRun.warnings as warn, idx (idx)}
                <span>{warn}</span>
              {/each}
            </div>
          </div>
        {/if}

        {#if dryRun.files.length > 0}
          <div class="table-wrap">
            <table>
              <thead>
                <tr>
                  <th scope="col">Signed Artifact</th>
                  <th scope="col">Status</th>
                  <th scope="col">Revision</th>
                  <th scope="col">.sig Prefix</th>
                  <th scope="col">Verification Details</th>
                </tr>
              </thead>
              <tbody>
                {#each dryRun.files as f (f.rel_path)}
                  <tr>
                    <td class="mono">
                      <div>{f.rel_path}</div>
                      <div class="text-caption text-muted">{f.rel_path}.sig</div>
                    </td>
                    <td>
                      <span class={`badge ${f.ok ? 'badge-ok' : 'badge-danger'}`}>
                        {f.ok ? 'Verified' : 'Error'}
                      </span>
                    </td>
                    <td class="mono">rev {f.revision}</td>
                    <td class="mono text-caption text-accent">
                      {f.signature_hex_prefix ? `${f.signature_hex_prefix}…` : '—'}
                    </td>
                    <td class={`text-small ${f.ok ? 'text-secondary' : 'text-danger'}`}>
                      {f.errors.join('; ') || 'Ed25519 detached signature verified'}
                    </td>
                  </tr>
                {/each}
              </tbody>
            </table>
          </div>
        {/if}
      </div>
    {/if}

    {#if lastPublish}
      <div class={`inline-alert ${lastPublish.pushed ? 'inline-alert-ok' : 'inline-alert-info'}`}>
        <Icon name={lastPublish.pushed ? 'check-circle' : 'git'} size={15} />
        <div class="inline-alert-body row section-bar grow">
          <span>
            {#if lastPublish.pushed}
              <strong>Published to GitHub</strong>
            {:else if lastPublish.committed}
              <strong>Committed Locally</strong> (not pushed yet)
            {:else}
              <strong>Publish Finished</strong>
            {/if}
            {#if lastPublish.commit_hash}
              · Commit <span class="mono">{lastPublish.commit_hash}</span>
            {/if}
            · {lastPublish.written_files.length} written, {lastPublish.deleted_files.length} deleted
          </span>
        </div>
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
          <Icon name="git" size={14} />
          {publishing ? 'Signing…' : 'Sign & Commit Only'}
        </button>
        <button
          class="btn btn-accent"
          type="button"
          disabled={publishing || !preview?.has_changes || !appState.key_status.exists}
          onclick={() => void handlePublish(true)}
        >
          <Icon name="upload" size={14} />
          {publishing ? 'Publishing…' : 'Sign & Push to GitHub'}
        </button>
      </div>
    </div>

    <!-- Timestamped Monospace Publish Console -->
    <div class="stack-tight">
      <div class="section-bar">
        <div class="row">
          <Icon name="terminal" size={13} />
          <span class="eyebrow">Publish Console</span>
          {#if logs.length > 0}
            <span class="badge mono">{logs.length}</span>
          {/if}
        </div>
        {#if logs.length > 0}
          <button class="btn btn-sm btn-ghost" type="button" onclick={() => (logs = [])}>
            Clear Log
          </button>
        {/if}
      </div>
      <div class="log-box selectable" role="log" aria-live="polite" aria-label="Publish console output">
        {#if logs.length === 0}
          <span class="text-muted">Ready. Run Dry-Run Verify or Sign &amp; Publish to inspect pipeline output.</span>
        {:else}
          {#each logs as entry (entry.id)}
            <div class={`log-line log-${entry.tone}`}>
              <span class="log-time">[{entry.time}]</span>
              <span>{entry.text}</span>
            </div>
          {/each}
        {/if}
      </div>
    </div>
  </section>
</div>

<style>
  ol.pipeline-bar {
    list-style: none;
  }

  .pipeline-step-title-row {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .disclosure-trigger {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    width: 100%;
    min-height: 28px;
    padding: 2px 0;
    background: transparent;
    border: 0;
    color: var(--text-primary);
    text-align: left;
  }

  .disclosure-trigger:hover {
    color: var(--accent-bright);
  }

  .disclosure-title {
    font-size: 12px;
    font-weight: 700;
  }

  .git-setup-grid {
    display: grid;
    grid-template-columns: 140px minmax(0, 1fr);
    gap: 10px;
  }

  .rev-bump {
    font-size: 11px;
    color: var(--accent-bright);
  }

  .checklist-grid {
    display: grid;
    grid-template-columns: repeat(3, minmax(0, 1fr));
    gap: 8px;
  }

  .checklist-item {
    display: flex;
    align-items: center;
    gap: 9px;
    padding: 8px 10px;
    border: 1px solid var(--border);
    border-radius: var(--radius);
    background: var(--bg-panel);
  }

  .checklist-item.ok {
    border-color: rgba(63, 207, 142, 0.3);
  }

  .checklist-item.warn {
    border-color: rgba(229, 169, 60, 0.35);
  }

  .checklist-item.fail {
    border-color: rgba(229, 91, 105, 0.4);
  }

  .checklist-title {
    font-size: 12px;
    font-weight: 700;
    color: var(--text-primary);
  }

  .log-line {
    display: flex;
    gap: 8px;
    align-items: baseline;
  }

  .log-time {
    color: var(--text-muted);
    flex: none;
    user-select: none;
  }

  .log-ok {
    color: #8ee8bc;
  }

  .log-warn {
    color: var(--warn);
  }

  .log-error {
    color: #f49ca5;
  }

  .log-info {
    color: var(--info);
  }

  .sr-only {
    position: absolute;
    width: 1px;
    height: 1px;
    padding: 0;
    margin: -1px;
    overflow: hidden;
    clip-path: inset(50%);
    white-space: nowrap;
    border: 0;
  }

  @media (max-width: 960px) {
    .git-setup-grid,
    .checklist-grid {
      grid-template-columns: minmax(0, 1fr);
    }
  }
</style>
