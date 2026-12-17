import type {
  AppStateDto,
  CreateStudioLicenseInput,
  CustomerLicenseViewDto,
  DryRunResultDto,
  KeyStatusDto,
  PublishPreviewDto,
  PublishResultDto,
  RepoStatusDto,
  StagedFileDiffDto,
  StudioLicenseViewDto,
  UpdateStudioLicenseInput,
  UpsertCustomerInput,
} from './types';
import { CUSTOMER_SLUG_PATTERN, MAX_AUTH_SERVER_USERS, nowUnixSeconds } from './format';

export function isTauri(): boolean {
  return typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;
}

async function tauriInvoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<T>(cmd, args);
}

/**
 * Svelte 5 `$state` proxy-safe deep clone helper.
 * NEVER use `structuredClone` here — reactive proxies throw `DataCloneError`.
 */
function cloneJson<T>(value: T): T {
  return JSON.parse(JSON.stringify(value)) as T;
}

function cloneState(s: AppStateDto): AppStateDto {
  const plain = cloneJson(s);
  return {
    ...plain,
    config: { ...plain.config },
    key_status: { ...plain.key_status },
    repo_status: { ...plain.repo_status },
    studio_entries: plain.studio_entries.map((entry) => ({
      ...entry,
      features: [...entry.features],
    })),
    customers: plain.customers.map((customer) => ({
      ...customer,
      server_hwid_hashes: [...customer.server_hwid_hashes],
      plaintext_server_hwids: [...customer.plaintext_server_hwids],
      extra_hwid_hashes: [...customer.extra_hwid_hashes],
      guard_allowed_mods: [...customer.guard_allowed_mods],
    })),
    load_warnings: [...plain.load_warnings],
  };
}

// ---------------------------------------------------------------------------
// Public IPC API (1:1 with src-tauri/src/commands.rs)
// ---------------------------------------------------------------------------

export async function getAppState(): Promise<AppStateDto> {
  if (!isTauri()) return mockGetAppState();
  return tauriInvoke<AppStateDto>('get_app_state');
}

export async function saveConfig(
  repo_path: string,
  signing_key_path: string
): Promise<AppStateDto> {
  if (!isTauri()) return mockSaveConfig(repo_path, signing_key_path);
  return tauriInvoke<AppStateDto>('save_config', { repo_path, signing_key_path });
}

export async function generateMasterKey(): Promise<KeyStatusDto> {
  if (!isTauri()) return mockGenerateMasterKey();
  return tauriInvoke<KeyStatusDto>('generate_master_key');
}

export async function initLicenseRepo(target_dir: string): Promise<RepoStatusDto> {
  if (!isTauri()) return mockInitLicenseRepo(target_dir);
  return tauriInvoke<RepoStatusDto>('init_license_repo', { target_dir });
}

export async function setupGitRepository(
  repoPath: string,
  branch: string,
  remoteUrl: string
): Promise<AppStateDto> {
  if (!isTauri()) return mockSetupGitRepository(repoPath, branch, remoteUrl);
  return tauriInvoke<AppStateDto>('setup_git_repository', {
    repo_path: repoPath,
    branch,
    remote_url: remoteUrl,
  });
}

export async function createStudioLicense(input: CreateStudioLicenseInput): Promise<AppStateDto> {
  if (!isTauri()) return mockCreateStudioLicense(input);
  return tauriInvoke<AppStateDto>('create_studio_license', { input });
}

export async function updateStudioLicense(input: UpdateStudioLicenseInput): Promise<AppStateDto> {
  if (!isTauri()) return mockUpdateStudioLicense(input);
  return tauriInvoke<AppStateDto>('update_studio_license', { input });
}

export async function upsertCustomerLicense(input: UpsertCustomerInput): Promise<AppStateDto> {
  if (!isTauri()) return mockUpsertCustomerLicense(input);
  return tauriInvoke<AppStateDto>('upsert_customer_license', { input });
}

export async function deleteCustomerLicense(customer_id: string): Promise<AppStateDto> {
  if (!isTauri()) return mockDeleteCustomerLicense(customer_id);
  return tauriInvoke<AppStateDto>('delete_customer_license', { customer_id });
}

