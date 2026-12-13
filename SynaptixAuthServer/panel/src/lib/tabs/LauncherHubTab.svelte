<script lang="ts">
  import type {
    LauncherHubDto,
    LauncherRemoteConfig,
    LauncherUpdateSpec,
    PatchPublishResult,
    RemoteGateEntry,
    RemoteNewsItem,
  } from '../types';
  import { errorText, isTauri, tauriInvoke, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';

  interface Props {
    api: AuthApiClient;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let { api, onNotify }: Props = $props();

  let hub = $state<LauncherHubDto | null>(null);
  let formConfig = $state<LauncherRemoteConfig | null>(null);
  let jsonDraft = $state('');
  let advancedJson = $state(false);
  let saving = $state(false);

  // 1-Click Client Patch Publisher state
  let patchSourceDir = $state('');
  let patchVersion = $state('v1.0.1');
  let patchBusy = $state(false);
  let patchResult = $state<PatchPublishResult | null>(null);

  // 1-Click Launcher Self-Update Publisher state
  let launcherExePath = $state('');
  let launcherUpdateVer = $state('0.5.1');
  let launcherBaseUrl = $state('');
  let launcherUpdateBusy = $state(false);

  function cloneConfig(cfg: LauncherRemoteConfig): LauncherRemoteConfig {
    return {
      ...cfg,
      news: (cfg.news ?? []).map((n) => ({ ...n })),
      gates: (cfg.gates ?? []).map((g) => ({ ...g })),
    };
  }

  function syncFromDto(res: LauncherHubDto) {
    hub = res;
    formConfig = cloneConfig(res.config);
    jsonDraft = JSON.stringify(res.config, null, 2);
  }

  async function loadHub() {
    try {
      const res = await api.request<LauncherHubDto>('/api/v1/launcher-hub');
      syncFromDto(res);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  $effect(() => {
    loadHub();
  });

  function toggleMode() {
    if (advancedJson) {
      try {
        const parsed = JSON.parse(jsonDraft) as LauncherRemoteConfig;
        formConfig = cloneConfig(parsed);
        advancedJson = false;
      } catch (e) {
        onNotify(`Invalid JSON: ${String(e)}`, true);
      }
    } else {
      if (formConfig) {
        jsonDraft = JSON.stringify(formConfig, null, 2);
      }
      advancedJson = true;
    }
  }

  async function saveAndSign() {
    saving = true;
    try {
      const payload = advancedJson ? JSON.parse(jsonDraft) : formConfig;
      if (!payload) return;
      const res = await api.request<LauncherHubDto>('/api/v1/launcher-hub/config', {
        method: 'PUT',
        body: JSON.stringify(payload),
      });
      syncFromDto(res);
      onNotify('Saved & Ed25519-signed /launcher/remote.json');
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      saving = false;
    }
  }

  async function rotateKeys() {
    const ok = await confirmAction({
      title: 'Rotate the launcher signing key?',
      message: 'Every launcher already installed pins the current public key. After rotation they reject remote.json and patch manifests until a launcher built with the new key is distributed. This cannot be undone without a backup of the old key file.',
      confirmLabel: 'Rotate keypair',
      danger: true,
      typeToConfirm: 'ROTATE',
    });
    if (!ok) return;
    try {
      const res = await api.request<LauncherHubDto>('/api/v1/launcher-hub/keygen', { method: 'POST' });
      syncFromDto(res);
      onNotify('Rotated Ed25519 keypair & re-signed remote.json');
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  function addNewsItem() {
    if (!formConfig) return;
    const today = new Date().toISOString().slice(0, 10);
    const next: RemoteNewsItem = { tag: 'UPDATE', date: today, title: '', body: '', url: '' };
    formConfig.news = [...formConfig.news, next];
  }

  function removeNewsItem(idx: number) {
    if (!formConfig) return;
    formConfig.news = formConfig.news.filter((_, i) => i !== idx);
  }

  function addGate() {
    if (!formConfig) return;
    const next: RemoteGateEntry = { name: 'Novus', ip: '127.0.0.1', port: 10001 };
    formConfig.gates = [...formConfig.gates, next];
  }

  function removeGate(idx: number) {
    if (!formConfig) return;
    formConfig.gates = formConfig.gates.filter((_, i) => i !== idx);
  }

  function fmtBytes(bytes: number): string {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  async function publishPatch() {
    if (!patchSourceDir.trim() || !patchVersion.trim()) {
      onNotify('Source folder and version tag are required', true);
      return;
    }
    patchBusy = true;
    try {
      const res = await tauriInvoke<PatchPublishResult>('publish_client_patch', {
        sourceDir: patchSourceDir.trim(),
        version: patchVersion.trim(),
      });
      patchResult = res;
      onNotify(`Published patch ${res.version} (${res.file_count} files, ${fmtBytes(res.total_bytes)})`);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      patchBusy = false;
    }
  }

  async function publishLauncherSelfUpdate() {
    if (!launcherExePath.trim() || !launcherUpdateVer.trim() || !formConfig) return;
    launcherUpdateBusy = true;
    try {
      const spec = await tauriInvoke<LauncherUpdateSpec>('publish_launcher_update', {
        exePath: launcherExePath.trim(),
        version: launcherUpdateVer.trim(),
        publicBaseUrl: launcherBaseUrl.trim(),
      });
      formConfig.launcher_version = spec.version;
      formConfig.launcher_update = spec;
      await saveAndSign();
      onNotify(`Published Launcher self-update v${spec.version} (${fmtBytes(spec.size)})`);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      launcherUpdateBusy = false;
    }
  }
</script>

<div class="stack">
  <!-- Top Key & Save Bar -->
  <div class="card section-bar">
    <div>
      <h2 class="card-title">Launcher Signing Key</h2>
      <div class="mono text-small text-accent hint-spacing select-all">
        {hub?.public_key_hex ?? 'Loading...'}
      </div>
      <div class="text-caption text-muted hint-spacing">
        Endpoints: <span class="mono">/launcher/remote.json</span> · <span class="mono">/launcher/remote.json.sig</span> · <span class="mono">/launcher/race-online.json</span>
        {#if hub} · Sig: <span class="mono">{hub.sig_hex.slice(0, 20)}...</span>{/if}
      </div>
    </div>
    <div class="actions">
      <button class="btn" onclick={toggleMode}>
        {advancedJson ? 'Visual Form' : 'Advanced JSON'}
      </button>
      <button class="btn" onclick={() => hub && navigator.clipboard.writeText(hub.public_key_hex).then(() => onNotify('Copied public key'))}>
        Copy PubKey
      </button>
      <button class="btn btn-danger" onclick={rotateKeys}>Rotate Keypair</button>
      <button class="btn btn-accent" disabled={saving || !formConfig} onclick={saveAndSign}>
        {saving ? 'Saving...' : 'Save & Sign `remote.json`'}
      </button>
    </div>
  </div>

  <!-- 1-Click Client Patch Publisher -->
  <div class="card stack">
    <div class="section-bar">
      <div>
        <h2 class="card-title">Client Patch Publisher</h2>
        <div class="text-caption text-muted">
          Scans source folder, copies into <span class="mono">patches/&lt;version&gt;/</span>, generates SHA-256 <span class="mono">manifest.json</span>, and signs <span class="mono">manifest.json.sig</span>.
        </div>
      </div>
      {#if !isTauri()}
        <span class="badge badge-warn">Desktop Tauri Required</span>
      {/if}
    </div>

    <div class="actions">
      <input
        class="input mono grow-double control-flex"
        aria-label="Patch source folder"
        placeholder="Source folder (e.g. D:\RF_Client_Patch_Files)"
        bind:value={patchSourceDir}
      />
      <input
        class="input mono control-short"
        aria-label="Patch version"
        placeholder="Version (v1.0.1)"
        bind:value={patchVersion}
      />
      <button
        class="btn btn-accent"
        disabled={!isTauri() || patchBusy || !patchSourceDir.trim() || !patchVersion.trim()}
        onclick={publishPatch}
      >
        {patchBusy ? 'Building & Signing...' : 'Build & Sign Patch'}
      </button>
    </div>

    {#if patchResult}
      <div class="inset-block stack-tight text-small">
        <div>
          <span class="badge badge-ok">PUBLISHED {patchResult.version}</span>
          <span class="mono offset-inline">{patchResult.file_count} files · {fmtBytes(patchResult.total_bytes)}</span>
        </div>
        <div class="mono text-caption text-accent select-all">
          URL: {patchResult.manifest_url}
        </div>
        <div class="mono text-caption text-muted">
          Sig: {patchResult.sig_hex.slice(0, 32)}... · {patchResult.manifest_path}
        </div>
      </div>
    {/if}
  </div>

  <!-- 1-Click Launcher Self-Update Publisher -->
  <div class="card stack">
    <h2 class="card-title">Launcher Self-Update Publisher</h2>
    <div class="actions">
      <input class="input mono grow-double control-flex" aria-label="Launcher executable path" placeholder="Path to SynaptixLauncher.exe" bind:value={launcherExePath} />
      <input class="input mono control-short" aria-label="Launcher update version" placeholder="0.5.1" bind:value={launcherUpdateVer} />
      <input class="input mono grow control-flex" aria-label="Public base URL" placeholder="Public base URL (https://auth.yourdomain.com)" bind:value={launcherBaseUrl} />
      <button
        class="btn btn-accent"
        disabled={!isTauri() || launcherUpdateBusy || !formConfig}
        onclick={publishLauncherSelfUpdate}
      >
        {launcherUpdateBusy ? 'Publishing...' : 'Publish & Sign Self-Update'}
      </button>
    </div>
    {#if formConfig?.launcher_update}
      <div class="mono text-caption text-muted">
        Active Offer: v{formConfig.launcher_update.version} · {fmtBytes(formConfig.launcher_update.size)} · SHA256 {formConfig.launcher_update.sha256.slice(0, 16)}...
      </div>
    {/if}
  </div>

  {#if advancedJson}
    <div class="card editor-panel stack">
      <div class="text-small text-secondary">Raw <span class="mono">remote.json</span> Editor</div>
      <textarea
        class="textarea mono config-editor"
        aria-label="Raw remote configuration"
        bind:value={jsonDraft}
      ></textarea>
    </div>
  {:else if formConfig}
    <!-- URLs & General -->
    <div class="card stack">
      <h2 class="card-title">Community & Service URLs</h2>
      <div class="split-even">
        <label class="field">
          Website URL
          <input class="input" placeholder="https://example.com" bind:value={formConfig.website_url} />
        </label>
        <label class="field">
          Register URL
          <input class="input" placeholder="https://example.com/register" bind:value={formConfig.register_url} />
        </label>
        <label class="field">
          Support URL
          <input class="input" placeholder="https://example.com/support" bind:value={formConfig.support_url} />
        </label>
        <label class="field">
          Discord URL
          <input class="input" placeholder="https://discord.gg/..." bind:value={formConfig.discord_url} />
        </label>
        <label class="field">
          Patch Base URL
          <input class="input" placeholder="http://127.0.0.1:28080/patches" bind:value={formConfig.patch_url} />
        </label>
        <label class="field">
          Forgot Password URL
          <input class="input" placeholder="https://example.com/forgot" bind:value={formConfig.forgot_url} />
        </label>
      </div>
    </div>

    <!-- Gates -->
    <div class="card stack">
      <div class="section-bar">
        <h2 class="card-title">Login Gates ({formConfig.gates.length})</h2>
        <button class="btn" onclick={addGate}>+ Add Gate</button>
      </div>
      {#if formConfig.gates.length === 0}
        <div class="text-small text-muted">No gates configured.</div>
      {:else}
        <div class="stack">
          {#each formConfig.gates as gate, idx}
            <div class="actions">
              <input class="input grow control-short" aria-label={`Gate ${idx + 1} name`} placeholder="Gate Name" bind:value={gate.name} />
              <input class="input mono grow control-short" aria-label={`Gate ${idx + 1} host`} placeholder="IP / Host" bind:value={gate.ip} />
              <input class="input mono control-short" aria-label={`Gate ${idx + 1} port`} type="number" placeholder="Port" bind:value={gate.port} />
              <button class="btn btn-danger" onclick={() => removeGate(idx)}>Remove</button>
            </div>
          {/each}
        </div>
      {/if}
    </div>

    <!-- News Items -->
    <div class="card stack">
      <div class="section-bar">
        <h2 class="card-title">Launcher News Feed ({formConfig.news.length})</h2>
        <button class="btn" onclick={addNewsItem}>+ Add News</button>
      </div>
      {#if formConfig.news.length === 0}
        <div class="text-small text-muted">No news items configured.</div>
      {:else}
        <div class="stack">
          {#each formConfig.news as item, idx}
            <div class="inset-block stack">
              <div class="actions">
                <input class="input control-short" aria-label={`News ${idx + 1} tag`} placeholder="Tag" bind:value={item.tag} />
                <input class="input mono control-short" aria-label={`News ${idx + 1} date`} placeholder="YYYY-MM-DD" bind:value={item.date} />
                <input class="input grow control-flex" aria-label={`News ${idx + 1} headline`} placeholder="Headline title" bind:value={item.title} />
                <button class="btn btn-danger" onclick={() => removeNewsItem(idx)}>Remove</button>
              </div>
              <input class="input" aria-label={`News ${idx + 1} link URL`} placeholder="Link URL (optional)" bind:value={item.url} />
              <textarea class="textarea" aria-label={`News ${idx + 1} body`} rows="2" placeholder="News body..." bind:value={item.body}></textarea>
            </div>
          {/each}
        </div>
      {/if}
    </div>
  {/if}
</div>
