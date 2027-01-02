import assert from 'node:assert/strict';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import { createPlatformApp } from '../app.js';
import { openSqliteDatabase } from '../database/sqliteConnection.js';
import { createLoginFailureTracker } from '../middlewares/rateLimiter.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const MOCK_ACCOUNT_PASSWORD = 'MockPass#2026';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

type TestServer = Awaited<ReturnType<typeof startTestServer>>;

async function startTestServer(overrides: Partial<Record<string, string | undefined>> = {}) {
  const ctx = createPlatformApp({
    NODE_ENV: 'test',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: TEST_JWT_SECRET,
    DISCORD_BRIDGE_TOKEN: '',
    SYNAPTIX_AUTH_API_TOKEN: '',
    DISCORD_BRIDGE_URL: 'http://127.0.0.1:9',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    ...overrides,
  });

  const server = await new Promise<ReturnType<typeof ctx.app.listen>>((resolve) => {
    const s = ctx.app.listen(0, '127.0.0.1', () => resolve(s));
  });
  const port = (server.address() as AddressInfo).port;

  return {
    baseUrl: `http://127.0.0.1:${port}/api/v1`,
    ctx,
    close: async () => {
      await new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      });
      await ctx.close();
    },
  };
}

const TEST_ORIGIN = 'http://localhost:5173';

interface TestSession {
  cookie: string;
  csrfToken: string;
}

async function login(
  baseUrl: string,
  username: string,
  password: string,
): Promise<{ status: number; session: TestSession; json: JsonEnvelope<any> }> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  const json = (await res.json()) as JsonEnvelope<any>;
  const cookie = (res.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
  if (res.status === 200) {
    assert.equal('token' in json.data, false);
  }
  return {
    status: res.status,
    session: { cookie, csrfToken: json.data?.csrfToken ?? '' },
    json,
  };
}

async function loginAs(baseUrl: string, username: string, password: string): Promise<TestSession> {
  const res = await login(baseUrl, username, password);
  assert.equal(res.status, 200);
  return res.session;
}

async function send(
  baseUrl: string,
  method: string,
  path: string,
  session: TestSession,
  body?: unknown,
  idempotencyKey?: string,
): Promise<{ status: number; json: JsonEnvelope<any>; headers: Headers }> {
  const headers: Record<string, string> = {
    Cookie: session.cookie,
    'Content-Type': 'application/json',
  };
  if (method.toUpperCase() !== 'GET' && method.toUpperCase() !== 'HEAD') {
    headers['Origin'] = TEST_ORIGIN;
    headers['X-CSRF-Token'] = session.csrfToken;
  }
  if (idempotencyKey) headers['Idempotency-Key'] = idempotencyKey;
  const res = await fetch(`${baseUrl}${path}`, {
    method,
    headers,
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  return { status: res.status, json: (await res.json()) as JsonEnvelope<any>, headers: res.headers };
}

interface MockAccount {
  serial: number;
  isStaff: boolean;
}

async function startMockAuthServer(accounts: Map<string, MockAccount>) {
  const hits = { login: 0, passwordChange: 0 };
  const server = http.createServer((req, res) => {
    let raw = '';
    req.on('data', (chunk) => {
      raw += String(chunk);
    });
    req.on('end', () => {
      const reply = (status: number, payload: unknown): void => {
        res.writeHead(status, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify(payload));
      };

      if (req.method === 'POST' && req.url === '/api/v1/client/login') {
        hits.login += 1;
        const parsed = JSON.parse(raw || '{}') as { account_id?: string; password?: string };
        const account = accounts.get(parsed.account_id ?? '');
        if (!account || parsed.password !== MOCK_ACCOUNT_PASSWORD) {
          reply(401, { code: 'auth.invalid', message: 'Invalid credentials' });
          return;
        }
        reply(200, {
          session_token: 'mock_session_token',
          account_id: parsed.account_id,
          account_serial: account.serial,
          is_staff: account.isStaff,
          billing_type: 1,
          cash_balance: 100,
          worlds: [],
        });
        return;
      }

      if (req.method === 'POST' && req.url === '/api/v1/client/logout') {
        reply(200, { ok: true });
        return;
      }

      if (req.method === 'POST' && req.url === '/api/v1/client/change-password') {
        const parsed = JSON.parse(raw || '{}') as {
          account_id?: string;
          old_password?: string;
        };
        const account = accounts.get(parsed.account_id ?? '');
        if (!account || parsed.old_password !== MOCK_ACCOUNT_PASSWORD) {
          reply(401, { code: 'auth.invalid', message: 'Invalid credentials' });
          return;
        }
        hits.passwordChange += 1;
        reply(200, { ok: true });
        return;
      }

      if (req.method === 'POST' && /^\/api\/v1\/accounts\/\d+\/password$/.test(req.url ?? '')) {
        hits.passwordChange += 1;
        reply(200, { ok: true });
        return;
      }

      reply(404, { code: 'not.found', message: 'Not found' });
    });
  });

  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', () => resolve()));
  const port = (server.address() as AddressInfo).port;
  return {
    hits,
    url: `http://127.0.0.1:${port}`,
    close: () =>
      new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      }),
  };
}

