import crypto from 'node:crypto';
import type { NextFunction, Request, Response } from 'express';
import jwt from 'jsonwebtoken';
import type { PlatformEnvironment } from '../configuration/environment.js';
import { sendError } from './responseEnvelope.js';

const STATE_MUTATING_METHODS = new Set(['POST', 'PUT', 'PATCH', 'DELETE']);

const PUBLIC_AUTH_MUTATION_PATHS = new Set([
  '/api/v1/auth/login',
  '/api/v1/auth/register',
  '/api/v1/auth/password-recovery/request',
  '/api/v1/auth/password-recovery/confirm',
]);

export function deriveCsrfToken(jwtSecret: string, sessionId: string): string {
  return crypto
    .createHmac('sha256', jwtSecret)
    .update(`csrf:v1:${sessionId}`, 'utf8')
    .digest('base64url');
}

function parseCookieHeader(cookieHeader: string | undefined): Record<string, string> {
  const cookies: Record<string, string> = {};
  if (!cookieHeader) return cookies;
  for (const segment of cookieHeader.split(';')) {
    const eqIndex = segment.indexOf('=');
    if (eqIndex <= 0) continue;
    const key = segment.slice(0, eqIndex).trim();
    const rawValue = segment.slice(eqIndex + 1).trim();
    if (!key) continue;
    try {
      cookies[key] = decodeURIComponent(rawValue);
    } catch {
      // Skip malformed percent-encoded cookie values
    }
  }
  return cookies;
}

function parseRequestOrigin(raw: string): string | null {
  const trimmed = raw.trim();
  if (!trimmed) return null;
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol !== 'http:' && parsed.protocol !== 'https:') {
      return null;
    }
    return parsed.origin.toLowerCase();
  } catch {
    return null;
  }
}

function normalizeConfiguredOrigin(origin: string): string {
  const parsed = parseRequestOrigin(origin);
  if (parsed) return parsed;
  return origin.trim().replace(/\/+$/, '').toLowerCase();
}

function constantTimeEqual(a: string, b: string): boolean {
  const bufA = Buffer.from(a, 'utf8');
  const bufB = Buffer.from(b, 'utf8');
  if (bufA.length !== bufB.length) return false;
  return crypto.timingSafeEqual(bufA, bufB);
}

export function createCsrfProtection(
  env: Pick<PlatformEnvironment, 'CORS_ORIGIN' | 'COOKIE_NAME' | 'JWT_SECRET'>,
) {
  const allowedOrigins = new Set(
    env.CORS_ORIGIN.split(',')
      .map((s) => normalizeConfiguredOrigin(s))
      .filter((s) => s.length > 0),
  );

  return (req: Request, res: Response, next: NextFunction): void => {
    if (!STATE_MUTATING_METHODS.has(req.method.toUpperCase())) {
      next();
      return;
    }

    const requestPath = (req.originalUrl || req.path).split('?')[0] ?? req.path;
    if (
      requestPath.startsWith('/api/v1/internal/') ||
      requestPath === '/api/v1/payments/midtrans/webhook'
    ) {
      next();
      return;
    }

    const cookies = parseCookieHeader(req.header('cookie'));
    const sessionCookie = cookies[env.COOKIE_NAME];
    const hasSessionCookie = Boolean(sessionCookie && sessionCookie.length > 0);
    const isAuthRoute = requestPath.startsWith('/api/v1/auth/');
    const isPublicAuthMutation = PUBLIC_AUTH_MUTATION_PATHS.has(requestPath);

    const rawOrigin = req.header('origin')?.trim();
    const rawReferer = req.header('referer')?.trim();

    if (rawOrigin) {
      const origin = parseRequestOrigin(rawOrigin);
      if (!origin || !allowedOrigins.has(origin)) {
        sendError(
          res,
          403,
          'CSRF_ORIGIN_MISMATCH',
          'Cross-origin state-mutating request rejected.',
        );
        return;
      }
    } else if (rawReferer) {
      const refererOrigin = parseRequestOrigin(rawReferer);
      if (!refererOrigin || !allowedOrigins.has(refererOrigin)) {
        sendError(
          res,
          403,
          'CSRF_ORIGIN_MISMATCH',
          'Cross-origin state-mutating request rejected.',
        );
        return;
      }
    } else if (hasSessionCookie || isAuthRoute) {
      sendError(
        res,
        403,
        'CSRF_ORIGIN_MISSING',
        'Origin or Referer header is required for state-mutating requests.',
      );
      return;
    }

    if (hasSessionCookie && !isPublicAuthMutation) {
      let claims: { sid?: unknown } | null = null;
      try {
        claims = jwt.verify(sessionCookie!, env.JWT_SECRET, {
          algorithms: ['HS256'],
        }) as { sid?: unknown };
      } catch {
        // Invalid or expired JWT — let requireAuth reject cleanly with 401 UNAUTHORIZED
        next();
        return;
      }

      if (typeof claims?.sid !== 'string' || claims.sid.length === 0) {
        next();
        return;
      }

      const expectedToken = deriveCsrfToken(env.JWT_SECRET, claims.sid);
      const providedToken = req.header('x-csrf-token')?.trim() ?? '';
      if (!providedToken || !constantTimeEqual(providedToken, expectedToken)) {
        sendError(
          res,
          403,
          'CSRF_TOKEN_INVALID',
          'Invalid or missing session-bound X-CSRF-Token header.',
        );
        return;
      }
    }

    next();
  };
}
