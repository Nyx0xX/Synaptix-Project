import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import { Router, type Response } from 'express';
import jwt from 'jsonwebtoken';
import { z } from 'zod';
import {
  PLAYER_ACCOUNT_ID_REGEX,
  PRINTABLE_ASCII_PASSWORD_REGEX,
  ROLE_PERMISSIONS,
  STAFF_OR_PLAYER_LOGIN_REGEX,
  type AccountOverview,
  type AuthSession,
  type StaffRole,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import {
  hashPassword,
  sha256Hex,
  verifyPassword,
} from '../../database/passwordHashing.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import {
  type SynaptixAuthClient,
  SynaptixAuthError,
  type SynaptixCashTransaction,
} from '../../game-integration/synaptixAuthClient.js';
import { createAuthMiddleware } from '../../middlewares/authentication.js';
import { extractClientIpv4 } from '../../middlewares/clientIp.js';
import {
  createLoginFailureTracker,
  type LoginFailureTracker,
} from '../../middlewares/rateLimiter.js';
import { AppError, sendError, sendSuccess } from '../../middlewares/responseEnvelope.js';

const RegisterSchema = z.object({
  username: z
    .string()
    .trim()
    .regex(
      PLAYER_ACCOUNT_ID_REGEX,
      'Username must be 3-12 alphanumeric characters.',
    ),
  email: z.string().trim().email(),
  password: z
    .string()
    .regex(
      PRINTABLE_ASCII_PASSWORD_REGEX,
      'Password must be 8-64 printable ASCII characters without spaces.',
    ),
});

const LoginSchema = z.object({
  username: z
    .string()
    .trim()
    .regex(STAFF_OR_PLAYER_LOGIN_REGEX, 'Invalid account identifier format.'),
  password: z.string().min(1).max(128),
});

const RecoveryRequestSchema = z.object({
  email: z.string().trim().email(),
});

const RecoveryConfirmSchema = z.object({
  token: z.string().trim().min(16),
  newPassword: z
    .string()
    .regex(
      PRINTABLE_ASCII_PASSWORD_REGEX,
      'Password must be 8-64 printable ASCII characters without spaces.',
    ),
});

const DUMMY_HASH = hashPassword(crypto.randomUUID());

function setSessionCookie(res: Response, env: PlatformEnvironment, token: string): void {
  res.cookie(env.COOKIE_NAME, token, {
    httpOnly: true,
    sameSite: 'lax',
    secure: env.NODE_ENV === 'production',
    maxAge: 7 * 24 * 60 * 60 * 1000,
    path: '/',
  });
}

function issueSession(
  platformDb: DatabaseSync,
  env: PlatformEnvironment,
  user: {
    id: string;
    account_serial: number;
    username: string;
    email: string;
    staff_role: StaffRole | null;
  },
  ipAddress: string | undefined,
  userAgent: string | undefined,
): AuthSession {
  const sessionId = `ses_${crypto.randomUUID()}`;
  const expiresAt = new Date(Date.now() + 7 * 24 * 60 * 60 * 1000).toISOString();

  const token = jwt.sign(
    {
      sub: user.id,
      serial: user.account_serial,
      username: user.username,
      sid: sessionId,
    },
    env.JWT_SECRET,
    { algorithm: 'HS256', expiresIn: env.JWT_EXPIRES_IN as jwt.SignOptions['expiresIn'] },
  );

  platformDb
    .prepare(
      `INSERT INTO auth_sessions (
        id, account_id, token_hash, expires_at, revoked_at, ip_address, user_agent, created_at
      ) VALUES (?, ?, ?, ?, NULL, ?, ?, ?)`,
    )
    .run(
      sessionId,
      user.id,
      sha256Hex(token),
      expiresAt,
      ipAddress ?? null,
      userAgent ?? null,
      new Date().toISOString(),
    );

  return {
    token,
    accountId: user.id,
    username: user.username,
    email: user.email,
    staffRole: user.staff_role,
    expiresAt,
  };
}

