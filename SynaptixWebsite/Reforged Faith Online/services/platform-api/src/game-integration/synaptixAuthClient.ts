import type { PlatformEnvironment } from '../configuration/environment.js';

export class SynaptixAuthError extends Error {
  public readonly status: number;
  public readonly code: string;

  constructor(status: number, code: string, message: string) {
    super(message);
    this.name = 'SynaptixAuthError';
    this.status = status;
    this.code = code;
  }
}

export interface SynaptixRaceCounts {
  bellato: number;
  cora: number;
  accretia: number;
}

export interface SynaptixHealthz {
  status: string;
  uptime_secs: number;
  external_login_open: boolean;
  maintenance_mode: boolean;
}

export interface SynaptixWorldSnapshot {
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

export interface SynaptixOverviewSnapshot {
  uptime_secs: number;
  external_login_open: boolean;
  maintenance_mode: boolean;
  total_sessions: number;
  lobby_sessions: number;
  handover_sessions: number;
  in_world_sessions: number;
  connected_worlds: number;
  total_worlds: number;
  race_counts: SynaptixRaceCounts;
  login_attempts_total: number;
}

export interface SynaptixSessionSnapshot {
  gid_index: number;
  gid_serial: number;
  account_id: string;
  account_serial: number;
  phase: string;
  world_code: number | null;
  char_name: string | null;
  level: number;
  client_ip: string;
  user_dgr: number;
  billing_type: number;
  chat_lock: boolean;
  connected_secs: number;
}

export interface SynaptixClientLoginResponse {
  session_token: string;
  account_id: string;
  account_serial: number;
  is_staff: boolean;
  /** Optional AuthServer staff grade (4+ = Owner). When omitted, callers resolve via `searchAccounts`. */
  grade?: number;
  billing_type: number;
  cash_balance: number;
  worlds: SynaptixWorldSnapshot[];
}

export interface SynaptixAccountSummary {
  serial: number;
  account_id: string;
  is_staff: boolean;
  grade: number;
  total_log_min: number;
  last_login_ip: string;
  last_login_time: string;
  is_banned: boolean;
}

export interface SynaptixBillingProfile {
  account_serial: number;
  billing_type: number;
  free_premium: boolean;
  free_cash: boolean;
  cash_balance: number;
  premium_end_at: string | null;
  votes: number;
}

export interface SynaptixCashTransaction {
  id: number;
  tx_type: string;
  amount: number;
  balance_after: number;
  reference_id: string | null;
  character_name: string | null;
  item_code: string | null;
  world_name: string | null;
  created_at: string;
}

export interface SynaptixBillingResponse {
  profile: SynaptixBillingProfile;
  transactions: SynaptixCashTransaction[];
}

export interface SynaptixBanRecord {
  account_serial: number;
  account_id: string | null;
  period_hours: number;
  kind: number;
  reason: string;
  writer: string;
  start_date: string;
}

export interface SynaptixPopulationLogRecord {
  id: number;
  recorded_at: string;
  world_name: string;
  avg_users: number;
  max_users: number;
  bellato: number;
  cora: number;
  accretia: number;
}

export interface SynaptixDbIpBlockRecord {
  id: number;
  ip_cidr: string;
  reason: string;
  expires_at: string | null;
  created_at: string;
}

export interface LauncherHubNewsItem {
  tag: string;
  date: string;
  title: string;
  body: string;
  url: string;
}

export type FetchLike = typeof fetch;

/**
 * REST client for Synaptix-AuthServer HTTP endpoints.
 * Never logs or exposes bearer tokens or credentials.
 *
 * Wave 3 Contract Parity (`SynaptixAuthServer/crates/auth-api/src/wave3_routes.rs`):
 * - Wired here: `forgot-password`, `reset-password`, and optional `totp_code` on
 *   `client/login`, `client/change-password`, and `client/reset-pin`.
 * - Deferred (not yet exposed in public Web UI / Game CP): `email/send-verify`,
 *   `email/verify`, `email/change-request`, `email/change-confirm`, `2fa/setup`,
 *   `2fa/confirm`, `2fa/disable`, `set-birthday`, `link-code/request`, `link-code/confirm`.
 */
export class SynaptixAuthClient {
  private readonly baseUrl: string;
  private readonly apiToken: string;
  private readonly fetchImpl: FetchLike;

