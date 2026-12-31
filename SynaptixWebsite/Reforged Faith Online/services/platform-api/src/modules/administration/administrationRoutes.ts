import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import { Router } from 'express';
import { z } from 'zod';
import {
  AdminCouponCreateRequestSchema,
  AdminCurrencyAdjustRequestSchema,
  AdminIpBlockCreateRequestSchema,
  AdminItemDistributeRequestSchema,
  AdminModerationRequestSchema,
  AdminStoreProductCreateSchema,
  AdminWorldAnnounceRequestSchema,
  IPV4_OR_CIDR_REGEX,
  PopulationDisplayConfigSchema,
  StaffRoleSchema,
  hasPermission,
  staffRoleRank,
  type StaffRole,
  type AdminActiveSession,
  type AdminCoupon,
  type AdminIpBlockEntry,
  type AuditLogEntry,
  type NewsArticle,
  type SupportTicket,
  type TalicType,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import {
  encodeTalicBitmask,
  type ItemCodeDecoder,
} from '../../game-integration/itemCodeDecoder.js';
import type { SynaptixAuthClient } from '../../game-integration/synaptixAuthClient.js';
import { syncLatestPublishedNewsToLauncherHub } from './launcherHubNewsSync.js';
import type { DiscordTicketBridgeClient } from '../../game-integration/discordTicketBridgeClient.js';
import {
  invalidateTicketSyncDebounce,
  mapSupportTicketRow,
  syncTicketWithDiscord,
  type SupportMessageRow,
  type SupportTicketRow,
} from '../tickets/ticketSyncService.js';
import { createAuthMiddleware } from '../../middlewares/authentication.js';
import {
  createIdempotencyMiddleware,
  validateConfirmationPhrase,
} from '../../middlewares/idempotency.js';
import type { IpFirewall } from '../../middlewares/ipFirewall.js';
import { requirePermission } from '../../middlewares/rbac.js';
import { AppError, sendSuccess } from '../../middlewares/responseEnvelope.js';
import { recordAuditLog, verifyAuditLogChain } from '../auditHelper.js';
import {
  applyPopulationDisplay,
  getPopulationDisplayConfig,
  savePopulationDisplayConfig,
} from '../public/populationDisplay.js';

const NewsStatusEnum = z.enum(['DRAFT', 'PUBLISHED', 'ARCHIVED']);
const NewsCategoryEnum = z.enum(['PATCH_NOTES', 'EVENT', 'ANNOUNCEMENT', 'DEV_BLOG']);

function escapeLikePattern(value: string): string {
  return value.replace(/[\\%_]/g, '\\$&');
}

function parseAdminPagination(
  query: Record<string, unknown>,
  defaultLimit = 50,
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

function validateCoverImageUrl(
  rawUrl: string | null | undefined,
  allowedHostsRaw: string | undefined,
): { valid: true; url: string | null } | { valid: false; message: string } {
  if (rawUrl === undefined || rawUrl === null) {
    return { valid: true, url: null };
  }
  const trimmed = rawUrl.trim();
  if (trimmed.length === 0) {
    return { valid: true, url: null };
  }
  if (trimmed.startsWith('/assets/') && !trimmed.startsWith('//') && !trimmed.includes('..')) {
    return { valid: true, url: trimmed };
  }
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol === 'https:') {
      const allowedHosts = new Set(
        (allowedHostsRaw ?? '')
          .split(',')
          .map((h) => h.trim().toLowerCase())
          .filter((h) => h.length > 0),
      );
      if (allowedHosts.has(parsed.hostname.toLowerCase())) {
        return { valid: true, url: trimmed };
      }
      return {
        valid: false,
        message: 'coverImageUrl HTTPS host is not allowed by NEWS_IMAGE_ALLOWED_HOSTS.',
      };
    }
  } catch {
    // Fall through to invalid URL error
  }
  return {
    valid: false,
    message: 'coverImageUrl must be a relative /assets/... path or an allowed https:// URL.',
  };
}

const PublishNewsSchema = z.object({
  title: z.string().trim().min(5).max(160),
  slug: z
    .string()
    .trim()
    .max(120)
    .optional(),
  category: NewsCategoryEnum,
  summary: z.string().trim().min(10).max(500),
  contentMarkdown: z.string().trim().min(20),
  featured: z.boolean().default(false),
  pinned: z.boolean().default(false),
  status: NewsStatusEnum.default('PUBLISHED'),
  coverImageUrl: z.string().trim().optional(),
  tags: z.array(z.string().trim().min(1).max(40)).max(12).default([]),
});

const UpdateNewsSchema = z.object({
  title: z.string().trim().min(5).max(160).optional(),
  slug: z
    .string()
    .trim()
    .min(3)
    .max(120)
    .regex(/^[a-z0-9-]+$/)
    .optional(),
  category: NewsCategoryEnum.optional(),
  summary: z.string().trim().min(10).max(500).optional(),
  contentMarkdown: z.string().trim().min(20).optional(),
  featured: z.boolean().optional(),
  pinned: z.boolean().optional(),
  status: NewsStatusEnum.optional(),
  coverImageUrl: z.string().trim().nullable().optional(),
  tags: z.array(z.string().trim().min(1).max(40)).max(12).optional(),
});

const ADMIN_NEWS_CATEGORY_SQL_EXPR = `CASE UPPER(TRIM(category))
  WHEN 'ANNOUNCEMENTS' THEN 'ANNOUNCEMENT'
  WHEN 'ANNOUNCEMENT' THEN 'ANNOUNCEMENT'
  WHEN 'DEVELOPMENT' THEN 'DEV_BLOG'
  WHEN 'LORE' THEN 'DEV_BLOG'
  WHEN 'DEV_BLOG' THEN 'DEV_BLOG'
  WHEN 'PATCH NOTES' THEN 'PATCH_NOTES'
  WHEN 'PATCH_NOTES' THEN 'PATCH_NOTES'
  WHEN 'EVENTS' THEN 'EVENT'
  WHEN 'EVENT' THEN 'EVENT'
  ELSE UPPER(TRIM(category))
END`;

interface AdminNewsDbRow {
  id: string;
  slug: string;
  title: string;
  category: string;
  summary: string;
  content_markdown: string;
  author_name: string;
  published_at: string;
  featured: number;
  cover_image_url: string | null;
  status: string | null;
  pinned: number | null;
  tags_json: string | null;
  view_count: number | null;
  updated_at: string | null;
}

function normalizeAdminNewsCategory(raw: string): NewsArticle['category'] {
  const upper = raw.trim().toUpperCase();
  if (upper === 'ANNOUNCEMENTS' || upper === 'ANNOUNCEMENT') return 'ANNOUNCEMENT';
  if (upper === 'DEVELOPMENT' || upper === 'LORE' || upper === 'DEV_BLOG') return 'DEV_BLOG';
  if (upper === 'PATCH NOTES' || upper === 'PATCH_NOTES') return 'PATCH_NOTES';
  if (upper === 'EVENTS' || upper === 'EVENT') return 'EVENT';
  return 'ANNOUNCEMENT';
}

function slugifyNewsBase(raw: string): string {
  const cleaned = raw
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 100);
  return cleaned.length >= 3 ? cleaned : `dispatch-${cleaned || 'post'}`;
}

function ensureUniqueNewsSlug(
  db: DatabaseSync,
  requestedSlug: string,
  excludeId?: string,
): string {
  const base = slugifyNewsBase(requestedSlug);
  const existsStmt = excludeId
    ? db.prepare('SELECT id FROM news_dispatches WHERE slug = ? AND id != ?')
    : db.prepare('SELECT id FROM news_dispatches WHERE slug = ?');

  let candidate = base;
  let suffix = 2;
  while (
    (excludeId ? existsStmt.get(candidate, excludeId) : existsStmt.get(candidate)) !== undefined
  ) {
    candidate = `${base.slice(0, 110)}-${suffix}`;
    suffix += 1;
  }
  return candidate;
}

function parseAdminNewsTags(raw: string | null | undefined): string[] {
  if (!raw) return [];
  try {
    const parsed = JSON.parse(raw);
    if (Array.isArray(parsed)) {
      return parsed.filter((v): v is string => typeof v === 'string' && v.trim().length > 0);
    }
  } catch {
    // Ignore malformed JSON
  }
  return [];
}

