import assert from 'node:assert/strict';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import jwt from 'jsonwebtoken';
import { RaceCode } from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { sha256Hex } from '../database/passwordHashing.js';
import { sanitizeDiscordText } from '../game-integration/discordTicketBridgeClient.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const ZWSP = '\u200b';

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
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    DISCORD_BRIDGE_TOKEN: '',
    SYNAPTIX_AUTH_API_TOKEN: '',
    DISCORD_BRIDGE_URL: 'http://127.0.0.1:9',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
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
  cookieToken: string;
}

async function loginAs(baseUrl: string, username: string, password: string): Promise<TestSession> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string; token?: unknown }>;
  assert.equal('token' in body.data, false);
  const cookie = (res.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
  const eqIdx = cookie.indexOf('=');
  const cookieToken = eqIdx > 0 ? decodeURIComponent(cookie.slice(eqIdx + 1)) : '';
  return { cookie, csrfToken: body.data.csrfToken, cookieToken };
}

async function send(
  baseUrl: string,
  method: string,
  path: string,
  session: TestSession | null,
  body?: unknown,
  idempotencyKey?: string,
): Promise<{ status: number; json: JsonEnvelope<any>; headers: Headers }> {
  const headers: Record<string, string> = { 'Content-Type': 'application/json' };
  if (session) {
    headers['Cookie'] = session.cookie;
    if (method.toUpperCase() !== 'GET' && method.toUpperCase() !== 'HEAD') {
      headers['Origin'] = TEST_ORIGIN;
      headers['X-CSRF-Token'] = session.csrfToken;
    }
  } else if (method.toUpperCase() !== 'GET' && method.toUpperCase() !== 'HEAD') {
    headers['Origin'] = TEST_ORIGIN;
  }
  if (idempotencyKey) headers['Idempotency-Key'] = idempotencyKey;
  const res = await fetch(`${baseUrl}${path}`, {
    method,
    headers,
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  return { status: res.status, json: (await res.json()) as JsonEnvelope<any>, headers: res.headers };
}

const ticketPayload = (subject: string, description = 'Ticket body for the phase 3 tests.') => ({
  category: 'BUG_REPORT',
  subject,
  description,
  priority: 'NORMAL',
});

test('1. Public endpoints are rate limited per IP', async () => {
  const srv = await startTestServer({ RATE_LIMIT_PUBLIC_MAX: '3' });
  try {
    for (let i = 0; i < 3; i += 1) {
      const ok = await send(srv.baseUrl, 'GET', '/public/news', null);
      assert.equal(ok.status, 200);
    }
    const limited = await send(srv.baseUrl, 'GET', '/public/news', null);
    assert.equal(limited.status, 429);
    assert.equal(limited.json.error?.code, 'RATE_LIMITED');
  } finally {
    await srv.close();
  }
});

test('2. Armory lookups have their own tighter limiter', async () => {
  const srv = await startTestServer({ RATE_LIMIT_ARMORY_MAX: '2' });
  try {
    for (let i = 0; i < 2; i += 1) {
      const res = await send(srv.baseUrl, 'GET', '/public/armory/Aurelia', null);
      assert.notEqual(res.status, 429);
    }
    const limited = await send(srv.baseUrl, 'GET', '/public/armory/Aurelia', null);
    assert.equal(limited.status, 429);
    assert.equal(limited.json.error?.code, 'RATE_LIMITED');

    const news = await send(srv.baseUrl, 'GET', '/public/news', null);
    assert.equal(news.status, 200);
  } finally {
    await srv.close();
  }
});

test('3. Open ticket cap is enforced per account and lifts after closing a ticket', async () => {
  const srv = await startTestServer({ TICKET_MAX_OPEN_PER_ACCOUNT: '2' });
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    srv.ctx.platformDb.exec('DELETE FROM support_messages; DELETE FROM support_tickets;');
    const first = await send(srv.baseUrl, 'POST', '/account/tickets', token, ticketPayload('Ticket one'));
    assert.equal(first.status, 201);
    const second = await send(srv.baseUrl, 'POST', '/account/tickets', token, ticketPayload('Ticket two'));
    assert.equal(second.status, 201);

    const third = await send(srv.baseUrl, 'POST', '/account/tickets', token, ticketPayload('Ticket three'));
    assert.equal(third.status, 429);
    assert.equal(third.json.error?.code, 'TICKET_LIMIT_REACHED');

    const closed = await send(
      srv.baseUrl,
      'POST',
      `/account/tickets/${first.json.data.id}/close`,
      token,
      {},
    );
    assert.equal(closed.status, 200);

    const fourth = await send(srv.baseUrl, 'POST', '/account/tickets', token, ticketPayload('Ticket four'));
    assert.equal(fourth.status, 201);
  } finally {
    await srv.close();
  }
});

test('4. Concurrent ticket creation yields distinct ids', async () => {
  const srv = await startTestServer({ TICKET_MAX_OPEN_PER_ACCOUNT: '20' });
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const existing = (
      srv.ctx.platformDb.prepare('SELECT COUNT(*) AS cnt FROM support_tickets').get() as {
        cnt: number;
      }
    ).cnt;
    const results = await Promise.all(
      Array.from({ length: 5 }, (_, i) =>
        send(srv.baseUrl, 'POST', '/account/tickets', token, ticketPayload(`Parallel ticket ${i}`)),
      ),
    );
    assert.ok(results.every((r) => r.status === 201));
    const ids = new Set(results.map((r) => r.json.data.id as string));
    assert.equal(ids.size, 5);
    const rows = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM support_tickets')
      .get() as { cnt: number };
    assert.equal(rows.cnt, existing + 5);
  } finally {
    await srv.close();
  }
});