async function startLiveServer(
  mockUrl: string,
  overrides: Partial<Record<string, string | undefined>> = {},
) {
  return startTestServer({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    SYNAPTIX_AUTH_API_URL: mockUrl,
    SYNAPTIX_AUTH_API_TOKEN: 'test-token',
    ...overrides,
  });
}

test('1. Sandbox password change requires the current password and revokes other sessions', async () => {
  const srv = await startTestServer();
  try {
    const otherSession = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const currentSession = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const newPassword = 'NewPass#2026x';

    const missing = await send(srv.baseUrl, 'POST', '/account/password', currentSession, {
      newPassword,
    });
    assert.equal(missing.status, 400);

    const wrong = await send(srv.baseUrl, 'POST', '/account/password', currentSession, {
      currentPassword: 'WrongPassword#1',
      newPassword,
    });
    assert.equal(wrong.status, 401);
    assert.equal(wrong.json.error?.code, 'INVALID_PASSWORD');

    const ok = await send(srv.baseUrl, 'POST', '/account/password', currentSession, {
      currentPassword: TEST_PLAYER_PASSWORD,
      newPassword,
    });
    assert.equal(ok.status, 200);
    assert.equal(ok.json.data.updated, true);
    assert.ok(ok.json.data.revokedSessions >= 1);

    const revoked = await send(srv.baseUrl, 'GET', '/auth/me', otherSession);
    assert.equal(revoked.status, 401);
    const stillValid = await send(srv.baseUrl, 'GET', '/auth/me', currentSession);
    assert.equal(stillValid.status, 200);

    const oldLogin = await login(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    assert.equal(oldLogin.status, 401);
    const newLogin = await login(srv.baseUrl, 'vanguard01', newPassword);
    assert.equal(newLogin.status, 200);
  } finally {
    await srv.close();
  }
});

test('2. Live-mode password change verifies the current password against the AuthServer first', async () => {
  const mock = await startMockAuthServer(new Map([['livepl', { serial: 1500, isStaff: false }]]));
  const srv = await startLiveServer(mock.url);
  try {
    const session = await loginAs(srv.baseUrl, 'livepl', MOCK_ACCOUNT_PASSWORD);
    const newPassword = 'NewLive#2026x';

    const wrong = await send(srv.baseUrl, 'POST', '/account/password', session, {
      currentPassword: 'WrongPassword#1',
      newPassword,
    });
    assert.equal(wrong.status, 401);
    assert.equal(wrong.json.error?.code, 'INVALID_PASSWORD');
    assert.equal(mock.hits.passwordChange, 0);

    const ok = await send(srv.baseUrl, 'POST', '/account/password', session, {
      currentPassword: MOCK_ACCOUNT_PASSWORD,
      newPassword,
    });
    assert.equal(ok.status, 200);
    assert.equal(mock.hits.passwordChange, 1);
  } finally {
    await srv.close();
    await mock.close();
  }
});

test('3. Synaptix SSO staff roles are mapped from is_staff, bootstrap list and assigned_by', async () => {
  const accounts = new Map<string, MockAccount>([
    ['ssoplayer', { serial: 2_000_000_001, isStaff: false }],
    ['ssostaff', { serial: 2_000_000_002, isStaff: true }],
    ['ssoboss', { serial: 2_000_000_003, isStaff: true }],
    ['ssohuman', { serial: 2_000_000_004, isStaff: true }],
  ]);
  const mock = await startMockAuthServer(accounts);
  const srv = await startLiveServer(mock.url, { STAFF_BOOTSTRAP_ADMIN_USERNAMES: ' SSOBoss ' });
  try {
    const roleOf = async (username: string): Promise<string | null> => {
      const res = await login(srv.baseUrl, username, MOCK_ACCOUNT_PASSWORD);
      assert.equal(res.status, 200);
      return res.json.data.staffRole;
    };

    assert.equal(await roleOf('ssoplayer'), null);
    assert.equal(await roleOf('ssostaff'), 'customer_support');
    assert.equal(await roleOf('ssoboss'), 'administrator');

    accounts.set('ssostaff', { serial: 2_000_000_002, isStaff: false });
    assert.equal(await roleOf('ssostaff'), null);
    const removed = srv.ctx.platformDb
      .prepare(
        `SELECT COUNT(*) AS cnt FROM staff_role_assignments r
         JOIN platform_users u ON u.id = r.account_id WHERE u.username = 'ssostaff'`,
      )
      .get() as { cnt: number };
    assert.equal(removed.cnt, 0);

    assert.equal(await roleOf('ssohuman'), 'customer_support');
    srv.ctx.platformDb
      .prepare(
        `UPDATE staff_role_assignments SET role = 'game_master', assigned_by = 'admin_synaptix'
         WHERE account_id = (SELECT id FROM platform_users WHERE username = 'ssohuman')`,
      )
      .run();
    accounts.set('ssohuman', { serial: 2_000_000_004, isStaff: false });
    assert.equal(await roleOf('ssohuman'), 'game_master');
  } finally {
    await srv.close();
    await mock.close();
  }
});

test('4. Unhandled errors never leak internal text and unsafe request ids are not echoed', async () => {
  const srv = await startTestServer();
  try {
    const session = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const gateway = srv.ctx.gameGateway as unknown as Record<string, unknown>;
    gateway['getCharactersByAccount'] = async () => {
      throw new Error('LEAK C:\\secret\\path');
    };
    try {
      const res = await fetch(`${srv.baseUrl}/account/characters`, {
        headers: { Cookie: session.cookie },
      });
      assert.equal(res.status, 500);
      const raw = await res.text();
      const json = JSON.parse(raw) as JsonEnvelope<null>;
      assert.equal(json.error?.code, 'INTERNAL_ERROR');
      assert.equal(json.error?.message, 'Internal server error.');
      assert.ok(!raw.includes('LEAK'));
    } finally {
      delete gateway['getCharactersByAccount'];
    }

    const bad = await fetch(`${srv.baseUrl}/public/server-status`, {
      headers: { 'x-request-id': 'bad id with spaces' },
    });
    assert.notEqual(bad.headers.get('x-request-id'), 'bad id with spaces');
    assert.ok(bad.headers.get('x-request-id'));

    const good = await fetch(`${srv.baseUrl}/public/server-status`, {
      headers: { 'x-request-id': 'trace-123.abc_DEF' },
    });
    assert.equal(good.headers.get('x-request-id'), 'trace-123.abc_DEF');
  } finally {
    await srv.close();
  }
});

test('5. Login cooldown is keyed on username and IP', () => {
  const tracker = createLoginFailureTracker();
  for (let i = 0; i < 5; i += 1) {
    tracker.recordFailure('victim', '203.0.113.1');
  }
  assert.equal(tracker.checkCooldown('victim', '203.0.113.1').blocked, true);
  assert.equal(tracker.checkCooldown('VICTIM', '203.0.113.1').blocked, true);
  assert.equal(tracker.checkCooldown('victim', '203.0.113.2').blocked, false);
});

test('6. TRUST_PROXY configures Express trust proxy', async () => {
  const trusted = await startTestServer({ TRUST_PROXY: '1' });
  try {
    assert.equal(trusted.ctx.app.get('trust proxy'), 1);
  } finally {
    await trusted.close();
  }

  const untrusted = await startTestServer({ TRUST_PROXY: '' });
  try {
    assert.ok(!untrusted.ctx.app.get('trust proxy'));
  } finally {
    await untrusted.close();
  }
});

test('7. Staff role changes are rank-checked', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);
    const reason = 'Phase 2 role change test';

    const self = await send(srv.baseUrl, 'PATCH', '/administration/staff/usr_admin_synaptix/role', admin, {
      role: 'game_master',
      reason,
    });
    assert.equal(self.status, 400);
    assert.equal(self.json.error?.code, 'SELF_ROLE_CHANGE');

    srv.ctx.platformDb
      .prepare("UPDATE staff_role_assignments SET role = 'administrator' WHERE account_id = 'usr_dev_synaptix'")
      .run();
    const peer = await send(srv.baseUrl, 'PATCH', '/administration/staff/usr_dev_synaptix/role', admin, {
      role: 'game_master',
      reason,
    });
    assert.equal(peer.status, 403);
    assert.equal(peer.json.error?.code, 'FORBIDDEN');

    const grant = await send(srv.baseUrl, 'PATCH', '/administration/staff/usr_vanguard01/role', admin, {
      role: 'game_master',
      reason,
    });
    assert.equal(grant.status, 200);
    assert.equal(grant.json.data.role, 'game_master');

    const audit = srv.ctx.platformDb
      .prepare(
        "SELECT metadata_json FROM audit_logs WHERE action = 'STAFF_ROLE_UPDATE' AND target_id = 'usr_vanguard01'",
      )
      .get() as { metadata_json: string };
    const metadata = JSON.parse(audit.metadata_json) as { previousRole: string | null };
    assert.equal(metadata.previousRole, null);
  } finally {
    await srv.close();
  }
});

