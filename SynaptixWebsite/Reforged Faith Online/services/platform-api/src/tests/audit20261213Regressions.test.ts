import assert from 'node:assert/strict';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import { createPlatformApp } from '../app.js';
import { DiscordTicketBridgeClient } from '../game-integration/discordTicketBridgeClient.js';
import { buildSqlcmdItemChargeInsertSql } from '../game-integration/mssqlGameDriver.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error?: { code: string; message: string };
}

function baseEnv(overrides: Record<string, string> = {}): Record<string, string> {
  return {
    NODE_ENV: 'test',
    RF_GAME_DRIVER: 'sandbox',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    RF_ALLOW_LIVE_WRITES: 'false',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    JWT_SECRET: TEST_JWT_SECRET,
    ...overrides,
  };
}

async function startApp(envOverrides: Record<string, string> = {}) {
  const ctx = createPlatformApp(baseEnv(envOverrides));
  const server = ctx.app.listen(0, '127.0.0.1');
  await new Promise<void>((resolve) => server.once('listening', resolve));
  const baseUrl = `http://127.0.0.1:${(server.address() as AddressInfo).port}/api/v1`;
  return {
    ctx,
    baseUrl,
    close: async () => {
      await new Promise<void>((resolve) => server.close(() => resolve()));
      await ctx.close();
    },
  };
}

const TEST_ORIGIN = 'http://localhost:5173';

interface LoginResult {
  status: number;
  cookie: string;
  csrfToken: string;
  json: JsonEnvelope<{ csrfToken: string; accountId: string; token?: unknown }>;
}

async function login(
  baseUrl: string,
  username: string,
  password: string,
  totpCode?: string,
): Promise<LoginResult> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify(totpCode ? { username, password, totpCode } : { username, password }),
  });
  const json = (await res.json()) as JsonEnvelope<{
    csrfToken: string;
    accountId: string;
    token?: unknown;
  }>;
  if (res.status === 200) {
    assert.equal('token' in json.data, false);
  }
  const cookie = (res.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
  return { status: res.status, cookie, csrfToken: json.data?.csrfToken ?? '', json };
}

test('buildSqlcmdItemChargeInsertSql uses table variable before FOR JSON PATH', () => {
  const sql = buildSqlcmdItemChargeInsertSql('RF_WORLD', [
    { avatorSerial: 1001, itemK: 12345, itemD: 5, itemU: 0x0fffffff },
    { avatorSerial: 1001, itemK: 67890, itemD: 0, itemU: 0x0fffffff },
  ]);

  assert.match(sql, /DECLARE @out TABLE \(nSerial INT\);/);
  assert.match(sql, /INSERT INTO \[RF_WORLD\]\.\[dbo\]\.\[tbl_ItemCharge\]/);
  assert.match(sql, /OUTPUT INSERTED\.\[nSerial\] INTO @out/);
  assert.match(sql, /SELECT nSerial FROM @out FOR JSON PATH;/);
  assert.ok(!/OUTPUT\s+INSERTED\.\[nSerial\]\s+VALUES[\s\S]*FOR JSON PATH/i.test(sql));
  assert.throws(() => buildSqlcmdItemChargeInsertSql('RF_WORLD; DROP TABLE x', [
    { avatorSerial: 1, itemK: 1, itemD: 1, itemU: 1 },
  ]));
});

test('DiscordTicketBridgeClient does not fall back to SYNAPTIX_AUTH_API_TOKEN when DISCORD_BRIDGE_TOKEN is empty', () => {
  const client = new DiscordTicketBridgeClient({
    DISCORD_BRIDGE_URL: 'http://127.0.0.1:9999',
    DISCORD_BRIDGE_TOKEN: '',
  });
  assert.equal(client.isConfigured, false);
});

test('Leaderboard float limit, malformed Cookie percent-encoding, and Armory % name do not return HTTP 500', async () => {
  const app = await startApp();
  try {
    const lbRes = await fetch(`${app.baseUrl}/public/leaderboards/level?limit=10.5`);
    assert.equal(lbRes.status, 200);

    const cookieRes = await fetch(`${app.baseUrl}/auth/me`, {
      headers: { Cookie: 'rfo_session=%E0%A4%A; bad=%ZZ' },
    });
    assert.notEqual(cookieRes.status, 500);
    assert.equal(cookieRes.status, 401);

    const armoryRes = await fetch(`${app.baseUrl}/public/armory/Test%25Name`);
    assert.notEqual(armoryRes.status, 500);
  } finally {
    await app.close();
  }
});