test('5. Discord text is sanitised before it reaches the bridge, stored text is untouched', async () => {
  assert.equal(sanitizeDiscordText('@everyone'), `@${ZWSP}everyone`);
  assert.equal(sanitizeDiscordText('@HERE'), `@${ZWSP}HERE`);
  assert.equal(sanitizeDiscordText('<@123>'), `<@${ZWSP}123>`);
  assert.equal(sanitizeDiscordText('<@!123>'), `<@!${ZWSP}123>`);
  assert.equal(sanitizeDiscordText('<@&456>'), `<@&${ZWSP}456>`);
  assert.equal(sanitizeDiscordText('<#789>'), `<#${ZWSP}789>`);
  for (const raw of ['@everyone', '@here', '<@123>', '<@!123>', '<@&456>', '<#789>']) {
    const cleaned = sanitizeDiscordText(raw);
    assert.ok(cleaned.includes(ZWSP));
    assert.ok(!/@(everyone|here)/i.test(cleaned));
    assert.ok(!/<(@[!&]?|#)\d+>/.test(cleaned));
  }
  const plain = 'Contact me at player@example.com about ticket #12 please';
  assert.equal(sanitizeDiscordText(plain), plain);

  const received: Array<{ subject?: string; message?: string }> = [];
  const bridge = http.createServer((req, res) => {
    let raw = '';
    req.on('data', (chunk) => {
      raw += String(chunk);
    });
    req.on('end', () => {
      const body = raw ? (JSON.parse(raw) as { ticket_id?: string }) : {};
      received.push(body as { subject?: string; message?: string });
      res.writeHead(201, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          ok: true,
          discord_channel_id: '157600000000000009',
          channel_name: 'web-ticket-test',
          linked_discord_user_id: null,
        }),
      );
    });
  });
  await new Promise<void>((resolve) => bridge.listen(0, '127.0.0.1', () => resolve()));
  const bridgePort = (bridge.address() as AddressInfo).port;

  const srv = await startTestServer({
    DISCORD_BRIDGE_URL: `http://127.0.0.1:${bridgePort}`,
    DISCORD_BRIDGE_TOKEN: 'bridge-test-token',
  });
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const description = 'Please help @everyone <@&1> thanks';
    const created = await send(
      srv.baseUrl,
      'POST',
      '/account/tickets',
      token,
      ticketPayload('Ping @here test', description),
    );
    assert.equal(created.status, 201);
    assert.equal(created.json.data.discordChannelId, '157600000000000009');
    assert.equal(received.length, 1);
    assert.equal(received[0]?.message, `Please help @${ZWSP}everyone <@&${ZWSP}1> thanks`);
    assert.equal(received[0]?.subject, `Ping @${ZWSP}here test`);

    const fetched = await send(srv.baseUrl, 'GET', `/account/tickets/${created.json.data.id}`, token);
    assert.equal(fetched.status, 200);
    assert.equal(fetched.json.data.ticket.description, description);

    const stored = srv.ctx.platformDb
      .prepare('SELECT discord_channel_id FROM support_tickets WHERE id = ?')
      .get(created.json.data.id) as { discord_channel_id: string | null };
    assert.equal(stored.discord_channel_id, '157600000000000009');
  } finally {
    await srv.close();
    await new Promise<void>((resolve, reject) => {
      bridge.close((err) => (err ? reject(err) : resolve()));
    });
  }
});

