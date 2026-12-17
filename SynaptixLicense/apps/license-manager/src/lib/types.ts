export type LicenseStatus = 'active' | 'revoked' | 'suspended';
export type TabId = 'studio' | 'customers' | 'publish';

export interface AppConfigDto {
  repo_path: string;
  signing_key_path: string;
  vault_path: string;
  config_path: string;
}

export interface KeyStatusDto {
  path: string;
  exists: boolean;
  public_key_hex: string | null;
  fingerprint: string | null;
  error: string | null;
}

export interface RepoStatusDto {
  path: string;
  exists: boolean;
  is_git_repo: boolean;
  has_gitattributes: boolean;
  gitattributes_valid: boolean;
  has_studio_file: boolean;
  git_branch: string | null;
  git_remote_url: string | null;
  git_dirty: boolean;
  error: string | null;
}

export interface StudioLicenseViewDto {
  id: string;
  label: string;
  status: LicenseStatus;
  tier: string;
  salt: string;
  key_hash: string;
  hwid_hash: string;
  expires_at: number;
  features: string[];
  plaintext_key: string | null;
  plaintext_hwid: string | null;
  masked_hwid: string | null;
  notes: string;
  created_at: number | null;
}

export interface CustomerLicenseViewDto {
  customer_id: string;
  display_name: string;
  status: LicenseStatus;
  revision: number;
  generated_at: number;
  expires_at: number;
  offline_grace_hours: number;
  salt: string;
  server_hwid_hashes: string[];
  plaintext_server_hwids: string[];
  extra_hwid_hashes: string[];
  launcher_enabled: boolean;
  launcher_message: string;
  auth_enabled: boolean;
  auth_max_users: number;
  guard_enabled: boolean;
  guard_allowed_mods: string[];
  website_enabled: boolean;
  notes: string;
}

export interface AppStateDto {
  config: AppConfigDto;
  key_status: KeyStatusDto;
  repo_status: RepoStatusDto;
  studio_revision: number;
  studio_generated_at: number;
  studio_offline_grace_hours: number;
  studio_entries: StudioLicenseViewDto[];
  customers: CustomerLicenseViewDto[];
  has_staged_changes: boolean;
  staged_change_count: number;
  last_created_studio_id: string | null;
  max_auth_server_users: number;
  load_warnings: string[];
}

export interface CreateStudioLicenseInput {
  label: string;
  tier: string;
  hwid: string;
  expires_at: number;
  features: string[];
  notes: string;
}

export interface UpdateStudioLicenseInput {
  id: string;
  label?: string | null;
  tier?: string | null;
  status?: LicenseStatus | null;
  expires_at?: number | null;
  features?: string[] | null;
  notes?: string | null;
  hwid?: string | null;
}

export interface UpsertCustomerInput {
  customer_id: string;
  display_name: string;
  status: LicenseStatus;
  expires_at: number;
  offline_grace_hours: number;
  server_hwids: string[];
  extra_hwid_hashes: string[];
  launcher_enabled: boolean;
  launcher_message: string;
  auth_enabled: boolean;
  auth_max_users: number;
  guard_enabled: boolean;
  guard_allowed_mods: string[];
  website_enabled: boolean;
  notes: string;
}

export type StagedChangeKind = 'created' | 'modified' | 'deleted' | 'unchanged';

export interface StagedFileDiffDto {
  rel_path: string;
  change_kind: StagedChangeKind | string;
  disk_revision: number | null;
  next_revision: number | null;
  before_json: string;
  staged_json: string;
  leak_findings: string[];
}

export interface PublishPreviewDto {
  files: StagedFileDiffDto[];
  warnings: string[];
  leak_check_passed: boolean;
  has_changes: boolean;
}

export interface DryRunFileResultDto {
  rel_path: string;
  ok: boolean;
  revision: number;
  signature_hex_prefix: string | null;
  errors: string[];
}

export interface DryRunResultDto {
  passed: boolean;
  key_ok: boolean;
  gitattributes_ok: boolean;
  leak_check_passed: boolean;
  public_key_hex: string | null;
  files: DryRunFileResultDto[];
  errors: string[];
  warnings: string[];
}

export interface PublishResultDto {
  success: boolean;
  committed: boolean;
  pushed: boolean;
  commit_hash: string | null;
  written_files: string[];
  deleted_files: string[];
  logs: string[];
  state: AppStateDto;
}