export async function previewPublish(): Promise<PublishPreviewDto> {
  if (!isTauri()) return mockPreviewPublish();
  return tauriInvoke<PublishPreviewDto>('preview_publish');
}

export async function dryRunVerify(): Promise<DryRunResultDto> {
  if (!isTauri()) return mockDryRunVerify();
  return tauriInvoke<DryRunResultDto>('dry_run_verify');
}

export async function signAndPublish(
  commit_message: string,
  push: boolean
): Promise<PublishResultDto> {
  if (!isTauri()) return mockSignAndPublish(commit_message, push);
  return tauriInvoke<PublishResultDto>('sign_and_publish', { commit_message, push });
}

export async function discardStagedChanges(): Promise<AppStateDto> {
  if (!isTauri()) return mockDiscardStagedChanges();
  return tauriInvoke<AppStateDto>('discard_staged_changes');
}

// ---------------------------------------------------------------------------
// Non-Tauri browser preview mock (active ONLY when __TAURI_INTERNALS__ absent)
// Contains zero real keys, zero real HWIDs, and zero secrets.
// ---------------------------------------------------------------------------

const MOCK_KEY_ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';

function randomHex(byteLen: number): string {
  const bytes = new Uint8Array(byteLen);
  crypto.getRandomValues(bytes);
  return Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
}

function randomPreviewKey(): string {
  const groups: string[] = [];
  const bytes = new Uint8Array(16);
  crypto.getRandomValues(bytes);
  for (let g = 0; g < 4; g++) {
    let chunk = '';
    for (let i = 0; i < 4; i++) {
      chunk += MOCK_KEY_ALPHABET[bytes[g * 4 + i] % MOCK_KEY_ALPHABET.length];
    }
    groups.push(chunk);
  }
  return ['SYN', ...groups].join('-');
}

async function previewSaltedHash(salt: string, value: string): Promise<string> {
  const payload = `SYNAPTIX-LIC-V1|${salt}|${value.trim().toUpperCase()}`;
  const encoded = new TextEncoder().encode(payload);
  const digest = await crypto.subtle.digest('SHA-256', encoded);
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, '0')).join('');
}

function maskPreviewHwid(raw: string): string {
  const clean = raw.trim().toUpperCase();
  if (clean.length <= 6) return '***';
  return `${clean.slice(0, 3)}***${clean.slice(-3)}`;
}

function validatePreviewRemoteUrl(rawUrl: string): string | null {
  const url = rawUrl.trim();
  if (!url) return null;
  if (/ghp_|github_pat_/i.test(url)) {
    return 'Refusing remote URL containing an embedded GitHub token. Use a clean HTTPS or SSH URL instead.';
  }
  if (/^https?:\/\/[^/\s]+@/i.test(url)) {
    return 'Refusing HTTP(S) remote URL with embedded credentials (user@host). Use Windows Credential Manager or SSH.';
  }
  if (!/^(https:\/\/|git@)/i.test(url)) {
    return 'Remote URL must start with https:// or git@ (SSH).';
  }
  return null;
}

interface MockStore {
  state: AppStateDto;
  diskStudioJson: string;
  diskCustomers: Record<string, string>;
}

function serializeStudioJson(state: AppStateDto, revOverride?: number): string {
  return (
    JSON.stringify(
      {
        schema: 1,
        product: 'studio',
        revision: revOverride ?? state.studio_revision,
        generated_at: state.studio_generated_at,
        offline_grace_hours: state.studio_offline_grace_hours,
        entries: state.studio_entries.map((e) => ({
          id: e.id,
          label: e.label,
          status: e.status,
          tier: e.tier,
          salt: e.salt,
          key_hash: e.key_hash,
          hwid_hash: e.hwid_hash,
          expires_at: e.expires_at,
          features: e.features,
        })),
      },
      null,
      2
    ) + '\n'
  );
}

function serializeCustomerJson(c: CustomerLicenseViewDto, revOverride?: number): string {
  return (
    JSON.stringify(
      {
        schema: 1,
        customer_id: c.customer_id,
        display_name: c.display_name,
        status: c.status,
        revision: revOverride ?? c.revision,
        generated_at: c.generated_at,
        expires_at: c.expires_at,
        offline_grace_hours: c.offline_grace_hours,
        salt: c.salt,
        server_hwid_hashes: c.server_hwid_hashes,
        products: {
          launcher: { enabled: c.launcher_enabled, message: c.launcher_message },
          auth_server: { enabled: c.auth_enabled, max_users: c.auth_max_users },
          guard_server: { enabled: c.guard_enabled, allowed_mods: c.guard_allowed_mods },
          website: { enabled: c.website_enabled },
        },
      },
      null,
      2
    ) + '\n'
  );
}