  constructor(
    env: Pick<PlatformEnvironment, 'SYNAPTIX_AUTH_API_URL' | 'SYNAPTIX_AUTH_API_TOKEN'>,
    fetchImpl: FetchLike = globalThis.fetch,
  ) {
    this.baseUrl = env.SYNAPTIX_AUTH_API_URL.replace(/\/+$/, '');
    this.apiToken = env.SYNAPTIX_AUTH_API_TOKEN;
    this.fetchImpl = fetchImpl;
  }

  private async requestJson<T>(
    path: string,
    init: RequestInit & { authMode?: 'none' | 'admin' | 'session'; sessionToken?: string } = {},
  ): Promise<T> {
    const { authMode = 'admin', sessionToken, headers: extraHeaders, ...rest } = init;
    const headers = new Headers(extraHeaders);
    if (rest.body !== undefined && !headers.has('Content-Type')) {
      headers.set('Content-Type', 'application/json');
    }

    if (authMode === 'admin') {
      if (!this.apiToken) {
        throw new SynaptixAuthError(500, 'AUTH_API_UNCONFIGURED', 'Auth server API token is not configured.');
      }
      headers.set('Authorization', `Bearer ${this.apiToken}`);
    } else if (authMode === 'session' && sessionToken) {
      headers.set('Authorization', `Bearer ${sessionToken}`);
    }

    const response = await this.fetchImpl(`${this.baseUrl}${path}`, {
      ...rest,
      headers,
      signal: rest.signal ?? AbortSignal.timeout(8000),
    });

    const text = await response.text();
    let parsed: unknown = null;
    if (text) {
      try {
        parsed = JSON.parse(text);
      } catch {
        parsed = text;
      }
    }

    if (!response.ok) {
      const obj = parsed && typeof parsed === 'object' ? (parsed as Record<string, unknown>) : null;
      const code = typeof obj?.['code'] === 'string' ? obj['code'] : `HTTP_${response.status}`;
      const message =
        typeof obj?.['message'] === 'string'
          ? obj['message']
          : typeof parsed === 'string' && parsed.trim()
            ? parsed.trim()
            : `AuthServer request failed with status ${response.status}`;
      throw new SynaptixAuthError(response.status, code, message);
    }

    return parsed as T;
  }

  // --- Public Endpoints ---

  public async getHealthz(): Promise<SynaptixHealthz> {
    return this.requestJson<SynaptixHealthz>('/healthz', { method: 'GET', authMode: 'none' });
  }

  public async getRaceOnline(): Promise<SynaptixRaceCounts> {
    return this.requestJson<SynaptixRaceCounts>('/launcher/race-online.json', {
      method: 'GET',
      authMode: 'none',
    });
  }

  public async clientLogin(
    accountId: string,
    password: string,
    clientIp?: string,
    totpCode?: string,
  ): Promise<SynaptixClientLoginResponse> {
    const headers: Record<string, string> = {};
    if (clientIp) {
      headers['X-Forwarded-For'] = clientIp;
    }

    const loginRes = await this.requestJson<SynaptixClientLoginResponse>('/api/v1/client/login', {
      method: 'POST',
      authMode: 'none',
      headers,
      body: JSON.stringify({
        account_id: accountId,
        password,
        ...(totpCode ? { totp_code: totpCode } : {}),
      }),
    });

    try {
      return loginRes;
    } finally {
      if (loginRes.session_token) {
        await this.clientLogout(loginRes.session_token).catch(() => {
          // Best-effort cleanup so website login never leaves a dangling Lobby session
        });
      }
    }
  }

  public async clientLogout(sessionToken: string): Promise<{ ok: boolean }> {
    return this.requestJson<{ ok: boolean }>('/api/v1/client/logout', {
      method: 'POST',
      authMode: 'session',
      sessionToken,
    });
  }

  public async resetGamePin(
    accountId: string,
    password: string,
    clientIp?: string,
    totpCode?: string,
  ): Promise<{ ok: boolean; serial: number }> {
    const headers: Record<string, string> = {};
    if (clientIp) {
      headers['X-Forwarded-For'] = clientIp;
    }

    return this.requestJson<{ ok: boolean; serial: number }>('/api/v1/client/reset-pin', {
      method: 'POST',
      authMode: 'none',
      headers,
      body: JSON.stringify({
        account_id: accountId,
        password,
        ...(totpCode ? { totp_code: totpCode } : {}),
      }),
    });
  }

