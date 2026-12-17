import type { DatabaseSync } from 'node:sqlite';
import type { NextFunction, Request, Response } from 'express';
import { sha256Hex } from '../database/passwordHashing.js';
import { sendError } from './responseEnvelope.js';

const MAX_KEY_LENGTH = 200;
const STALE_RESERVATION_MS = 5 * 60_000;

export function createIdempotencyMiddleware(platformDb: DatabaseSync) {
  return (req: Request, res: Response, next: NextFunction): void => {
    const key = req.header('idempotency-key')?.trim();
    if (!key) {
      sendError(
        res,
        400,
        'IDEMPOTENCY_KEY_REQUIRED',
        'Idempotency-Key header is required for this mutation.',
      );
      return;
    }
    if (key.length > MAX_KEY_LENGTH) {
      sendError(
        res,
        400,
        'IDEMPOTENCY_KEY_INVALID',
        `Idempotency-Key must be at most ${MAX_KEY_LENGTH} characters.`,
      );
      return;
    }

    const actorId = req.auth?.accountId ?? 'anonymous';
    const compositeKey = `${actorId}:${req.method}:${req.baseUrl}${req.path}:${key}`;
    const requestHash = sha256Hex(JSON.stringify(req.body ?? {}));

    const sendInProgress = (): void => {
      res.setHeader('Retry-After', '2');
      sendError(
        res,
        409,
        'IDEMPOTENCY_IN_PROGRESS',
        'A request with this Idempotency-Key is still being processed.',
      );
    };

    let existing = platformDb
      .prepare(
        'SELECT request_hash, status_code, response_json, created_at FROM idempotency_keys WHERE key = ?',
      )
      .get(compositeKey) as
      | { request_hash: string; status_code: number; response_json: string; created_at: string }
      | undefined;

    if (existing) {
      if (existing.request_hash !== requestHash) {
        sendError(
          res,
          409,
          'IDEMPOTENCY_CONFLICT',
          'Idempotency-Key was already used with a different request payload.',
        );
        return;
      }

      if (existing.status_code === 0) {
        const ageMs = Date.now() - Date.parse(existing.created_at);
        if (!(ageMs > STALE_RESERVATION_MS)) {
          sendInProgress();
          return;
        }
        platformDb.prepare('DELETE FROM idempotency_keys WHERE key = ?').run(compositeKey);
        existing = undefined;
      } else {
        res.setHeader('X-Idempotent-Replay', 'true');
        res.status(existing.status_code).json(JSON.parse(existing.response_json));
        return;
      }
    }

    try {
      platformDb
        .prepare(
          `INSERT INTO idempotency_keys (
            key, method, path, actor_id, request_hash, status_code, response_json, created_at
          ) VALUES (?, ?, ?, ?, ?, 0, '', ?)`,
        )
        .run(
          compositeKey,
          req.method,
          `${req.baseUrl}${req.path}`,
          actorId,
          requestHash,
          new Date().toISOString(),
        );
    } catch {
      sendInProgress();
      return;
    }

    let responseCaptured = false;
    const releaseReservation = (): void => {
      try {
        platformDb
          .prepare('DELETE FROM idempotency_keys WHERE key = ? AND status_code = 0')
          .run(compositeKey);
      } catch {
        // Do not break response if idempotency persistence fails
      }
    };

    const originalJson = res.json.bind(res);
    res.json = ((body: unknown) => {
      if (!responseCaptured) {
        responseCaptured = true;
        if (res.statusCode >= 200 && res.statusCode < 300) {
          try {
            platformDb
              .prepare(
                'UPDATE idempotency_keys SET status_code = ?, response_json = ? WHERE key = ?',
              )
              .run(res.statusCode, JSON.stringify(body), compositeKey);
          } catch {
            // Do not break response if idempotency persistence fails
          }
        } else {
          releaseReservation();
        }
      }
      return originalJson(body);
    }) as Response['json'];

    res.on('finish', () => {
      if (!responseCaptured && res.statusCode >= 400) {
        responseCaptured = true;
        releaseReservation();
      }
    });

    next();
  };
}

export function pruneIdempotencyKeys(
  platformDb: DatabaseSync,
  maxAgeMs = 7 * 86_400_000,
): void {
  platformDb
    .prepare('DELETE FROM idempotency_keys WHERE created_at < ?')
    .run(new Date(Date.now() - maxAgeMs).toISOString());
}

export function validateConfirmationPhrase(
  provided: unknown,
  expectedPhrase: string,
): boolean {
  return typeof provided === 'string' && provided.trim() === expectedPhrase;
}