test('SUSPENDED account rejected by resolveAuth & login; BAN/SUSPEND revokes all active auth_sessions', async () => {
  const app = await startApp();
  try {
    const playerLogin = await login(app.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    assert.equal(playerLogin.status, 200);
    const playerRow = app.ctx.platformDb
      .prepare('SELECT id FROM platform_users WHERE username = ?')
      .get('vanguard01') as { id: string };
    const playerId = playerRow.id;

    const staffRow = app.ctx.platformDb
      .prepare(
        `SELECT u.username FROM platform_users u
         JOIN staff_role_assignments r ON r.account_id = u.id
         WHERE r.role = 'administrator' LIMIT 1`,
      )
      .get() as { username: string };
    const staffLogin = await login(app.baseUrl, staffRow.username, TEST_STAFF_PASSWORD);
    assert.equal(staffLogin.status, 200);

    // Suspend the player via admin moderation endpoint
    const suspendRes = await fetch(`${app.baseUrl}/administration/accounts/moderate`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: staffLogin.cookie,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': staffLogin.csrfToken,
        'Idempotency-Key': 'audit-suspend-test-1',
      },
      body: JSON.stringify({
        accountId: playerId,
        action: 'SUSPEND',
        reason: 'Audit suspension test',
        durationHours: 24,
        confirmationPhrase: 'CONFIRM_ACCOUNT_MODERATION',
      }),
    });
    assert.equal(suspendRes.status, 200);

    // All active auth_sessions for the suspended player must be revoked
    const activeSessions = app.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM auth_sessions WHERE account_id = ? AND revoked_at IS NULL')
      .get(playerId) as { cnt: number };
    assert.equal(activeSessions.cnt, 0);

    // Existing session cookie must be rejected by resolveAuth
    const meRes = await fetch(`${app.baseUrl}/auth/me`, {
      headers: { Cookie: playerLogin.cookie },
    });
    assert.equal(meRes.status, 401);

    // New login attempt must be rejected
    const reLogin = await login(app.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    assert.equal(reLogin.status, 403);
  } finally {
    await app.close();
  }
});

test('POST /api/v1/internal/discord-tickets/events enforces DISCORD_BRIDGE_TOKEN and updates ticket to RESOLVED/CLOSED', async () => {
  const bridgeToken = 'internal-discord-bridge-secret-2026';
  const app = await startApp({ DISCORD_BRIDGE_TOKEN: bridgeToken });
  try {
    const playerLogin = await login(app.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    assert.equal(playerLogin.status, 200);

    // Create two tickets
    const createTicket = async (subject: string) => {
      const res = await fetch(`${app.baseUrl}/account/tickets`, {
        method: 'POST',
        headers: {
          'Content-Type': 'application/json',
          Cookie: playerLogin.cookie,
          Origin: TEST_ORIGIN,
          'X-CSRF-Token': playerLogin.csrfToken,
        },
        body: JSON.stringify({
          category: 'TECHNICAL',
          priority: 'NORMAL',
          subject,
          description: 'Regression test ticket for internal discord webhook.',
        }),
      });
      assert.equal(res.status, 201);
      return ((await res.json()) as JsonEnvelope<{ id: string }>).data.id;
    };

    const ticketResolved = await createTicket('Webhook resolve test');
    const ticketClosed = await createTicket('Webhook close test');

    // 401 on bad token
    const badAuth = await fetch(`${app.baseUrl}/internal/discord-tickets/events`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Authorization: 'Bearer wrong-token',
      },
      body: JSON.stringify({ event: 'ticket_closed', ticket_id: ticketResolved }),
    });
    assert.equal(badAuth.status, 401);

    // 200 on valid token with resolution -> RESOLVED
    const resolveRes = await fetch(`${app.baseUrl}/internal/discord-tickets/events`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Authorization: `Bearer ${bridgeToken}`,
      },
      body: JSON.stringify({
        event: 'ticket_closed',
        ticket_id: ticketResolved,
        closed_by: 'GM_Nyx',
        resolution: 'Issue resolved in-game.',
        transcript_messages: 4,
      }),
    });
    assert.equal(resolveRes.status, 200);
    const resolveJson = (await resolveRes.json()) as JsonEnvelope<{ status: string }>;
    assert.equal(resolveJson.data.status, 'RESOLVED');

    // 200 on valid token without resolution -> CLOSED
    const closeRes = await fetch(`${app.baseUrl}/internal/discord-tickets/events`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Authorization: `Bearer ${bridgeToken}`,
      },
      body: JSON.stringify({
        event: 'ticket_closed',
        ticket_id: ticketClosed,
        closed_by: 'GM_Nyx',
      }),
    });
    assert.equal(closeRes.status, 200);
    const closeJson = (await closeRes.json()) as JsonEnvelope<{ status: string }>;
    assert.equal(closeJson.data.status, 'CLOSED');
  } finally {
    await app.close();
  }
});