  public async clientChangePassword(
    accountId: string,
    oldPassword: string,
    newPassword: string,
    totpCode?: string,
    clientIp?: string,
  ): Promise<{ ok: boolean }> {
    const headers: Record<string, string> = {};
    if (clientIp) {
      headers['X-Forwarded-For'] = clientIp;
    }

    return this.requestJson<{ ok: boolean }>('/api/v1/client/change-password', {
      method: 'POST',
      authMode: 'none',
      headers,
      body: JSON.stringify({
        account_id: accountId,
        old_password: oldPassword,
        new_password: newPassword,
        ...(totpCode ? { totp_code: totpCode } : {}),
      }),
    });
  }

  public async clientForgotPassword(
    identifier: string,
    birthDate?: string,
    clientIp?: string,
  ): Promise<{ ok: boolean; message?: string; dev_code?: string }> {
    const headers: Record<string, string> = {};
    if (clientIp) {
      headers['X-Forwarded-For'] = clientIp;
    }

    return this.requestJson<{ ok: boolean; message?: string; dev_code?: string }>(
      '/api/v1/client/forgot-password',
      {
        method: 'POST',
        authMode: 'none',
        headers,
        body: JSON.stringify({
          identifier,
          ...(birthDate ? { birth_date: birthDate } : {}),
        }),
      },
    );
  }

  public async clientResetPassword(
    accountId: string,
    code: string,
    newPassword: string,
    clientIp?: string,
  ): Promise<{ ok: boolean; message?: string }> {
    const headers: Record<string, string> = {};
    if (clientIp) {
      headers['X-Forwarded-For'] = clientIp;
    }

    return this.requestJson<{ ok: boolean; message?: string }>('/api/v1/client/reset-password', {
      method: 'POST',
      authMode: 'none',
      headers,
      body: JSON.stringify({
        account_id: accountId,
        code,
        new_password: newPassword,
      }),
    });
  }

  // --- Protected Endpoints (Bearer SYNAPTIX_AUTH_API_TOKEN) ---

  public async getOverview(): Promise<SynaptixOverviewSnapshot> {
    return this.requestJson<SynaptixOverviewSnapshot>('/api/v1/overview', { method: 'GET' });
  }

  public async getWorlds(): Promise<SynaptixWorldSnapshot[]> {
    return this.requestJson<SynaptixWorldSnapshot[]>('/api/v1/worlds', { method: 'GET' });
  }

  public async getSessions(): Promise<SynaptixSessionSnapshot[]> {
    return this.requestJson<SynaptixSessionSnapshot[]>('/api/v1/sessions', { method: 'GET' });
  }

  public async searchAccounts(query = ''): Promise<SynaptixAccountSummary[]> {
    return this.requestJson<SynaptixAccountSummary[]>(
      `/api/v1/accounts?q=${encodeURIComponent(query)}`,
      { method: 'GET' },
    );
  }

  public async createPlayerAccount(input: {
    account_id: string;
    password: string;
    email?: string;
    is_adult?: boolean;
  }): Promise<{ serial: number }> {
    return this.requestJson<{ serial: number }>('/api/v1/accounts/player', {
      method: 'POST',
      body: JSON.stringify({
        account_id: input.account_id,
        password: input.password,
        ...(input.email ? { email: input.email } : {}),
        is_adult: input.is_adult ?? true,
      }),
    });
  }

  public async setAccountPassword(serial: number, newPassword: string): Promise<{ ok: boolean }> {
    return this.requestJson<{ ok: boolean }>(`/api/v1/accounts/${serial}/password`, {
      method: 'POST',
      body: JSON.stringify({ new_password: newPassword }),
    });
  }

  public async getBilling(serial: number): Promise<SynaptixBillingResponse> {
    return this.requestJson<SynaptixBillingResponse>(`/api/v1/billing/${serial}`, {
      method: 'GET',
    });
  }

  public async adjustWallet(
    serial: number,
    input: {
      tx_type?: string;
      delta: number;
      reference_id?: string;
      character_name?: string;
      item_code?: string;
      world_name?: string;
    },
  ): Promise<{ account_serial: number; cash_balance: number }> {
    return this.requestJson<{ account_serial: number; cash_balance: number }>(
      `/api/v1/billing/${serial}/wallet`,
      {
        method: 'POST',
        body: JSON.stringify(input),
      },
    );
  }

  public async activatePremium(serial: number, days: number): Promise<SynaptixBillingProfile> {
    return this.requestJson<SynaptixBillingProfile>(`/api/v1/billing/${serial}/premium`, {
      method: 'POST',
      body: JSON.stringify({ days }),
    });
  }