test('6. Tokens signed with a different algorithm are rejected', async () => {
  const srv = await startTestServer();
  try {
    const session = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const claims = jwt.decode(session.cookieToken) as { sub: string; serial: number; username: string; sid: string };
    const forged = jwt.sign(
      { sub: claims.sub, serial: claims.serial, username: claims.username, sid: claims.sid },
      TEST_JWT_SECRET,
      { algorithm: 'HS512', expiresIn: '1h' },
    );
    srv.ctx.platformDb
      .prepare('UPDATE auth_sessions SET token_hash = ? WHERE id = ?')
      .run(sha256Hex(forged), claims.sid);

    const res = await send(srv.baseUrl, 'GET', '/auth/me', {
      cookie: `${srv.ctx.env.COOKIE_NAME}=${forged}`,
      csrfToken: session.csrfToken,
      cookieToken: forged,
    });
    assert.equal(res.status, 401);
  } finally {
    await srv.close();
  }
});

test('7. Catalog search limit is clamped to 50', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);
    const res = await send(srv.baseUrl, 'GET', '/administration/catalog/items?q=a&limit=100000', admin);
    assert.equal(res.status, 200);
    assert.ok(res.json.data.length > 0);
    assert.ok(res.json.data.length <= 50);
  } finally {
    await srv.close();
  }
});

function insertRestrictedProduct(srv: TestServer, id: string, race: number): void {
  srv.ctx.platformDb
    .prepare(
      `INSERT INTO store_products (
        id, item_code, name, description, category, price_cash_points, stack_quantity,
        sprite_url, featured, race_restriction, active, product_kind, duration_days,
        cash_grant_amount, created_at
      ) VALUES (?, ?, ?, ?, 0, 100, 1, NULL, 0, ?, 1, 'ITEM', NULL, NULL, ?)`,
    )
    .run(id, `code_${id}`, `Product ${id}`, `Product ${id}`, race, new Date().toISOString());
}

test('8. Race-restricted items are only delivered to characters of the same faction', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const balance = (): number =>
      (
        srv.ctx.platformDb
          .prepare("SELECT cash_points FROM platform_users WHERE id = 'usr_vanguard01'")
          .get() as { cash_points: number }
      ).cash_points;

    insertRestrictedProduct(srv, 'race_accretia', RaceCode.ACCRETIA);
    insertRestrictedProduct(srv, 'race_cora', RaceCode.CORMALE);

    const before = balance();
    const blocked = await send(
      srv.baseUrl,
      'POST',
      '/account/store/orders',
      token,
      { productId: 'race_accretia', characterSerial: 2001, quantity: 1 },
      'race-blocked',
    );
    assert.equal(blocked.status, 400);
    assert.equal(blocked.json.error?.code, 'RACE_RESTRICTED');
    assert.equal(balance(), before);

    const allowed = await send(
      srv.baseUrl,
      'POST',
      '/account/store/orders',
      token,
      { productId: 'race_cora', characterSerial: 2001, quantity: 1 },
      'race-allowed',
    );
    assert.equal(allowed.status, 201);
    assert.equal(balance(), before - 100);
  } finally {
    await srv.close();
  }
});

test('9. Player IPs in the staff session list require accounts:moderate', async () => {
  const srv = await startTestServer();
  try {
    const developer = await loginAs(srv.baseUrl, 'dev_synaptix', TEST_STAFF_PASSWORD);
    const gm = await loginAs(srv.baseUrl, 'gm_novus', TEST_STAFF_PASSWORD);
    const hidden = await send(srv.baseUrl, 'GET', '/administration/sessions', developer);
    assert.equal(hidden.status, 200);
    assert.ok(hidden.json.data.length > 0);
    assert.ok(hidden.json.data.every((s: { clientIp: string }) => s.clientIp === 'hidden'));

    const visible = await send(srv.baseUrl, 'GET', '/administration/sessions', gm);
    assert.ok(visible.json.data.length > 0);
    assert.ok(visible.json.data.every((s: { clientIp: string }) => s.clientIp !== 'hidden'));
  } finally {
    await srv.close();
  }
});
