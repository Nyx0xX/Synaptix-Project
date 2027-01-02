import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import { Router, type RequestHandler } from 'express';
import { z } from 'zod';
import {
  CouponRedeemRequestSchema,
  PRINTABLE_ASCII_PASSWORD_REGEX,
  RACE_TO_FACTION,
  ResetGamePinRequestSchema,
  type RaceCode,
  type AccountOverview,
  type ResetGamePinResult,
  type StoreOrder,
  type SupportTicket,
  type TalicType,
  type WebSessionInfo,
} from '@reforged-faith/shared-contracts';
import {
  buildSessionCookieOptions,
  type PlatformEnvironment,
} from '../../configuration/environment.js';
import {
  EXTERNAL_AUTH_PASSWORD_SENTINEL,
  hashPassword,
  verifyPassword,
} from '../../database/passwordHashing.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import {
  SynaptixAuthError,
  type SynaptixAuthClient,
  type SynaptixCashTransaction,
} from '../../game-integration/synaptixAuthClient.js';
import {
  mapTicketCategoryToDiscord,
  type DiscordTicketBridgeClient,
} from '../../game-integration/discordTicketBridgeClient.js';
import {
  generateNextTicketId,
  invalidateTicketSyncDebounce,
  mapSupportTicketRow,
  syncTicketWithDiscord,
  type SupportMessageRow,
  type SupportTicketRow,
} from '../tickets/ticketSyncService.js';
import { createAuthMiddleware } from '../../middlewares/authentication.js';
import { extractClientIpv4 } from '../../middlewares/clientIp.js';
import { createIdempotencyMiddleware } from '../../middlewares/idempotency.js';
import {
  createLoginFailureTracker,
  type LoginFailureTracker,
} from '../../middlewares/rateLimiter.js';
import { AppError, sendError, sendSuccess } from '../../middlewares/responseEnvelope.js';
import { recordAuditLog } from '../auditHelper.js';
import {
  hasActiveStoreSaga,
  mapStoreSagaStatusToPublicStatus,
  withAccountWalletLock,
} from './storeSagaReconciler.js';

function isUniqueActiveStoreOrderError(err: unknown): boolean {
  const message = err instanceof Error ? err.message : String(err);
  return /unique constraint/i.test(message);
}

function truncateFailureReason(value: string, maxLen = 240): string {
  return value.length <= maxLen ? value : `${value.slice(0, maxLen - 3)}...`;
}

function parseStoredUpgradeSpec(
  rawUpgradeSlots: number | null | undefined,
  rawTalicsJson: string | null | undefined,
): { upgradeSlots: number; talics: TalicType[] } {
  const slots = Number.isFinite(Number(rawUpgradeSlots))
    ? Math.max(0, Math.min(7, Math.trunc(Number(rawUpgradeSlots))))
    : 0;
  if (slots === 0 || !rawTalicsJson) {
    return { upgradeSlots: slots, talics: [] };
  }
  try {
    const parsed = JSON.parse(rawTalicsJson);
    if (!Array.isArray(parsed)) {
      return { upgradeSlots: slots, talics: [] };
    }
    const validTalics: TalicType[] = [];
    for (const entry of parsed) {
      const n = Number(entry);
      if (Number.isInteger(n) && n >= 0 && n <= 13) {
        validTalics.push(n as TalicType);
      }
      if (validTalics.length >= slots) {
        break;
      }
    }
    return { upgradeSlots: slots, talics: validTalics };
  } catch {
    return { upgradeSlots: slots, talics: [] };
  }
}

function runImmediateTransaction<T>(db: DatabaseSync, work: () => T): T {
  db.exec('BEGIN IMMEDIATE');
  try {
    const result = work();
    db.exec('COMMIT');
    return result;
  } catch (err) {
    db.exec('ROLLBACK');
    throw err;
  }
}

const COUPON_MAX_FAILED_ATTEMPTS = 8;
const COUPON_FAILURE_WINDOW_MS = 15 * 60_000;
const COUPON_LOCKOUT_MS = 15 * 60_000;
const COUPON_TRACKER_MAX_ENTRIES = 10_000;

interface CouponFailureState {
  failures: number;
  windowStartedAt: number;
  lockedUntil: number;
}

function createCouponFailureTracker() {
  const states = new Map<string, CouponFailureState>();

  const sweepExpired = (now: number): void => {
    for (const [key, state] of states) {
      const lockExpired = state.lockedUntil === 0 || state.lockedUntil <= now;
      const windowExpired = now - state.windowStartedAt > COUPON_FAILURE_WINDOW_MS;
      if (lockExpired && windowExpired) {
        states.delete(key);
      }
    }
    while (states.size >= COUPON_TRACKER_MAX_ENTRIES) {
      let evicted = false;
      for (const [key, state] of states) {
        if (state.lockedUntil <= now) {
          states.delete(key);
          evicted = true;
          break;
        }
      }
      if (!evicted) {
        const oldestKey = states.keys().next().value;
        if (oldestKey === undefined) break;
        states.delete(oldestKey);
      }
    }
  };

  return {
    checkCooldown(accountId: string): { blocked: boolean; retryAfterSeconds: number } {
      const now = Date.now();
      const state = states.get(accountId);
      if (!state) return { blocked: false, retryAfterSeconds: 0 };
      if (state.lockedUntil > now) {
        return {
          blocked: true,
          retryAfterSeconds: Math.max(1, Math.ceil((state.lockedUntil - now) / 1000)),
        };
      }
      if (state.lockedUntil > 0 && state.lockedUntil <= now) {
        states.delete(accountId);
      }
      return { blocked: false, retryAfterSeconds: 0 };
    },
    recordFailure(accountId: string): void {
      const now = Date.now();
      const existing = states.get(accountId);
      if (!existing || now - existing.windowStartedAt > COUPON_FAILURE_WINDOW_MS) {
        if (!existing && states.size >= COUPON_TRACKER_MAX_ENTRIES) {
          sweepExpired(now);
        }
        states.set(accountId, {
          failures: 1,
          windowStartedAt: now,
          lockedUntil: 0,
        });
        return;
      }
      existing.failures += 1;
      if (existing.failures >= COUPON_MAX_FAILED_ATTEMPTS) {
        existing.lockedUntil = now + COUPON_LOCKOUT_MS;
      }
    },
    clear(accountId: string): void {
      states.delete(accountId);
    },
  };
}

function parseAccountPagination(
  query: Record<string, unknown>,
  defaultLimit = 25,
  maxLimit = 100,
): { limit: number; offset: number; page: number } {
  const rawLimit = Number(query['limit']);
  const limit =
    Number.isFinite(rawLimit) && rawLimit > 0
      ? Math.min(maxLimit, Math.max(1, Math.trunc(rawLimit)))
      : defaultLimit;
  const rawOffset = Number(query['offset']);
  if (Number.isFinite(rawOffset) && rawOffset >= 0) {
    const offset = Math.trunc(rawOffset);
    return { limit, offset, page: Math.floor(offset / limit) + 1 };
  }
  const rawPage = Number(query['page']);
  const page = Number.isFinite(rawPage) && rawPage >= 1 ? Math.trunc(rawPage) : 1;
  return { limit, offset: (page - 1) * limit, page };
}

function isLiveWritesDisabledError(err: unknown): boolean {
  return (
    typeof err === 'object' &&
    err !== null &&
    (err as { code?: string }).code === 'LIVE_WRITES_DISABLED'
  );
}