let mockStore: MockStore | null = null;

function ensureMockStore(): MockStore {
  if (mockStore) return mockStore;
  const now = nowUnixSeconds();
  const baseState: AppStateDto = {
    config: {
      repo_path: 'C:\\Users\\Operator\\synaptix-licenses',
      signing_key_path: 'C:\\Users\\Operator\\.synaptix-keys\\license-master.key',
      vault_path: 'C:\\Users\\Operator\\AppData\\Roaming\\SynaptixLicenseManager\\vault.json',
      config_path: 'C:\\Users\\Operator\\AppData\\Roaming\\SynaptixLicenseManager\\config.json',
    },
    key_status: {
      path: 'C:\\Users\\Operator\\.synaptix-keys\\license-master.key',
      exists: false,
      public_key_hex: null,
      fingerprint: null,
      error: null,
    },
    repo_status: {
      path: 'C:\\Users\\Operator\\synaptix-licenses',
      exists: true,
      is_git_repo: true,
      has_gitattributes: true,
      gitattributes_valid: true,
      has_studio_file: true,
      git_branch: 'main',
      git_remote_url: 'https://github.com/Nyx0xX/synaptix-licenses.git',
      git_dirty: false,
      error: null,
    },
    studio_revision: 1,
    studio_generated_at: now - 3600,
    studio_offline_grace_hours: 72,
    studio_entries: [
      {
        id: 'stu_preview01',
        label: 'Aether Forge (Preview)',
        status: 'active',
        tier: 'pro',
        salt: randomHex(16),
        key_hash: randomHex(32),
        hwid_hash: randomHex(32),
        expires_at: now + 9 * 86400,
        features: ['edf-editor', 'bsp-viewer', 'batch-export'],
        plaintext_key: null,
        plaintext_hwid: null,
        masked_hwid: 'PRE***M01',
        notes: 'Synthetic browser preview entry expiring within 14d.',
        created_at: now - 21 * 86400,
      },
      {
        id: 'stu_preview02',
        label: 'Obsidian Labs (Preview)',
        status: 'active',
        tier: 'enterprise',
        salt: randomHex(16),
        key_hash: randomHex(32),
        hwid_hash: randomHex(32),
        expires_at: 0,
        features: ['edf-editor', 'bsp-viewer', 'map-tools', 'plugin-sdk'],
        plaintext_key: null,
        plaintext_hwid: null,
        masked_hwid: 'PRE***M02',
        notes: 'Synthetic browser preview lifetime entry.',
        created_at: now - 45 * 86400,
      },
    ],
    customers: [
      {
        customer_id: 'preview-realm',
        display_name: 'Preview Realm (Browser Mock)',
        status: 'active',
        revision: 1,
        generated_at: now - 3600,
        expires_at: now + 90 * 86400,
        offline_grace_hours: 24,
        salt: randomHex(16),
        server_hwid_hashes: [randomHex(32)],
        plaintext_server_hwids: ['PREVIEW-HOST-01'],
        extra_hwid_hashes: [],
        launcher_enabled: true,
        launcher_message: '',
        auth_enabled: true,
        auth_max_users: 1000,
        guard_enabled: true,
        guard_allowed_mods: ['AutoLoot', 'MountSystem'],
        website_enabled: true,
        notes: 'Synthetic browser preview entry (not persisted).',
      },
    ],
    has_staged_changes: false,
    staged_change_count: 0,
    last_created_studio_id: null,
    max_auth_server_users: MAX_AUTH_SERVER_USERS,
    load_warnings: [
      'Browser preview mode active (Tauri runtime not detected). Actions operate on in-memory mock data.',
    ],
  };

  const diskCustomers: Record<string, string> = {};
  for (const c of baseState.customers) {
    diskCustomers[c.customer_id] = serializeCustomerJson(c);
  }
  mockStore = {
    state: baseState,
    diskStudioJson: serializeStudioJson(baseState),
    diskCustomers,
  };
  return mockStore;
}

