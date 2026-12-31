import type { DatabaseSync } from 'node:sqlite';
import { Router, type Request } from 'express';
import jwt from 'jsonwebtoken';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import { sha256Hex } from '../../database/passwordHashing.js';
import type { SynaptixAuthClient } from '../../game-integration/synaptixAuthClient.js';
import { parseCookies, type JwtClaims } from '../../middlewares/authentication.js';
import { sendError } from '../../middlewares/responseEnvelope.js';

export interface InternalOwnerAuthRouterDeps {
  platformDb: DatabaseSync;
  env: Pick<PlatformEnvironment, 'COOKIE_NAME' | 'JWT_SECRET' | 'RF_GAME_DRIVER'>;
  authClient: Pick<SynaptixAuthClient, 'searchAccounts'>;
}

const OWNER_GRADE_CACHE_TTL_MS = 30_000;
const OWNER_GRADE_CACHE_MAX_ENTRIES = 512;

interface OwnerGradeCacheEntry {
  grade: number;
  expiresAt: number;
}

function isLoopbackRemoteAddress(remoteAddress: string | undefined): boolean {
  if (!remoteAddress) return false;
  const normalized = remoteAddress.trim().toLowerCase();
  return (
    normalized === '127.0.0.1' ||
    normalized === '::1' ||
    normalized === '::ffff:127.0.0.1'
  );
}

function extractOwnerSessionToken(req: Request, primaryCookieName: string): string | null {
  const cookies = parseCookies(req.header('cookie'));
  const candidates = [
    primaryCookieName,
    '__Secure-rfo_session',
    '__Host-rfo_session',
  ];
  for (const name of candidates) {
    const token = cookies[name];
    if (token && token.length > 0) {
      return token;
    }
  }
  return null;
}

function isOwnerLocalRole(staffRole: string | null | undefined): boolean {
  if (!staffRole) return false;
  const normalized = staffRole.trim().toLowerCase();
  return normalized === 'owner' || normalized === 'administrator';
}

export function createInternalOwnerAuthRouter(
  deps: InternalOwnerAuthRouterDeps,
): Router {
  const router = Router();
  const verifiedOwnerCache = new Map<string, OwnerGradeCacheEntry>();

  function getCachedOwnerGrade(cacheKey: string): number | null {
    const entry = verifiedOwnerCache.get(cacheKey);
    if (!entry) return null;
    if (entry.expiresAt <= Date.now()) {
      verifiedOwnerCache.delete(cacheKey);
      return null;
    }
    return entry.grade;
  }

  function setCachedOwnerGrade(cacheKey: string, grade: number): void {
    const now = Date.now();
    if (verifiedOwnerCache.size >= OWNER_GRADE_CACHE_MAX_ENTRIES) {
      for (const [key, entry] of verifiedOwnerCache) {
        if (entry.expiresAt <= now) {
          verifiedOwnerCache.delete(key);
        }
      }
      if (verifiedOwnerCache.size >= OWNER_GRADE_CACHE_MAX_ENTRIES) {
        const oldestKey = verifiedOwnerCache.keys().next().value;
        if (oldestKey !== undefined) {
          verifiedOwnerCache.delete(oldestKey);
        }
      }
    }
    verifiedOwnerCache.set(cacheKey, {
      grade,
      expiresAt: now + OWNER_GRADE_CACHE_TTL_MS,
    });
  }

  router.get('/auth/verify-owner', async (req, res) => {
    // Strictly require direct loopback socket peer (cannot be spoofed via X-Forwarded-For)
    if (!isLoopbackRemoteAddress(req.socket.remoteAddress)) {
      sendError(res, 403, 'FORBIDDEN', 'Access denied.');
      return;
    }

    const token = extractOwnerSessionToken(req, deps.env.COOKIE_NAME);
    if (!token) {
      sendError(res, 401, 'UNAUTHORIZED', 'Authentication required.');
      return;
    }

    let claims: JwtClaims;
    try {
      claims = jwt.verify(token, deps.env.JWT_SECRET, { algorithms: ['HS256'] }) as JwtClaims;
    } catch {
      sendError(res, 401, 'UNAUTHORIZED', 'Authentication required.');
      return;
    }

    const tokenHash = sha256Hex(token);
    const session = deps.platformDb
      .prepare(
        `SELECT s.id, s.account_id, s.expires_at, s.revoked_at,
                u.account_serial, u.username, u.account_status,
                r.role AS staff_role
         FROM auth_sessions s
         JOIN platform_users u ON u.id = s.account_id
         LEFT JOIN staff_role_assignments r ON r.account_id = u.id
         WHERE s.id = ? AND s.token_hash = ?`,
      )
      .get(claims.sid, tokenHash) as
      | {
          id: string;
          account_id: string;
          expires_at: string;
          revoked_at: string | null;
          account_serial: number;
          username: string;
          account_status: string;
          staff_role: string | null;
        }
      | undefined;

    if (
      !session ||
      session.revoked_at !== null ||
      Date.parse(session.expires_at) <= Date.now() ||
      session.account_status !== 'ACTIVE'
    ) {
      sendError(res, 401, 'UNAUTHORIZED', 'Authentication required.');
      return;
    }

    if (!isOwnerLocalRole(session.staff_role)) {
      sendError(res, 403, 'FORBIDDEN', 'Owner access required.');
      return;
    }

    let verifiedGrade = 4;

    if (deps.env.RF_GAME_DRIVER === 'synaptix') {
      const cacheKey = `${session.account_id}:${session.id}`;
      const cached = getCachedOwnerGrade(cacheKey);
      if (cached !== null && cached >= 4) {
        verifiedGrade = cached;
      } else {
        try {
          const matches = await deps.authClient.searchAccounts(session.username);
          const account = matches.find(
            (item) =>
              item.serial === session.account_serial ||
              item.account_id.toLowerCase() === session.username.toLowerCase(),
          );
          if (!account || account.is_staff !== true || Number(account.grade) < 4) {
            sendError(res, 403, 'FORBIDDEN', 'Owner access required.');
            return;
          }
          verifiedGrade = Number(account.grade);
          setCachedOwnerGrade(cacheKey, verifiedGrade);
        } catch {
          // Fail closed on upstream lookup failure; never leak internal service details
          sendError(res, 403, 'FORBIDDEN', 'Owner verification unavailable.');
          return;
        }
      }
    }

    res.status(200).json({
      ok: true,
      accountId: session.account_id,
      grade: verifiedGrade,
    });
  });

  return router;
}