test('8. Moderation respects rank, self-protection and mute restrictions', async () => {
  const srv = await startTestServer();
  try {
    const gm = await loginAs(srv.baseUrl, 'gm_novus', TEST_STAFF_PASSWORD);
    const moderate = (accountId: string, action: string, key: string) =>
      send(
        srv.baseUrl,
        'POST',
        '/administration/accounts/moderate',
        gm,
        {
          accountId,
          action,
          durationHours: 24,
          reason: 'Phase 2 moderation test',
          confirmationPhrase: 'CONFIRM_ACCOUNT_MODERATION',
        },
        key,
      );

    const banAdmin = await moderate('usr_admin_synaptix', 'BAN', 'mod-admin');
    assert.equal(banAdmin.status, 403);
    assert.equal(banAdmin.json.error?.code, 'FORBIDDEN');

    const self = await moderate('usr_gm_novus', 'BAN', 'mod-self');
    assert.equal(self.status, 400);
    assert.equal(self.json.error?.code, 'SELF_MODERATION');

    const statusOf = (): string =>
      (
        srv.ctx.platformDb
          .prepare('SELECT account_status FROM platform_users WHERE id = ?')
          .get('usr_vanguard01') as { account_status: string }
      ).account_status;

    srv.ctx.platformDb
      .prepare("UPDATE platform_users SET account_status = 'BANNED' WHERE id = 'usr_vanguard01'")
      .run();
    const muteBanned = await moderate('usr_vanguard01', 'MUTE', 'mod-mute-banned');
    assert.equal(muteBanned.status, 409);
    assert.equal(muteBanned.json.error?.code, 'ACCOUNT_RESTRICTED');
    assert.equal(statusOf(), 'BANNED');

    srv.ctx.platformDb
      .prepare("UPDATE platform_users SET account_status = 'ACTIVE' WHERE id = 'usr_vanguard01'")
      .run();
    const muteActive = await moderate('usr_vanguard01', 'MUTE', 'mod-mute-active');
    assert.equal(muteActive.status, 200);
    assert.equal(muteActive.json.data.accountStatus, 'ACTIVE');
    assert.equal(statusOf(), 'ACTIVE');
  } finally {
    await srv.close();
  }
});