function recomputeMockDiffs(store: MockStore): StagedFileDiffDto[] {
  const files: StagedFileDiffDto[] = [];
  const currentStudio = serializeStudioJson(store.state);
  if (currentStudio !== store.diskStudioJson) {
    files.push({
      rel_path: 'v1/studio/licenses.json',
      change_kind: 'modified',
      disk_revision: store.state.studio_revision,
      next_revision: store.state.studio_revision + 1,
      before_json: store.diskStudioJson,
      staged_json: serializeStudioJson(store.state, store.state.studio_revision + 1),
      leak_findings: [],
    });
  }

  const seen = new Set<string>();
  for (const c of store.state.customers) {
    seen.add(c.customer_id);
    const before = store.diskCustomers[c.customer_id];
    const current = serializeCustomerJson(c);
    if (!before) {
      files.push({
        rel_path: `v1/customers/${c.customer_id}.json`,
        change_kind: 'created',
        disk_revision: null,
        next_revision: Math.max(1, c.revision + 1),
        before_json: '',
        staged_json: serializeCustomerJson(c, Math.max(1, c.revision + 1)),
        leak_findings: [],
      });
    } else if (before !== current) {
      files.push({
        rel_path: `v1/customers/${c.customer_id}.json`,
        change_kind: 'modified',
        disk_revision: c.revision,
        next_revision: c.revision + 1,
        before_json: before,
        staged_json: serializeCustomerJson(c, c.revision + 1),
        leak_findings: [],
      });
    }
  }

  for (const id of Object.keys(store.diskCustomers)) {
    if (!seen.has(id)) {
      files.push({
        rel_path: `v1/customers/${id}.json`,
        change_kind: 'deleted',
        disk_revision: 1,
        next_revision: null,
        before_json: store.diskCustomers[id],
        staged_json: '',
        leak_findings: [],
      });
    }
  }

  store.state.staged_change_count = files.length;
  store.state.has_staged_changes = files.length > 0;
  return files;
}