const CreateStoreOrderSchema = z.object({
  productId: z.string().min(1),
  characterSerial: z.number().int().nonnegative().optional(),
  quantity: z.number().int().min(1).max(20).default(1),
});

const CreateTicketSchema = z.object({
  category: z.enum(['BILLING', 'TECHNICAL', 'BUG_REPORT', 'PLAYER_REPORT', 'APPEAL']),
  subject: z.string().trim().min(4).max(140),
  description: z.string().trim().min(10).max(4000),
  priority: z.enum(['LOW', 'NORMAL', 'HIGH', 'URGENT']).default('NORMAL'),
  characterName: z.string().trim().max(32).optional(),
});

const ReplyTicketSchema = z.object({
  body: z.string().trim().min(2).max(4000),
});

const ChangePasswordSchema = z.object({
  currentPassword: z.string().min(1).max(128),
  newPassword: z
    .string()
    .regex(
      PRINTABLE_ASCII_PASSWORD_REGEX,
      'Password must be 8-64 printable ASCII characters without spaces.',
    ),
  totpCode: z.string().trim().min(6).max(32).optional(),
});

export function createAccountRouter(deps: {
  platformDb: DatabaseSync;
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  authClient?: SynaptixAuthClient;
  discordBridge?: DiscordTicketBridgeClient;
  loginFailureTracker?: LoginFailureTracker;
  ticketRateLimiter?: RequestHandler;
}) {
  const router = Router();
  const loginFailureTracker = deps.loginFailureTracker ?? createLoginFailureTracker();
  const couponFailureTracker = createCouponFailureTracker();
  const ticketRateLimiter: RequestHandler = deps.ticketRateLimiter ?? ((_req, _res, next) => next());
  const { requireAuth } = createAuthMiddleware(deps.platformDb, deps.env);
  const requireIdempotencyKey = createIdempotencyMiddleware(deps.platformDb);
  const isLiveMode = deps.gameGateway.driverName !== 'sandbox' && Boolean(deps.authClient);

  router.use(requireAuth);

  router.get('/overview', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const user = deps.platformDb
        .prepare(
          `SELECT id, username, email, account_serial, cash_points, vote_points,
                  premium_active_until, account_status, ban_reason, last_login_at, created_at
           FROM platform_users WHERE id = ?`,
        )
        .get(auth.accountId) as
        | {
            id: string;
            username: string;
            email: string;
            account_serial: number;
            cash_points: number;
            vote_points: number;
            premium_active_until: string | null;
            account_status: AccountOverview['accountStatus'];
            ban_reason: string | null;
            last_login_at: string | null;
            created_at: string;
          }
        | undefined;

      if (!user) {
        next(new AppError(404, 'ACCOUNT_NOT_FOUND', 'Account not found.'));
        return;
      }

      let cashPoints = user.cash_points;
      let votePoints = user.vote_points;
      let premiumActiveUntil = user.premium_active_until;
      let cashTransactions: SynaptixCashTransaction[] = [];

      if (isLiveMode && deps.authClient) {
        try {
          const billing = await deps.authClient.getBilling(user.account_serial);
          const hasActiveOrder = hasActiveStoreSaga(deps.platformDb, user.id);

          votePoints = Number(billing.profile.votes ?? votePoints);
          premiumActiveUntil = billing.profile.premium_end_at ?? null;
          cashTransactions = billing.transactions ?? [];

          if (hasActiveOrder) {
            deps.platformDb
              .prepare(
                `UPDATE platform_users
                 SET vote_points = ?, premium_active_until = ?, updated_at = ?
                 WHERE id = ?`,
              )
              .run(votePoints, premiumActiveUntil, new Date().toISOString(), user.id);
          } else {
            cashPoints = Number(billing.profile.cash_balance ?? cashPoints);
            deps.platformDb
              .prepare(
                `UPDATE platform_users
                 SET cash_points = ?, vote_points = ?, premium_active_until = ?, updated_at = ?
                 WHERE id = ?`,
              )
              .run(cashPoints, votePoints, premiumActiveUntil, new Date().toISOString(), user.id);
          }
        } catch {
          // Fall back to cached SQLite values if AuthServer billing is temporarily unreachable
        }
      }

      const characters = await deps.gameGateway.getCharactersByAccount(user.account_serial);
      const overview: AccountOverview & { cashTransactions: SynaptixCashTransaction[] } = {
        accountId: user.id,
        username: user.username,
        email: user.email,
        cashPoints,
        votePoints,
        premiumActiveUntil,
        accountStatus: user.account_status,
        banReason: user.ban_reason,
        lastLoginAt: user.last_login_at,
        createdAt: user.created_at,
        characterCount: characters.length,
        cashTransactions,
      };

      sendSuccess(res, overview);
    } catch (err) {
      next(err);
    }
  });

  router.get('/cash-transactions', async (req, res, next) => {
    try {
      const auth = req.auth!;
      if (isLiveMode && deps.authClient) {
        try {
          const billing = await deps.authClient.getBilling(auth.accountSerial);
          sendSuccess(res, billing.transactions ?? []);
          return;
        } catch {
          sendSuccess(res, []);
          return;
        }
      }
      sendSuccess(res, []);
    } catch (err) {
      next(err);
    }
  });

  router.post('/password', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const parsed = ChangePasswordSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid password format.',
          ),
        );
        return;
      }

      const clientIp = req.ip || req.socket.remoteAddress || 'unknown';
      const cooldown = loginFailureTracker.checkCooldown(auth.username, clientIp);
      if (cooldown.blocked) {
        res.setHeader('Retry-After', String(cooldown.retryAfterSeconds));
        sendError(
          res,
          429,
          'ACCOUNT_COOLDOWN',
          'Too many failed attempts. Please wait before trying again.',
        );
        return;
      }

      const rejectInvalidPassword = (): void => {
        loginFailureTracker.recordFailure(auth.username, clientIp);
        next(new AppError(401, 'INVALID_PASSWORD', 'Current account password is incorrect.'));
      };

      if (isLiveMode && deps.authClient) {
        if (!deps.env.RF_ALLOW_LIVE_WRITES) {
          next(new AppError(403, 'LIVE_WRITES_DISABLED', 'Live game writes are disabled.'));
          return;
        }
        try {
          await deps.authClient.clientChangePassword(
            auth.username,
            parsed.data.currentPassword,
            parsed.data.newPassword,
            parsed.data.totpCode,
            extractClientIpv4(req.ip),
          );
        } catch (err) {
          if (err instanceof SynaptixAuthError) {
            if (err.code === 'login.2fa_required') {
              next(
                new AppError(
                  401,
                  '2FA_REQUIRED',
                  err.message || 'Two-factor authentication code is required.',
                ),
              );
            } else if (err.code === 'login.invalid_2fa') {
              loginFailureTracker.recordFailure(auth.username, clientIp);
              next(
                new AppError(
                  401,
                  'INVALID_2FA_CODE',
                  err.message || 'Invalid two-factor authentication code.',
                ),
              );
            } else if (err.code === 'login.2fa_reused') {
              loginFailureTracker.recordFailure(auth.username, clientIp);
              next(
                new AppError(
                  401,
                  'REUSED_2FA_CODE',
                  err.message || 'Two-factor authentication code has already been used.',
                ),
              );
            } else if (err.status === 401 || err.status === 400) {
              rejectInvalidPassword();
            } else if (err.status === 409) {
              next(
                new AppError(
                  409,
                  'ACCOUNT_ONLINE',
                  'Log out of the game before changing your password.',
                ),
              );
            } else if (err.status === 403) {
              next(new AppError(403, 'ACCOUNT_BANNED', 'This account is restricted.'));
            } else {
              next(
                new AppError(
                  502,
                  'AUTH_SERVER_UNAVAILABLE',
                  'Password verification is temporarily unavailable.',
                ),
              );
            }
            return;
          }
          throw err;
        }
      } else {
        const currentUser = deps.platformDb
          .prepare('SELECT password_hash FROM platform_users WHERE id = ?')
          .get(auth.accountId) as { password_hash: string } | undefined;
        if (
          !currentUser ||
          !(await verifyPassword(parsed.data.currentPassword, currentUser.password_hash))
        ) {
          rejectInvalidPassword();
          return;
        }
      }

      loginFailureTracker.clear(auth.username, clientIp);
      const nextPasswordHash = isLiveMode
        ? EXTERNAL_AUTH_PASSWORD_SENTINEL
        : await hashPassword(parsed.data.newPassword);
      const now = new Date().toISOString();
      deps.platformDb
        .prepare('UPDATE platform_users SET password_hash = ?, updated_at = ? WHERE id = ?')
        .run(nextPasswordHash, now, auth.accountId);

      const revoked = deps.platformDb
        .prepare(
          `UPDATE auth_sessions SET revoked_at = ?
           WHERE account_id = ? AND id != ? AND revoked_at IS NULL`,
        )
        .run(now, auth.accountId, auth.sessionId);

      sendSuccess(res, { updated: true, revokedSessions: Number(revoked.changes) });
    } catch (err) {
      next(err);
    }
  });

  router.post('/reset-pin', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const parsed = ResetGamePinRequestSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Current account password is required.',
          ),
        );
        return;
      }

      const clientIp = req.ip || req.socket.remoteAddress || 'unknown';
      const cooldown = loginFailureTracker.checkCooldown(auth.username, clientIp);
      if (cooldown.blocked) {
        res.setHeader('Retry-After', String(cooldown.retryAfterSeconds));
        sendError(
          res,
          429,
          'ACCOUNT_COOLDOWN',
          'Too many failed attempts. Please wait before trying again.',
        );
        return;
      }

      const user = deps.platformDb
        .prepare(
          'SELECT id, username, account_serial, password_hash FROM platform_users WHERE id = ?',
        )
        .get(auth.accountId) as
        | {
            id: string;
            username: string;
            account_serial: number;
            password_hash: string;
          }
        | undefined;

      if (!user) {
        next(new AppError(404, 'ACCOUNT_NOT_FOUND', 'Account not found.'));
        return;
      }

      if (isLiveMode && deps.authClient) {
        if (!deps.env.RF_ALLOW_LIVE_WRITES) {
          next(new AppError(403, 'LIVE_WRITES_DISABLED', 'Live game writes are disabled.'));
          return;
        }
        try {
          await deps.authClient.resetGamePin(
            user.username,
            parsed.data.password,
            extractClientIpv4(req.ip),
            parsed.data.totpCode,
          );
        } catch (err) {
          if (err instanceof SynaptixAuthError) {
            if (err.code === 'login.2fa_required') {
              next(
                new AppError(
                  401,
                  '2FA_REQUIRED',
                  err.message || 'Two-factor authentication code is required.',
                ),
              );
              return;
            }
            if (err.code === 'login.invalid_2fa') {
              loginFailureTracker.recordFailure(auth.username, clientIp);
              next(
                new AppError(
                  401,
                  'INVALID_2FA_CODE',
                  err.message || 'Invalid two-factor authentication code.',
                ),
              );
              return;
            }
            if (err.code === 'login.2fa_reused') {
              loginFailureTracker.recordFailure(auth.username, clientIp);
              next(
                new AppError(
                  401,
                  'REUSED_2FA_CODE',
                  err.message || 'Two-factor authentication code has already been used.',
                ),
              );
              return;
            }
            if (err.code === 'account.wrong_password' || err.status === 400 || err.status === 401) {
              loginFailureTracker.recordFailure(auth.username, clientIp);
              next(new AppError(401, 'INVALID_PASSWORD', 'Current account password is incorrect.'));
              return;
            }
            if (err.status === 429) {
              next(new AppError(429, 'RATE_LIMITED', err.message));
              return;
            }
            if (err.status === 403) {
              next(new AppError(403, 'IP_BLOCKED', err.message));
              return;
            }
            if (err.status === 404) {
              next(new AppError(404, 'ACCOUNT_NOT_FOUND', err.message));
              return;
            }
          }
          throw err;
        }
      } else {
        if (!(await verifyPassword(parsed.data.password, user.password_hash))) {
          loginFailureTracker.recordFailure(auth.username, clientIp);
          next(new AppError(401, 'INVALID_PASSWORD', 'Current account password is incorrect.'));
          return;
        }
      }

      loginFailureTracker.clear(auth.username, clientIp);

      const now = new Date().toISOString();
      deps.platformDb
        .prepare(
          `INSERT INTO notifications (id, account_id, title, message, category, is_read, created_at)
           VALUES (?, ?, ?, ?, 'SECURITY', 0, ?)`,
        )
        .run(
          `ntf_${crypto.randomUUID()}`,
          user.id,
          'Fireguard PIN (UILock) Reset',
          'Your in-game Fireguard PIN (UILock) was cleared via Account Security.',
          now,
        );

      const result: ResetGamePinResult = {
        reset: true,
        accountSerial: user.account_serial,
        resetAt: now,
        message:
          'Fireguard PIN (UILock) has been cleared. Initialize a new PIN upon your next in-game bank access.',
      };

      sendSuccess(res, result);
    } catch (err) {
      next(err);
    }
  });

  router.get('/characters', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const characters = await deps.gameGateway.getCharactersByAccount(auth.accountSerial);
      sendSuccess(res, characters, 200, { total: characters.length });
    } catch (err) {
      next(err);
    }
  });

  router.get('/characters/:serial', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const serial = Number(req.params['serial']);
      if (!Number.isInteger(serial) || serial < 0) {
        next(new AppError(400, 'INVALID_CHARACTER_SERIAL', 'Invalid character serial.'));
        return;
      }

      const details = await deps.gameGateway.getCharacterDetails(auth.accountSerial, serial);
      if (!details) {
        next(
          new AppError(
            404,
            'CHARACTER_NOT_FOUND',
            `Character #${serial} not found on your account.`,
          ),
        );
        return;
      }

      sendSuccess(res, details);
    } catch (err) {
      next(err);
    }
  });

  router.post('/characters/:serial/unstuck', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const serial = Number(req.params['serial']);
      if (!Number.isInteger(serial) || serial < 0) {
        next(new AppError(400, 'INVALID_CHARACTER_SERIAL', 'Invalid character serial.'));
        return;
      }

      const result = await deps.gameGateway.unstuckCharacterToHq(auth.accountSerial, serial);
      sendSuccess(res, result);
    } catch (err) {
      next(err);
    }
  });

  router.get('/sessions', (req, res) => {
    const auth = req.auth!;
    const nowIso = new Date().toISOString();
    const { limit, offset, page } = parseAccountPagination(
      req.query as Record<string, unknown>,
      25,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, ip_address, user_agent, created_at, expires_at
         FROM auth_sessions
         WHERE account_id = ? AND revoked_at IS NULL AND expires_at > ?
         ORDER BY created_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(auth.accountId, nowIso, limit, offset) as Array<{
      id: string;
      ip_address: string | null;
      user_agent: string | null;
      created_at: string;
      expires_at: string;
    }>;

    const sessions: WebSessionInfo[] = rows
      .map((r) => ({
        id: r.id,
        ipAddress: r.ip_address,
        userAgent: r.user_agent,
        createdAt: r.created_at,
        expiresAt: r.expires_at,
        isCurrent: r.id === auth.sessionId,
      }))
      .sort((a, b) => Number(b.isCurrent) - Number(a.isCurrent));

    sendSuccess(res, sessions, 200, { total: sessions.length, limit, offset, page });
  });

  router.delete('/sessions/:sessionId', (req, res, next) => {
    const auth = req.auth!;
    const sessionId = String(req.params['sessionId'] ?? '').trim();
    if (!sessionId) {
      next(new AppError(400, 'INVALID_SESSION_ID', 'Session ID is required.'));
      return;
    }

    const existing = deps.platformDb
      .prepare('SELECT id FROM auth_sessions WHERE id = ? AND account_id = ?')
      .get(sessionId, auth.accountId) as { id: string } | undefined;

    if (!existing) {
      next(new AppError(404, 'SESSION_NOT_FOUND', 'Session not found on your account.'));
      return;
    }

    deps.platformDb
      .prepare('UPDATE auth_sessions SET revoked_at = ? WHERE id = ? AND account_id = ?')
      .run(new Date().toISOString(), sessionId, auth.accountId);

    if (sessionId === auth.sessionId) {
      res.clearCookie(deps.env.COOKIE_NAME, buildSessionCookieOptions(deps.env));
    }

    sendSuccess(res, { revoked: true, sessionId });
  });

  router.post('/sessions/revoke-others', (req, res) => {
    const auth = req.auth!;
    const result = deps.platformDb
      .prepare(
        `UPDATE auth_sessions
         SET revoked_at = ?
         WHERE account_id = ? AND id != ? AND revoked_at IS NULL`,
      )
      .run(new Date().toISOString(), auth.accountId, auth.sessionId);

    sendSuccess(res, { revokedCount: Number(result.changes ?? 0) });
  });

  router.get('/store/orders', (req, res) => {
    const auth = req.auth!;
    const { limit, offset, page } = parseAccountPagination(
      req.query as Record<string, unknown>,
      25,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, account_id, character_serial, character_name, product_id,
                product_name, quantity, total_cash_points, status, created_at, delivered_at
         FROM store_orders
         WHERE account_id = ?
         ORDER BY created_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(auth.accountId, limit, offset) as Array<{
      id: string;
      account_id: string;
      character_serial: number;
      character_name: string;
      product_id: string;
      product_name: string;
      quantity: number;
      total_cash_points: number;
      status: string;
      created_at: string;
      delivered_at: string | null;
    }>;

    const orders: StoreOrder[] = rows.map((r) => ({
      id: r.id,
      accountId: r.account_id,
      characterSerial: r.character_serial,
      characterName: r.character_name,
      productId: r.product_id,
      productName: r.product_name,
      quantity: r.quantity,
      totalCashPoints: r.total_cash_points,
      status: mapStoreSagaStatusToPublicStatus(r.status),
      createdAt: r.created_at,
      deliveredAt: r.delivered_at,
    }));

    sendSuccess(res, orders, 200, { total: orders.length, limit, offset, page });
  });

  router.post('/store/orders', requireIdempotencyKey, async (req, res, next) => {
    try {
      const auth = req.auth!;
      const parsed = CreateStoreOrderSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid store order payload.',
          ),
        );
        return;
      }

      const product = deps.platformDb
        .prepare(
          `SELECT id, item_code, name, price_cash_points, stack_quantity, race_restriction,
                  product_kind, duration_days, cash_grant_amount, upgrade_slots, talics_json, active
           FROM store_products WHERE id = ?`,
        )
        .get(parsed.data.productId) as
        | {
            id: string;
            item_code: string;
            name: string;
            price_cash_points: number;
            stack_quantity: number;
            race_restriction: number | null;
            product_kind: string;
            duration_days: number | null;
            cash_grant_amount: number | null;
            upgrade_slots: number | null;
            talics_json: string | null;
            active: number;
          }
        | undefined;

      if (!product || product.active !== 1) {
        next(new AppError(404, 'PRODUCT_NOT_FOUND', 'Store product not found or inactive.'));
        return;
      }

      if (product.product_kind === 'CASH_PACK') {
        next(
          new AppError(
            501,
            'PAYMENT_GATEWAY_REQUIRED',
            'Cash Coin packs require a verified payment gateway, which is not yet available.',
          ),
        );
        return;
      }

      const quantity = parsed.data.quantity;
      const totalCost = product.price_cash_points * quantity;
      const characters = await deps.gameGateway.getCharactersByAccount(auth.accountSerial);
      const targetCharacter =
        parsed.data.characterSerial !== undefined
          ? characters.find((c) => c.serial === parsed.data.characterSerial)
          : characters[0];

      if (product.product_kind === 'ITEM' && !targetCharacter) {
        next(
          new AppError(
            400,
            'CHARACTER_REQUIRED',
            'A valid owned character is required to receive item deliveries.',
          ),
        );
        return;
      }

      if (
        product.product_kind === 'ITEM' &&
        product.race_restriction !== null &&
        targetCharacter &&
        RACE_TO_FACTION[product.race_restriction as RaceCode] !==
          RACE_TO_FACTION[targetCharacter.race]
      ) {
        next(
          new AppError(
            400,
            'RACE_RESTRICTED',
            'This item cannot be delivered to a character of that race.',
          ),
        );
        return;
      }

      await withAccountWalletLock(auth.accountId, async () => {
        const user = deps.platformDb
          .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
          .get(auth.accountId) as { cash_points: number } | undefined;

        if (!user) {
          next(new AppError(404, 'ACCOUNT_NOT_FOUND', 'Account not found.'));
          return;
        }

        const now = new Date().toISOString();
        const orderId = `ord_${crypto.randomUUID()}`;
        const orderCharacterSerial = targetCharacter?.serial ?? 0;
        const orderCharacterName = targetCharacter?.name ?? auth.username;

        let walletDebited = false;
        if (isLiveMode) {
          try {
            runImmediateTransaction(deps.platformDb, () => {
              deps.platformDb
                .prepare(
                  `INSERT INTO store_orders (
                    id, account_id, character_serial, character_name, product_id,
                    product_name, quantity, total_cash_points, status, created_at,
                    delivered_at, updated_at, failure_reason
                  ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'INITIATED', ?, NULL, ?, NULL)`,
                )
                .run(
                  orderId,
                  auth.accountId,
                  orderCharacterSerial,
                  orderCharacterName,
                  product.id,
                  product.name,
                  quantity,
                  totalCost,
                  now,
                  now,
                );
            });
          } catch (err) {
            if (isUniqueActiveStoreOrderError(err)) {
              next(
                new AppError(
                  409,
                  'STORE_ORDER_IN_PROGRESS',
                  'Another store purchase is already in progress for this account. Please wait a moment and try again.',
                ),
              );
              return;
            }
            throw err;
          }
        } else {
          let reserved: boolean;
          try {
            reserved = runImmediateTransaction(deps.platformDb, () => {
              const debit = deps.platformDb
                .prepare(
                  `UPDATE platform_users SET cash_points = cash_points - ?, updated_at = ?
                   WHERE id = ? AND cash_points >= ?`,
                )
                .run(totalCost, now, auth.accountId, totalCost);
              if (Number(debit.changes) !== 1) return false;

              deps.platformDb
                .prepare(
                  `INSERT INTO store_orders (
                    id, account_id, character_serial, character_name, product_id,
                    product_name, quantity, total_cash_points, status, created_at,
                    delivered_at, updated_at, failure_reason
                  ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'INITIATED', ?, NULL, ?, NULL)`,
                )
                .run(
                  orderId,
                  auth.accountId,
                  orderCharacterSerial,
                  orderCharacterName,
                  product.id,
                  product.name,
                  quantity,
                  totalCost,
                  now,
                  now,
                );
              return true;
            });
          } catch (err) {
            if (isUniqueActiveStoreOrderError(err)) {
              next(
                new AppError(
                  409,
                  'STORE_ORDER_IN_PROGRESS',
                  'Another store purchase is already in progress for this account. Please wait a moment and try again.',
                ),
              );
              return;
            }
            throw err;
          }

          if (!reserved) {
            const current = deps.platformDb
              .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
              .get(auth.accountId) as { cash_points: number } | undefined;
            next(
              new AppError(
                400,
                'INSUFFICIENT_CASH_POINTS',
                `Requires ${totalCost} Cash Points (balance: ${current?.cash_points ?? user.cash_points}).`,
              ),
            );
            return;
          }
        }

        try {
          const authoritativeBalance = await deps.gameGateway.adjustCashPoints(
            auth.accountSerial,
            -totalCost,
            {
              referenceId: orderId,
              txType: 'PURCHASE',
              characterName: targetCharacter?.name,
              itemCode: product.item_code,
            },
          );
          walletDebited = true;

          const debitedAt = new Date().toISOString();
          runImmediateTransaction(deps.platformDb, () => {
            deps.platformDb
              .prepare("UPDATE store_orders SET status = 'DEBITED', updated_at = ? WHERE id = ?")
              .run(debitedAt, orderId);
            if (isLiveMode) {
              deps.platformDb
                .prepare('UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?')
                .run(authoritativeBalance, debitedAt, auth.accountId);
            }
          });

          if (product.product_kind === 'PREMIUM') {
            const days = (product.duration_days ?? 1) * quantity;
            const nextExpiry = await deps.gameGateway.grantPremiumDays(auth.accountSerial, days);
            deps.platformDb
              .prepare('UPDATE platform_users SET premium_active_until = ? WHERE id = ?')
              .run(nextExpiry, auth.accountId);
          } else {
            const upgradeSpec = parseStoredUpgradeSpec(product.upgrade_slots, product.talics_json);
            await deps.gameGateway.distributeItem({
              characterSerial: targetCharacter!.serial,
              itemCode: product.item_code,
              quantity: product.stack_quantity * quantity,
              upgradeSlots: upgradeSpec.upgradeSlots,
              talics: upgradeSpec.talics,
            });
          }
        } catch (err) {
          const errMsg = err instanceof Error ? err.message : String(err);
          let refundFailed = false;
          if (isLiveMode) {
            if (walletDebited) {
              try {
                const refundedBalance = await deps.gameGateway.adjustCashPoints(
                  auth.accountSerial,
                  totalCost,
                  {
                    referenceId: `${orderId}:refund`,
                    txType: 'TOPUP',
                    characterName: targetCharacter?.name,
                    itemCode: product.item_code,
                  },
                );
                const refundedAt = new Date().toISOString();
                runImmediateTransaction(deps.platformDb, () => {
                  deps.platformDb
                    .prepare(
                      'UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?',
                    )
                    .run(refundedBalance, refundedAt, auth.accountId);
                  deps.platformDb
                    .prepare(
                      `UPDATE store_orders
                       SET status = 'REFUNDED', updated_at = ?, failure_reason = ?
                       WHERE id = ?`,
                    )
                    .run(
                      refundedAt,
                      truncateFailureReason(`DELIVERY_FAILED_REFUNDED: ${errMsg}`),
                      orderId,
                    );
                });
              } catch (refundErr) {
                refundFailed = true;
                const refundErrMsg =
                  refundErr instanceof Error ? refundErr.message : String(refundErr);
                const failedAt = new Date().toISOString();
                runImmediateTransaction(deps.platformDb, () => {
                  deps.platformDb
                    .prepare(
                      `UPDATE store_orders
                       SET status = 'RECONCILE_REQUIRED', updated_at = ?, failure_reason = ?
                       WHERE id = ?`,
                    )
                    .run(
                      failedAt,
                      truncateFailureReason(`REFUND_FAILED: ${refundErrMsg}`),
                      orderId,
                    );
                  recordAuditLog(deps.platformDb, {
                    actorAccountId: 'system:store-saga',
                    actorUsername: 'system',
                    actorRole: 'administrator',
                    action: 'STORE_ORDER_RECONCILE_REQUIRED',
                    targetType: 'STORE',
                    targetId: orderId,
                    reason: `Live store order refund failed after debit for account ${auth.accountId}`,
                    metadata: {
                      accountId: auth.accountId,
                      accountSerial: auth.accountSerial,
                      productId: product.id,
                      totalCashPoints: totalCost,
                      deliveryError: errMsg,
                      refundError: refundErrMsg,
                    },
                  });
                });
              }
            } else {
              const failedAt = new Date().toISOString();
              deps.platformDb
                .prepare(
                  `UPDATE store_orders
                   SET status = 'FAILED', updated_at = ?, failure_reason = ?
                   WHERE id = ?`,
                )
                .run(failedAt, truncateFailureReason(`DEBIT_FAILED: ${errMsg}`), orderId);
            }
          } else {
            const refundedAt = new Date().toISOString();
            deps.platformDb
              .prepare(
                'UPDATE platform_users SET cash_points = cash_points + ?, updated_at = ? WHERE id = ?',
              )
              .run(totalCost, refundedAt, auth.accountId);

            if (walletDebited) {
              try {
                await deps.gameGateway.adjustCashPoints(auth.accountSerial, totalCost, {
                  referenceId: `${orderId}:refund`,
                  txType: 'TOPUP',
                  characterName: targetCharacter?.name,
                  itemCode: product.item_code,
                });
              } catch {
                refundFailed = true;
              }
            }

            deps.platformDb
              .prepare(
                `UPDATE store_orders
                 SET status = ?, updated_at = ?, failure_reason = ?
                 WHERE id = ?`,
              )
              .run(
                refundFailed ? 'RECONCILE_REQUIRED' : 'FAILED',
                refundedAt,
                truncateFailureReason(
                  refundFailed ? `SANDBOX_REFUND_FAILED: ${errMsg}` : `DELIVERY_FAILED: ${errMsg}`,
                ),
                orderId,
              );
          }

          if (refundFailed) {
            console.error(
              `[platform-api] Store order ${orderId} RECONCILE_REQUIRED for account serial ${auth.accountSerial}; manual wallet reconciliation required.`,
            );
          }

          if (isLiveWritesDisabledError(err)) throw err;
          if (
            isLiveMode &&
            !walletDebited &&
            err instanceof SynaptixAuthError &&
            (err.status === 400 ||
              err.status === 402 ||
              err.code.toLowerCase().includes('insufficient'))
          ) {
            next(
              new AppError(
                400,
                'INSUFFICIENT_CASH_POINTS',
                err.message || `Requires ${totalCost} Cash Points.`,
              ),
            );
            return;
          }
          next(
            new AppError(
              502,
              'ORDER_DELIVERY_FAILED',
              refundFailed
                ? 'The purchase could not be completed. Support has been notified to restore your balance.'
                : 'The purchase could not be completed. Your Cash Points were refunded.',
            ),
          );
          return;
        }

        const deliveredAt = new Date().toISOString();
        deps.platformDb
          .prepare(
            `UPDATE store_orders
             SET status = 'DELIVERED', delivered_at = ?, updated_at = ?, failure_reason = NULL
             WHERE id = ?`,
          )
          .run(deliveredAt, deliveredAt, orderId);

        const order: StoreOrder = {
          id: orderId,
          accountId: auth.accountId,
          characterSerial: orderCharacterSerial,
          characterName: orderCharacterName,
          productId: product.id,
          productName: product.name,
          quantity,
          totalCashPoints: totalCost,
          status: 'DELIVERED',
          createdAt: now,
          deliveredAt,
        };

        sendSuccess(res, order, 201);
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/coupons/redeem', requireIdempotencyKey, async (req, res, next) => {
    try {
      const auth = req.auth!;
      const couponCooldown = couponFailureTracker.checkCooldown(auth.accountId);
      if (couponCooldown.blocked) {
        res.setHeader('Retry-After', String(couponCooldown.retryAfterSeconds));
        sendError(
          res,
          429,
          'COUPON_COOLDOWN',
          'Too many invalid coupon attempts. Please wait before trying again.',
        );
        return;
      }

      const parsed = CouponRedeemRequestSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid coupon payload.',
          ),
        );
        return;
      }

      const code = parsed.data.code.toUpperCase();
      const coupon = deps.platformDb
        .prepare(
          `SELECT id, code, title, reward_cash_points, reward_item_code,
                  reward_item_quantity, reward_upgrade_slots, reward_talics_json,
                  reward_premium_days, max_redemptions,
                  redemption_count, expires_at, active
           FROM coupons WHERE code = ?`,
        )
        .get(code) as
        | {
            id: string;
            code: string;
            title: string;
            reward_cash_points: number;
            reward_item_code: string | null;
            reward_item_quantity: number;
            reward_upgrade_slots: number | null;
            reward_talics_json: string | null;
            reward_premium_days: number;
            max_redemptions: number;
            redemption_count: number;
            expires_at: string | null;
            active: number;
          }
        | undefined;

      if (!coupon || coupon.active !== 1) {
        couponFailureTracker.recordFailure(auth.accountId);
        next(new AppError(404, 'COUPON_NOT_FOUND', `Coupon '${code}' is invalid or inactive.`));
        return;
      }

      if (coupon.expires_at && Date.parse(coupon.expires_at) <= Date.now()) {
        couponFailureTracker.recordFailure(auth.accountId);
        next(new AppError(410, 'COUPON_EXPIRED', `Coupon '${code}' has expired.`));
        return;
      }

      if (coupon.redemption_count >= coupon.max_redemptions) {
        couponFailureTracker.recordFailure(auth.accountId);
        next(new AppError(409, 'COUPON_EXHAUSTED', `Coupon '${code}' reached max redemptions.`));
        return;
      }

      const characters = await deps.gameGateway.getCharactersByAccount(auth.accountSerial);
      const character = characters.find((c) => c.serial === parsed.data.characterSerial);
      if (!character) {
        next(
          new AppError(
            404,
            'CHARACTER_NOT_FOUND',
            `Character #${parsed.data.characterSerial} does not belong to your account.`,
          ),
        );
        return;
      }

      await withAccountWalletLock(auth.accountId, async () => {
        const existingRedemption = deps.platformDb
          .prepare(
            'SELECT id FROM coupon_redemptions WHERE coupon_id = ? AND account_serial = ?',
          )
          .get(coupon.id, auth.accountSerial) as { id: string } | undefined;

        if (existingRedemption) {
          next(
            new AppError(
              409,
              'COUPON_ALREADY_REDEEMED',
              `Coupon '${code}' has already been redeemed on this account.`,
            ),
          );
          return;
        }

        const now = new Date().toISOString();
        const redemptionId = `red_${crypto.randomUUID()}`;
        let reservation: 'RESERVED' | 'EXHAUSTED';
        try {
          reservation = runImmediateTransaction(deps.platformDb, () => {
            const bump = deps.platformDb
              .prepare(
                `UPDATE coupons SET redemption_count = redemption_count + 1
                 WHERE id = ? AND redemption_count < max_redemptions`,
              )
              .run(coupon.id);
            if (Number(bump.changes) !== 1) return 'EXHAUSTED';

            deps.platformDb
              .prepare(
                `INSERT INTO coupon_redemptions (id, coupon_id, account_serial, account_id, character_serial, redeemed_at)
                 VALUES (?, ?, ?, ?, ?, ?)`,
              )
              .run(
                redemptionId,
                coupon.id,
                auth.accountSerial,
                auth.accountId,
                character.serial,
                now,
              );
            return 'RESERVED';
          });
        } catch (err) {
          if (!/constraint/i.test(err instanceof Error ? err.message : String(err))) throw err;
          next(
            new AppError(
              409,
              'COUPON_ALREADY_REDEEMED',
              `Coupon '${code}' has already been redeemed on this account.`,
            ),
          );
          return;
        }

        if (reservation === 'EXHAUSTED') {
          next(new AppError(409, 'COUPON_EXHAUSTED', `Coupon '${code}' reached max redemptions.`));
          return;
        }

        let cashGranted = false;
        let walletCredited = false;
        let irreversibleGranted = false;
        const couponUpgradeSpec = parseStoredUpgradeSpec(
          coupon.reward_upgrade_slots,
          coupon.reward_talics_json,
        );
        try {
          if (coupon.reward_item_code) {
            await deps.gameGateway.distributeItem({
              characterSerial: character.serial,
              itemCode: coupon.reward_item_code,
              quantity: coupon.reward_item_quantity,
              upgradeSlots: couponUpgradeSpec.upgradeSlots,
              talics: couponUpgradeSpec.talics,
            });
            irreversibleGranted = true;
          }

          if (coupon.reward_premium_days > 0) {
            const nextExpiry = await deps.gameGateway.grantPremiumDays(
              auth.accountSerial,
              coupon.reward_premium_days,
            );
            irreversibleGranted = true;
            deps.platformDb
              .prepare('UPDATE platform_users SET premium_active_until = ? WHERE id = ?')
              .run(nextExpiry, auth.accountId);
          }

          if (coupon.reward_cash_points > 0) {
            const liveBalance = await deps.gameGateway.adjustCashPoints(
              auth.accountSerial,
              coupon.reward_cash_points,
              {
                referenceId: redemptionId,
                txType: 'COUPON',
                characterName: character.name,
              },
            );
            walletCredited = true;
            if (isLiveMode) {
              deps.platformDb
                .prepare('UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?')
                .run(liveBalance, now, auth.accountId);
            } else {
              deps.platformDb
                .prepare(
                  'UPDATE platform_users SET cash_points = cash_points + ?, updated_at = ? WHERE id = ?',
                )
                .run(coupon.reward_cash_points, now, auth.accountId);
            }
            cashGranted = true;
          }
        } catch (err) {
          if (walletCredited) {
            try {
              const reversedBalance = await deps.gameGateway.adjustCashPoints(
                auth.accountSerial,
                -coupon.reward_cash_points,
                {
                  referenceId: `${redemptionId}:reversal`,
                  txType: 'COUPON',
                  characterName: character.name,
                },
              );
              if (cashGranted) {
                if (isLiveMode) {
                  deps.platformDb
                    .prepare(
                      'UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?',
                    )
                    .run(reversedBalance, new Date().toISOString(), auth.accountId);
                } else {
                  deps.platformDb
                    .prepare(
                      'UPDATE platform_users SET cash_points = MAX(cash_points - ?, 0), updated_at = ? WHERE id = ?',
                    )
                    .run(coupon.reward_cash_points, new Date().toISOString(), auth.accountId);
                }
              }
            } catch {
              irreversibleGranted = true;
              console.error(
                `[platform-api] Coupon redemption ${redemptionId} cash reversal failed for account serial ${auth.accountSerial}; manual wallet reconciliation required.`,
              );
            }
          } else if (cashGranted) {
            deps.platformDb
              .prepare(
                'UPDATE platform_users SET cash_points = MAX(cash_points - ?, 0), updated_at = ? WHERE id = ?',
              )
              .run(coupon.reward_cash_points, new Date().toISOString(), auth.accountId);
          }

          if (irreversibleGranted) {
            console.error(
              `[platform-api] Coupon redemption ${redemptionId} partially delivered; manual reconciliation required.`,
            );
          } else {
            runImmediateTransaction(deps.platformDb, () => {
              deps.platformDb
                .prepare('DELETE FROM coupon_redemptions WHERE id = ?')
                .run(redemptionId);
              deps.platformDb
                .prepare(
                  'UPDATE coupons SET redemption_count = MAX(redemption_count - 1, 0) WHERE id = ?',
                )
                .run(coupon.id);
            });
          }

          if (isLiveWritesDisabledError(err)) throw err;
          next(
            irreversibleGranted
              ? new AppError(
                  502,
                  'COUPON_REWARD_PARTIAL',
                  'Part of the coupon reward could not be delivered. Support has been notified.',
                )
              : new AppError(
                  502,
                  'COUPON_REWARD_FAILED',
                  'The coupon reward could not be delivered. The coupon was not consumed; please try again.',
                ),
          );
          return;
        }

        couponFailureTracker.clear(auth.accountId);
        sendSuccess(res, {
          redeemed: true,
          couponCode: coupon.code,
          title: coupon.title,
          characterSerial: character.serial,
          characterName: character.name,
          rewards: {
            cashPoints: coupon.reward_cash_points,
            premiumDays: coupon.reward_premium_days,
            itemCode: coupon.reward_item_code,
            itemQuantity: coupon.reward_item_code ? coupon.reward_item_quantity : 0,
            upgradeSlots: coupon.reward_item_code ? couponUpgradeSpec.upgradeSlots : 0,
            talics: coupon.reward_item_code ? couponUpgradeSpec.talics : [],
          },
          redeemedAt: now,
        });
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/tickets', (req, res) => {
    const auth = req.auth!;
    const { limit, offset, page } = parseAccountPagination(
      req.query as Record<string, unknown>,
      25,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, account_id, username, character_name, category, subject, description,
                status, priority, assigned_staff_name,
                discord_channel_id, discord_channel_name, linked_discord_user_id,
                created_at, updated_at
         FROM support_tickets
         WHERE account_id = ?
         ORDER BY updated_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(auth.accountId, limit, offset) as unknown as SupportTicketRow[];

    const tickets: SupportTicket[] = rows.map(mapSupportTicketRow);
    sendSuccess(res, tickets, 200, { total: tickets.length, limit, offset, page });
  });

  router.post('/tickets', ticketRateLimiter, async (req, res, next) => {
    try {
      const auth = req.auth!;
      const parsed = CreateTicketSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid support ticket payload.',
          ),
        );
        return;
      }

      const openTickets = deps.platformDb
        .prepare("SELECT COUNT(*) AS cnt FROM support_tickets WHERE account_id = ? AND status != 'CLOSED'")
        .get(auth.accountId) as { cnt: number };
      if (openTickets.cnt >= deps.env.TICKET_MAX_OPEN_PER_ACCOUNT) {
        next(
          new AppError(
            429,
            'TICKET_LIMIT_REACHED',
            'You have too many open tickets. Please close or wait for a resolution before opening another.',
          ),
        );
        return;
      }

      const now = new Date().toISOString();
      const characterName = parsed.data.characterName?.trim() || null;

      const id = runImmediateTransaction(deps.platformDb, () => {
        const ticketId = generateNextTicketId(deps.platformDb);
        deps.platformDb
          .prepare(
            `INSERT INTO support_tickets (
              id, account_id, username, character_name, category, subject, description,
              status, priority, assigned_staff_name,
              discord_channel_id, discord_channel_name, linked_discord_user_id,
              created_at, updated_at
            ) VALUES (?, ?, ?, ?, ?, ?, ?, 'OPEN', ?, NULL, NULL, NULL, NULL, ?, ?)`,
          )
          .run(
            ticketId,
            auth.accountId,
            auth.username,
            characterName,
            parsed.data.category,
            parsed.data.subject,
            parsed.data.description,
            parsed.data.priority,
            now,
            now,
          );
        deps.platformDb
          .prepare(
            `INSERT INTO support_messages (
              id, ticket_id, sender_account_id, sender_username, sender_role, body,
              discord_message_id, source, created_at
            ) VALUES (?, ?, ?, ?, NULL, ?, NULL, 'web', ?)`,
          )
          .run(
            `msg_${crypto.randomUUID()}`,
            ticketId,
            auth.accountId,
            auth.username,
            parsed.data.description,
            now,
          );
        return ticketId;
      });

      let discordChannelId: string | null = null;
      let discordChannelName: string | null = null;
      let linkedDiscordUserId: string | null = null;

      if (deps.discordBridge?.isConfigured) {
        try {
          const bridgeResp = await deps.discordBridge.createTicketChannel({
            ticket_id: id,
            account_id: auth.username,
            ...(characterName ? { character_name: characterName } : {}),
            category: mapTicketCategoryToDiscord(parsed.data.category),
            subject: parsed.data.subject,
            message: parsed.data.description,
          });
          if (bridgeResp.ok && bridgeResp.discord_channel_id) {
            discordChannelId = bridgeResp.discord_channel_id;
            discordChannelName = bridgeResp.channel_name ?? null;
            linkedDiscordUserId = bridgeResp.linked_discord_user_id ?? null;
            deps.platformDb
              .prepare(
                `UPDATE support_tickets
                 SET discord_channel_id = ?, discord_channel_name = ?, linked_discord_user_id = ?
                 WHERE id = ?`,
              )
              .run(discordChannelId, discordChannelName, linkedDiscordUserId, id);
          }
        } catch (err) {
          console.warn(
            `[DiscordBridge] Failed to create Discord ticket channel for ${id}:`,
            err instanceof Error ? err.message : String(err),
          );
        }
      }

      const ticket: SupportTicket = {
        id,
        accountId: auth.accountId,
        username: auth.username,
        characterName,
        category: parsed.data.category,
        subject: parsed.data.subject,
        description: parsed.data.description,
        status: 'OPEN',
        priority: parsed.data.priority,
        assignedStaffName: null,
        discordChannelId,
        discordChannelName,
        linkedDiscordUserId,
        createdAt: now,
        updatedAt: now,
      };

      sendSuccess(res, ticket, 201);
    } catch (err) {
      next(err);
    }
  });

  router.get('/tickets/:id', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const ticketId = req.params['id'] ?? '';
      const row = deps.platformDb
        .prepare(
          `SELECT id, account_id, username, character_name, category, subject, description,
                  status, priority, assigned_staff_name,
                  discord_channel_id, discord_channel_name, linked_discord_user_id,
                  created_at, updated_at
           FROM support_tickets WHERE id = ? AND account_id = ?`,
        )
        .get(ticketId, auth.accountId) as SupportTicketRow | undefined;

      if (!row) {
        next(new AppError(404, 'TICKET_NOT_FOUND', 'Support ticket not found.'));
        return;
      }

      const syncResult = await syncTicketWithDiscord(deps.platformDb, deps.discordBridge, row);

      const messages = deps.platformDb
        .prepare(
          `SELECT id, ticket_id, sender_account_id, sender_username, sender_role, body,
                  discord_message_id, source, created_at
           FROM support_messages WHERE ticket_id = ? ORDER BY created_at ASC, id ASC`,
        )
        .all(row.id) as unknown as SupportMessageRow[];

      sendSuccess(res, {
        ticket: mapSupportTicketRow(row),
        messages,
        discordSynced: syncResult.discordSynced,
        discordOpen: syncResult.discordOpen,
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/tickets/:id/messages', ticketRateLimiter, async (req, res, next) => {
    try {
      const auth = req.auth!;
      const ticketId = String(req.params['id'] ?? '');
      const parsed = ReplyTicketSchema.safeParse(req.body);
      if (!parsed.success) {
        next(new AppError(400, 'VALIDATION_ERROR', 'Message body is required.'));
        return;
      }

      const row = deps.platformDb
        .prepare(
          `SELECT id, status, discord_channel_id
           FROM support_tickets WHERE id = ? AND account_id = ?`,
        )
        .get(ticketId, auth.accountId) as
        | { id: string; status: SupportTicket['status']; discord_channel_id: string | null }
        | undefined;

      if (!row) {
        next(new AppError(404, 'TICKET_NOT_FOUND', 'Support ticket not found.'));
        return;
      }

      if (row.status === 'CLOSED') {
        next(new AppError(400, 'TICKET_CLOSED', 'This support ticket is already closed.'));
        return;
      }

      let discordMessageId: string | null = null;
      if (row.discord_channel_id && deps.discordBridge?.isConfigured) {
        try {
          const bridgeResp = await deps.discordBridge.sendReply(row.discord_channel_id, {
            author: auth.username,
            message: parsed.data.body,
          });
          if (bridgeResp.ok && bridgeResp.discord_message_id) {
            discordMessageId = bridgeResp.discord_message_id;
          }
        } catch (err) {
          console.warn(
            `[DiscordBridge] Failed to relay player reply for ${ticketId}:`,
            err instanceof Error ? err.message : String(err),
          );
        }
      }

      const now = new Date().toISOString();
      const messageId = `msg_${crypto.randomUUID()}`;
      deps.platformDb
        .prepare(
          `INSERT INTO support_messages (
            id, ticket_id, sender_account_id, sender_username, sender_role, body,
            discord_message_id, source, created_at
          ) VALUES (?, ?, ?, ?, NULL, ?, ?, 'web', ?)`,
        )
        .run(
          messageId,
          ticketId,
          auth.accountId,
          auth.username,
          parsed.data.body,
          discordMessageId,
          now,
        );

      deps.platformDb
        .prepare('UPDATE support_tickets SET updated_at = ? WHERE id = ?')
        .run(now, ticketId);

      invalidateTicketSyncDebounce(deps.platformDb, ticketId);

      sendSuccess(
        res,
        {
          id: messageId,
          ticketId,
          body: parsed.data.body,
          discordMessageId,
          createdAt: now,
        },
        201,
      );
    } catch (err) {
      next(err);
    }
  });

  router.post('/tickets/:id/close', async (req, res, next) => {
    try {
      const auth = req.auth!;
      const ticketId = req.params['id'] ?? '';
      const row = deps.platformDb
        .prepare(
          `SELECT id, status, discord_channel_id
           FROM support_tickets WHERE id = ? AND account_id = ?`,
        )
        .get(ticketId, auth.accountId) as
        | { id: string; status: SupportTicket['status']; discord_channel_id: string | null }
        | undefined;

      if (!row) {
        next(new AppError(404, 'TICKET_NOT_FOUND', 'Support ticket not found.'));
        return;
      }

      let transcriptMessages: number | null = null;
      if (row.discord_channel_id && deps.discordBridge?.isConfigured && row.status !== 'CLOSED') {
        try {
          const closeResp = await deps.discordBridge.closeTicketChannel(row.discord_channel_id, {
            closed_by: auth.username,
          });
          if (typeof closeResp.transcript_messages === 'number') {
            transcriptMessages = closeResp.transcript_messages;
          }
        } catch (err) {
          console.warn(
            `[DiscordBridge] Failed to close Discord channel for ${ticketId}:`,
            err instanceof Error ? err.message : String(err),
          );
        }
      }

      const now = new Date().toISOString();
      deps.platformDb
        .prepare("UPDATE support_tickets SET status = 'CLOSED', updated_at = ? WHERE id = ?")
        .run(now, ticketId);

      invalidateTicketSyncDebounce(deps.platformDb, ticketId);

      sendSuccess(res, {
        id: ticketId,
        status: 'CLOSED' as const,
        transcriptMessages,
        closedAt: now,
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/notifications', (req, res) => {
    const auth = req.auth!;
    const { limit, offset, page } = parseAccountPagination(
      req.query as Record<string, unknown>,
      25,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, title, message, category, is_read, created_at
         FROM notifications
         WHERE account_id = ?
         ORDER BY created_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(auth.accountId, limit, offset) as Array<{
      id: string;
      title: string;
      message: string;
      category: string;
      is_read: number;
      created_at: string;
    }>;

    sendSuccess(
      res,
      rows.map((r) => ({
        id: r.id,
        title: r.title,
        message: r.message,
        category: r.category,
        isRead: r.is_read === 1,
        createdAt: r.created_at,
      })),
      200,
      { total: rows.length, limit, offset, page },
    );
  });

  router.patch('/notifications/:id/read', (req, res, next) => {
    const auth = req.auth!;
    const id = req.params['id'] ?? '';
    const existing = deps.platformDb
      .prepare('SELECT id FROM notifications WHERE id = ? AND account_id = ?')
      .get(id, auth.accountId) as { id: string } | undefined;

    if (!existing) {
      next(new AppError(404, 'NOTIFICATION_NOT_FOUND', 'Notification not found.'));
      return;
    }

    deps.platformDb.prepare('UPDATE notifications SET is_read = 1 WHERE id = ?').run(id);
    sendSuccess(res, { id, isRead: true });
  });

  return router;
}
