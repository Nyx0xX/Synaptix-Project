import type { LicenseStatus, PanelBootstrap } from './types';

export type { LicenseStatus };

export function isTauri(): boolean {
  return typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;
}

export async function tauriInvoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<T>(cmd, args);
}

export async function getBootstrap(): Promise<PanelBootstrap | null> {
  if (!isTauri()) return null;
  return tauriInvoke<PanelBootstrap>('get_panel_bootstrap');
}

/** An API failure with the HTTP status and the server's own message, if it sent one. */
export class ApiError extends Error {
  constructor(
    public status: number,
    message: string,
    public code?: string
  ) {
    super(message);
    this.name = 'ApiError';
  }
}

/** Turns any thrown value into a short sentence an operator can read. */
export function errorText(e: unknown): string {
  if (e instanceof ApiError) return e.message;
  if (e instanceof TypeError) return 'Cannot reach the AuthServer (is the daemon running?)';
  if (e instanceof Error) return e.message;
  return String(e);
}

export class AuthApiClient {
  constructor(
    public baseUrl: string,
    public token: string
  ) {}

  async request<T>(path: string, init?: RequestInit): Promise<T> {
    const res = await fetch(`${this.baseUrl}${path}`, {
      ...init,
      headers: {
        'Content-Type': 'application/json',
        Authorization: `Bearer ${this.token}`,
        ...(init?.headers ?? {}),
      },
    });
    if (!res.ok) {
      const raw = await res.text().catch(() => '');
      let message = raw.trim();
      let code: string | undefined;
      try {
        const parsed = JSON.parse(raw);
        if (parsed && typeof parsed === 'object') {
          if (typeof parsed.message === 'string') message = parsed.message;
          if (typeof parsed.code === 'string') code = parsed.code;
        }
      } catch {
        // plain-text error body
      }
      if (res.status === 401) message = 'Invalid API token';
      else if (!message) message = res.statusText || 'Request failed';
      throw new ApiError(res.status, `${message} (HTTP ${res.status})`, code);
    }
    return res.json() as Promise<T>;
  }

  async wsTicket(): Promise<string> {
    const res = await this.request<{ ticket: string }>('/api/v1/ws/ticket', {
      method: 'POST',
    });
    return res.ticket;
  }

  async createWsUrl(): Promise<string> {
    const u = this.baseUrl.replace(/^http/i, 'ws');
    try {
      const ticket = await this.wsTicket();
      if (ticket) {
        return `${u}/ws/v1/live?ticket=${encodeURIComponent(ticket)}`;
      }
    } catch (e) {
      if (e instanceof ApiError && e.status !== 404) {
        throw e;
      }
    }
    return `${u}/ws/v1/live?token=${encodeURIComponent(this.token)}`;
  }

  wsUrl(): string {
    const u = this.baseUrl.replace(/^http/i, 'ws');
    return `${u}/ws/v1/live?token=${encodeURIComponent(this.token)}`;
  }

  async getLicenseStatus(): Promise<LicenseStatus> {
    return this.request<LicenseStatus>('/api/v1/license/status');
  }
}

export async function fetchLicenseStatus(api: AuthApiClient): Promise<LicenseStatus> {
  return api.getLicenseStatus();
}
