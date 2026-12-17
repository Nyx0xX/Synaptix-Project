import net from 'node:net';
import type { NextFunction, Request, Response } from 'express';
import { sendError } from './responseEnvelope.js';

interface Bucket {
  count: number;
  resetAt: number;
}

const DEFAULT_MAX_ENTRIES = 10_000;

function expandIpv6Hextets(rawIpv6: string): string[] | null {
  let addr = rawIpv6.toLowerCase();
  const zoneIdx = addr.indexOf('%');
  if (zoneIdx !== -1) {
    addr = addr.slice(0, zoneIdx);
  }

  const lastColon = addr.lastIndexOf(':');
  if (lastColon !== -1 && addr.slice(lastColon + 1).includes('.')) {
    const ipv4Part = addr.slice(lastColon + 1);
    if (!net.isIPv4(ipv4Part)) return null;
    const octets = ipv4Part.split('.').map((o) => Number.parseInt(o, 10));
    if (octets.length !== 4 || octets.some((o) => Number.isNaN(o) || o < 0 || o > 255)) {
      return null;
    }
    const hi = ((octets[0]! << 8) | octets[1]!).toString(16).padStart(4, '0');
    const lo = ((octets[2]! << 8) | octets[3]!).toString(16).padStart(4, '0');
    addr = `${addr.slice(0, lastColon)}:${hi}:${lo}`;
  }

  const doubleColonParts = addr.split('::');
  if (doubleColonParts.length > 2) return null;

  const left =
    doubleColonParts[0] && doubleColonParts[0].length > 0
      ? doubleColonParts[0].split(':')
      : [];
  const right =
    doubleColonParts.length === 2 && doubleColonParts[1] && doubleColonParts[1].length > 0
      ? doubleColonParts[1].split(':')
      : [];

  let groups: string[];
  if (doubleColonParts.length === 2) {
    const missing = 8 - (left.length + right.length);
    if (missing < 1) return null;
    groups = [...left, ...Array<string>(missing).fill('0000'), ...right];
  } else {
    if (left.length !== 8) return null;
    groups = left;
  }

  if (groups.length !== 8) return null;
  const padded: string[] = [];
  for (const g of groups) {
    if (!/^[0-9a-f]{1,4}$/.test(g)) return null;
    padded.push(g.padStart(4, '0'));
  }
  return padded;
}

export function normalizeRateLimitIp(rawIp: string): string {
  let cleaned = rawIp.trim().replace(/^\[|\]$/g, '');
  const zoneIdx = cleaned.indexOf('%');
  if (zoneIdx !== -1) {
    cleaned = cleaned.slice(0, zoneIdx);
  }
  if (!cleaned) {
    return 'unknown';
  }

  if (cleaned.toLowerCase().startsWith('::ffff:')) {
    const mappedV4 = cleaned.slice(7);
    if (net.isIPv4(mappedV4)) {
      return mappedV4;
    }
  }

  if (net.isIPv4(cleaned)) {
    return cleaned;
  }

  if (net.isIPv6(cleaned)) {
    const hextets = expandIpv6Hextets(cleaned);
    if (hextets) {
      const isMappedV4 =
        hextets[0] === '0000' &&
        hextets[1] === '0000' &&
        hextets[2] === '0000' &&
        hextets[3] === '0000' &&
        hextets[4] === '0000' &&
        hextets[5] === 'ffff';
      if (isMappedV4) {
        const hi = Number.parseInt(hextets[6]!, 16);
        const lo = Number.parseInt(hextets[7]!, 16);
        return `${(hi >> 8) & 0xff}.${hi & 0xff}.${(lo >> 8) & 0xff}.${lo & 0xff}`;
      }
      return `${hextets[0]}:${hextets[1]}:${hextets[2]}:${hextets[3]}::/64`;
    }
  }

  return cleaned;
}

function sweepBoundedMap<T>(
  map: Map<string, T>,
  maxEntries: number,
  isExpired: (entry: T, now: number) => boolean,
  now: number,
  isPenalized?: (entry: T, now: number) => boolean,
): void {
  if (map.size < maxEntries) return;

  // 1. Always purge expired entries first before touching active entries.
  for (const [key, entry] of map.entries()) {
    if (isExpired(entry, now)) {
      map.delete(key);
    }
  }

  if (map.size < maxEntries) return;

  // 2. Evict oldest non-penalized entries first so active rate limits/lockouts survive IP floods.
  if (isPenalized) {
    for (const [key, entry] of map.entries()) {
      if (map.size < maxEntries) break;
      if (!isPenalized(entry, now)) {
        map.delete(key);
      }
    }
  }

  // 3. Last resort only when every remaining entry is actively penalized.
  while (map.size >= maxEntries) {
    const oldestKey = map.keys().next().value;
    if (oldestKey === undefined) break;
    map.delete(oldestKey);
  }
}