function mapAdminNewsRow(row: AdminNewsDbRow): NewsArticle {
  const rawStatus = (row.status ?? 'PUBLISHED').toUpperCase();
  const status: NonNullable<NewsArticle['status']> =
    rawStatus === 'DRAFT' || rawStatus === 'ARCHIVED' ? rawStatus : 'PUBLISHED';

  return {
    id: row.id,
    slug: row.slug,
    title: row.title,
    category: normalizeAdminNewsCategory(row.category),
    summary: row.summary,
    contentMarkdown: row.content_markdown,
    authorName: row.author_name,
    publishedAt: row.published_at,
    featured: row.featured === 1,
    ...(row.cover_image_url ? { coverImageUrl: row.cover_image_url } : {}),
    status,
    pinned: Number(row.pinned ?? 0) === 1,
    tags: parseAdminNewsTags(row.tags_json),
    viewCount: Math.max(0, Number(row.view_count ?? 0)),
    ...(row.updated_at ? { updatedAt: row.updated_at } : {}),
  };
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

const TicketReplySchema = z.object({
  body: z.string().trim().min(2).max(4000),
  status: z.enum(['OPEN', 'IN_PROGRESS', 'RESOLVED', 'CLOSED']).optional(),
});

const TicketStatusSchema = z.object({
  status: z.enum(['OPEN', 'IN_PROGRESS', 'RESOLVED', 'CLOSED']),
});

const StaffRoleUpdateSchema = z.object({
  role: StaffRoleSchema.nullable(),
  reason: z.string().trim().min(5).max(300),
});

export function createAdministrationRouter(deps: {
  platformDb: DatabaseSync;
  gameDb?: DatabaseSync | null;
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  decoder: ItemCodeDecoder;
  authClient?: SynaptixAuthClient;
  discordBridge?: DiscordTicketBridgeClient;
  ipFirewall?: IpFirewall;
}) {
  const router = Router();
  const { requireAuth } = createAuthMiddleware(deps.platformDb, deps.env);
  const requireIdempotencyKey = createIdempotencyMiddleware(deps.platformDb);
  const isLiveMode = deps.gameGateway.driverName !== 'sandbox' && Boolean(deps.authClient);

  router.use(requireAuth);

  router.get('/overview', requirePermission('server:status:read'), async (_req, res, next) => {
    try {
      const telemetry = await deps.gameGateway.getTelemetry();
      const accounts = (
        deps.platformDb.prepare('SELECT COUNT(*) AS cnt FROM platform_users').get() as {
          cnt: number;
        }
      ).cnt;
      const openTickets = (
        deps.platformDb
          .prepare(
            "SELECT COUNT(*) AS cnt FROM support_tickets WHERE status IN ('OPEN', 'IN_PROGRESS')",
          )
          .get() as { cnt: number }
      ).cnt;
      const orders = (
        deps.platformDb.prepare('SELECT COUNT(*) AS cnt FROM store_orders').get() as {
          cnt: number;
        }
      ).cnt;

      sendSuccess(res, {
        driver: deps.gameGateway.driverName,
        liveWritesAllowed: deps.env.RF_ALLOW_LIVE_WRITES,
        telemetry,
        counts: {
          accounts,
          openTickets,
          orders,
        },
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/accounts', requirePermission('accounts:read'), async (req, res, next) => {
    try {
      const search = typeof req.query['search'] === 'string' ? req.query['search'].trim() : '';
      const { limit, offset } = parseAdminPagination(req.query as Record<string, unknown>, 50, 100);
      const escapedSearch = search ? `%${escapeLikePattern(search)}%` : '';
      const rows = search
        ? (deps.platformDb
            .prepare(
              `SELECT u.id, u.username, u.email, u.account_serial, u.cash_points, u.vote_points,
                      u.premium_active_until, u.account_status, u.ban_reason, u.last_login_at,
                      u.created_at, r.role AS staff_role
               FROM platform_users u
               LEFT JOIN staff_role_assignments r ON r.account_id = u.id
               WHERE u.username LIKE ? ESCAPE '\\' OR u.email LIKE ? ESCAPE '\\'
               ORDER BY u.created_at DESC
               LIMIT ? OFFSET ?`,
            )
            .all(escapedSearch, escapedSearch, limit, offset) as Array<Record<string, unknown>>)
        : (deps.platformDb
            .prepare(
              `SELECT u.id, u.username, u.email, u.account_serial, u.cash_points, u.vote_points,
                      u.premium_active_until, u.account_status, u.ban_reason, u.last_login_at,
                      u.created_at, r.role AS staff_role
               FROM platform_users u
               LEFT JOIN staff_role_assignments r ON r.account_id = u.id
               ORDER BY u.created_at DESC
               LIMIT ? OFFSET ?`,
            )
            .all(limit, offset) as Array<Record<string, unknown>>);

      if (isLiveMode && deps.authClient) {
        try {
          const [liveAccounts, liveBans] = await Promise.all([
            deps.authClient.searchAccounts(search),
            deps.authClient.listBans(),
          ]);
          const banMap = new Map(liveBans.map((b) => [b.account_serial, b]));
          const bySerial = new Map(rows.map((r) => [Number(r['account_serial']), r]));

          const merged = liveAccounts.map((acc) => {
            const local = bySerial.get(acc.serial);
            const ban = banMap.get(acc.serial);
            return {
              id: local?.['id'] ?? `pg_${acc.serial}`,
              username: acc.account_id,
              email: local?.['email'] ?? `${acc.account_id.replace(/^!/, '')}@synaptix.local`,
              account_serial: acc.serial,
              cash_points: local?.['cash_points'] ?? 0,
              vote_points: local?.['vote_points'] ?? 0,
              premium_active_until: local?.['premium_active_until'] ?? null,
              account_status: acc.is_banned || ban ? 'BANNED' : 'ACTIVE',
              ban_reason: ban?.reason ?? (local?.['ban_reason'] as string | null) ?? null,
              last_login_at: acc.last_login_time || (local?.['last_login_at'] as string | null) || null,
              created_at: (local?.['created_at'] as string) ?? new Date().toISOString(),
              staff_role:
                (local?.['staff_role'] as string | null) ??
                (acc.is_staff ? 'administrator' : null),
            };
          });
          sendSuccess(res, merged);
          return;
        } catch {
          // Fall back to SQLite records if AuthServer is temporarily unreachable
        }
      }

      sendSuccess(res, rows);
    } catch (err) {
      next(err);
    }
  });

  router.post(
    '/accounts/currency',
    requirePermission('accounts:currency:adjust'),
    requireIdempotencyKey,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const body = req.body as Record<string, unknown>;
        if (!validateConfirmationPhrase(body['confirmationPhrase'], 'CONFIRM_CURRENCY_ADJUST')) {
          next(
            new AppError(
              400,
              'CONFIRMATION_PHRASE_REQUIRED',
              "confirmationPhrase must equal 'CONFIRM_CURRENCY_ADJUST'.",
            ),
          );
          return;
        }

        const parsed = AdminCurrencyAdjustRequestSchema.safeParse(body);
        if (!parsed.success) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              parsed.error.issues[0]?.message ?? 'Invalid currency adjustment request.',
            ),
          );
          return;
        }

        const { accountId, currencyType, delta, reason } = parsed.data;
        const user = deps.platformDb
          .prepare(
            'SELECT id, account_serial, cash_points, vote_points FROM platform_users WHERE id = ?',
          )
          .get(accountId) as
          | {
              id: string;
              account_serial: number;
              cash_points: number;
              vote_points: number;
            }
          | undefined;

        if (!user) {
          next(new AppError(404, 'ACCOUNT_NOT_FOUND', `Account '${accountId}' not found.`));
          return;
        }

        const now = new Date().toISOString();
        const referenceId = `adm_${crypto.randomUUID()}`;
        let newBalance = 0;

        if (currencyType === 'CASH_POINTS') {
          const liveBalance = await deps.gameGateway.adjustCashPoints(user.account_serial, delta, {
            referenceId,
            txType: delta >= 0 ? 'ADMIN_GRANT' : 'ADMIN_DEDUCT',
          });
          newBalance = runImmediateTransaction(deps.platformDb, () => {
            if (isLiveMode) {
              deps.platformDb
                .prepare('UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?')
                .run(liveBalance, now, user.id);
              return liveBalance;
            }
            deps.platformDb
              .prepare(
                'UPDATE platform_users SET cash_points = MAX(cash_points + ?, 0), updated_at = ? WHERE id = ?',
              )
              .run(delta, now, user.id);
            const row = deps.platformDb
              .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
              .get(user.id) as { cash_points: number } | undefined;
            return row?.cash_points ?? 0;
          });
        } else {
          newBalance = runImmediateTransaction(deps.platformDb, () => {
            deps.platformDb
              .prepare(
                'UPDATE platform_users SET vote_points = MAX(vote_points + ?, 0), updated_at = ? WHERE id = ?',
              )
              .run(delta, now, user.id);
            const row = deps.platformDb
              .prepare('SELECT vote_points FROM platform_users WHERE id = ?')
              .get(user.id) as { vote_points: number } | undefined;
            return row?.vote_points ?? 0;
          });
        }

        const auditId = recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: 'CURRENCY_ADJUST',
          targetType: 'ACCOUNT',
          targetId: user.id,
          reason,
          metadata: { currencyType, delta, newBalance },
        });

        sendSuccess(res, {
          accountId: user.id,
          currencyType,
          delta,
          newBalance,
          auditId,
        });
      } catch (err) {
        next(err);
      }
    },
  );

  router.post(
    '/accounts/moderate',
    requirePermission('accounts:moderate'),
    requireIdempotencyKey,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const body = req.body as Record<string, unknown>;
        if (!validateConfirmationPhrase(body['confirmationPhrase'], 'CONFIRM_ACCOUNT_MODERATION')) {
          next(
            new AppError(
              400,
              'CONFIRMATION_PHRASE_REQUIRED',
              "confirmationPhrase must equal 'CONFIRM_ACCOUNT_MODERATION'.",
            ),
          );
          return;
        }

        const parsed = AdminModerationRequestSchema.safeParse(body);
        if (!parsed.success) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              parsed.error.issues[0]?.message ?? 'Invalid moderation payload.',
            ),
          );
          return;
        }

        const { accountId, action, durationHours, reason } = parsed.data;
        const user = deps.platformDb
          .prepare(
            `SELECT u.id, u.account_serial, u.account_status, r.role AS staff_role
             FROM platform_users u
             LEFT JOIN staff_role_assignments r ON r.account_id = u.id
             WHERE u.id = ?`,
          )
          .get(accountId) as
          | {
              id: string;
              account_serial: number;
              account_status: string;
              staff_role: StaffRole | null;
            }
          | undefined;

        if (!user) {
          next(new AppError(404, 'ACCOUNT_NOT_FOUND', `Account '${accountId}' not found.`));
          return;
        }

        if (user.id === auth.accountId) {
          next(new AppError(400, 'SELF_MODERATION', 'You cannot moderate your own account.'));
          return;
        }

        if (user.staff_role && staffRoleRank(user.staff_role) >= staffRoleRank(auth.staffRole)) {
          next(
            new AppError(
              403,
              'FORBIDDEN',
              'You cannot moderate a staff member of equal or higher rank.',
            ),
          );
          return;
        }

        const isMuteAction = action === 'MUTE' || action === 'UNMUTE';
        if (isMuteAction && (user.account_status === 'BANNED' || user.account_status === 'SUSPENDED')) {
          next(
            new AppError(
              409,
              'ACCOUNT_RESTRICTED',
              'Lift the ban or suspension before changing the mute state.',
            ),
          );
          return;
        }

        const nextStatus: 'ACTIVE' | 'SUSPENDED' | 'BANNED' =
          action === 'BAN'
            ? 'BANNED'
            : action === 'SUSPEND'
              ? 'SUSPENDED'
              : 'ACTIVE';

        if (isLiveMode && !deps.env.RF_ALLOW_LIVE_WRITES) {
          next(
            new AppError(
              403,
              'LIVE_WRITES_DISABLED',
              'Live game moderation writes are disabled (RF_ALLOW_LIVE_WRITES=false).',
            ),
          );
          return;
        }

        let kickedSession = false;
        if (isLiveMode && deps.authClient && deps.env.RF_ALLOW_LIVE_WRITES) {
          if (action === 'UNBAN' || action === 'UNMUTE') {
            await deps.authClient.removeBan(user.account_serial);
          } else if (action === 'MUTE') {
            await deps.authClient.addBan({
              account_serial: user.account_serial,
              period_hours: durationHours ?? 24,
              kind: 1,
              reason,
              writer: auth.username,
              kick_if_online: false,
            });
          } else {
            const banRes = await deps.authClient.banAccountBySerial(user.account_serial, {
              period_hours: action === 'BAN' ? (durationHours ?? 99999) : (durationHours ?? 24),
              kind: 0,
              reason,
              writer: auth.username,
            });
            kickedSession = Boolean(banRes.kicked);
          }
        } else if (!isMuteAction) {
          await deps.gameGateway.setAccountStatus(
            user.account_serial,
            nextStatus,
            nextStatus === 'ACTIVE' ? null : reason,
          );
        }

        const nowIso = new Date().toISOString();
        if (!isMuteAction) {
          deps.platformDb
            .prepare(
              'UPDATE platform_users SET account_status = ?, ban_reason = ?, updated_at = ? WHERE id = ?',
            )
            .run(
              nextStatus,
              nextStatus === 'ACTIVE' ? null : reason,
              nowIso,
              user.id,
            );
          if (action === 'BAN' || action === 'SUSPEND') {
            deps.platformDb
              .prepare(
                'UPDATE auth_sessions SET revoked_at = ? WHERE account_id = ? AND revoked_at IS NULL',
              )
              .run(nowIso, user.id);
          }
        }
        const resultingStatus = isMuteAction ? user.account_status : nextStatus;

        const auditId = recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: `ACCOUNT_${action}`,
          targetType: 'ACCOUNT',
          targetId: user.id,
          reason,
          metadata: { action, durationHours, nextStatus: resultingStatus, kickedSession },
        });

        sendSuccess(res, {
          accountId: user.id,
          accountStatus: resultingStatus,
          kickedSession,
          auditId,
        });
      } catch (err) {
        next(err);
      }
    },
  );

  router.get(
    '/characters/lookup',
    requirePermission('characters:items:distribute'),
    async (req, res, next) => {
      try {
        const rawQuery =
          typeof req.query['q'] === 'string'
            ? req.query['q']
            : typeof req.query['query'] === 'string'
              ? req.query['query']
              : '';
        const q = rawQuery.trim();
        if (q.length < 1 || q.length > 32) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              'Character lookup query must be between 1 and 32 characters.',
            ),
          );
          return;
        }
        const rawLimit = Number(req.query['limit'] ?? 10);
        const limit = Number.isFinite(rawLimit)
          ? Math.max(1, Math.min(10, Math.trunc(rawLimit)))
          : 10;
        const characters = await deps.gameGateway.lookupCharacters(q, limit);
        sendSuccess(res, characters, 200, { total: characters.length });
      } catch (err) {
        next(err);
      }
    },
  );

  router.post(
    '/characters/items',
    requirePermission('characters:items:distribute'),
    requireIdempotencyKey,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const body = req.body as Record<string, unknown>;
        if (!validateConfirmationPhrase(body['confirmationPhrase'], 'CONFIRM_ITEM_DISTRIBUTE')) {
          next(
            new AppError(
              400,
              'CONFIRMATION_PHRASE_REQUIRED',
              "confirmationPhrase must equal 'CONFIRM_ITEM_DISTRIBUTE'.",
            ),
          );
          return;
        }

        const parsed = AdminItemDistributeRequestSchema.safeParse(body);
        if (!parsed.success) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              parsed.error.issues[0]?.message ?? 'Invalid item distribution request.',
            ),
          );
          return;
        }

        const { characterSerial, itemCode, quantity, upgradeSlots, talics, reason } = parsed.data;
        const upgradeMask = encodeTalicBitmask(upgradeSlots, talics);
        const upgradeMaskHex = `0x${(upgradeMask >>> 0).toString(16).padStart(8, '0')}`;
        const delivery = await deps.gameGateway.distributeItem({
          characterSerial,
          itemCode,
          quantity,
          upgradeSlots,
          talics,
        });

        const distId = `dst_${crypto.randomUUID()}`;
        const now = new Date().toISOString();
        deps.platformDb
          .prepare(
            `INSERT INTO item_distributions (
              id, account_id, character_serial, item_code, quantity,
              upgrade_slots, talics_json, reason, distributed_by, status, created_at
            ) VALUES (?, NULL, ?, ?, ?, ?, ?, ?, ?, 'DELIVERED', ?)`,
          )
          .run(
            distId,
            characterSerial,
            itemCode,
            quantity,
            upgradeSlots,
            JSON.stringify(talics),
            reason,
            auth.username,
            now,
          );

        const auditId = recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: 'ITEM_DISTRIBUTE',
          targetType: 'CHARACTER',
          targetId: String(characterSerial),
          reason,
          metadata: {
            itemCode,
            quantity,
            upgradeSlots,
            talics,
            upgradeMask,
            upgradeMaskHex,
            itemSerial: delivery.itemSerial,
            slotIndex: delivery.slotIndex,
          },
        });

        sendSuccess(res, {
          distributionId: distId,
          auditId,
          upgradeSlots,
          talics,
          upgradeMask,
          upgradeMaskHex,
          delivery,
        }, 201);
      } catch (err) {
        next(err);
      }
    },
  );

  router.get('/tickets', requirePermission('tickets:read'), (req, res) => {
    const { limit, offset, page } = parseAdminPagination(
      req.query as Record<string, unknown>,
      50,
      100,
    );
    const rawStatus =
      typeof req.query['status'] === 'string' ? req.query['status'].trim().toUpperCase() : '';
    const statusFilter =
      rawStatus === 'OPEN' ||
      rawStatus === 'IN_PROGRESS' ||
      rawStatus === 'RESOLVED' ||
      rawStatus === 'CLOSED'
        ? rawStatus
        : null;

    const rows = (
      statusFilter
        ? deps.platformDb
            .prepare(
              `SELECT id, account_id, username, character_name, category, subject, description,
                      status, priority, assigned_staff_name,
                      discord_channel_id, discord_channel_name, linked_discord_user_id,
                      created_at, updated_at
               FROM support_tickets
               WHERE status = ?
               ORDER BY updated_at DESC, id DESC
               LIMIT ? OFFSET ?`,
            )
            .all(statusFilter, limit, offset)
        : deps.platformDb
            .prepare(
              `SELECT id, account_id, username, character_name, category, subject, description,
                      status, priority, assigned_staff_name,
                      discord_channel_id, discord_channel_name, linked_discord_user_id,
                      created_at, updated_at
               FROM support_tickets
               ORDER BY updated_at DESC, id DESC
               LIMIT ? OFFSET ?`,
            )
            .all(limit, offset)
    ) as unknown as SupportTicketRow[];

    sendSuccess(res, rows.map(mapSupportTicketRow), 200, {
      total: rows.length,
      limit,
      offset,
      page,
    });
  });

  router.get('/tickets/:id', requirePermission('tickets:read'), async (req, res, next) => {
    try {
      const ticketId = String(req.params['id'] ?? '');
      const row = deps.platformDb
        .prepare(
          `SELECT id, account_id, username, character_name, category, subject, description,
                  status, priority, assigned_staff_name,
                  discord_channel_id, discord_channel_name, linked_discord_user_id,
                  created_at, updated_at
           FROM support_tickets WHERE id = ?`,
        )
        .get(ticketId) as SupportTicketRow | undefined;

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

  router.post(
    '/tickets/:id/reply',
    requirePermission('tickets:respond'),
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const ticketId = String(req.params['id'] ?? '');
        const parsed = TicketReplySchema.safeParse(req.body);
        if (!parsed.success) {
          next(new AppError(400, 'VALIDATION_ERROR', 'Reply body is required.'));
          return;
        }

        const ticket = deps.platformDb
          .prepare('SELECT id, discord_channel_id FROM support_tickets WHERE id = ?')
          .get(ticketId) as { id: string; discord_channel_id: string | null } | undefined;

        if (!ticket) {
          next(new AppError(404, 'TICKET_NOT_FOUND', 'Support ticket not found.'));
          return;
        }

        const nextStatus = parsed.data.status ?? 'IN_PROGRESS';
        let discordMessageId: string | null = null;
        if (ticket.discord_channel_id && deps.discordBridge?.isConfigured) {
          try {
            const bridgeResp = await deps.discordBridge.sendReply(ticket.discord_channel_id, {
              author: `${auth.username} [Staff]`,
              message: parsed.data.body,
            });
            if (bridgeResp.ok && bridgeResp.discord_message_id) {
              discordMessageId = bridgeResp.discord_message_id;
            }
          } catch (err) {
            console.warn(
              `[DiscordBridge] Failed to relay staff reply for ${ticketId}:`,
              err instanceof Error ? err.message : String(err),
            );
          }

          if (nextStatus === 'CLOSED') {
            try {
              await deps.discordBridge.closeTicketChannel(ticket.discord_channel_id, {
                closed_by: auth.username,
              });
            } catch (err) {
              console.warn(
                `[DiscordBridge] Failed to close Discord channel on staff reply for ${ticketId}:`,
                err instanceof Error ? err.message : String(err),
              );
            }
          }
        }

        const now = new Date().toISOString();
        const messageId = `msg_${crypto.randomUUID()}`;
        deps.platformDb
          .prepare(
            `INSERT INTO support_messages (
              id, ticket_id, sender_account_id, sender_username, sender_role, body,
              discord_message_id, source, created_at
            ) VALUES (?, ?, ?, ?, ?, ?, ?, 'web', ?)`,
          )
          .run(
            messageId,
            ticketId,
            auth.accountId,
            auth.username,
            auth.staffRole,
            parsed.data.body,
            discordMessageId,
            now,
          );

        deps.platformDb
          .prepare(
            'UPDATE support_tickets SET status = ?, assigned_staff_name = ?, updated_at = ? WHERE id = ?',
          )
          .run(nextStatus, auth.username, now, ticketId);

        invalidateTicketSyncDebounce(deps.platformDb, ticketId);

        recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: 'TICKET_REPLY',
          targetType: 'TICKET',
          targetId: ticketId,
          reason: `Staff reply (${nextStatus})`,
        });

        sendSuccess(res, { messageId, ticketId, status: nextStatus, discordMessageId }, 201);
      } catch (err) {
        next(err);
      }
    },
  );

  router.patch(
    '/tickets/:id/status',
    requirePermission('tickets:respond'),
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const ticketId = String(req.params['id'] ?? '');
        const parsed = TicketStatusSchema.safeParse(req.body);
        if (!parsed.success) {
          next(new AppError(400, 'VALIDATION_ERROR', 'Valid ticket status is required.'));
          return;
        }

        const ticket = deps.platformDb
          .prepare('SELECT id, discord_channel_id FROM support_tickets WHERE id = ?')
          .get(ticketId) as { id: string; discord_channel_id: string | null } | undefined;
        if (!ticket) {
          next(new AppError(404, 'TICKET_NOT_FOUND', 'Support ticket not found.'));
          return;
        }

        if (
          parsed.data.status === 'CLOSED' &&
          ticket.discord_channel_id &&
          deps.discordBridge?.isConfigured
        ) {
          try {
            await deps.discordBridge.closeTicketChannel(ticket.discord_channel_id, {
              closed_by: auth.username,
            });
          } catch (err) {
            console.warn(
              `[DiscordBridge] Failed to close Discord channel on status update for ${ticketId}:`,
              err instanceof Error ? err.message : String(err),
            );
          }
        }

        deps.platformDb
          .prepare('UPDATE support_tickets SET status = ?, updated_at = ? WHERE id = ?')
          .run(parsed.data.status, new Date().toISOString(), ticketId);

        invalidateTicketSyncDebounce(deps.platformDb, ticketId);

        recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: 'TICKET_STATUS_UPDATE',
          targetType: 'TICKET',
          targetId: ticketId,
          reason: `Changed status to ${parsed.data.status}`,
        });

        sendSuccess(res, { id: ticketId, status: parsed.data.status });
      } catch (err) {
        next(err);
      }
    },
  );

  router.get('/news', requirePermission('news:publish'), (req, res) => {
    const rawStatus =
      typeof req.query['status'] === 'string' ? req.query['status'].trim().toUpperCase() : '';
    const statusFilter =
      rawStatus === 'DRAFT' || rawStatus === 'PUBLISHED' || rawStatus === 'ARCHIVED'
        ? rawStatus
        : null;
    const rawCategory =
      typeof req.query['category'] === 'string' ? req.query['category'].trim() : '';
    const categoryFilter =
      rawCategory && rawCategory.toUpperCase() !== 'ALL'
        ? normalizeAdminNewsCategory(rawCategory)
        : null;
    const search =
      typeof req.query['search'] === 'string' ? req.query['search'].trim().toLowerCase() : '';

    const { limit, offset, page } = parseAdminPagination(
      req.query as Record<string, unknown>,
      50,
      100,
    );
    const whereClauses: string[] = [];
    const params: Array<string | number> = [];

    if (statusFilter) {
      whereClauses.push('status = ?');
      params.push(statusFilter);
    }
    if (categoryFilter) {
      whereClauses.push(`(${ADMIN_NEWS_CATEGORY_SQL_EXPR}) = ?`);
      params.push(categoryFilter);
    }
    if (search) {
      const like = `%${escapeLikePattern(search)}%`;
      whereClauses.push(
        "(LOWER(title) LIKE ? ESCAPE '\\' OR LOWER(summary) LIKE ? ESCAPE '\\' OR LOWER(slug) LIKE ? ESCAPE '\\' OR LOWER(COALESCE(tags_json, '')) LIKE ? ESCAPE '\\' OR LOWER(author_name) LIKE ? ESCAPE '\\')",
      );
      params.push(like, like, like, like, like);
    }

    const whereSql = whereClauses.length > 0 ? `WHERE ${whereClauses.join(' AND ')}` : '';
    const rows = deps.platformDb
      .prepare(
        `SELECT id, slug, title, category, summary, content_markdown, author_name,
                published_at, featured, cover_image_url, status, pinned, tags_json,
                view_count, updated_at
         FROM news_dispatches
         ${whereSql}
         ORDER BY pinned DESC, COALESCE(updated_at, published_at) DESC, published_at DESC
         LIMIT ? OFFSET ?`,
      )
      .all(...params, limit, offset) as unknown as AdminNewsDbRow[];

    const statusRows = deps.platformDb
      .prepare(
        `SELECT status AS norm_status, COUNT(*) AS cnt
         FROM news_dispatches
         GROUP BY norm_status`,
      )
      .all() as Array<{ norm_status: string; cnt: number }>;

    const statusCounts = { ALL: 0, PUBLISHED: 0, DRAFT: 0, ARCHIVED: 0 };
    for (const sRow of statusRows) {
      const cnt = Number(sRow.cnt ?? 0);
      const key = sRow.norm_status.toUpperCase();
      if (key === 'DRAFT' || key === 'ARCHIVED' || key === 'PUBLISHED') {
        statusCounts[key] += cnt;
      } else {
        statusCounts.PUBLISHED += cnt;
      }
      statusCounts.ALL += cnt;
    }

    const articles = rows.map(mapAdminNewsRow);
    sendSuccess(res, articles, 200, {
      total: articles.length,
      limit,
      offset,
      page,
      statusCounts,
    });
  });

  router.post('/news', requirePermission('news:publish'), async (req, res, next) => {
    const auth = req.auth!;
    const parsed = PublishNewsSchema.safeParse(req.body);
    if (!parsed.success) {
      next(
        new AppError(
          400,
          'VALIDATION_ERROR',
          parsed.error.issues[0]?.message ?? 'Invalid news article payload.',
        ),
      );
      return;
    }

    const now = new Date().toISOString();
    const id = `news_${crypto.randomUUID()}`;
    const rawSlugInput = parsed.data.slug?.trim() || parsed.data.title;
    const uniqueSlug = ensureUniqueNewsSlug(deps.platformDb, rawSlugInput);
    const normalizedTags = Array.from(
      new Set(parsed.data.tags.map((t) => t.trim()).filter((t) => t.length > 0)),
    );
    const coverValidation = validateCoverImageUrl(
      parsed.data.coverImageUrl,
      deps.env.NEWS_IMAGE_ALLOWED_HOSTS,
    );
    if (!coverValidation.valid) {
      next(new AppError(400, 'VALIDATION_ERROR', coverValidation.message));
      return;
    }
    const coverImageUrl = coverValidation.url ?? '/assets/media/ether-panorama.png';

    deps.platformDb
      .prepare(
        `INSERT INTO news_dispatches (
          id, slug, title, category, summary, content_markdown, author_name,
          published_at, featured, cover_image_url, status, pinned, tags_json,
          view_count, updated_at, created_by, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0, ?, ?, ?)`,
      )
      .run(
        id,
        uniqueSlug,
        parsed.data.title,
        parsed.data.category,
        parsed.data.summary,
        parsed.data.contentMarkdown,
        'Reforged Faith Online Team',
        now,
        parsed.data.featured ? 1 : 0,
        coverImageUrl,
        parsed.data.status,
        parsed.data.pinned ? 1 : 0,
        JSON.stringify(normalizedTags),
        now,
        auth.username,
        now,
      );

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: 'NEWS_PUBLISH',
      targetType: 'STORE',
      targetId: id,
      reason: `Created news '${uniqueSlug}' (${parsed.data.status})`,
      metadata: {
        slug: uniqueSlug,
        category: parsed.data.category,
        status: parsed.data.status,
        featured: parsed.data.featured,
        pinned: parsed.data.pinned,
        tags: normalizedTags,
      },
    });

    const created: NewsArticle = {
      id,
      slug: uniqueSlug,
      title: parsed.data.title,
      category: parsed.data.category,
      summary: parsed.data.summary,
      contentMarkdown: parsed.data.contentMarkdown,
      authorName: 'Reforged Faith Online Team',
      publishedAt: now,
      featured: parsed.data.featured,
      coverImageUrl,
      status: parsed.data.status,
      pinned: parsed.data.pinned,
      tags: normalizedTags,
      viewCount: 0,
      updatedAt: now,
    };

    await syncLatestPublishedNewsToLauncherHub(
      deps.platformDb,
      deps.env,
      deps.authClient,
    );

    sendSuccess(res, created, 201);
  });

  router.patch('/news/:id', requirePermission('news:publish'), async (req, res, next) => {
    const auth = req.auth!;
    const newsId = String(req.params['id'] ?? '').trim();
    const existing = deps.platformDb
      .prepare(
        `SELECT id, slug, title, category, summary, content_markdown, author_name,
                published_at, featured, cover_image_url, status, pinned, tags_json,
                view_count, updated_at
         FROM news_dispatches WHERE id = ?`,
      )
      .get(newsId) as AdminNewsDbRow | undefined;

    if (!existing) {
      next(new AppError(404, 'NEWS_NOT_FOUND', `News dispatch '${newsId}' not found.`));
      return;
    }

    const parsed = UpdateNewsSchema.safeParse(req.body);
    if (!parsed.success) {
      next(
        new AppError(
          400,
          'VALIDATION_ERROR',
          parsed.error.issues[0]?.message ?? 'Invalid news update payload.',
        ),
      );
      return;
    }

    const now = new Date().toISOString();
    const nextTitle = parsed.data.title ?? existing.title;
    const nextSlug =
      parsed.data.slug && parsed.data.slug !== existing.slug
        ? ensureUniqueNewsSlug(deps.platformDb, parsed.data.slug, newsId)
        : existing.slug;
    const nextCategory = parsed.data.category ?? normalizeAdminNewsCategory(existing.category);
    const nextSummary = parsed.data.summary ?? existing.summary;
    const nextContentMarkdown = parsed.data.contentMarkdown ?? existing.content_markdown;
    const nextFeatured =
      parsed.data.featured !== undefined ? parsed.data.featured : existing.featured === 1;
    const nextPinned =
      parsed.data.pinned !== undefined ? parsed.data.pinned : Number(existing.pinned ?? 0) === 1;
    const existingStatus = ((existing.status ?? 'PUBLISHED').toUpperCase() || 'PUBLISHED') as
      | 'DRAFT'
      | 'PUBLISHED'
      | 'ARCHIVED';
    const nextStatus = parsed.data.status ?? existingStatus;
    let nextCoverImageUrl = existing.cover_image_url;
    if (parsed.data.coverImageUrl !== undefined) {
      const coverValidation = validateCoverImageUrl(
        parsed.data.coverImageUrl,
        deps.env.NEWS_IMAGE_ALLOWED_HOSTS,
      );
      if (!coverValidation.valid) {
        next(new AppError(400, 'VALIDATION_ERROR', coverValidation.message));
        return;
      }
      nextCoverImageUrl = coverValidation.url ?? '/assets/media/ether-panorama.png';
    }
    const nextTags =
      parsed.data.tags !== undefined
        ? Array.from(new Set(parsed.data.tags.map((t) => t.trim()).filter((t) => t.length > 0)))
        : parseAdminNewsTags(existing.tags_json);
    const nextPublishedAt =
      existingStatus === 'DRAFT' && nextStatus === 'PUBLISHED' ? now : existing.published_at;

    deps.platformDb
      .prepare(
        `UPDATE news_dispatches
         SET slug = ?, title = ?, category = ?, summary = ?, content_markdown = ?,
             published_at = ?, featured = ?, cover_image_url = ?, status = ?,
             pinned = ?, tags_json = ?, updated_at = ?
         WHERE id = ?`,
      )
      .run(
        nextSlug,
        nextTitle,
        nextCategory,
        nextSummary,
        nextContentMarkdown,
        nextPublishedAt,
        nextFeatured ? 1 : 0,
        nextCoverImageUrl,
        nextStatus,
        nextPinned ? 1 : 0,
        JSON.stringify(nextTags),
        now,
        newsId,
      );

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: 'NEWS_UPDATE',
      targetType: 'STORE',
      targetId: newsId,
      reason: `Updated news '${nextSlug}' (${nextStatus})`,
      metadata: {
        slug: nextSlug,
        category: nextCategory,
        status: nextStatus,
        featured: nextFeatured,
        pinned: nextPinned,
        tags: nextTags,
      },
    });

    const updated: NewsArticle = {
      id: newsId,
      slug: nextSlug,
      title: nextTitle,
      category: nextCategory,
      summary: nextSummary,
      contentMarkdown: nextContentMarkdown,
      authorName: existing.author_name,
      publishedAt: nextPublishedAt,
      featured: nextFeatured,
      ...(nextCoverImageUrl ? { coverImageUrl: nextCoverImageUrl } : {}),
      status: nextStatus,
      pinned: nextPinned,
      tags: nextTags,
      viewCount: Math.max(0, Number(existing.view_count ?? 0)),
      updatedAt: now,
    };

    await syncLatestPublishedNewsToLauncherHub(
      deps.platformDb,
      deps.env,
      deps.authClient,
    );

    sendSuccess(res, updated);
  });

  router.delete('/news/:id', requirePermission('news:publish'), async (req, res, next) => {
    const auth = req.auth!;
    const newsId = String(req.params['id'] ?? '').trim();
    const existing = deps.platformDb
      .prepare('SELECT id, slug, title FROM news_dispatches WHERE id = ?')
      .get(newsId) as { id: string; slug: string; title: string } | undefined;

    if (!existing) {
      next(new AppError(404, 'NEWS_NOT_FOUND', `News dispatch '${newsId}' not found.`));
      return;
    }

    deps.platformDb.prepare('DELETE FROM news_dispatches WHERE id = ?').run(newsId);

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: 'NEWS_DELETE',
      targetType: 'STORE',
      targetId: newsId,
      reason: `Deleted news '${existing.slug}'`,
      metadata: {
        slug: existing.slug,
        title: existing.title,
      },
    });

    await syncLatestPublishedNewsToLauncherHub(
      deps.platformDb,
      deps.env,
      deps.authClient,
    );

    sendSuccess(res, { id: newsId, slug: existing.slug, deleted: true });
  });

  router.get('/store/products', requirePermission('store:catalog:manage'), (req, res) => {
    const { limit, offset, page } = parseAdminPagination(
      req.query as Record<string, unknown>,
      50,
      100,
    );
    const rows = deps.platformDb
      .prepare('SELECT * FROM store_products ORDER BY created_at DESC, id DESC LIMIT ? OFFSET ?')
      .all(limit, offset) as Array<Record<string, unknown>>;
    const products = rows.map((row) => {
      const upgrade = parseStoredUpgradeSpec(
        row['upgrade_slots'] as number | null | undefined,
        row['talics_json'] as string | null | undefined,
      );
      return {
        ...row,
        upgrade_slots: upgrade.upgradeSlots,
        talics_json:
          typeof row['talics_json'] === 'string'
            ? row['talics_json']
            : JSON.stringify(upgrade.talics),
        upgradeSlots: upgrade.upgradeSlots,
        talics: upgrade.talics,
      };
    });
    sendSuccess(res, products, 200, { total: products.length, limit, offset, page });
  });

  router.post('/store/products', requirePermission('store:catalog:manage'), (req, res, next) => {
    const auth = req.auth!;
    const parsed = AdminStoreProductCreateSchema.safeParse(req.body);
    if (!parsed.success) {
      next(
        new AppError(
          400,
          'VALIDATION_ERROR',
          parsed.error.issues[0]?.message ?? 'Invalid store product payload.',
        ),
      );
      return;
    }

    const id = `prod_${crypto.randomUUID()}`;
    const now = new Date().toISOString();
    const talicsJson = JSON.stringify(parsed.data.talics);
    deps.platformDb
      .prepare(
        `INSERT INTO store_products (
          id, item_code, name, description, category, price_cash_points, stack_quantity,
          sprite_url, featured, race_restriction, active, product_kind, duration_days,
          cash_grant_amount, upgrade_slots, talics_json, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, '/assets/item-sprites/unknown_sprite.png', ?, NULL, 1, 'ITEM', NULL, NULL, ?, ?, ?)`,
      )
      .run(
        id,
        parsed.data.itemCode,
        parsed.data.name,
        parsed.data.description,
        parsed.data.category,
        parsed.data.priceCashPoints,
        parsed.data.stackQuantity,
        parsed.data.featured ? 1 : 0,
        parsed.data.upgradeSlots,
        talicsJson,
        now,
      );

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: 'STORE_PRODUCT_CREATE',
      targetType: 'STORE',
      targetId: id,
      reason: `Created product '${parsed.data.name}'`,
      metadata: {
        itemCode: parsed.data.itemCode,
        priceCashPoints: parsed.data.priceCashPoints,
        stackQuantity: parsed.data.stackQuantity,
        upgradeSlots: parsed.data.upgradeSlots,
        talics: parsed.data.talics,
      },
    });

    sendSuccess(
      res,
      {
        id,
        ...parsed.data,
        upgrade_slots: parsed.data.upgradeSlots,
        talics_json: talicsJson,
      },
      201,
    );
  });

  router.get('/audit-logs/verify', requirePermission('audit:read'), (_req, res) => {
    const verification = verifyAuditLogChain(deps.platformDb);
    sendSuccess(res, verification);
  });

  router.get('/catalog/items', requirePermission('server:status:read'), (req, res) => {
    const query = typeof req.query['q'] === 'string' ? req.query['q'] : '';
    const requestedLimit = Math.trunc(Number(req.query['limit'] ?? 20)) || 20;
    const limit = Math.min(50, Math.max(1, requestedLimit));
    const items = deps.decoder.searchCatalogItems(query, limit);
    sendSuccess(res, items, 200, {
      total: items.length,
      totalCatalogCount: deps.decoder.getCatalogTotalCount(),
    });
  });

  router.get('/sessions', requirePermission('server:status:read'), async (req, res, next) => {
    try {
      const revealIps = hasPermission(req.auth!.staffRole, 'accounts:moderate');
      if (isLiveMode && deps.authClient) {
        try {
          const liveSessions = await deps.authClient.getSessions();
          const mapped: AdminActiveSession[] = liveSessions.map((s) => ({
            accountId: s.account_id,
            accountSerial: s.account_serial,
            characterName: s.char_name ?? null,
            level: Number(s.level ?? 0),
            phase: s.phase,
            clientIp: revealIps ? s.client_ip : 'hidden',
            connectedSeconds: Number(s.connected_secs ?? 0),
            chatLock: Boolean(s.chat_lock),
            worldCode: s.world_code ?? null,
          }));
          sendSuccess(res, mapped, 200, { total: mapped.length });
          return;
        } catch {
          sendSuccess(res, [], 200, { total: 0 });
          return;
        }
      }

      if (deps.gameDb) {
        const rows = deps.gameDb
          .prepare(
            `SELECT b.AccountSerial, b.Name, b.Lv, a.id AS AccountName
             FROM tbl_base b
             LEFT JOIN tbl_rfaccount a ON a.serial = b.AccountSerial
             WHERE b.Online = 1
             ORDER BY b.Lv DESC`,
          )
          .all() as Array<{
          AccountSerial: number;
          Name: string;
          Lv: number;
          AccountName: string | null;
        }>;

        const mapped: AdminActiveSession[] = rows.map((r) => ({
          accountId: r.AccountName ?? `acc_${r.AccountSerial}`,
          accountSerial: r.AccountSerial,
          characterName: r.Name,
          level: r.Lv,
          phase: 'InWorld',
          clientIp: revealIps ? '127.0.0.1' : 'hidden',
          connectedSeconds: 3600,
          chatLock: false,
          worldCode: 0,
        }));
        sendSuccess(res, mapped, 200, { total: mapped.length });
        return;
      }

      sendSuccess(res, [], 200, { total: 0 });
    } catch (err) {
      next(err);
    }
  });

  router.get('/coupons', requirePermission('store:coupons:manage'), (req, res) => {
    const { limit, offset, page } = parseAdminPagination(
      req.query as Record<string, unknown>,
      50,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, code, title, reward_cash_points, reward_premium_days,
                reward_item_code, reward_item_quantity, reward_upgrade_slots, reward_talics_json,
                max_redemptions, redemption_count, expires_at, active, created_at
         FROM coupons
         ORDER BY created_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(limit, offset) as Array<{
      id: string;
      code: string;
      title: string;
      reward_cash_points: number;
      reward_premium_days: number;
      reward_item_code: string | null;
      reward_item_quantity: number;
      reward_upgrade_slots: number | null;
      reward_talics_json: string | null;
      max_redemptions: number;
      redemption_count: number;
      expires_at: string | null;
      active: number;
      created_at: string;
    }>;

    const coupons: AdminCoupon[] = rows.map((r) => {
      const upgrade = parseStoredUpgradeSpec(r.reward_upgrade_slots, r.reward_talics_json);
      return {
        id: r.id,
        code: r.code,
        title: r.title,
        rewardCashPoints: r.reward_cash_points,
        rewardPremiumDays: r.reward_premium_days,
        rewardItemCode: r.reward_item_code,
        rewardItemQuantity: r.reward_item_quantity,
        rewardUpgradeSlots: upgrade.upgradeSlots,
        rewardTalics: upgrade.talics,
        maxRedemptions: r.max_redemptions,
        redemptionCount: r.redemption_count,
        expiresAt: r.expires_at,
        active: r.active === 1,
        createdAt: r.created_at,
      };
    });

    sendSuccess(res, coupons, 200, { total: coupons.length, limit, offset, page });
  });

  router.post(
    '/coupons',
    requirePermission('store:coupons:manage'),
    requireIdempotencyKey,
    (req, res, next) => {
    const auth = req.auth!;
    const rawBody = (req.body && typeof req.body === 'object' ? req.body : {}) as Record<
      string,
      unknown
    >;
    if (!validateConfirmationPhrase(rawBody['confirmationPhrase'], 'CONFIRM_COUPON_CREATE')) {
      next(
        new AppError(
          400,
          'CONFIRMATION_PHRASE_REQUIRED',
          "confirmationPhrase must equal 'CONFIRM_COUPON_CREATE'.",
        ),
      );
      return;
    }
    const normalizedInput = {
      ...rawBody,
      rewardItemCode:
        typeof rawBody['rewardItemCode'] === 'string' && rawBody['rewardItemCode'].trim().length > 0
          ? rawBody['rewardItemCode'].trim()
          : null,
      expiresAt:
        typeof rawBody['expiresAt'] === 'string' && rawBody['expiresAt'].trim().length > 0
          ? rawBody['expiresAt'].trim()
          : null,
    };

    const parsed = AdminCouponCreateRequestSchema.safeParse(normalizedInput);
    if (!parsed.success) {
      next(
        new AppError(
          400,
          'VALIDATION_ERROR',
          parsed.error.issues[0]?.message ?? 'Invalid coupon creation payload.',
        ),
      );
      return;
    }

    const code = parsed.data.code.trim().toUpperCase();
    const rewardItemCode = parsed.data.rewardItemCode ? parsed.data.rewardItemCode.trim() : null;

    if (rewardItemCode && !deps.decoder.findCatalogItemByCode(rewardItemCode)) {
      next(new AppError(400, 'VALIDATION_ERROR', 'Unknown reward item code.'));
      return;
    }

    if (
      parsed.data.rewardCashPoints <= 0 &&
      parsed.data.rewardPremiumDays <= 0 &&
      !rewardItemCode
    ) {
      next(
        new AppError(
          400,
          'VALIDATION_ERROR',
          'Coupon must grant at least Cash Points, Premium Days, or an Item Code.',
        ),
      );
      return;
    }

    let expiresIso: string | null = null;
    if (parsed.data.expiresAt) {
      const ts = Date.parse(parsed.data.expiresAt);
      if (!Number.isFinite(ts)) {
        next(new AppError(400, 'VALIDATION_ERROR', 'Invalid coupon expiration date.'));
        return;
      }
      expiresIso = new Date(ts).toISOString();
    }

    const existing = deps.platformDb
      .prepare('SELECT id FROM coupons WHERE code = ?')
      .get(code) as { id: string } | undefined;
    if (existing) {
      next(new AppError(409, 'COUPON_EXISTS', `Coupon code '${code}' already exists.`));
      return;
    }

    const id = `cpn_${crypto.randomUUID()}`;
    const now = new Date().toISOString();
    const description = parsed.data.description?.trim() || parsed.data.title;
    const rewardUpgradeSlots = rewardItemCode ? parsed.data.rewardUpgradeSlots : 0;
    const rewardTalics = rewardItemCode ? parsed.data.rewardTalics : [];
    const rewardTalicsJson = JSON.stringify(rewardTalics);

    deps.platformDb
      .prepare(
        `INSERT INTO coupons (
          id, code, title, description, reward_cash_points, reward_item_code,
          reward_item_quantity, reward_upgrade_slots, reward_talics_json,
          reward_premium_days, max_redemptions, redemption_count,
          expires_at, active, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0, ?, 1, ?)`,
      )
      .run(
        id,
        code,
        parsed.data.title,
        description,
        parsed.data.rewardCashPoints,
        rewardItemCode,
        parsed.data.rewardItemQuantity,
        rewardUpgradeSlots,
        rewardTalicsJson,
        parsed.data.rewardPremiumDays,
        parsed.data.maxRedemptions,
        expiresIso,
        now,
      );

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: 'COUPON_CREATE',
      targetType: 'STORE',
      targetId: id,
      reason: `Created promo coupon '${code}'`,
      metadata: {
        code,
        rewardCashPoints: parsed.data.rewardCashPoints,
        rewardPremiumDays: parsed.data.rewardPremiumDays,
        rewardItemCode,
        rewardItemQuantity: parsed.data.rewardItemQuantity,
        rewardUpgradeSlots,
        rewardTalics,
        maxRedemptions: parsed.data.maxRedemptions,
      },
    });

    const created: AdminCoupon = {
      id,
      code,
      title: parsed.data.title,
      rewardCashPoints: parsed.data.rewardCashPoints,
      rewardPremiumDays: parsed.data.rewardPremiumDays,
      rewardItemCode,
      rewardItemQuantity: parsed.data.rewardItemQuantity,
      rewardUpgradeSlots,
      rewardTalics,
      maxRedemptions: parsed.data.maxRedemptions,
      redemptionCount: 0,
      expiresAt: expiresIso,
      active: true,
      createdAt: now,
    };

    sendSuccess(res, created, 201);
    },
  );

  router.patch('/coupons/:id/toggle', requirePermission('store:coupons:manage'), (req, res, next) => {
    const auth = req.auth!;
    const couponId = String(req.params['id'] ?? '').trim();
    const existing = deps.platformDb
      .prepare(
        `SELECT id, code, title, reward_cash_points, reward_premium_days,
                reward_item_code, reward_item_quantity, reward_upgrade_slots, reward_talics_json,
                max_redemptions, redemption_count, expires_at, active, created_at
         FROM coupons WHERE id = ?`,
      )
      .get(couponId) as
      | {
          id: string;
          code: string;
          title: string;
          reward_cash_points: number;
          reward_premium_days: number;
          reward_item_code: string | null;
          reward_item_quantity: number;
          reward_upgrade_slots: number | null;
          reward_talics_json: string | null;
          max_redemptions: number;
          redemption_count: number;
          expires_at: string | null;
          active: number;
          created_at: string;
        }
      | undefined;

    if (!existing) {
      next(new AppError(404, 'COUPON_NOT_FOUND', 'Promo coupon not found.'));
      return;
    }

    const explicitActive =
      req.body && typeof req.body === 'object' && typeof (req.body as Record<string, unknown>)['active'] === 'boolean'
        ? Boolean((req.body as Record<string, unknown>)['active'])
        : existing.active !== 1;
    const nextActiveInt = explicitActive ? 1 : 0;

    deps.platformDb
      .prepare('UPDATE coupons SET active = ? WHERE id = ?')
      .run(nextActiveInt, couponId);

    recordAuditLog(deps.platformDb, {
      actorAccountId: auth.accountId,
      actorUsername: auth.username,
      actorRole: auth.staffRole!,
      action: explicitActive ? 'COUPON_ENABLE' : 'COUPON_DISABLE',
      targetType: 'STORE',
      targetId: couponId,
      reason: `${explicitActive ? 'Enabled' : 'Disabled'} promo coupon '${existing.code}'`,
      metadata: { code: existing.code, active: explicitActive },
    });

    const upgrade = parseStoredUpgradeSpec(
      existing.reward_upgrade_slots,
      existing.reward_talics_json,
    );
    const updated: AdminCoupon = {
      id: existing.id,
      code: existing.code,
      title: existing.title,
      rewardCashPoints: existing.reward_cash_points,
      rewardPremiumDays: existing.reward_premium_days,
      rewardItemCode: existing.reward_item_code,
      rewardItemQuantity: existing.reward_item_quantity,
      rewardUpgradeSlots: upgrade.upgradeSlots,
      rewardTalics: upgrade.talics,
      maxRedemptions: existing.max_redemptions,
      redemptionCount: existing.redemption_count,
      expiresAt: existing.expires_at,
      active: explicitActive,
      createdAt: existing.created_at,
    };

    sendSuccess(res, updated);
  });

  router.get('/audit-logs', requirePermission('audit:read'), (req, res) => {
    const { limit, offset, page } = parseAdminPagination(
      req.query as Record<string, unknown>,
      50,
      100,
    );
    const rows = deps.platformDb
      .prepare(
        `SELECT id, actor_account_id, actor_username, actor_role, action,
                target_type, target_id, reason, metadata_json, created_at
         FROM audit_logs
         ORDER BY created_at DESC, id DESC
         LIMIT ? OFFSET ?`,
      )
      .all(limit, offset) as Array<{
      id: string;
      actor_account_id: string;
      actor_username: string;
      actor_role: AuditLogEntry['actorRole'];
      action: string;
      target_type: AuditLogEntry['targetType'];
      target_id: string;
      reason: string;
      metadata_json: string;
      created_at: string;
    }>;

    const entries: AuditLogEntry[] = rows.map((r) => ({
      id: r.id,
      actorAccountId: r.actor_account_id,
      actorUsername: r.actor_username,
      actorRole: r.actor_role,
      action: r.action,
      targetType: r.target_type,
      targetId: r.target_id,
      reason: r.reason,
      metadata: JSON.parse(r.metadata_json) as Record<string, unknown>,
      createdAt: r.created_at,
    }));

    sendSuccess(res, entries, 200, { total: entries.length, limit, offset, page });
  });

  router.get('/staff', requirePermission('staff:roles:manage'), (_req, res) => {
    const rows = deps.platformDb
      .prepare(
        `SELECT u.id AS accountId, u.username, u.email, r.role, r.assigned_by, r.assigned_at
         FROM staff_role_assignments r
         JOIN platform_users u ON u.id = r.account_id
         ORDER BY r.assigned_at DESC`,
      )
      .all();
    sendSuccess(res, rows);
  });

  router.patch(
    '/staff/:accountId/role',
    requirePermission('staff:roles:manage'),
    (req, res, next) => {
      const auth = req.auth!;
      const targetAccountId = String(req.params['accountId'] ?? '');
      const parsed = StaffRoleUpdateSchema.safeParse(req.body);
      if (!parsed.success) {
        next(new AppError(400, 'VALIDATION_ERROR', 'Valid role and reason required.'));
        return;
      }

      const target = deps.platformDb
        .prepare(
          `SELECT u.id, r.role AS current_role
           FROM platform_users u
           LEFT JOIN staff_role_assignments r ON r.account_id = u.id
           WHERE u.id = ?`,
        )
        .get(targetAccountId) as { id: string; current_role: StaffRole | null } | undefined;
      if (!target) {
        next(new AppError(404, 'ACCOUNT_NOT_FOUND', 'Target account not found.'));
        return;
      }

      const previousRole = target.current_role;
      if (targetAccountId === auth.accountId) {
        next(new AppError(400, 'SELF_ROLE_CHANGE', 'You cannot change your own staff role.'));
        return;
      }
      if (staffRoleRank(previousRole) >= staffRoleRank(auth.staffRole)) {
        next(
          new AppError(
            403,
            'FORBIDDEN',
            'You cannot modify a staff member of equal or higher rank.',
          ),
        );
        return;
      }
      if (
        parsed.data.role !== null &&
        staffRoleRank(parsed.data.role) > staffRoleRank(auth.staffRole)
      ) {
        next(new AppError(403, 'FORBIDDEN', 'You cannot grant a role above your own.'));
        return;
      }
      if (previousRole === 'administrator' && parsed.data.role !== 'administrator') {
        const adminCount = deps.platformDb
          .prepare("SELECT COUNT(*) AS cnt FROM staff_role_assignments WHERE role = 'administrator'")
          .get() as { cnt: number };
        if (adminCount.cnt <= 1) {
          next(
            new AppError(
              409,
              'LAST_ADMINISTRATOR',
              'At least one administrator must remain.',
            ),
          );
          return;
        }
      }

      if (parsed.data.role === null) {
        deps.platformDb
          .prepare('DELETE FROM staff_role_assignments WHERE account_id = ?')
          .run(targetAccountId);
      } else {
        deps.platformDb
          .prepare(
            `INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
             VALUES (?, ?, ?, ?)
             ON CONFLICT(account_id) DO UPDATE SET role = excluded.role, assigned_by = excluded.assigned_by, assigned_at = excluded.assigned_at`,
          )
          .run(targetAccountId, parsed.data.role, auth.username, new Date().toISOString());
      }

      recordAuditLog(deps.platformDb, {
        actorAccountId: auth.accountId,
        actorUsername: auth.username,
        actorRole: auth.staffRole!,
        action: 'STAFF_ROLE_UPDATE',
        targetType: 'ACCOUNT',
        targetId: targetAccountId,
        reason: parsed.data.reason,
        metadata: { role: parsed.data.role, previousRole },
      });

      sendSuccess(res, { accountId: targetAccountId, role: parsed.data.role });
    },
  );

  // -------------------------------------------------------------------------
  // Wave 3: In-Game GM Notice Broadcast & Persistent IP Blocklist
  // -------------------------------------------------------------------------

  router.post('/worlds/:code/announce', requirePermission('server:maintenance:manage'), async (req, res, next) => {
    try {
      const auth = req.auth!;
      const worldCode = Number(req.params['code'] ?? 0);
      if (!Number.isInteger(worldCode) || worldCode < 0 || worldCode > 255) {
        next(new AppError(400, 'INVALID_WORLD_CODE', 'World code must be between 0 and 255.'));
        return;
      }

      const parsed = AdminWorldAnnounceRequestSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid broadcast message.',
          ),
        );
        return;
      }

      let sentTo = 0;
      if (isLiveMode && deps.authClient) {
        if (!deps.env.RF_ALLOW_LIVE_WRITES) {
          next(new AppError(403, 'LIVE_WRITES_DISABLED', 'Live game writes are disabled.'));
          return;
        }
        const liveRes = await deps.authClient.announceWorld(worldCode, parsed.data.message);
        sentTo = Math.max(0, Number(liveRes.sent_to ?? 0));
      } else if (deps.gameDb) {
        const countRow = deps.gameDb
          .prepare('SELECT COUNT(*) AS cnt FROM tbl_base WHERE Online = 1')
          .get() as { cnt: number };
        sentTo = Math.max(0, Number(countRow?.cnt ?? 0));
      }

      const auditId = recordAuditLog(deps.platformDb, {
        actorAccountId: auth.accountId,
        actorUsername: auth.username,
        actorRole: auth.staffRole!,
        action: 'WORLD_ANNOUNCE',
        targetType: 'SERVER',
        targetId: `world_${worldCode}`,
        reason: parsed.data.message,
        metadata: {
          worldCode,
          message: parsed.data.message,
          sentTo,
        },
      });

      sendSuccess(res, {
        worldCode,
        message: parsed.data.message,
        sentTo,
        auditId,
      });
    } catch (err) {
      next(err);
    }
  });

  router.get('/firewall/blocks', requirePermission('server:maintenance:manage'), async (_req, res, next) => {
    try {
      if (isLiveMode && deps.authClient) {
        try {
          const liveRows = await deps.authClient.getDbIpBlocks();
          const mapped: AdminIpBlockEntry[] = liveRows.map((r) => ({
            id: Math.max(0, Number(r.id ?? 0)),
            ipCidr: r.ip_cidr,
            reason: r.reason || 'Blocked by Staff Admin',
            expiresAt: r.expires_at ?? null,
            createdAt: r.created_at,
          }));
          sendSuccess(res, mapped, 200, { total: mapped.length });
          return;
        } catch {
          sendSuccess(res, [], 200, { total: 0 });
          return;
        }
      }

      const nowIso = new Date().toISOString();
      const rows = deps.platformDb
        .prepare(
          `SELECT id, ip_cidr, reason, expires_at, created_at
           FROM firewall_ip_blocks
           WHERE expires_at IS NULL OR expires_at > ?
           ORDER BY id DESC`,
        )
        .all(nowIso) as Array<{
        id: number;
        ip_cidr: string;
        reason: string;
        expires_at: string | null;
        created_at: string;
      }>;

      const blocks: AdminIpBlockEntry[] = rows.map((r) => ({
        id: r.id,
        ipCidr: r.ip_cidr,
        reason: r.reason,
        expiresAt: r.expires_at,
        createdAt: r.created_at,
      }));

      sendSuccess(res, blocks, 200, { total: blocks.length });
    } catch (err) {
      next(err);
    }
  });

  router.post('/firewall/blocks', requirePermission('server:maintenance:manage'), async (req, res, next) => {
    try {
      const auth = req.auth!;
      const rawBody = (req.body && typeof req.body === 'object' ? req.body : {}) as Record<
        string,
        unknown
      >;
      const normalizedInput = {
        ipCidr: String(rawBody['ipCidr'] ?? rawBody['ip_cidr'] ?? ''),
        reason:
          typeof rawBody['reason'] === 'string' && rawBody['reason'].trim().length > 0
            ? rawBody['reason'].trim()
            : 'Blocked by Staff Admin',
        expiresHours:
          rawBody['expiresHours'] !== undefined && rawBody['expiresHours'] !== ''
            ? rawBody['expiresHours']
            : rawBody['expires_hours'] !== undefined && rawBody['expires_hours'] !== ''
              ? rawBody['expires_hours']
              : null,
      };

      const parsed = AdminIpBlockCreateRequestSchema.safeParse(normalizedInput);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid IP/CIDR block payload.',
          ),
        );
        return;
      }

      const normalizedCidr = parsed.data.ipCidr.includes('/')
        ? parsed.data.ipCidr
        : `${parsed.data.ipCidr}/32`;

      const prefixLength = Number(normalizedCidr.split('/')[1]);
      if (!Number.isInteger(prefixLength) || prefixLength < 8) {
        next(
          new AppError(400, 'CIDR_TOO_BROAD', 'CIDR blocks broader than /8 are not allowed.'),
        );
        return;
      }

      const firstOctet = Number(normalizedCidr.split('.')[0]);
      if (firstOctet === 127 || firstOctet === 0) {
        next(
          new AppError(
            400,
            'LOOPBACK_PROTECTED',
            'Loopback addresses (127.0.0.0/8) cannot be added to the persistent firewall blocklist.',
          ),
        );
        return;
      }

      let entry: AdminIpBlockEntry;
      if (isLiveMode && deps.authClient) {
        if (!deps.env.RF_ALLOW_LIVE_WRITES) {
          next(new AppError(403, 'LIVE_WRITES_DISABLED', 'Live game writes are disabled.'));
          return;
        }
        const created = await deps.authClient.upsertDbIpBlock({
          ip_cidr: normalizedCidr,
          reason: parsed.data.reason,
          expires_hours: parsed.data.expiresHours,
        });
        entry = {
          id: Math.max(0, Number(created.id ?? 0)),
          ipCidr: created.ip_cidr,
          reason: created.reason || parsed.data.reason,
          expiresAt: created.expires_at ?? null,
          createdAt: created.created_at,
        };
        // Mirror live block into platformDb so HTTP/SSE ipFirewall enforces it immediately
        deps.platformDb
          .prepare(
            `INSERT INTO firewall_ip_blocks (ip_cidr, reason, expires_at, created_at)
             VALUES (?, ?, ?, ?)
             ON CONFLICT(ip_cidr) DO UPDATE SET
               reason = excluded.reason,
               expires_at = excluded.expires_at,
               created_at = excluded.created_at`,
          )
          .run(entry.ipCidr, entry.reason, entry.expiresAt, entry.createdAt);
      } else {
        const nowMs = Date.now();
        const nowIso = new Date(nowMs).toISOString();
        const expiresAt =
          parsed.data.expiresHours != null
            ? new Date(nowMs + parsed.data.expiresHours * 3_600_000).toISOString()
            : null;

        deps.platformDb
          .prepare(
            `INSERT INTO firewall_ip_blocks (ip_cidr, reason, expires_at, created_at)
             VALUES (?, ?, ?, ?)
             ON CONFLICT(ip_cidr) DO UPDATE SET
               reason = excluded.reason,
               expires_at = excluded.expires_at,
               created_at = excluded.created_at`,
          )
          .run(normalizedCidr, parsed.data.reason, expiresAt, nowIso);

        const row = deps.platformDb
          .prepare(
            'SELECT id, ip_cidr, reason, expires_at, created_at FROM firewall_ip_blocks WHERE ip_cidr = ?',
          )
          .get(normalizedCidr) as {
          id: number;
          ip_cidr: string;
          reason: string;
          expires_at: string | null;
          created_at: string;
        };

        entry = {
          id: row.id,
          ipCidr: row.ip_cidr,
          reason: row.reason,
          expiresAt: row.expires_at,
          createdAt: row.created_at,
        };
      }

      deps.ipFirewall?.reload();

      recordAuditLog(deps.platformDb, {
        actorAccountId: auth.accountId,
        actorUsername: auth.username,
        actorRole: auth.staffRole!,
        action: 'FIREWALL_IP_BLOCK',
        targetType: 'SERVER',
        targetId: entry.ipCidr,
        reason: entry.reason,
        metadata: {
          ipCidr: entry.ipCidr,
          expiresHours: parsed.data.expiresHours,
          expiresAt: entry.expiresAt,
        },
      });

      sendSuccess(res, entry, 201);
    } catch (err) {
      next(err);
    }
  });

  router.delete(
    '/firewall/blocks',
    requirePermission('server:maintenance:manage'),
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const bodyObj = (req.body && typeof req.body === 'object' ? req.body : {}) as Record<
          string,
          unknown
        >;
        const rawCidr = String(
          bodyObj['ipCidr'] ??
            bodyObj['ip_cidr'] ??
            req.query['ipCidr'] ??
            req.query['ip_cidr'] ??
            '',
        ).trim();

        if (!IPV4_OR_CIDR_REGEX.test(rawCidr)) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              'Valid ipCidr is required to remove an IP block.',
            ),
          );
          return;
        }

        const normalizedCidr = rawCidr.includes('/') ? rawCidr : `${rawCidr}/32`;
        let removed = false;

        if (isLiveMode && deps.authClient) {
          if (!deps.env.RF_ALLOW_LIVE_WRITES) {
            next(new AppError(403, 'LIVE_WRITES_DISABLED', 'Live game writes are disabled.'));
            return;
          }
          const delRes = await deps.authClient.removeDbIpBlock(normalizedCidr);
          removed = Boolean(delRes.removed);
          deps.platformDb
            .prepare('DELETE FROM firewall_ip_blocks WHERE ip_cidr = ? OR ip_cidr = ?')
            .run(normalizedCidr, rawCidr);
        } else {
          const delRes = deps.platformDb
            .prepare('DELETE FROM firewall_ip_blocks WHERE ip_cidr = ? OR ip_cidr = ?')
            .run(normalizedCidr, rawCidr);
          removed = Number(delRes.changes ?? 0) > 0;
        }

        deps.ipFirewall?.reload();

        const auditId = recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole!,
          action: 'FIREWALL_IP_UNBLOCK',
          targetType: 'SERVER',
          targetId: normalizedCidr,
          reason: `Unblocked ${normalizedCidr}`,
          metadata: { ipCidr: normalizedCidr, removed },
        });

        sendSuccess(res, { removed, ipCidr: normalizedCidr, auditId });
      } catch (err) {
        next(err);
      }
    },
  );

  router.get(
    '/settings/population-display',
    requirePermission('server:status:read'),
    async (_req, res, next) => {
      try {
        const config = getPopulationDisplayConfig(deps.platformDb, deps.env);
        const telemetry = await deps.gameGateway.getTelemetry();
        const boosted = applyPopulationDisplay(
          telemetry.raceCounts,
          telemetry.populationCount,
          config,
          Date.now(),
        );
        sendSuccess(res, {
          config,
          realOnline: telemetry.populationCount,
          displayedOnline: boosted.populationCount,
        });
      } catch (err) {
        next(err);
      }
    },
  );

  router.put('/settings/population-display', requirePermission('server:maintenance:manage'), async (req, res, next) => {
    try {
      const auth = req.auth!;
      const parsed = PopulationDisplayConfigSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid population display configuration.',
          ),
        );
        return;
      }

      const config = savePopulationDisplayConfig(deps.platformDb, parsed.data);
      const telemetry = await deps.gameGateway.getTelemetry();
      const boosted = applyPopulationDisplay(
        telemetry.raceCounts,
        telemetry.populationCount,
        config,
        Date.now(),
      );

      const auditId = recordAuditLog(deps.platformDb, {
        actorAccountId: auth.accountId,
        actorUsername: auth.username,
        actorRole: auth.staffRole!,
        action: 'POPULATION_DISPLAY_CONFIG',
        targetType: 'SERVER',
        targetId: 'population_display',
        reason: `Updated population display boost (enabled=${config.enabled}, base=${config.dummyBase}, multiplier=${config.liveMultiplier})`,
        metadata: {
          ...config,
          realOnline: telemetry.populationCount,
          displayedOnline: boosted.populationCount,
        },
      });

      sendSuccess(res, {
        config,
        realOnline: telemetry.populationCount,
        displayedOnline: boosted.populationCount,
        auditId,
      });
    } catch (err) {
      next(err);
    }
  });

  return router;
}