  public async listBans(): Promise<SynaptixBanRecord[]> {
    return this.requestJson<SynaptixBanRecord[]>('/api/v1/bans', { method: 'GET' });
  }

  public async addBan(input: {
    account_serial: number;
    period_hours: number;
    kind?: number;
    reason: string;
    writer?: string;
    kick_if_online?: boolean;
  }): Promise<{ ok: boolean }> {
    return this.requestJson<{ ok: boolean }>('/api/v1/bans', {
      method: 'POST',
      body: JSON.stringify({
        account_serial: input.account_serial,
        period_hours: input.period_hours,
        kind: input.kind ?? 0,
        reason: input.reason,
        writer: input.writer ?? 'WebAdmin',
        kick_if_online: input.kick_if_online ?? true,
      }),
    });
  }

  public async removeBan(serial: number): Promise<{ ok: boolean }> {
    return this.requestJson<{ ok: boolean }>(`/api/v1/bans/${serial}`, {
      method: 'DELETE',
    });
  }

  public async banAccountBySerial(
    serial: number,
    input: {
      period_hours: number;
      kind?: number;
      reason: string;
      writer?: string;
    },
  ): Promise<{ ok: boolean; kicked: boolean }> {
    return this.requestJson<{ ok: boolean; kicked: boolean }>(
      `/api/v1/accounts/${encodeURIComponent(String(serial))}/ban`,
      {
        method: 'POST',
        body: JSON.stringify({
          period_hours: input.period_hours,
          kind: input.kind ?? 0,
          reason: input.reason,
          writer: input.writer ?? 'WebAdmin',
        }),
      },
    );
  }

  public async getPopulationHistory(limit = 48): Promise<SynaptixPopulationLogRecord[]> {
    const safeLimit = Math.min(Math.max(Math.trunc(limit), 1), 288);
    return this.requestJson<SynaptixPopulationLogRecord[]>(
      `/api/v1/history/population?limit=${encodeURIComponent(String(safeLimit))}`,
      { method: 'GET' },
    );
  }

  public async announceWorld(
    worldCode: number,
    message: string,
  ): Promise<{ sent_to: number }> {
    return this.requestJson<{ sent_to: number }>(
      `/api/v1/worlds/${encodeURIComponent(String(worldCode))}/announce`,
      {
        method: 'POST',
        body: JSON.stringify({ message }),
      },
    );
  }

  public async getDbIpBlocks(): Promise<SynaptixDbIpBlockRecord[]> {
    return this.requestJson<SynaptixDbIpBlockRecord[]>('/api/v1/firewall/db-blocks', {
      method: 'GET',
    });
  }

  public async upsertDbIpBlock(input: {
    ip_cidr: string;
    reason?: string;
    expires_hours?: number | null;
  }): Promise<SynaptixDbIpBlockRecord> {
    return this.requestJson<SynaptixDbIpBlockRecord>('/api/v1/firewall/db-blocks', {
      method: 'POST',
      body: JSON.stringify({
        ip_cidr: input.ip_cidr,
        reason: input.reason ?? '',
        ...(input.expires_hours != null ? { expires_hours: input.expires_hours } : {}),
      }),
    });
  }

  public async removeDbIpBlock(ipCidr: string): Promise<{ ok: boolean; removed: boolean }> {
    return this.requestJson<{ ok: boolean; removed: boolean }>(
      `/api/v1/firewall/db-blocks?ip_cidr=${encodeURIComponent(ipCidr)}`,
      {
        method: 'DELETE',
        body: JSON.stringify({ ip_cidr: ipCidr }),
      },
    );
  }

  public async patchLauncherHubNews(
    news: LauncherHubNewsItem[],
  ): Promise<{ ok?: boolean }> {
    return this.requestJson<{ ok?: boolean }>('/api/v1/launcher-hub/news', {
      method: 'PATCH',
      body: JSON.stringify({ news }),
    });
  }

  public async getLauncherHubConfig(): Promise<Record<string, unknown>> {
    return this.requestJson<Record<string, unknown>>('/api/v1/launcher-hub', {
      method: 'GET',
    });
  }

  public async putLauncherHubConfig(
    config: Record<string, unknown>,
  ): Promise<{ ok?: boolean }> {
    return this.requestJson<{ ok?: boolean }>('/api/v1/launcher-hub/config', {
      method: 'PUT',
      body: JSON.stringify(config),
    });
  }
}
