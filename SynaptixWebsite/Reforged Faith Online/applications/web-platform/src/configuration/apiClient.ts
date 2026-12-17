import type { ApiErrorDetail, ApiResponse } from '@reforged-faith/shared-contracts';

const API_BASE_URL = '/api/v1';
const LEGACY_TOKEN_STORAGE_KEY = 'rfo-auth-token';

/**
 * Ephemeral in-memory fallback token (never persisted to localStorage or sessionStorage).
 * Primary browser session persistence relies on the HttpOnly `rfo_session` cookie.
 */
let memoryAuthToken: string | null = null;

if (typeof window !== 'undefined') {
  try {
    window.localStorage.removeItem(LEGACY_TOKEN_STORAGE_KEY);
  } catch {
    // Ignore storage access errors in restricted browser contexts.
  }
}

export class ApiClientError extends Error {
  public readonly status: number;
  public readonly code: string;
  public readonly field?: string;
  public readonly retryAfterSeconds?: number;

  constructor(
    message: string,
    status: number,
    code = 'API_ERROR',
    field?: string,
    retryAfterSeconds?: number
  ) {
    super(message);
    this.name = 'ApiClientError';
    this.status = status;
    this.code = code;
    this.field = field;
    this.retryAfterSeconds = retryAfterSeconds;
  }
}

export interface ApiRequestOptions extends Omit<RequestInit, 'body'> {
  body?: unknown;
  idempotencyKey?: string;
  includeIdempotencyKey?: boolean;
  query?: Record<string, string | number | boolean | undefined | null>;
}

let unauthorizedHandler: (() => void) | null = null;

const UNAUTHORIZED_EXEMPT_PATHS = [
  '/auth/login',
  '/auth/register',
  '/auth/session',
  '/auth/logout',
  '/auth/password-recovery',
];

export function setUnauthorizedHandler(handler: (() => void) | null): void {
  unauthorizedHandler = handler;
}

function isUnauthorizedExempt(path: string): boolean {
  const normalized = path.startsWith('/') ? path : `/${path}`;
  const relative = normalized.startsWith(API_BASE_URL)
    ? normalized.slice(API_BASE_URL.length)
    : normalized;
  return UNAUTHORIZED_EXEMPT_PATHS.some(
    (exempt) => relative === exempt || relative.startsWith(`${exempt}/`)
  );
}

export function createIdempotencyKey(): string {
  if (typeof crypto !== 'undefined' && typeof crypto.randomUUID === 'function') {
    return crypto.randomUUID();
  }
  return `rfo-${Date.now()}-${Math.random().toString(36).slice(2, 11)}`;
}

export function getStoredAuthToken(): string | null {
  return memoryAuthToken;
}

export function setStoredAuthToken(token: string): void {
  memoryAuthToken = token || null;
}

export function clearStoredAuthToken(): void {
  memoryAuthToken = null;
  if (typeof window !== 'undefined') {
    try {
      window.localStorage.removeItem(LEGACY_TOKEN_STORAGE_KEY);
    } catch {
      // Ignore storage errors.
    }
  }
}

function buildUrl(
  path: string,
  query?: Record<string, string | number | boolean | undefined | null>
): string {
  const normalizedPath = path.startsWith('/') ? path : `/${path}`;
  const fullPath = normalizedPath.startsWith(API_BASE_URL)
    ? normalizedPath
    : `${API_BASE_URL}${normalizedPath}`;

  if (!query) return fullPath;

  const params = new URLSearchParams();
  for (const [key, value] of Object.entries(query)) {
    if (value !== undefined && value !== null && value !== '') {
      params.set(key, String(value));
    }
  }
  const qs = params.toString();
  return qs ? `${fullPath}?${qs}` : fullPath;
}

async function request<T>(path: string, options: ApiRequestOptions = {}): Promise<T> {
  const {
    body,
    idempotencyKey,
    includeIdempotencyKey,
    query,
    headers: customHeaders,
    method = 'GET',
    ...rest
  } = options;

  const headers = new Headers(customHeaders);
  headers.set('Accept', 'application/json');
  headers.set('X-RFO-Request', '1');

  const token = getStoredAuthToken();
  if (token && !headers.has('Authorization')) {
    headers.set('Authorization', `Bearer ${token}`);
  }

  if (idempotencyKey) {
    headers.set('Idempotency-Key', idempotencyKey);
  } else if (includeIdempotencyKey) {
    headers.set('Idempotency-Key', createIdempotencyKey());
  }

  let serializedBody: BodyInit | undefined;
  if (body !== undefined) {
    if (body instanceof FormData || typeof body === 'string') {
      serializedBody = body;
    } else {
      headers.set('Content-Type', 'application/json');
      serializedBody = JSON.stringify(body);
    }
  }

  const response = await fetch(buildUrl(path, query), {
    method,
    headers,
    body: serializedBody,
    credentials: 'include',
    ...rest,
  });

  let payload: ApiResponse<T> | null = null;
  const contentType = response.headers.get('content-type') ?? '';
  if (contentType.includes('application/json')) {
    try {
      payload = (await response.json()) as ApiResponse<T>;
    } catch {
      payload = null;
    }
  }

  if (response.status === 401 && unauthorizedHandler && !isUnauthorizedExempt(path)) {
    unauthorizedHandler();
  }

  if (!response.ok || (payload && !payload.success)) {
    const errorDetail: ApiErrorDetail | null = payload?.error ?? null;
    const retryAfterRaw = response.headers.get('retry-after');
    let retryAfterSeconds: number | undefined;
    if (retryAfterRaw) {
      const parsedRetry = Number(retryAfterRaw.trim());
      if (Number.isFinite(parsedRetry) && parsedRetry > 0) {
        retryAfterSeconds = Math.ceil(parsedRetry);
      }
    }
    throw new ApiClientError(
      errorDetail?.message || `Request failed with status ${response.status}`,
      response.status,
      errorDetail?.code || `HTTP_${response.status}`,
      errorDetail?.field,
      retryAfterSeconds
    );
  }

  if (payload && 'data' in payload) {
    return payload.data as T;
  }

  return undefined as T;
}

export const apiClient = {
  request,
  get: <T>(path: string, options?: Omit<ApiRequestOptions, 'method' | 'body'>) =>
    request<T>(path, { ...options, method: 'GET' }),
  post: <T>(path: string, body?: unknown, options?: Omit<ApiRequestOptions, 'method' | 'body'>) =>
    request<T>(path, { ...options, method: 'POST', body }),
  put: <T>(path: string, body?: unknown, options?: Omit<ApiRequestOptions, 'method' | 'body'>) =>
    request<T>(path, { ...options, method: 'PUT', body }),
  patch: <T>(path: string, body?: unknown, options?: Omit<ApiRequestOptions, 'method' | 'body'>) =>
    request<T>(path, { ...options, method: 'PATCH', body }),
  delete: <T>(path: string, options?: Omit<ApiRequestOptions, 'method'>) =>
    request<T>(path, { ...options, method: 'DELETE' }),
};
