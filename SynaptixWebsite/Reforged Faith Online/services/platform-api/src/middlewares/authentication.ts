import type { DatabaseSync } from 'node:sqlite';
import type { NextFunction, Request, Response } from 'express';
import jwt from 'jsonwebtoken';
import type { StaffRole } from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../configuration/environment.js';
import { sha256Hex } from '../database/passwordHashing.js';
import { sendError } from './responseEnvelope.js';

export interface AuthenticatedUser {
  accountId: string;
  accountSerial: number;
  username: string;
  email: string;
  staffRole: StaffRole | null;
  sessionId: string;
  token: string;
}

declare global {
  namespace Express {
    interface Request {
      auth?: AuthenticatedUser;
    }
  }
}

export interface JwtClaims {
  sub: string;
  serial: number;
  username: string;
  sid: string;
}

function parseCookies(cookieHeader: string | undefined): Record<string, string> {
  const result: Record<string, string> = {};
  if (!cookieHeader) return result;
  for (const part of cookieHeader.split(';')) {
    const idx = part.indexOf('=');
    if (idx <= 0) continue;
    const key = part.slice(0, idx).trim();
    const rawVal = part.slice(idx + 1).trim();
    try {
      result[key] = decodeURIComponent(rawVal);
    } catch {
      // Skip malformed percent-encoded cookie values instead of throwing URIError
    }
  }
  return result;
}

function extractToken(req: Request, cookieName: string): string | null {
  const authHeader = req.header('authorization');
  if (authHeader && authHeader.toLowerCase().startsWith('bearer ')) {
    const bearer = authHeader.slice(7).trim();
    if (bearer.length > 0) return bearer;
  }

  const cookies = parseCookies(req.header('cookie'));
  const cookieToken = cookies[cookieName];
  return cookieToken && cookieToken.length > 0 ? cookieToken : null;
}

export function createAuthMiddleware(platformDb: DatabaseSync, env: PlatformEnvironment) {
  function resolveAuth(req: Request): AuthenticatedUser | null {
    const token = extractToken(req, env.COOKIE_NAME);
    if (!token) return null;

    let claims: JwtClaims;
    try {
      claims = jwt.verify(token, env.JWT_SECRET, { algorithms: ['HS256'] }) as JwtClaims;
    } catch {
      return null;
    }

    const tokenHash = sha256Hex(token);
    const session = platformDb
      .prepare(
        `SELECT s.id, s.account_id, s.expires_at, s.revoked_at,
                u.account_serial, u.username, u.email, u.account_status,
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
          email: string;
          account_status: string;
          staff_role: StaffRole | null;
        }
      | undefined;

    if (!session || session.revoked_at !== null) {
      return null;
    }

    if (Date.parse(session.expires_at) <= Date.now()) {
      return null;
    }

    if (session.account_status !== 'ACTIVE') {
      return null;
    }

    return {
      accountId: session.account_id,
      accountSerial: session.account_serial,
      username: session.username,
      email: session.email,
      staffRole: session.staff_role ?? null,
      sessionId: session.id,
      token,
    };
  }

  const requireAuth = (req: Request, res: Response, next: NextFunction): void => {
    const auth = resolveAuth(req);
    if (!auth) {
      sendError(res, 401, 'UNAUTHORIZED', 'Authentication required.');
      return;
    }
    req.auth = auth;
    next();
  };

  const optionalAuth = (req: Request, _res: Response, next: NextFunction): void => {
    const auth = resolveAuth(req);
    if (auth) {
      req.auth = auth;
    }
    next();
  };

  return { requireAuth, optionalAuth };
}