export function createAuthRouter(deps: {
  platformDb: DatabaseSync;
  gameDb: DatabaseSync | null;
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  authClient?: SynaptixAuthClient;
  loginFailureTracker?: LoginFailureTracker;
}) {
  const router = Router();
  const { requireAuth, optionalAuth } = createAuthMiddleware(deps.platformDb, deps.env);
  const loginTracker = deps.loginFailureTracker ?? createLoginFailureTracker();
  const isLiveMode = deps.gameGateway.driverName !== 'sandbox' && Boolean(deps.authClient);

  router.post('/register', async (req, res, next) => {
    try {
      const parsed = RegisterSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Invalid registration payload.',
          ),
        );
        return;
      }

      const { username, email, password } = parsed.data;
      const existing = deps.platformDb
        .prepare('SELECT id FROM platform_users WHERE username = ? OR email = ?')
        .get(username, email) as { id: string } | undefined;

      if (existing) {
        next(
          new AppError(
            409,
            'ACCOUNT_EXISTS',
            'An account with that username or email already exists.',
          ),
        );
        return;
      }

      let nextSerial: number;
      if (isLiveMode && deps.authClient) {
        try {
          const created = await deps.authClient.createPlayerAccount({
            account_id: username,
            password,
            email,
            is_adult: true,
          });
          nextSerial = created.serial;
        } catch (err) {
          if (err instanceof SynaptixAuthError) {
            next(
              new AppError(
                err.status === 400 ? 409 : err.status,
                'ACCOUNT_EXISTS',
                err.message,
              ),
            );
            return;
          }
          throw err;
        }
      } else {
        const maxSerialRow = deps.platformDb
          .prepare('SELECT COALESCE(MAX(account_serial), 1000) AS max_serial FROM platform_users')
          .get() as { max_serial: number };
        nextSerial = maxSerialRow.max_serial + 1;
      }

      const id = `usr_${crypto.randomUUID()}`;
      const now = new Date().toISOString();
      const passwordHash = hashPassword(password);

      deps.platformDb
        .prepare(
          `INSERT INTO platform_users (
            id, username, email, password_hash, account_serial, cash_points, vote_points,
            premium_active_until, account_status, ban_reason, discord_id, last_login_at,
            created_at, updated_at
          ) VALUES (?, ?, ?, ?, ?, 0, 0, NULL, 'ACTIVE', NULL, NULL, ?, ?, ?)`,
        )
        .run(id, username, email, passwordHash, nextSerial, now, now, now);

      if (deps.gameDb && deps.gameGateway.driverName === 'sandbox') {
        deps.gameDb
          .prepare(
            `INSERT OR IGNORE INTO tbl_rfaccount (serial, id, Email, accounttype, Cash, DTEndPrem, ban_status)
             VALUES (?, ?, ?, 0, 0, NULL, 'ACTIVE')`,
          )
          .run(nextSerial, username, email);
      }

      const session = issueSession(
        deps.platformDb,
        deps.env,
        {
          id,
          account_serial: nextSerial,
          username,
          email,
          staff_role: null,
        },
        req.ip,
        req.header('user-agent'),
      );

      setSessionCookie(res, deps.env, session.token);
      sendSuccess(res, session, 201);
    } catch (err) {
      next(err);
    }
  });

  router.post('/login', async (req, res, next) => {
    try {
      const parsed = LoginSchema.safeParse(req.body);
      if (!parsed.success) {
        next(new AppError(400, 'VALIDATION_ERROR', 'Username and password are required.'));
        return;
      }

      const { username, password } = parsed.data;
      const clientIp = req.ip || req.socket.remoteAddress || 'unknown';
      const cooldown = loginTracker.checkCooldown(username, clientIp);
      if (cooldown.blocked) {
        res.setHeader('Retry-After', String(cooldown.retryAfterSeconds));
        sendError(
          res,
          429,
          'ACCOUNT_COOLDOWN',
          'Too many failed login attempts. Please wait before trying again.',
        );
        return;
      }

      const now = new Date().toISOString();

      if (isLiveMode && deps.authClient) {
        let loginRes;
        try {
          loginRes = await deps.authClient.clientLogin(
            username,
            password,
            extractClientIpv4(req.ip),
          );
        } catch (err) {
          if (err instanceof SynaptixAuthError) {
            if (
              deps.env.NODE_ENV !== 'production' &&
              deps.env.SEED_DEV_DATA &&
              (err.status === 401 || err.status === 400)
            ) {
              const localStaff = deps.platformDb
                .prepare(
                  `SELECT u.id, u.username, u.email, u.password_hash, u.account_serial,
                          u.account_status, u.ban_reason, r.role AS staff_role
                   FROM platform_users u
                   JOIN staff_role_assignments r ON r.account_id = u.id
                   WHERE u.username = ? OR u.email = ?`,
                )
                .get(username, username) as
                | {
                    id: string;
                    username: string;
                    email: string;
                    password_hash: string;
                    account_serial: number;
                    account_status: string;
                    ban_reason: string | null;
                    staff_role: StaffRole;
                  }
                | undefined;

              if (localStaff && verifyPassword(password, localStaff.password_hash)) {
                if (localStaff.account_status === 'BANNED') {
                  next(
                    new AppError(
                      403,
                      'ACCOUNT_BANNED',
                      localStaff.ban_reason
                        ? `Account banned: ${localStaff.ban_reason}`
                        : 'Account is banned.',
                    ),
                  );
                  return;
                }

                loginTracker.clear(username, clientIp);
                deps.platformDb
                  .prepare(
                    'UPDATE platform_users SET last_login_at = ?, updated_at = ? WHERE id = ?',
                  )
                  .run(now, now, localStaff.id);

                const session = issueSession(
                  deps.platformDb,
                  deps.env,
                  localStaff,
                  req.ip,
                  req.header('user-agent'),
                );
                setSessionCookie(res, deps.env, session.token);
                sendSuccess(res, session);
                return;
              }
            }

            if (err.status === 401) {
              loginTracker.recordFailure(username, clientIp);
              next(new AppError(401, 'INVALID_CREDENTIALS', 'Invalid username or password.'));
              return;
            }
            if (err.status === 403) {
              next(new AppError(403, 'ACCOUNT_BANNED', err.message));
              return;
            }
            if (err.status === 409) {
              next(new AppError(409, 'ACCOUNT_ALREADY_ONLINE', err.message));
              return;
            }
            next(new AppError(err.status >= 400 ? err.status : 502, err.code, err.message));
            return;
          }
          throw err;
        }

        loginTracker.clear(username, clientIp);

        const cleanId = loginRes.account_id.replace(/^!/, '') || loginRes.account_id;
        const existingUser = deps.platformDb
          .prepare(
            'SELECT id, username, email, account_serial FROM platform_users WHERE account_serial = ? OR username = ?',
          )
          .get(loginRes.account_serial, loginRes.account_id) as
          | { id: string; username: string; email: string; account_serial: number }
          | undefined;

        let userId: string;
        let userEmail: string;
        if (existingUser) {
          userId = existingUser.id;
          userEmail = existingUser.email || `${cleanId}@synaptix.local`;
          deps.platformDb
            .prepare(
              `UPDATE platform_users
               SET username = ?, account_serial = ?, cash_points = ?, last_login_at = ?, updated_at = ?
               WHERE id = ?`,
            )
            .run(
              loginRes.account_id,
              loginRes.account_serial,
              loginRes.cash_balance,
              now,
              now,
              userId,
            );
        } else {
          userId = `usr_${crypto.randomUUID()}`;
          userEmail = `${cleanId}@synaptix.local`;
          deps.platformDb
            .prepare(
              `INSERT INTO platform_users (
                id, username, email, password_hash, account_serial, cash_points, vote_points,
                premium_active_until, account_status, ban_reason, discord_id, last_login_at,
                created_at, updated_at
              ) VALUES (?, ?, ?, ?, ?, ?, 0, NULL, 'ACTIVE', NULL, NULL, ?, ?, ?)`,
            )
            .run(
              userId,
              loginRes.account_id,
              userEmail,
              hashPassword(password),
              loginRes.account_serial,
              loginRes.cash_balance,
              now,
              now,
              now,
            );
        }

        const isStaff = loginRes.is_staff === true;
        const isBootstrapAdmin = deps.env.STAFF_BOOTSTRAP_ADMIN_USERNAMES.split(',')
          .map((entry) => entry.trim().toLowerCase())
          .filter(Boolean)
          .includes(cleanId.toLowerCase());
        const existingRole = deps.platformDb
          .prepare('SELECT role, assigned_by FROM staff_role_assignments WHERE account_id = ?')
          .get(userId) as { role: StaffRole; assigned_by: string } | undefined;

        if (isStaff) {
          if (!existingRole) {
            deps.platformDb
              .prepare(
                `INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
                 VALUES (?, ?, 'synaptix-sso', ?)`,
              )
              .run(
                userId,
                isBootstrapAdmin ? 'administrator' : deps.env.STAFF_SSO_DEFAULT_ROLE,
                now,
              );
          } else if (
            existingRole.assigned_by === 'synaptix-sso' &&
            isBootstrapAdmin &&
            existingRole.role !== 'administrator'
          ) {
            deps.platformDb
              .prepare(
                "UPDATE staff_role_assignments SET role = 'administrator', assigned_at = ? WHERE account_id = ?",
              )
              .run(now, userId);
          }
        } else if (existingRole?.assigned_by === 'synaptix-sso') {
          deps.platformDb
            .prepare('DELETE FROM staff_role_assignments WHERE account_id = ?')
            .run(userId);
        }

        const roleRow = deps.platformDb
          .prepare('SELECT role FROM staff_role_assignments WHERE account_id = ?')
          .get(userId) as { role: StaffRole } | undefined;

        const session = issueSession(
          deps.platformDb,
          deps.env,
          {
            id: userId,
            account_serial: loginRes.account_serial,
            username: loginRes.account_id,
            email: userEmail,
            staff_role: roleRow?.role ?? null,
          },
          req.ip,
          req.header('user-agent'),
        );

        setSessionCookie(res, deps.env, session.token);
        sendSuccess(res, session);
        return;
      }

      const user = deps.platformDb
        .prepare(
          `SELECT u.id, u.username, u.email, u.password_hash, u.account_serial,
                  u.account_status, u.ban_reason, r.role AS staff_role
           FROM platform_users u
           LEFT JOIN staff_role_assignments r ON r.account_id = u.id
           WHERE u.username = ? OR u.email = ?`,
        )
        .get(username, username) as
        | {
            id: string;
            username: string;
            email: string;
            password_hash: string;
            account_serial: number;
            account_status: string;
            ban_reason: string | null;
            staff_role: StaffRole | null;
          }
        | undefined;

      const passwordValid = verifyPassword(password, user?.password_hash ?? DUMMY_HASH);
      if (!user || !passwordValid) {
        loginTracker.recordFailure(username, clientIp);
        next(new AppError(401, 'INVALID_CREDENTIALS', 'Invalid username or password.'));
        return;
      }

      loginTracker.clear(username, clientIp);

      if (user.account_status === 'BANNED') {
        next(
          new AppError(
            403,
            'ACCOUNT_BANNED',
            user.ban_reason ? `Account banned: ${user.ban_reason}` : 'Account is banned.',
          ),
        );
        return;
      }

      deps.platformDb
        .prepare('UPDATE platform_users SET last_login_at = ?, updated_at = ? WHERE id = ?')
        .run(now, now, user.id);

      const session = issueSession(
        deps.platformDb,
        deps.env,
        user,
        req.ip,
        req.header('user-agent'),
      );

      setSessionCookie(res, deps.env, session.token);
      sendSuccess(res, session);
    } catch (err) {
      next(err);
    }
  });

  router.post('/logout', requireAuth, (req, res) => {
    const auth = req.auth!;
    deps.platformDb
      .prepare('UPDATE auth_sessions SET revoked_at = ? WHERE id = ?')
      .run(new Date().toISOString(), auth.sessionId);

    res.clearCookie(deps.env.COOKIE_NAME, { path: '/' });
    sendSuccess(res, { loggedOut: true });
  });

  router.post('/refresh', requireAuth, (req, res) => {
    const auth = req.auth!;
    deps.platformDb
      .prepare('UPDATE auth_sessions SET revoked_at = ? WHERE id = ?')
      .run(new Date().toISOString(), auth.sessionId);

    const session = issueSession(
      deps.platformDb,
      deps.env,
      {
        id: auth.accountId,
        account_serial: auth.accountSerial,
        username: auth.username,
        email: auth.email,
        staff_role: auth.staffRole,
      },
      req.ip,
      req.header('user-agent'),
    );

    setSessionCookie(res, deps.env, session.token);
    sendSuccess(res, session);
  });

  router.get('/session', optionalAuth, (req, res) => {
    const auth = req.auth;
    if (!auth) {
      sendSuccess(res, { authenticated: false, session: null });
      return;
    }

    const sessionRow = deps.platformDb
      .prepare('SELECT expires_at FROM auth_sessions WHERE id = ?')
      .get(auth.sessionId) as { expires_at: string } | undefined;

    sendSuccess(res, {
      authenticated: true,
      session: {
        accountId: auth.accountId,
        accountSerial: auth.accountSerial,
        username: auth.username,
        email: auth.email,
        staffRole: auth.staffRole,
        expiresAt: sessionRow?.expires_at ?? new Date(Date.now() + 7 * 86_400_000).toISOString(),
      },
    });
  });

  router.get('/me', requireAuth, async (req, res, next) => {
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
          cashPoints = Number(billing.profile.cash_balance ?? cashPoints);
          votePoints = Number(billing.profile.votes ?? votePoints);
          premiumActiveUntil = billing.profile.premium_end_at ?? null;
          cashTransactions = billing.transactions ?? [];
          deps.platformDb
            .prepare(
              `UPDATE platform_users
               SET cash_points = ?, vote_points = ?, premium_active_until = ?, updated_at = ?
               WHERE id = ?`,
            )
            .run(cashPoints, votePoints, premiumActiveUntil, new Date().toISOString(), user.id);
        } catch {
          // Fall back to cached SQLite values if AuthServer billing is temporarily unreachable
        }
      }

      const characters = await deps.gameGateway.getCharactersByAccount(user.account_serial);
      const permissions = auth.staffRole ? [...ROLE_PERMISSIONS[auth.staffRole]] : [];

      const overview: AccountOverview = {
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
      };

      sendSuccess(res, {
        session: {
          accountId: auth.accountId,
          accountSerial: auth.accountSerial,
          username: auth.username,
          email: auth.email,
          staffRole: auth.staffRole,
        },
        overview,
        permissions,
        cashTransactions,
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/password-recovery/request', (req, res, next) => {
    try {
      const parsed = RecoveryRequestSchema.safeParse(req.body);
      if (!parsed.success) {
        next(new AppError(400, 'VALIDATION_ERROR', 'Valid email is required.'));
        return;
      }

      const user = deps.platformDb
        .prepare('SELECT id FROM platform_users WHERE email = ?')
        .get(parsed.data.email) as { id: string } | undefined;

      if (user) {
        const rawToken = crypto.randomBytes(24).toString('hex');
        const expiresAt = new Date(Date.now() + 60 * 60 * 1000).toISOString();
        deps.platformDb
          .prepare(
            `INSERT INTO password_recovery_tokens (id, account_id, token_hash, expires_at, used_at, created_at)
             VALUES (?, ?, ?, ?, NULL, ?)`,
          )
          .run(
            `prt_${crypto.randomUUID()}`,
            user.id,
            sha256Hex(rawToken),
            expiresAt,
            new Date().toISOString(),
          );
      }

      sendSuccess(res, {
        requested: true,
        message: 'If an account matches that email, a recovery token has been issued.',
      });
    } catch (err) {
      next(err);
    }
  });

  router.post('/password-recovery/confirm', async (req, res, next) => {
    try {
      const parsed = RecoveryConfirmSchema.safeParse(req.body);
      if (!parsed.success) {
        next(
          new AppError(
            400,
            'VALIDATION_ERROR',
            parsed.error.issues[0]?.message ?? 'Valid token and new password required.',
          ),
        );
        return;
      }

      const tokenHash = sha256Hex(parsed.data.token);
      const record = deps.platformDb
        .prepare(
          `SELECT id, account_id, expires_at, used_at
           FROM password_recovery_tokens WHERE token_hash = ?`,
        )
        .get(tokenHash) as
        | { id: string; account_id: string; expires_at: string; used_at: string | null }
        | undefined;

      if (!record || record.used_at !== null || Date.parse(record.expires_at) <= Date.now()) {
        next(new AppError(400, 'INVALID_RECOVERY_TOKEN', 'Recovery token is invalid or expired.'));
        return;
      }

      if (isLiveMode && deps.authClient) {
        const targetUser = deps.platformDb
          .prepare('SELECT account_serial FROM platform_users WHERE id = ?')
          .get(record.account_id) as { account_serial: number } | undefined;
        if (targetUser) {
          await deps.authClient.setAccountPassword(
            targetUser.account_serial,
            parsed.data.newPassword,
          );
        }
      }

      const now = new Date().toISOString();
      deps.platformDb
        .prepare('UPDATE platform_users SET password_hash = ?, updated_at = ? WHERE id = ?')
        .run(hashPassword(parsed.data.newPassword), now, record.account_id);
      deps.platformDb
        .prepare('UPDATE password_recovery_tokens SET used_at = ? WHERE id = ?')
        .run(now, record.id);
      deps.platformDb
        .prepare('UPDATE auth_sessions SET revoked_at = ? WHERE account_id = ? AND revoked_at IS NULL')
        .run(now, record.account_id);

      sendSuccess(res, { reset: true });
    } catch (err) {
      next(err);
    }
  });

  return router;
}
