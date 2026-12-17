import net from 'node:net';
import type { DatabaseSync } from 'node:sqlite';
import type { NextFunction, Request, RequestHandler, Response } from 'express';
import { sendError } from './responseEnvelope.js';

export interface IpFirewall {
  middleware: RequestHandler;
  reload: () => number;
  registerSseStream: (ip: string, res: Response) => void;
  unregisterSseStream: (res: Response) => void;
  evictBlockedStreams: () => number;
  isBlocked: (rawIp: string) => boolean;
}

interface NormalizedAddress {
  ip: string;
  family: 'ipv4' | 'ipv6';
}

function normalizeFirewallIp(rawIp: string): NormalizedAddress | null {
  let cleaned = rawIp.trim().replace(/^\[|\]$/g, '');
  const zoneIdx = cleaned.indexOf('%');
  if (zoneIdx !== -1) {
    cleaned = cleaned.slice(0, zoneIdx);
  }
  if (!cleaned) {
    return null;
  }

  if (cleaned.toLowerCase().startsWith('::ffff:')) {
    const mappedV4 = cleaned.slice(7);
    if (net.isIPv4(mappedV4)) {
      return { ip: mappedV4, family: 'ipv4' };
    }
  }

  if (net.isIPv4(cleaned)) {
    return { ip: cleaned, family: 'ipv4' };
  }

  if (net.isIPv6(cleaned)) {
    return { ip: cleaned, family: 'ipv6' };
  }

  return null;
}

function addRuleToBlockList(blockList: net.BlockList, rawEntry: string): boolean {
  const trimmed = rawEntry.trim();
  if (!trimmed) return false;

  const slashIdx = trimmed.indexOf('/');
  if (slashIdx === -1) {
    const parsed = normalizeFirewallIp(trimmed);
    if (!parsed) return false;
    try {
      blockList.addAddress(parsed.ip, parsed.family);
      return true;
    } catch {
      return false;
    }
  }

  if (slashIdx !== trimmed.lastIndexOf('/')) {
    return false;
  }

  const addrPart = trimmed.slice(0, slashIdx).trim();
  const prefixRaw = trimmed.slice(slashIdx + 1).trim();
  if (!/^\d+$/.test(prefixRaw)) {
    return false;
  }

  const parsed = normalizeFirewallIp(addrPart);
  if (!parsed) return false;

  const prefix = Number.parseInt(prefixRaw, 10);
  const maxPrefix = parsed.family === 'ipv4' ? 32 : 128;
  if (!Number.isInteger(prefix) || prefix < 0 || prefix > maxPrefix) {
    return false;
  }

  try {
    if (prefix === maxPrefix) {
      blockList.addAddress(parsed.ip, parsed.family);
    } else {
      blockList.addSubnet(parsed.ip, prefix, parsed.family);
    }
    return true;
  } catch {
    return false;
  }
}

function terminateSseStream(res: Response): void {
  try {
    if (!res.writableEnded) {
      res.end();
    }
  } catch {
    // Ignore errors when closing an already-ending SSE response
  }
  try {
    res.socket?.destroy();
  } catch {
    // Ignore socket destruction errors
  }
  try {
    if (!res.destroyed) {
      res.destroy();
    }
  } catch {
    // Ignore response stream destruction errors
  }
}

export function createIpFirewall(platformDb: DatabaseSync): IpFirewall {
  let blockList = new net.BlockList();
  let earliestExpiresAtMs: number | null = null;
  const activeSseStreams = new Map<Response, string>();

  const checkCurrentBlockList = (rawIp: string): boolean => {
    const parsed = normalizeFirewallIp(rawIp);
    if (!parsed) return false;
    try {
      return blockList.check(parsed.ip, parsed.family);
    } catch {
      return false;
    }
  };

  const evictBlockedStreams = (): number => {
    let evicted = 0;
    for (const [res, clientIp] of activeSseStreams.entries()) {
      if (res.writableEnded || res.destroyed) {
        activeSseStreams.delete(res);
        continue;
      }
      if (checkCurrentBlockList(clientIp)) {
        activeSseStreams.delete(res);
        terminateSseStream(res);
        evicted += 1;
      }
    }
    return evicted;
  };

  const reload = (): number => {
    const nextBlockList = new net.BlockList();
    const nowIso = new Date().toISOString();
    let nextEarliestExpiry: number | null = null;
    let loadedRules = 0;

    try {
      const rows = platformDb
        .prepare(
          `SELECT ip_cidr, expires_at
           FROM firewall_ip_blocks
           WHERE expires_at IS NULL OR expires_at > ?`,
        )
        .all(nowIso) as Array<{ ip_cidr: string; expires_at: string | null }>;

      for (const row of rows) {
        if (typeof row.ip_cidr !== 'string') continue;
        if (addRuleToBlockList(nextBlockList, row.ip_cidr)) {
          loadedRules += 1;
          if (row.expires_at) {
            const expMs = Date.parse(row.expires_at);
            if (Number.isFinite(expMs)) {
              if (nextEarliestExpiry === null || expMs < nextEarliestExpiry) {
                nextEarliestExpiry = expMs;
              }
            }
          }
        }
      }
    } catch {
      // If table does not exist or DB is closing, keep empty/previous safe list without crashing
      return 0;
    }

    // Atomic swap of active BlockList
    blockList = nextBlockList;
    earliestExpiresAtMs = nextEarliestExpiry;

    evictBlockedStreams();
    return loadedRules;
  };

  const ensureFresh = (): void => {
    if (earliestExpiresAtMs !== null && Date.now() >= earliestExpiresAtMs) {
      reload();
    }
  };

  const isBlocked = (rawIp: string): boolean => {
    ensureFresh();
    return checkCurrentBlockList(rawIp);
  };

  const registerSseStream = (ip: string, res: Response): void => {
    if (isBlocked(ip)) {
      terminateSseStream(res);
      return;
    }
    activeSseStreams.set(res, ip);
  };

  const unregisterSseStream = (res: Response): void => {
    activeSseStreams.delete(res);
  };

  const middleware: RequestHandler = (req: Request, res: Response, next: NextFunction): void => {
    const clientIp = req.ip || req.socket.remoteAddress || '';
    if (clientIp && isBlocked(clientIp)) {
      sendError(
        res,
        403,
        'IP_BLOCKED',
        'Access denied by server IP firewall policy.',
      );
      return;
    }
    next();
  };

  // Load initial firewall rules immediately on startup
  reload();

  return {
    middleware,
    reload,
    registerSseStream,
    unregisterSseStream,
    evictBlockedStreams,
    isBlocked,
  };
}