test('Coupon multi-reward partial failure preserves coupon_redemptions when an irreversible reward was granted', async () => {
  const app = await startApp();
  try {
    const playerLogin = await login(app.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    assert.equal(playerLogin.status, 200);

    const now = new Date().toISOString();
    app.ctx.platformDb
      .prepare(
        `INSERT INTO coupons
           (id, code, title, description, reward_cash_points, reward_item_code, reward_item_quantity,
            reward_premium_days, max_redemptions, redemption_count, expires_at, active, created_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      )
      .run(
        'cmp-partial-fail',
        'PARTIALFAIL2026',
        'Partial Fail Campaign',
        'Tests preservation of coupon_redemptions on partial reward failure',
        500,
        null,
        0,
        3,
        10,
        0,
        null,
        1,
        now,
      );

    const charsRes = await fetch(`${app.baseUrl}/account/characters`, {
      headers: { Cookie: playerLogin.cookie },
    });
    assert.equal(charsRes.status, 200);
    const charsJson = (await charsRes.json()) as JsonEnvelope<Array<{ serial: number }>>;
    const charSerial = charsJson.data[0]!.serial;

    // Force adjustCashPoints to fail AFTER grantPremiumDays succeeds
    const origAdjust = app.ctx.gameGateway.adjustCashPoints.bind(app.ctx.gameGateway);
    app.ctx.gameGateway.adjustCashPoints = async () => {
      throw new Error('Simulated wallet credit failure');
    };

    try {
      const redeemRes = await fetch(`${app.baseUrl}/account/coupons/redeem`, {
        method: 'POST',
        headers: {
          'Content-Type': 'application/json',
          Cookie: playerLogin.cookie,
          Origin: TEST_ORIGIN,
          'X-CSRF-Token': playerLogin.csrfToken,
          'Idempotency-Key': 'coupon-partial-fail-key-1',
        },
        body: JSON.stringify({ code: 'PARTIALFAIL2026', characterSerial: charSerial }),
      });
      assert.ok(redeemRes.status >= 400);

      // coupon_redemptions MUST be preserved so the user cannot replay and farm premium days
      const redemptions = app.ctx.platformDb
        .prepare('SELECT COUNT(*) AS cnt FROM coupon_redemptions WHERE coupon_id = ?')
        .get('cmp-partial-fail') as { cnt: number };
      assert.equal(redemptions.cnt, 1);
    } finally {
      app.ctx.gameGateway.adjustCashPoints = origAdjust;
    }
  } finally {
    await app.close();
  }
});

test('Live mode: MUTE/UNMUTE returns 403 LIVE_WRITES_DISABLED with no fake audit log, and 2FA login + PIN reset flow works', async () => {
  const authCalls: Array<{ url: string; body: Record<string, unknown> }> = [];

  const mockAuthServer = http.createServer(async (req, res) => {
    let bodyText = '';
    for await (const chunk of req) {
      bodyText += chunk.toString('utf8');
    }
    const body = (bodyText ? JSON.parse(bodyText) : {}) as Record<string, unknown>;
    const url = req.url ?? '';
    authCalls.push({ url, body });

    if (req.method === 'POST' && url === '/api/v1/client/login') {
      if (body.account_id !== 'liveplayer1') {
        res.writeHead(401, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ code: 'auth.invalid', message: 'Invalid credentials.' }));
        return;
      }
      if (!body.totp_code) {
        res.writeHead(401, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ code: 'login.2fa_required', message: 'Two-factor code required.' }));
        return;
      }
      if (body.totp_code !== '123456') {
        res.writeHead(401, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ code: 'login.invalid_2fa', message: 'Invalid TOTP code.' }));
        return;
      }
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          account_serial: 7777,
          account_id: 'liveplayer1',
          is_staff: false,
          billing_type: 1,
          cash_balance: 1000,
          worlds: [],
        }),
      );
      return;
    }

    if (req.method === 'POST' && url === '/api/v1/client/reset-pin') {
      if (!body.totp_code) {
        res.writeHead(401, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ code: 'login.2fa_required', message: 'Two-factor code required.' }));
        return;
      }
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: true, message: 'PIN reset complete.' }));
      return;
    }

    if (req.method === 'GET' && url.startsWith('/api/v1/accounts/')) {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          ok: true,
          account_id: 'liveplayer1',
          cash_points: 1000,
          premium_until: null,
          banned: false,
        }),
      );
      return;
    }

    res.writeHead(404, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ ok: false, error: 'NOT_FOUND' }));
  });

  await new Promise<void>((resolve) => mockAuthServer.listen(0, '127.0.0.1', resolve));
  const authPort = (mockAuthServer.address() as AddressInfo).port;

  const appWriteEnabled = await startApp({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    SYNAPTIX_AUTH_API_URL: `http://127.0.0.1:${authPort}`,
    SYNAPTIX_AUTH_API_TOKEN: 'mock-auth-token',
  });
  const appReadOnly = await startApp({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'false',
    SYNAPTIX_AUTH_API_URL: `http://127.0.0.1:${authPort}`,
    SYNAPTIX_AUTH_API_TOKEN: 'mock-auth-token',
  });

  try {
    // 1. 2FA login: first without totpCode -> 401 2FA_REQUIRED
    const loginNo2fa = await login(appWriteEnabled.baseUrl, 'liveplayer1', 'LivePass#2026');
    assert.equal(loginNo2fa.status, 401);
    assert.equal(loginNo2fa.json.error?.code, '2FA_REQUIRED');

    // 2. 2FA login: with valid totpCode -> 200
    const loginWith2fa = await login(
      appWriteEnabled.baseUrl,
      'liveplayer1',
      'LivePass#2026',
      '123456',
    );
    assert.equal(loginWith2fa.status, 200);

    // 3. 2FA PIN reset: without totpCode -> 401 2FA_REQUIRED
    const pinNo2fa = await fetch(`${appWriteEnabled.baseUrl}/account/reset-pin`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: loginWith2fa.cookie,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': loginWith2fa.csrfToken,
      },
      body: JSON.stringify({ password: 'LivePass#2026' }),
    });
    assert.equal(pinNo2fa.status, 401);
    const pinNo2faJson = (await pinNo2fa.json()) as JsonEnvelope;
    assert.equal(pinNo2faJson.error?.code, '2FA_REQUIRED');

    // 4. 2FA PIN reset: with totpCode -> 200
    const pinWith2fa = await fetch(`${appWriteEnabled.baseUrl}/account/reset-pin`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: loginWith2fa.cookie,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': loginWith2fa.csrfToken,
      },
      body: JSON.stringify({ password: 'LivePass#2026', totpCode: '123456' }),
    });
    assert.equal(pinWith2fa.status, 200);

    // 5. MUTE/UNMUTE in live mode with RF_ALLOW_LIVE_WRITES=false -> 403 LIVE_WRITES_DISABLED, no fake audit log
    const roLogin = await login(appReadOnly.baseUrl, 'liveplayer1', 'LivePass#2026', '123456');
    assert.equal(roLogin.status, 200);
    const liveUserRow = appReadOnly.ctx.platformDb
      .prepare('SELECT id FROM platform_users WHERE username = ?')
      .get('liveplayer1') as { id: string };
    const liveUserId = liveUserRow.id;

    const staffRow = appReadOnly.ctx.platformDb
      .prepare(
        `SELECT u.username FROM platform_users u
         JOIN staff_role_assignments r ON r.account_id = u.id
         WHERE r.role = 'administrator' LIMIT 1`,
      )
      .get() as { username: string };
    const staffLogin = await login(appReadOnly.baseUrl, staffRow.username, TEST_STAFF_PASSWORD);
    assert.equal(staffLogin.status, 200);

    const beforeAudit = appReadOnly.ctx.platformDb
      .prepare("SELECT COUNT(*) AS cnt FROM audit_logs WHERE action IN ('ACCOUNT_MUTE', 'ACCOUNT_UNMUTE')")
      .get() as { cnt: number };

    for (const action of ['MUTE', 'UNMUTE'] as const) {
      const muteRes = await fetch(`${appReadOnly.baseUrl}/administration/accounts/moderate`, {
        method: 'POST',
        headers: {
          'Content-Type': 'application/json',
          Cookie: staffLogin.cookie,
          Origin: TEST_ORIGIN,
          'X-CSRF-Token': staffLogin.csrfToken,
          'Idempotency-Key': `audit-live-mute-${action}`,
        },
        body: JSON.stringify({
          accountId: liveUserId,
          action,
          reason: `Live write guard check ${action}`,
          durationHours: 1,
          confirmationPhrase: 'CONFIRM_ACCOUNT_MODERATION',
        }),
      });
      assert.equal(muteRes.status, 403);
      const muteJson = (await muteRes.json()) as JsonEnvelope;
      assert.equal(muteJson.error?.code, 'LIVE_WRITES_DISABLED');
    }

    const afterAudit = appReadOnly.ctx.platformDb
      .prepare("SELECT COUNT(*) AS cnt FROM audit_logs WHERE action IN ('ACCOUNT_MUTE', 'ACCOUNT_UNMUTE')")
      .get() as { cnt: number };
    assert.equal(afterAudit.cnt, beforeAudit.cnt);
  } finally {
    await appWriteEnabled.close();
    await appReadOnly.close();
    await new Promise<void>((resolve) => mockAuthServer.close(() => resolve()));
  }
});
