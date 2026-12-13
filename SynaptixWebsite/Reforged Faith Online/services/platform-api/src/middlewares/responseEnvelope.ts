import crypto from 'node:crypto';
import type { NextFunction, Request, Response } from 'express';
import type { ApiResponse } from '@reforged-faith/shared-contracts';
import { SynaptixAuthError } from '../game-integration/synaptixAuthClient.js';

const SAFE_REQUEST_ID_REGEX = /^[A-Za-z0-9._-]{1,64}$/;

export class AppError extends Error {
  public readonly statusCode: number;
  public readonly code: string;
  public readonly field?: string;

  constructor(statusCode: number, code: string, message: string, field?: string) {
    super(message);
    this.name = 'AppError';
    this.statusCode = statusCode;
    this.code = code;
    this.field = field;
  }
}

export interface ApiEnvelopeWithMeta<T> extends ApiResponse<T> {
  meta?: Record<string, unknown>;
}

export function attachRequestId(req: Request, res: Response, next: NextFunction): void {
  const headerId = req.header('x-request-id');
  const requestId =
    headerId && SAFE_REQUEST_ID_REGEX.test(headerId.trim()) ? headerId.trim() : crypto.randomUUID();
  res.locals['requestId'] = requestId;
  res.setHeader('X-Request-Id', requestId);
  next();
}

export function sendSuccess<T>(
  res: Response,
  data: T,
  statusCode = 200,
  meta?: Record<string, unknown>,
): void {
  const payload: ApiEnvelopeWithMeta<T> = {
    success: true,
    data,
    error: null,
    timestamp: new Date().toISOString(),
    requestId: typeof res.locals['requestId'] === 'string' ? res.locals['requestId'] : undefined,
  };
  if (meta) {
    payload.meta = meta;
  }
  res.status(statusCode).json(payload);
}

export function sendError(
  res: Response,
  statusCode: number,
  code: string,
  message: string,
  field?: string,
): void {
  const payload: ApiResponse<null> = {
    success: false,
    data: null,
    error: {
      code,
      message,
      ...(field ? { field } : {}),
    },
    timestamp: new Date().toISOString(),
    requestId: typeof res.locals['requestId'] === 'string' ? res.locals['requestId'] : undefined,
  };
  res.status(statusCode).json(payload);
}

export function errorHandler(
  err: unknown,
  req: Request,
  res: Response,
  next: NextFunction,
): void {
  if (res.headersSent) {
    next(err);
    return;
  }

  if (err instanceof AppError) {
    sendError(res, err.statusCode, err.code, err.message, err.field);
    return;
  }

  if (
    err &&
    typeof err === 'object' &&
    'code' in err &&
    (err as { code?: string }).code === 'LIVE_WRITES_DISABLED'
  ) {
    sendError(
      res,
      403,
      'LIVE_WRITES_DISABLED',
      err instanceof Error ? err.message : 'Live SQL Server writes are disabled.',
    );
    return;
  }

  if (process.env['NODE_ENV'] !== 'test') {
    const requestId = typeof res.locals['requestId'] === 'string' ? res.locals['requestId'] : '-';
    const routePath = req.originalUrl.split('?')[0];
    console.error(
      `[platform-api] Unhandled error requestId=${requestId} ${req.method} ${routePath}\n${
        err instanceof Error ? (err.stack ?? err.message) : String(err)
      }`,
    );
  }

  if (err instanceof SynaptixAuthError) {
    sendError(res, 502, 'UPSTREAM_ERROR', 'A game service is temporarily unavailable.');
    return;
  }

  sendError(res, 500, 'INTERNAL_ERROR', 'Internal server error.');
}