async function mockGetAppState(): Promise<AppStateDto> {
  const store = ensureMockStore();
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockSaveConfig(repo_path: string, signing_key_path: string): Promise<AppStateDto> {
  const store = ensureMockStore();
  store.state.config.repo_path = repo_path.trim();
  store.state.config.signing_key_path = signing_key_path.trim();
  store.state.repo_status.path = repo_path.trim();
  store.state.key_status.path = signing_key_path.trim();
  return cloneState(store.state);
}

async function mockGenerateMasterKey(): Promise<KeyStatusDto> {
  const store = ensureMockStore();
  if (store.state.key_status.exists) {
    throw new Error('Master signing key already exists. Refusing to overwrite.');
  }
  const pub = randomHex(32);
  store.state.key_status = {
    path: store.state.config.signing_key_path,
    exists: true,
    public_key_hex: pub,
    fingerprint: pub.slice(0, 16).toUpperCase().match(/.{1,4}/g)?.join(':') ?? pub.slice(0, 16),
    error: null,
  };
  return cloneJson(store.state.key_status);
}

async function mockInitLicenseRepo(target_dir: string): Promise<RepoStatusDto> {
  const store = ensureMockStore();
  store.state.config.repo_path = target_dir.trim();
  store.state.repo_status = {
    ...store.state.repo_status,
    path: target_dir.trim(),
    exists: true,
    has_gitattributes: true,
    gitattributes_valid: true,
    has_studio_file: true,
    error: null,
  };
  return cloneJson(store.state.repo_status);
}

async function mockSetupGitRepository(
  repoPath: string,
  branch: string,
  remoteUrl: string
): Promise<AppStateDto> {
  const store = ensureMockStore();
  const cleanPath = repoPath.trim();
  if (!cleanPath) {
    throw new Error('Repository directory path is required.');
  }
  const cleanBranch = branch.trim() || 'main';
  if (!/^[A-Za-z0-9._/-]+$/.test(cleanBranch)) {
    throw new Error('Invalid Git branch name.');
  }
  const cleanRemote = remoteUrl.trim();
  if (cleanRemote) {
    const err = validatePreviewRemoteUrl(cleanRemote);
    if (err) throw new Error(err);
  }
  store.state.config.repo_path = cleanPath;
  store.state.repo_status = {
    ...store.state.repo_status,
    path: cleanPath,
    exists: true,
    is_git_repo: true,
    git_branch: cleanBranch,
    git_remote_url: cleanRemote || store.state.repo_status.git_remote_url,
    error: null,
  };
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockCreateStudioLicense(input: CreateStudioLicenseInput): Promise<AppStateDto> {
  const store = ensureMockStore();
  if (!input.label.trim()) throw new Error('License label is required.');
  if (!input.hwid.trim()) throw new Error('Buyer HWID is required.');
  const salt = randomHex(16);
  const key = randomPreviewKey();
  const id = `stu_${randomHex(6)}`;
  const entry: StudioLicenseViewDto = {
    id,
    label: input.label.trim(),
    status: 'active',
    tier: input.tier.trim() || 'standard',
    salt,
    key_hash: await previewSaltedHash(salt, key),
    hwid_hash: await previewSaltedHash(salt, input.hwid),
    expires_at: input.expires_at,
    features: [...input.features],
    plaintext_key: key,
    plaintext_hwid: input.hwid.trim().toUpperCase(),
    masked_hwid: maskPreviewHwid(input.hwid),
    notes: input.notes,
    created_at: nowUnixSeconds(),
  };
  store.state.studio_entries = [entry, ...store.state.studio_entries];
  store.state.last_created_studio_id = id;
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockUpdateStudioLicense(input: UpdateStudioLicenseInput): Promise<AppStateDto> {
  const store = ensureMockStore();
  const target = store.state.studio_entries.find((e) => e.id === input.id);
  if (!target) throw new Error(`Studio license '${input.id}' not found.`);
  if (input.label != null) target.label = input.label.trim();
  if (input.tier != null) target.tier = input.tier.trim();
  if (input.status != null) target.status = input.status;
  if (input.expires_at != null) target.expires_at = input.expires_at;
  if (input.features != null) target.features = [...input.features];
  if (input.notes != null) target.notes = input.notes;
  if (input.hwid != null && input.hwid.trim()) {
    target.hwid_hash = await previewSaltedHash(target.salt, input.hwid);
    target.plaintext_hwid = input.hwid.trim().toUpperCase();
    target.masked_hwid = maskPreviewHwid(input.hwid);
  }
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockUpsertCustomerLicense(input: UpsertCustomerInput): Promise<AppStateDto> {
  const store = ensureMockStore();
  const slug = input.customer_id.trim();
  if (!CUSTOMER_SLUG_PATTERN.test(slug)) {
    throw new Error('Customer ID must match [a-z0-9_-]+.');
  }
  if (input.auth_max_users > MAX_AUTH_SERVER_USERS) {
    throw new Error(`AuthServer max_users cannot exceed ${MAX_AUTH_SERVER_USERS}.`);
  }
  const existingIdx = store.state.customers.findIndex((c) => c.customer_id === slug);
  const existing = existingIdx >= 0 ? store.state.customers[existingIdx] : null;
  const salt = existing?.salt ?? randomHex(16);
  const normalizedHwids = input.server_hwids.map((h) => h.trim().toUpperCase()).filter(Boolean);
  const computedHashes = await Promise.all(normalizedHwids.map((h) => previewSaltedHash(salt, h)));
  const allHashes = Array.from(new Set([...computedHashes, ...input.extra_hwid_hashes]));

  const updated: CustomerLicenseViewDto = {
    customer_id: slug,
    display_name: input.display_name.trim() || slug,
    status: input.status,
    revision: existing?.revision ?? 0,
    generated_at: existing?.generated_at ?? 0,
    expires_at: input.expires_at,
    offline_grace_hours: input.offline_grace_hours,
    salt,
    server_hwid_hashes: allHashes,
    plaintext_server_hwids: normalizedHwids,
    extra_hwid_hashes: [...input.extra_hwid_hashes],
    launcher_enabled: input.launcher_enabled,
    launcher_message: input.launcher_message,
    auth_enabled: input.auth_enabled,
    auth_max_users: input.auth_max_users,
    guard_enabled: input.guard_enabled,
    guard_allowed_mods: [...input.guard_allowed_mods],
    website_enabled: input.website_enabled,
    notes: input.notes,
  };

  if (existingIdx >= 0) {
    store.state.customers[existingIdx] = updated;
  } else {
    store.state.customers = [...store.state.customers, updated];
  }
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockDeleteCustomerLicense(customer_id: string): Promise<AppStateDto> {
  const store = ensureMockStore();
  store.state.customers = store.state.customers.filter((c) => c.customer_id !== customer_id);
  recomputeMockDiffs(store);
  return cloneState(store.state);
}

async function mockPreviewPublish(): Promise<PublishPreviewDto> {
  const store = ensureMockStore();
  const files = recomputeMockDiffs(store);
  return {
    files,
    warnings: store.state.key_status.exists
      ? []
      : ['Signing key not generated yet. Generate a master key before publishing.'],
    leak_check_passed: files.every((f) => f.leak_findings.length === 0),
    has_changes: files.length > 0,
  };
}

async function mockDryRunVerify(): Promise<DryRunResultDto> {
  const store = ensureMockStore();
  const files = recomputeMockDiffs(store);
  const keyOk = store.state.key_status.exists;
  const errors = keyOk ? [] : ['Master signing key is missing.'];
  return {
    passed: keyOk,
    key_ok: keyOk,
    gitattributes_ok: store.state.repo_status.gitattributes_valid,
    leak_check_passed: true,
    public_key_hex: store.state.key_status.public_key_hex,
    files: files.map((f) => ({
      rel_path: f.rel_path,
      ok: keyOk,
      revision: f.next_revision ?? f.disk_revision ?? 1,
      signature_hex_prefix: keyOk ? randomHex(8) : null,
      errors: keyOk ? [] : ['Cannot sign without master key.'],
    })),
    errors,
    warnings: ['Browser mock verification (no disk files modified).'],
  };
}

async function mockSignAndPublish(
  commit_message: string,
  push: boolean
): Promise<PublishResultDto> {
  const store = ensureMockStore();
  if (!store.state.key_status.exists) {
    throw new Error('Generate or configure a master signing key before publishing.');
  }
  const files = recomputeMockDiffs(store);
  if (files.length === 0) {
    throw new Error('No staged license changes to publish.');
  }
  const now = nowUnixSeconds();
  const written: string[] = [];
  const deleted: string[] = [];

  for (const f of files) {
    if (f.rel_path === 'v1/studio/licenses.json') {
      store.state.studio_revision = f.next_revision ?? store.state.studio_revision + 1;
      store.state.studio_generated_at = now;
      store.diskStudioJson = serializeStudioJson(store.state);
      written.push(f.rel_path, `${f.rel_path}.sig`);
    } else if (f.change_kind === 'deleted') {
      const id = f.rel_path.replace('v1/customers/', '').replace('.json', '');
      delete store.diskCustomers[id];
      deleted.push(f.rel_path, `${f.rel_path}.sig`);
    } else {
      const id = f.rel_path.replace('v1/customers/', '').replace('.json', '');
      const c = store.state.customers.find((item) => item.customer_id === id);
      if (c) {
        c.revision = f.next_revision ?? c.revision + 1;
        c.generated_at = now;
        store.diskCustomers[id] = serializeCustomerJson(c);
        written.push(f.rel_path, `${f.rel_path}.sig`);
      }
    }
  }
  recomputeMockDiffs(store);
  const hash = randomHex(4);
  const branch = store.state.repo_status.git_branch || 'main';
  const logs = [
    `[mock] Signed ${written.length / 2} JSON file(s) with Ed25519 master key`,
    `[mock] Verified detached .sig files against embedded public key`,
    `[mock] git commit -m "${commit_message.trim() || 'Update Synaptix licenses'}" -> ${hash}`,
    ...(push
      ? [`[mock] git push -u origin ${branch} -> OK`]
      : ['[mock] Push skipped (commit-only mode)']),
  ];
  return {
    success: true,
    committed: true,
    pushed: push,
    commit_hash: hash,
    written_files: written,
    deleted_files: deleted,
    logs,
    state: cloneState(store.state),
  };
}

async function mockDiscardStagedChanges(): Promise<AppStateDto> {
  mockStore = null;
  return mockGetAppState();
}
