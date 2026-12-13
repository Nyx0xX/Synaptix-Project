import type { NextFunction, Request, Response } from 'express';
import type { PlatformEnvironment } from '../configuration/environment.js';
import { sendError } from './responseEnvelope.js';

const STATE_MUTATING_METHODS = new Set(['POST', 'PUT', 'PATCH', 'DELETE']);

function parseCookieHeader(cookieHeader: string | undefined): Record<string, string> {
  const cookies: Record<string, string> = {};
  if (!cookieHeader) return cookies;
  for (const segment of cookieHeader.split(';')) {
    const eqIndex = segment.indexOf('=');
    if (eqIndex <= 0) continue;
    const key = segment.slice(0, eqIndex).trim();
    const rawValue = segment.slice(eqIndex + 1).trim();
    if (key) {
      cookies[key] = rawValue;
    }
  }
  return cookies;
}

function normalizeOrigin(origin: string): string {
  return origin.trim().replace(/\/+$/, '').toLowerCase();
}

export function createCsrfProtection(
  env: Pick<PlatformEnvironment, 'CORS_ORIGIN' | 'COOKIE_NAME'>,
) {
  const allowedOrigins = new Set(
    env.CORS_ORIGIN.split(',')
      .map((s) => normalizeOrigin(s))
      .filter((s) => s.length > 0),
  );

  return (req: Request, res: Response, next: NextFunction): void => {
    if (!STATE_MUTATING_METHODS.has(req.method.toUpperCase())) {
      next();
      return;
    }

    const originHeader = req.header('origin');
    if (originHeader && originHeader.trim().length > 0) {
      const normalized = normalizeOrigin(originHeader);
      if (!allowedOrigins.has(normalized)) {
        sendError(
          res,
          403,
          'CSRF_ORIGIN_MISMATCH',
          'Cross-origin state-mutating request rejected.',
        );
        return;
      }
    }

    const authHeader = req.header('authorization') ?? '';
    const hasBearerToken =
      authHeader.toLowerCase().startsWith('bearer ') && authHeader.slice(7).trim().length > 0;

    const cookies = parseCookieHeader(req.header('cookie'));
    const hasSessionCookie = Boolean(
      cookies[env.COOKIE_NAME] && cookies[env.COOKIE_NAME]!.length > 0,
    );

    if (hasSessionCookie && !hasBearerToken) {
      const customHeader = req.header('x-rfo-request')?.trim();
      if (customHeader !== '1') {
        sendError(
          res,
          403,
          'CSRF_HEADER_MISSING',
          'Cookie-authenticated state-mutating requests require the X-RFO-Request: 1 header.',
        );
        return;
      }
    }

    next();
  };
}