test('9. Broadcast and firewall require server maintenance clearance and sane CIDR ranges', async () => {
  const srv = await startTestServer();
  try {
    const gm = await loginAs(srv.baseUrl, 'gm_novus', TEST_STAFF_PASSWORD);
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);

    const gmBlock = await send(srv.baseUrl, 'POST', '/administration/firewall/blocks', gm, {
      ipCidr: '203.0.113.9',
    });
    assert.equal(gmBlock.status, 403);
    const gmAnnounce = await send(srv.baseUrl, 'POST', '/administration/worlds/0/announce', gm, {
      message: '[GM] Not allowed',
    });
    assert.equal(gmAnnounce.status, 403);

    for (const cidr of ['0.0.0.0/0', '10.0.0.0/7']) {
      const broad = await send(srv.baseUrl, 'POST', '/administration/firewall/blocks', admin, {
        ipCidr: cidr,
      });
      assert.equal(broad.status, 400);
      assert.equal(broad.json.error?.code, 'CIDR_TOO_BROAD');
    }

    const ok = await send(srv.baseUrl, 'POST', '/administration/firewall/blocks', admin, {
      ipCidr: '203.0.113.0/24',
    });
    assert.equal(ok.status, 201);
  } finally {
    await srv.close();
  }
});

test('10. SQLite connections set a busy timeout', () => {
  const db = openSqliteDatabase(':memory:');
  try {
    const row = db.prepare('PRAGMA busy_timeout').get() as Record<string, number>;
    assert.equal(Object.values(row)[0], 5000);
  } finally {
    db.close();
  }
});
