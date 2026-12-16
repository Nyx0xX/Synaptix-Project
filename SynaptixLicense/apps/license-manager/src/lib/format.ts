export type ExpiryPreset = '30d' | '90d' | '1y' | 'lifetime' | 'custom';

export const MAX_AUTH_SERVER_USERS = 2532;
export const CUSTOMER_SLUG_PATTERN = /^[a-z0-9_-]+$/;

export function nowUnixSeconds(): number {
  return Math.floor(Date.now() / 1000);
}

export function formatUnixDate(ts: number): string {
  if (!ts || ts <= 0) return 'Lifetime';
  const d = new Date(ts * 1000);
  if (Number.isNaN(d.getTime())) return 'Invalid Date';
  return d.toISOString().slice(0, 10);
}

export function formatUnixDateTime(ts: number): string {
  if (!ts || ts <= 0) return 'Never';
  const d = new Date(ts * 1000);
  if (Number.isNaN(d.getTime())) return 'Invalid Date';
  return `${d.toISOString().slice(0, 10)} ${d.toISOString().slice(11, 19)} UTC`;
}

export function isExpired(expiresAt: number): boolean {
  return expiresAt > 0 && expiresAt <= nowUnixSeconds();
}

export function expiryCountdown(expiresAt: number): string {
  if (!expiresAt || expiresAt <= 0) return 'Never expires';
  const diffSec = expiresAt - nowUnixSeconds();
  const absDays = Math.ceil(Math.abs(diffSec) / 86400);
  if (diffSec <= 0) return `Expired ${absDays}d ago`;
  if (absDays <= 1) {
    const hours = Math.max(1, Math.ceil(diffSec / 3600));
    return `${hours}h remaining`;
  }
  return `${absDays}d remaining`;
}

export function computePresetExpiry(
  preset: ExpiryPreset,
  customDateStr: string,
  baseUnix?: number
): number {
  if (preset === 'lifetime') return 0;
  if (preset === 'custom') {
    if (!customDateStr) return 0;
    const parsed = Date.parse(`${customDateStr}T23:59:59Z`);
    return Number.isNaN(parsed) ? 0 : Math.floor(parsed / 1000);
  }
  const now = nowUnixSeconds();
  const start = baseUnix && baseUnix > now ? baseUnix : now;
  const days = preset === '30d' ? 30 : preset === '90d' ? 90 : 365;
  return start + days * 86400;
}

export function unixToDateInput(ts: number): string {
  if (!ts || ts <= 0) return '';
  const d = new Date(ts * 1000);
  if (Number.isNaN(d.getTime())) return '';
  return d.toISOString().slice(0, 10);
}

export function shortHash(value: string, head = 10, tail = 6): string {
  if (!value) return '—';
  if (value.length <= head + tail + 3) return value;
  return `${value.slice(0, head)}…${value.slice(-tail)}`;
}

export function formatFingerprint(pubkeyHex: string | null | undefined): string {
  if (!pubkeyHex) return '—';
  const clean = pubkeyHex.trim().toUpperCase();
  const parts = clean.slice(0, 16).match(/.{1,4}/g);
  return parts ? parts.join(':') : clean;
}

export async function copyToClipboard(text: string): Promise<boolean> {
  if (!text) return false;
  try {
    if (navigator.clipboard && navigator.clipboard.writeText) {
      await navigator.clipboard.writeText(text);
      return true;
    }
  } catch {
    // Fall back to execCommand below
  }
  try {
    const ta = document.createElement('textarea');
    ta.value = text;
    ta.style.position = 'fixed';
    ta.style.left = '-9999px';
    document.body.appendChild(ta);
    ta.select();
    const ok = document.execCommand('copy');
    document.body.removeChild(ta);
    return ok;
  } catch {
    return false;
  }
}

export function errorText(err: unknown): string {
  if (err instanceof Error) return err.message;
  if (typeof err === 'string') return err;
  try {
    return JSON.stringify(err);
  } catch {
    return String(err);
  }
}

export interface DiffLine {
  kind: 'ctx' | 'add' | 'del';
  text: string;
}

/** Simple line-by-line unified diff for JSON preview readability. */
export function buildUnifiedDiff(beforeText: string, afterText: string): DiffLine[] {
  const a = beforeText ? beforeText.replace(/\r\n/g, '\n').split('\n') : [];
  const b = afterText ? afterText.replace(/\r\n/g, '\n').split('\n') : [];

  // Guard huge inputs against O(N*M) blowup
  if (a.length * b.length > 250000) {
    return [
      ...a.map((text): DiffLine => ({ kind: 'del', text })),
      ...b.map((text): DiffLine => ({ kind: 'add', text })),
    ];
  }

  const m = a.length;
  const n = b.length;
  const dp: Uint32Array[] = Array.from({ length: m + 1 }, () => new Uint32Array(n + 1));

  for (let i = m - 1; i >= 0; i--) {
    for (let j = n - 1; j >= 0; j--) {
      if (a[i] === b[j]) {
        dp[i][j] = dp[i + 1][j + 1] + 1;
      } else {
        dp[i][j] = dp[i + 1][j] >= dp[i][j + 1] ? dp[i + 1][j] : dp[i][j + 1];
      }
    }
  }

  const out: DiffLine[] = [];
  let i = 0;
  let j = 0;
  while (i < m && j < n) {
    if (a[i] === b[j]) {
      out.push({ kind: 'ctx', text: a[i] });
      i++;
      j++;
    } else if (dp[i + 1][j] >= dp[i][j + 1]) {
      out.push({ kind: 'del', text: a[i] });
      i++;
    } else {
      out.push({ kind: 'add', text: b[j] });
      j++;
    }
  }
  while (i < m) {
    out.push({ kind: 'del', text: a[i++] });
  }
  while (j < n) {
    out.push({ kind: 'add', text: b[j++] });
  }
  return out;
}
