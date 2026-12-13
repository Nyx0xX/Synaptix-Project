import type { NextFunction, Request, Response } from 'express';
import { sendError } from './responseEnvelope.js';

interface Bucket {
  count: number;
  resetAt: number;
}

const DEFAULT_MAX_ENTRIES = 10_000;

function sweepBoundedMap<T>(
  map: Map<string, T>,
  maxEntries: number,
  isExpired: (entry: T, now: number) => boolean,
  now: number,
): void {
  if (map.size < maxEntries) return;

  for (const [key, entry] of map.entries()) {
    if (isExpired(entry, now)) {
      map.delete(key);
    }
  }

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
    const ip = options.keyFn ? options.keyFn(req) : req.ip || req.socket.remoteAddress || 'unknown';
    const key = `${options.keyPrefix ?? 'global'}:${ip}`;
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
      sweepBoundedMap(buckets, maxEntries, (b, t) => b.resetAt <= t, now);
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
    `${username.trim().toLowerCase()}|${ip}`;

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
    const ip = req.ip || req.socket.remoteAddress || 'unknown';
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
      const oldestKey = activeByIp.keys().next().value;
      if (oldestKey !== undefined) {
        activeByIp.delete(oldestKey);
      }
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