export function createRateLimiter(options: {
  windowMs: number;
  maxRequests: number;
  keyPrefix?: string;
  maxEntries?: number;
  keyFn?: (req: Request) => string;
}) {
  const maxEntries = options.maxEntries ?? DEFAULT_MAX_ENTRIES;
  const buckets = new Map<string, Bucket>();
  let opsSinceSweep = 0;

  return (req: Request, res: Response, next: NextFunction): void => {
    const rawKey = options.keyFn
      ? options.keyFn(req)
      : normalizeRateLimitIp(req.ip || req.socket.remoteAddress || 'unknown');
    const key = `${options.keyPrefix ?? 'global'}:${rawKey}`;
    const now = Date.now();

    opsSinceSweep += 1;
    if (opsSinceSweep >= 250 || buckets.size >= maxEntries) {
      opsSinceSweep = 0;
      for (const [k, b] of buckets.entries()) {
        if (b.resetAt <= now) {
          buckets.delete(k);
        }
      }
    }

    const existing = buckets.get(key);

    if (!existing || existing.resetAt <= now) {
      sweepBoundedMap(
        buckets,
        maxEntries,
        (b, t) => b.resetAt <= t,
        now,
        (b, t) => b.count >= options.maxRequests && b.resetAt > t,
      );
      buckets.set(key, { count: 1, resetAt: now + options.windowMs });
      next();
      return;
    }

    existing.count += 1;
    if (existing.count > options.maxRequests) {
      const retryAfter = Math.max(1, Math.ceil((existing.resetAt - now) / 1000));
      res.setHeader('Retry-After', String(retryAfter));
      sendError(res, 429, 'RATE_LIMITED', 'Too many requests. Please slow down.');
      return;
    }

    next();
  };
}

interface LoginFailureEntry {
  failures: number;
  windowResetAt: number;
  cooldownUntil: number;
}

export interface LoginFailureTracker {
  checkCooldown(username: string, ip: string): { blocked: boolean; retryAfterSeconds: number };
  recordFailure(username: string, ip: string): {
    triggeredCooldown: boolean;
    retryAfterSeconds: number;
  };
  clear(username: string, ip: string): void;
}

export function createLoginFailureTracker(options?: {
  maxFailures?: number;
  windowMs?: number;
  cooldownMs?: number;
  maxEntries?: number;
}): LoginFailureTracker {
  const maxFailures = options?.maxFailures ?? 5;
  const windowMs = options?.windowMs ?? 5 * 60_000;
  const cooldownMs = options?.cooldownMs ?? 60_000;
  const maxEntries = options?.maxEntries ?? DEFAULT_MAX_ENTRIES;
  const tracker = new Map<string, LoginFailureEntry>();

  const normalizeKey = (username: string, ip: string): string =>
    `${username.trim().toLowerCase()}|${normalizeRateLimitIp(ip)}`;

  return {
    checkCooldown(username: string, ip: string) {
      const key = normalizeKey(username, ip);
      const now = Date.now();
      const entry = tracker.get(key);
      if (!entry) {
        return { blocked: false, retryAfterSeconds: 0 };
      }

      if (entry.cooldownUntil > now) {
        return {
          blocked: true,
          retryAfterSeconds: Math.max(1, Math.ceil((entry.cooldownUntil - now) / 1000)),
        };
      }

      if (entry.windowResetAt <= now) {
        tracker.delete(key);
      }

      return { blocked: false, retryAfterSeconds: 0 };
    },

    recordFailure(username: string, ip: string) {
      const key = normalizeKey(username, ip);
      const now = Date.now();
      const existing = tracker.get(key);

      if (!existing || (existing.windowResetAt <= now && existing.cooldownUntil <= now)) {
        sweepBoundedMap(
          tracker,
          maxEntries,
          (e, t) => e.windowResetAt <= t && e.cooldownUntil <= t,
          now,
          (e, t) => e.cooldownUntil > t || e.failures >= maxFailures,
        );
        const cooldownUntil = maxFailures <= 1 ? now + cooldownMs : 0;
        tracker.set(key, {
          failures: 1,
          windowResetAt: now + windowMs,
          cooldownUntil,
        });
        return {
          triggeredCooldown: cooldownUntil > 0,
          retryAfterSeconds: cooldownUntil > 0 ? Math.ceil(cooldownMs / 1000) : 0,
        };
      }

      existing.failures += 1;
      if (existing.failures >= maxFailures) {
        existing.cooldownUntil = now + cooldownMs;
        return {
          triggeredCooldown: true,
          retryAfterSeconds: Math.max(1, Math.ceil(cooldownMs / 1000)),
        };
      }

      return { triggeredCooldown: false, retryAfterSeconds: 0 };
    },

    clear(username: string, ip: string) {
      tracker.delete(normalizeKey(username, ip));
    },
  };
}

export function createSseConnectionLimiter(options?: {
  maxConcurrentPerIp?: number;
  maxEntries?: number;
}) {
  const maxConcurrent = options?.maxConcurrentPerIp ?? 8;
  const maxEntries = options?.maxEntries ?? DEFAULT_MAX_ENTRIES;
  const activeByIp = new Map<string, number>();

  return (req: Request, res: Response, next: NextFunction): void => {
    const ip = normalizeRateLimitIp(req.ip || req.socket.remoteAddress || 'unknown');
    const current = activeByIp.get(ip) ?? 0;

    if (current >= maxConcurrent) {
      res.setHeader('Retry-After', '5');
      sendError(
        res,
        429,
        'SSE_CONNECTION_LIMIT',
        `Maximum concurrent SSE streams (${maxConcurrent}) reached for this IP.`,
      );
      return;
    }

    if (!activeByIp.has(ip) && activeByIp.size >= maxEntries) {
      sweepBoundedMap(
        activeByIp,
        maxEntries,
        (count) => count <= 0,
        Date.now(),
        (count) => count >= maxConcurrent,
      );
    }

    activeByIp.set(ip, current + 1);

    let released = false;
    const release = () => {
      if (released) return;
      released = true;
      const remaining = (activeByIp.get(ip) ?? 1) - 1;
      if (remaining <= 0) {
        activeByIp.delete(ip);
      } else {
        activeByIp.set(ip, remaining);
      }
    };

    req.on('close', release);
    res.on('close', release);
    next();
  };
}
