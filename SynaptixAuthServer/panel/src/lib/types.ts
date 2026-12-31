export interface RaceCounts {
  bellato: number;
  cora: number;
  accretia: number;
}

export interface DbHealth {
  user_db_ok: boolean;
  billing_db_ok: boolean;
  mode: string;
  last_error: string | null;
}

export interface EngineOverview {
  uptime_secs: number;
  external_login_open: boolean;
  maintenance_mode: boolean;
  total_sessions: number;
  lobby_sessions: number;
  handover_sessions: number;
  in_world_sessions: number;
  connected_worlds: number;
  total_worlds: number;
  race_counts: RaceCounts;
  db_health: DbHealth;
  firewall_rejected_accepts: number;
  firewall_malformed_drops: number;
  firewall_dev_blocks: number;
  login_attempts_total: number;
}

export interface WorldSnapshot {
  code: number;
  name: string;
  db_ip: string;
  db_name: string;
  world_type: number;
  open: boolean;
  service: boolean;
  gate_ip: string;
  gate_port: number;
  online_users: number;
  max_users: number;
  bellato: number;
  cora: number;
  accretia: number;
  last_ping_ms_ago: number | null;
}

export interface SessionSnapshot {
  gid_index: number;
  gid_serial: number;
  account_id: string;
  account_serial: number;
  phase: string;
  world_code: number | null;
  char_name: string | null;
  level: number;
  client_ip: string;
  masked_hwid?: string | null;
  user_dgr: number;
  billing_type: number;
  chat_lock: boolean;
  connected_secs: number;
}

export interface AccountRecordSummary {
  serial: number;
  account_id: string;
  is_staff: boolean;
  grade: number;
  total_log_min: number;
  last_login_ip: string;
  last_login_time: string;
  is_banned: boolean;
  email?: string | null;
  birth_date?: string | null;
  email_verified?: boolean;
  totp_enabled?: boolean;
}

export interface BanRecordSummary {
  account_serial: number;
  account_id: string | null;
  period_hours: number;
  kind: number;
  reason: string;
  writer: string;
  start_date: string;
}

export interface TempBanEntry {
  ip: string;
  remaining_secs: number;
  auth_fails: number;
  malformed_strikes: number;
}

export interface FirewallSnapshot {
  blocked_ips: string[];
  whitelist_cidrs: string[];
  dev_allowed_cidrs: string[];
  zone_allowed_cidrs: string[];
  temp_bans: TempBanEntry[];
  total_rejected_accepts: number;
  total_malformed_drops: number;
  total_dev_guard_blocks: number;
}

export interface WindowLimitConfig {
  max_windows_per_hwid: number;
  require_client_hwid: boolean;
  dev_hwid_exempt: boolean;
}

export interface LogEntry {
  timestamp: string;
  level: string;
  category: string;
  message: string;
}

export interface RemoteNewsItem {
  tag: string;
  date: string;
  title: string;
  body: string;
  url: string;
}

export interface RemoteGateEntry {
  name: string;
  ip: string;
  port: number;
}

export interface LauncherUpdateSpec {
  version: string;
  url: string;
  size: number;
  sha256: string;
}

export interface LauncherRemoteConfig {
  theme: string | null;
  news: RemoteNewsItem[];
  gates: RemoteGateEntry[];
  login_ip: string | null;
  login_port: number | null;
  patch_url: string | null;
  race_online_url: string | null;
  website_url: string | null;
  discord_url: string | null;
  support_url: string | null;
  register_url: string | null;
  forgot_url: string | null;
  launcher_version: string | null;
  launcher_update?: LauncherUpdateSpec | null;
}

export interface LauncherHubDto {
  config: LauncherRemoteConfig;
  public_key_hex: string;
  sig_hex: string;
}

export interface PanelBootstrap {
  api_url: string;
  api_token: string;
  daemon_exe: string;
  config_path: string;
  daemon_running: boolean;
  managed_pid: number | null;
  pg_running: boolean;
  pg_bin_dir: string;
  pg_data_dir: string;
  bot_running: boolean;
  bot_pid: number | null;
  bot_script: string;
}

export interface BackupResult {
  file_path: string;
  size_bytes: number;
}

export interface WorldBackupResult {
  file_path: string;
  size_bytes: number;
  sha256: string;
}

export interface PatchPublishResult {
  version: string;
  file_count: number;
  total_bytes: number;
  manifest_path: string;
  sig_path: string;
  manifest_url: string;
  sig_hex: string;
}

export interface DbIpBlockEntry {
  id?: number;
  ip_cidr: string;
  reason: string;
  expires_hours?: number | null;
  expires_at?: string | null;
  created_at?: string;
  created_by?: string | null;
}

export interface BillingProfile {
  account_serial: number;
  cash_balance: number;
  billing_type: number;
  premium_end_at: string | null;
  free_premium: boolean;
  free_cash: number;
}

export interface CashTransactionSummary {
  id: number;
  account_serial: number;
  tx_type: string;
  delta: number;
  balance_after: number;
  reference_id: string | null;
  created_at: string;
}

export interface SessionLogRecord {
  id: number;
  account_serial: number;
  account_id: string;
  world_code: number;
  client_ip: string;
  char_name: string | null;
  login_at: string;
  logout_at: string | null;
  duration_secs: number | null;
}

export interface BanHistoryRecord {
  id: number;
  account_serial: number;
  account_id: string | null;
  period_hours: number;
  kind: number;
  reason: string;
  writer: string;
  start_date: string;
  end_date: string | null;
}

export interface PushCloseLogRecord {
  id: number;
  account_serial: number;
  account_id: string;
  old_ip: string;
  new_ip: string;
  created_at: string;
}

export interface PopulationLogRecord {
  id: number;
  world_code: number;
  bellato: number;
  cora: number;
  accretia: number;
  total: number;
  recorded_at: string;
}

export interface MailOutboxEntry {
  id: number;
  timestamp: string;
  to_email: string;
  account_id: string | null;
  purpose: string;
  subject: string;
  code: string | null;
  body: string;
  delivered_via: string;
}

export interface LicenseStatus {
  allowed: boolean;
  outcome: string;
  customer_id: string | null;
  display_name: string | null;
  effective_max_users: number;
  expires_at: number;
  expiry_warning: boolean;
  days_remaining: number | null;
  grace_cached: boolean;
  masked_hwid: string;
  last_checked_at: number;
  message: string;
}
