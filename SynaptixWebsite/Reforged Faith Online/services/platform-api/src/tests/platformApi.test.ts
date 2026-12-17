import assert from 'node:assert/strict';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import { RaceCode, TalicType } from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import {
  decodeBaseShape,
  decodeTalicBitmask,
  encodeTalicBitmask,
  ItemCodeDecoder,
  packBaseEquipCatalogId,
  packItemChargeKey,
  unpackEmbellKeyToCatalogId,
  unpackInvenKeyToCatalogId,
} from '../game-integration/itemCodeDecoder.js';
import {
  LiveWritesDisabledError,
  MssqlAoP415GameDriver,
} from '../game-integration/mssqlGameDriver.js';
import { ServerDisplayReader } from '../game-integration/serverDisplayReader.js';
import {
  SynaptixAuthClient,
  SynaptixAuthError,
} from '../game-integration/synaptixAuthClient.js';
import { loadEnvironment } from '../configuration/environment.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

async function startTestServer() {
  const ctx = createPlatformApp({
    NODE_ENV: 'test',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    DISCORD_BRIDGE_TOKEN: '',
    SYNAPTIX_AUTH_API_TOKEN: '',
    DISCORD_BRIDGE_URL: 'http://127.0.0.1:9',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    JWT_SECRET: TEST_JWT_SECRET,
  });

  const server = await new Promise<ReturnType<typeof ctx.app.listen>>((resolve) => {
    const s = ctx.app.listen(0, '127.0.0.1', () => resolve(s));
  });
  const port = (server.address() as AddressInfo).port;
  const baseUrl = `http://127.0.0.1:${port}/api/v1`;

  return {
    baseUrl,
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

interface AuthSessionCookies {
  cookie: string;
  cookieToken: string;
  csrfToken: string;
  headers: () => Record<string, string>;
  mutatingHeaders: (extra?: Record<string, string>) => Record<string, string>;
}

async function loginAs(
  baseUrl: string,
  username: string,
  password: string,
): Promise<AuthSessionCookies> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string; token?: unknown }>;
  assert.equal(body.success, true);
  assert.equal('token' in body.data, false);
  assert.ok(typeof body.data.csrfToken === 'string' && body.data.csrfToken.length >= 16);
  const setCookie = res.headers.get('set-cookie') ?? '';
  const cookie = setCookie.split(';')[0] ?? '';
  const eqIdx = cookie.indexOf('=');
  const cookieToken = eqIdx > 0 ? decodeURIComponent(cookie.slice(eqIdx + 1)) : '';
  const csrfToken = body.data.csrfToken;
  return {
    cookie,
    cookieToken,
    csrfToken,
    headers: () => ({ Cookie: cookie }),
    mutatingHeaders: (extra = {}) => ({
      Cookie: cookie,
      Origin: TEST_ORIGIN,
      'X-CSRF-Token': csrfToken,
      ...extra,
    }),
  };
}

test('ItemCodeDecoder decodes Talic bitmask accurately', () => {
  const empty = decodeTalicBitmask(0x0fffffff);
  assert.equal(empty.upgradeSlots, 0);
  assert.deepEqual(empty.talics, []);

  const encoded = encodeTalicBitmask(7, Array(7).fill(TalicType.KEEN));
  const decoded = decodeTalicBitmask(encoded);
  assert.equal(decoded.upgradeSlots, 7);
  assert.equal(decoded.talics.length, 7);
  assert.ok(decoded.talics.every((t) => t === TalicType.KEEN));
});

test('MssqlAoP415GameDriver enforces RF_ALLOW_LIVE_WRITES=false lock', async () => {
  const env = loadEnvironment({
    RF_GAME_DRIVER: 'mssql',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: TEST_JWT_SECRET,
  });
  const driver = new MssqlAoP415GameDriver(
    env,
    new ItemCodeDecoder(env.CATALOG_DIR),
    new ServerDisplayReader(env.SERVER_DISPLAY_INI_PATH),
  );
  assert.equal(driver.isReadOnly(), true);

  await assert.rejects(
    () => driver.adjustCashPoints(1001, 500),
    (err: unknown) => err instanceof LiveWritesDisabledError,
  );
  await assert.rejects(
    () =>
      driver.distributeItem({
        characterSerial: 2001,
        itemCode: 'ipcs01',
        quantity: 1,
        upgradeSlots: 0,
        talics: [],
      }),
    (err: unknown) => err instanceof LiveWritesDisabledError,
  );
});

test('Auth register, login, /me, and /refresh work strictly via HttpOnly cookie + CSRF token (no raw token in JSON)', async () => {
  const srv = await startTestServer();
  try {
    const regRes = await fetch(`${srv.baseUrl}/auth/register`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({
        username: 'newpilot01',
        email: 'newpilot01@reforgedfaith.online',
        password: 'NewPilot#2026',
      }),
    });
    assert.equal(regRes.status, 201);
    const regJson = (await regRes.json()) as JsonEnvelope<{
      username: string;
      csrfToken: string;
      token?: unknown;
    }>;
    assert.equal(regJson.data.username, 'newpilot01');
    assert.equal('token' in regJson.data, false);
    assert.ok(regJson.data.csrfToken.length >= 16);

    const session = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    assert.ok(session.cookie.includes('rfo_session='));

    // Authorization: Bearer must be rejected for user sessions (HIGH-01)
    const bearerRes = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: { Authorization: `Bearer ${session.cookieToken}` },
    });
    assert.equal(bearerRes.status, 401);

    const meRes = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: session.headers(),
    });
    assert.equal(meRes.status, 200);
    const meJson = (await meRes.json()) as JsonEnvelope<{
      overview: { username: string; cashPoints: number; characterCount: number };
    }>;
    assert.equal(meJson.data.overview.username, 'vanguard01');
    assert.equal(meJson.data.overview.cashPoints, 12500);
    assert.equal(meJson.data.overview.characterCount, 5);

    const refreshRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: session.mutatingHeaders(),
    });
    assert.equal(refreshRes.status, 200);
    const refreshJson = (await refreshRes.json()) as JsonEnvelope<{
      csrfToken: string;
      token?: unknown;
    }>;
    assert.equal('token' in refreshJson.data, false);
    assert.ok(refreshJson.data.csrfToken.length >= 16);
    assert.notEqual(refreshJson.data.csrfToken, session.csrfToken);
  } finally {
    await srv.close();
  }
});

test('Game CP returns all 5 archetypes, decoded equipment, inventory, and Account Trunk', async () => {
  const srv = await startTestServer();
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');

    const listRes = await fetch(`${srv.baseUrl}/account/characters`, {
      headers: player.headers(),
    });
    assert.equal(listRes.status, 200);
    const listJson = (await listRes.json()) as JsonEnvelope<
      Array<{ serial: number; name: string; race: RaceCode }>
    >;
    assert.equal(listJson.data.length, 5);

    const races = new Set(listJson.data.map((c) => c.race));
    assert.deepEqual(
      races,
      new Set([
        RaceCode.BELMALE,
        RaceCode.BELFEMALE,
        RaceCode.CORMALE,
        RaceCode.CORFEMALE,
        RaceCode.ACCRETIA,
      ]),
    );

    const aureliaRes = await fetch(`${srv.baseUrl}/account/characters/2001`, {
      headers: player.headers(),
    });
    assert.equal(aureliaRes.status, 200);
    const aureliaJson = (await aureliaRes.json()) as JsonEnvelope<{
      name: string;
      equipped: Array<{ slotName: string; upgradeSlots: number; talics: TalicType[] }>;
      inventory: Array<{ bagIndex: number; itemCode: string }>;
      trunk: Array<{ trunkIndex: number; itemCode: string }>;
    }>;

    assert.equal(aureliaJson.data.name, 'Aurelia');
    assert.ok(aureliaJson.data.equipped.length >= 8);
    const weapon = aureliaJson.data.equipped.find((s) => s.slotName === 'Weapon');
    assert.ok(weapon);
    assert.equal(weapon.upgradeSlots, 7);
    assert.equal(aureliaJson.data.inventory.length, 5);
    assert.equal(aureliaJson.data.trunk.length, 5);
  } finally {
    await srv.close();
  }
});

test('Coupon redemption succeeds once and blocks duplicate with 409', async () => {
  const srv = await startTestServer();
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');

    const firstRes = await fetch(`${srv.baseUrl}/account/coupons/redeem`, {
      method: 'POST',
      headers: player.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'redeem-welcome-1',
      }),
      body: JSON.stringify({ code: 'ETHER-WELCOME-2026', characterSerial: 2001 }),
    });
    assert.equal(firstRes.status, 200);

    const dupRes = await fetch(`${srv.baseUrl}/account/coupons/redeem`, {
      method: 'POST',
      headers: player.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'redeem-welcome-2',
      }),
      body: JSON.stringify({ code: 'ETHER-WELCOME-2026', characterSerial: 2002 }),
    });
    assert.equal(dupRes.status, 409);
    const dupJson = (await dupRes.json()) as JsonEnvelope<null>;
    assert.equal(dupJson.error?.code, 'COUPON_ALREADY_REDEEMED');
  } finally {
    await srv.close();
  }
});

test('Admin item distribution enforces Idempotency-Key and RBAC 403', async () => {
  const srv = await startTestServer();
  try {
    const support = await loginAs(srv.baseUrl, 'support_desk', 'StaffEther#2026');
    const editor = await loginAs(srv.baseUrl, 'editor_ether', 'StaffEther#2026');
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');

    // customer_support blocked from currency adjust (403)
    const supportCurrencyRes = await fetch(`${srv.baseUrl}/administration/accounts/currency`, {
      method: 'POST',
      headers: support.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'key-support-1',
      }),
      body: JSON.stringify({
        accountId: 'usr_vanguard01',
        currencyType: 'CASH_POINTS',
        delta: 100,
        reason: 'Unauthorized test',
        confirmationPhrase: 'CONFIRM_CURRENCY_ADJUST',
      }),
    });
    assert.equal(supportCurrencyRes.status, 403);

    // content_manager blocked from item distribution (403)
    const editorItemRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: editor.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'key-editor-1',
      }),
      body: JSON.stringify({
        characterSerial: 2001,
        itemCode: 'tlkeen01',
        quantity: 5,
        reason: 'Unauthorized item test',
        confirmationPhrase: 'CONFIRM_ITEM_DISTRIBUTE',
      }),
    });
    assert.equal(editorItemRes.status, 403);

    // Missing Idempotency-Key returns 400
    const missingKeyRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
      }),
      body: JSON.stringify({
        characterSerial: 2001,
        itemCode: 'tlkeen01',
        quantity: 5,
        reason: 'Legitimate admin grant',
        confirmationPhrase: 'CONFIRM_ITEM_DISTRIBUTE',
      }),
    });
    assert.equal(missingKeyRes.status, 400);

    // Valid idempotent item distribution
    const payload = {
      characterSerial: 2001,
      itemCode: 'tlkeen01',
      quantity: 5,
      upgradeSlots: 0,
      talics: [],
      reason: 'Legitimate admin grant',
      confirmationPhrase: 'CONFIRM_ITEM_DISTRIBUTE',
    };
    const grantRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'admin-grant-2001-1',
      }),
      body: JSON.stringify(payload),
    });
    assert.equal(grantRes.status, 201);
    const grantJson = (await grantRes.json()) as JsonEnvelope<{
      distributionId: string;
      auditId: string;
    }>;
    assert.ok(grantJson.data.distributionId);

    // Replay with same key returns cached response
    const replayRes = await fetch(`${srv.baseUrl}/administration/characters/items`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'admin-grant-2001-1',
      }),
      body: JSON.stringify(payload),
    });
    assert.equal(replayRes.status, 201);
    assert.equal(replayRes.headers.get('x-idempotent-replay'), 'true');
  } finally {
    await srv.close();
  }
});

test('RF_WORLD bit-packing helpers and decodeBaseShape work accurately', () => {
  assert.equal(packBaseEquipCatalogId(6, 0x0123), 0x060123);
  assert.equal(packBaseEquipCatalogId(0, -1), -1);
  assert.equal(packBaseEquipCatalogId(0, 0xffff), -1);

  assert.equal(unpackEmbellKeyToCatalogId((0x0123 << 16) | (0x08 << 8)), 0x080123);
  assert.equal(unpackEmbellKeyToCatalogId(-1), -1);

  assert.equal(unpackInvenKeyToCatalogId((0x0042 << 16) | (0x14 << 8)), 0x140042);
  assert.equal(unpackInvenKeyToCatalogId(-1), -1);

  assert.equal(packItemChargeKey(0x06, 0x0015), (0x0015 << 16) | (0x06 << 8));

  const appearance = decodeBaseShape(0x00341204);
  assert.deepEqual(appearance, {
    upperIndex: 4,
    lowerIndex: 0,
    glovesIndex: 2,
    shoesIndex: 1,
    hairIndex: 4,
    faceIndex: 3,
  });

  const clamped = decodeBaseShape(0x00999999);
  assert.deepEqual(clamped, {
    upperIndex: 4,
    lowerIndex: 4,
    glovesIndex: 4,
    shoesIndex: 4,
    hairIndex: 4,
    faceIndex: 4,
  });
});

test('SynaptixAuthClient cleans up Lobby session on login and handles 409', async () => {
  const calls: Array<{ url: string; method: string; auth: string | null }> = [];
  const mockFetch = (async (input: string | URL | Request, init?: RequestInit) => {
    const url = String(input);
    const method = init?.method ?? 'GET';
    const headers = new Headers(init?.headers);
    calls.push({ url, method, auth: headers.get('Authorization') });

    if (url.endsWith('/api/v1/client/login')) {
      return new Response(
        JSON.stringify({
          session_token: 'sess_tok_abc',
          account_id: 'pilot01',
          account_serial: 1005,
          is_staff: false,
          billing_type: 1,
          cash_balance: 500,
          worlds: [],
        }),
        { status: 200, headers: { 'Content-Type': 'application/json' } },
      );
    }
    if (url.endsWith('/api/v1/client/logout')) {
      return new Response(JSON.stringify({ ok: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (url.endsWith('/api/v1/overview')) {
      return new Response(
        JSON.stringify({
          uptime_secs: 100,
          external_login_open: true,
          maintenance_mode: false,
          total_sessions: 1,
          lobby_sessions: 0,
          handover_sessions: 0,
          in_world_sessions: 1,
          connected_worlds: 1,
          total_worlds: 1,
          race_counts: { bellato: 1, cora: 0, accretia: 0 },
          login_attempts_total: 1,
        }),
        { status: 200, headers: { 'Content-Type': 'application/json' } },
      );
    }
    return new Response(JSON.stringify({ code: 'not.found', message: 'Not found' }), {
      status: 404,
      headers: { 'Content-Type': 'application/json' },
    });
  }) as typeof fetch;

  const client = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: 'test-admin-token',
    },
    mockFetch,
  );

  const loginRes = await client.clientLogin('pilot01', 'Pass1234!', '127.0.0.1');
  assert.equal(loginRes.account_serial, 1005);
  assert.equal(calls.length, 2);
  assert.ok(calls[0]!.url.endsWith('/api/v1/client/login'));
  assert.ok(calls[1]!.url.endsWith('/api/v1/client/logout'));
  assert.equal(calls[1]!.auth, 'Bearer sess_tok_abc');

  const overview = await client.getOverview();
  assert.equal(overview.in_world_sessions, 1);
  assert.equal(calls[2]!.auth, 'Bearer test-admin-token');

  const conflictClient = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: 'test-admin-token',
    },
    (async () =>
      new Response(
        JSON.stringify({ code: 'login.alreadyIn', message: 'Already signed in' }),
        { status: 409, headers: { 'Content-Type': 'application/json' } },
      )) as typeof fetch,
  );

  await assert.rejects(
    () => conflictClient.clientLogin('pilot01', 'Pass1234!'),
    (err: unknown) => err instanceof SynaptixAuthError && err.status === 409,
  );
});

test('Wave 2 AuthServer Sync: Fireguard PIN reset, Population History, GM Notice & IP Blocklist', async () => {
  const srv = await startTestServer();
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    const support = await loginAs(srv.baseUrl, 'support_desk', 'StaffEther#2026');
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');

    // 1. Self-Service Fireguard PIN Reset (UILock)
    const badPinRes = await fetch(`${srv.baseUrl}/account/reset-pin`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ password: 'WrongPassword!123' }),
    });
    assert.equal(badPinRes.status, 401);
    const badPinJson = (await badPinRes.json()) as JsonEnvelope<null>;
    assert.equal(badPinJson.error?.code, 'INVALID_PASSWORD');

    const okPinRes = await fetch(`${srv.baseUrl}/account/reset-pin`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ password: 'EtherFaith#2026' }),
    });
    assert.equal(okPinRes.status, 200);
    const okPinJson = (await okPinRes.json()) as JsonEnvelope<{
      reset: boolean;
      accountSerial: number;
    }>;
    assert.equal(okPinJson.data.reset, true);
    assert.ok(okPinJson.data.accountSerial > 0);

    // 2. Public Population History (48/24 snapshots)
    const popRes = await fetch(`${srv.baseUrl}/public/population-history?limit=24`);
    assert.equal(popRes.status, 200);
    const popJson = (await popRes.json()) as JsonEnvelope<
      Array<{
        id: number;
        recordedAt: string;
        worldName: string;
        avgUsers: number;
        maxUsers: number;
        bellato: number;
        cora: number;
        accretia: number;
      }>
    >;
    assert.equal(popJson.data.length, 24);
    assert.ok(Date.parse(popJson.data[0]!.recordedAt) <= Date.parse(popJson.data[23]!.recordedAt));
    assert.equal(popJson.data[0]!.worldName, 'RF NOVUS');

    // 3. Staff In-Game GM Notice Broadcast (RBAC + audit)
    const forbiddenAnnounce = await fetch(`${srv.baseUrl}/administration/worlds/0/announce`, {
      method: 'POST',
      headers: support.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ message: '[GM] Unauthorized test' }),
    });
    assert.equal(forbiddenAnnounce.status, 403);

    const okAnnounce = await fetch(`${srv.baseUrl}/administration/worlds/0/announce`, {
      method: 'POST',
      headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ message: '[GM] Crag Mine Chip War begins in 10 minutes!' }),
    });
    assert.equal(okAnnounce.status, 200);
    const okAnnounceJson = (await okAnnounce.json()) as JsonEnvelope<{
      worldCode: number;
      sentTo: number;
      auditId: string;
    }>;
    assert.equal(okAnnounceJson.data.worldCode, 0);
    assert.ok(okAnnounceJson.data.sentTo >= 0);
    assert.ok(okAnnounceJson.data.auditId.startsWith('aud_'));

    // 4. Persistent IP Blocklist (loopback protection + CRUD + RBAC)
    const loopbackBlock = await fetch(`${srv.baseUrl}/administration/firewall/blocks`, {
      method: 'POST',
      headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ ipCidr: '127.0.0.1', reason: 'Self-lockout test' }),
    });
    assert.equal(loopbackBlock.status, 400);
    const loopbackJson = (await loopbackBlock.json()) as JsonEnvelope<null>;
    assert.equal(loopbackJson.error?.code, 'LOOPBACK_PROTECTED');

    const createBlock = await fetch(`${srv.baseUrl}/administration/firewall/blocks`, {
      method: 'POST',
      headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        ipCidr: '203.0.113.42',
        reason: 'Automated credential stuffing',
        expiresHours: 48,
      }),
    });
    assert.equal(createBlock.status, 201);
    const createBlockJson = (await createBlock.json()) as JsonEnvelope<{
      ipCidr: string;
      reason: string;
      expiresAt: string | null;
    }>;
    assert.equal(createBlockJson.data.ipCidr, '203.0.113.42/32');
    assert.ok(createBlockJson.data.expiresAt);

    const listBlocks = await fetch(`${srv.baseUrl}/administration/firewall/blocks`, {
      headers: admin.headers(),
    });
    assert.equal(listBlocks.status, 200);
    const listBlocksJson = (await listBlocks.json()) as JsonEnvelope<Array<{ ipCidr: string }>>;
    assert.equal(listBlocksJson.data.length, 1);
    assert.equal(listBlocksJson.data[0]!.ipCidr, '203.0.113.42/32');

    const deleteBlock = await fetch(
      `${srv.baseUrl}/administration/firewall/blocks?ip_cidr=${encodeURIComponent('203.0.113.42/32')}`,
      {
        method: 'DELETE',
        headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
        body: JSON.stringify({ ipCidr: '203.0.113.42/32' }),
      },
    );
    assert.equal(deleteBlock.status, 200);
    const deleteBlockJson = (await deleteBlock.json()) as JsonEnvelope<{ removed: boolean }>;
    assert.equal(deleteBlockJson.data.removed, true);

    const verifyAudit = await fetch(`${srv.baseUrl}/administration/audit-logs/verify`, {
      headers: admin.headers(),
    });
    assert.equal(verifyAudit.status, 200);
    const verifyAuditJson = (await verifyAudit.json()) as JsonEnvelope<{ valid: boolean }>;
    assert.equal(verifyAuditJson.data.valid, true);
  } finally {
    await srv.close();
  }
});

test('SynaptixAuthClient Wave 2 methods invoke exact AuthServer endpoints', async () => {
  const recorded: Array<{ url: string; method: string; body: string | null }> = [];
  const mockFetch = (async (input: string | URL | Request, init?: RequestInit) => {
    const url = String(input);
    const method = init?.method ?? 'GET';
    const body = typeof init?.body === 'string' ? init.body : null;
    recorded.push({ url, method, body });

    if (url.endsWith('/api/v1/client/reset-pin')) {
      return new Response(JSON.stringify({ ok: true, serial: 77 }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (url.includes('/api/v1/history/population')) {
      return new Response(
        JSON.stringify([
          {
            id: 1,
            recorded_at: '2026-11-28T00:00:00Z',
            world_name: 'RF NOVUS',
            avg_users: 12,
            max_users: 15,
            bellato: 4,
            cora: 5,
            accretia: 3,
          },
        ]),
        { status: 200, headers: { 'Content-Type': 'application/json' } },
      );
    }
    if (url.endsWith('/api/v1/worlds/0/announce')) {
      return new Response(JSON.stringify({ sent_to: 12 }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (url.endsWith('/api/v1/accounts/77/ban')) {
      return new Response(JSON.stringify({ ok: true, kicked: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (url.includes('/api/v1/firewall/db-blocks') && method === 'GET') {
      return new Response(JSON.stringify([]), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    if (url.includes('/api/v1/firewall/db-blocks') && method === 'POST') {
      return new Response(
        JSON.stringify({
          id: 5,
          ip_cidr: '198.51.100.8/32',
          reason: 'Botnet',
          expires_at: null,
          created_at: '2026-11-28T00:00:00Z',
        }),
        { status: 200, headers: { 'Content-Type': 'application/json' } },
      );
    }
    if (url.includes('/api/v1/firewall/db-blocks') && method === 'DELETE') {
      return new Response(JSON.stringify({ ok: true, removed: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }

    return new Response(JSON.stringify({ code: 'not.found', message: 'Not found' }), {
      status: 404,
      headers: { 'Content-Type': 'application/json' },
    });
  }) as typeof fetch;

  const client = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: 'test-token',
    },
    mockFetch,
  );

  const pinRes = await client.resetGamePin('vanguard01', 'EtherFaith#2026', '203.0.113.1');
  assert.equal(pinRes.serial, 77);

  const popRes = await client.getPopulationHistory(48);
  assert.equal(popRes.length, 1);
  assert.equal(popRes[0]!.cora, 5);

  const annRes = await client.announceWorld(0, '[GM] Welcome to Novus');
  assert.equal(annRes.sent_to, 12);

  const banRes = await client.banAccountBySerial(77, {
    period_hours: 24,
    kind: 0,
    reason: 'Exploit',
  });
  assert.equal(banRes.kicked, true);

  const createdBlock = await client.upsertDbIpBlock({
    ip_cidr: '198.51.100.8/32',
    reason: 'Botnet',
  });
  assert.equal(createdBlock.ip_cidr, '198.51.100.8/32');

  const listedBlocks = await client.getDbIpBlocks();
  assert.equal(listedBlocks.length, 0);

  const delBlock = await client.removeDbIpBlock('198.51.100.8/32');
  assert.equal(delBlock.removed, true);
  assert.equal(recorded.length, 7);
});

test('Population Display Boost config updates public server-status, history, and SHA-256 audit chain', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');

    const updateRes = await fetch(`${srv.baseUrl}/administration/settings/population-display`, {
      method: 'PUT',
      headers: admin.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        enabled: true,
        dummyBase: 500,
        liveMultiplier: 5,
        bellatoShare: 34,
        coraShare: 35,
        accretiaShare: 31,
      }),
    });
    assert.equal(updateRes.status, 200);
    const updateJson = (await updateRes.json()) as JsonEnvelope<{
      config: { enabled: boolean; dummyBase: number; liveMultiplier: number };
      auditId: string;
    }>;
    assert.equal(updateJson.data.config.enabled, true);
    assert.equal(updateJson.data.config.dummyBase, 500);
    assert.equal(updateJson.data.config.liveMultiplier, 5);
    assert.ok(updateJson.data.auditId.startsWith('aud_'));

    const statusRes = await fetch(`${srv.baseUrl}/public/server-status`);
    assert.equal(statusRes.status, 200);
    const statusJson = (await statusRes.json()) as JsonEnvelope<{
      populationCount: number;
    }>;
    assert.ok(statusJson.data.populationCount >= 485);

    const histRes = await fetch(`${srv.baseUrl}/public/population-history?limit=12`);
    assert.equal(histRes.status, 200);
    const histJson = (await histRes.json()) as JsonEnvelope<
      Array<{ avgUsers: number; bellato: number; cora: number; accretia: number }>
    >;
    assert.equal(histJson.data.length, 12);
    const latest = histJson.data[histJson.data.length - 1]!;
    assert.ok(latest.avgUsers >= 485);
    assert.equal(latest.avgUsers, statusJson.data.populationCount);

    const verifyAudit = await fetch(`${srv.baseUrl}/administration/audit-logs/verify`, {
      headers: admin.headers(),
    });
    assert.equal(verifyAudit.status, 200);
    const verifyJson = (await verifyAudit.json()) as JsonEnvelope<{ valid: boolean }>;
    assert.equal(verifyJson.data.valid, true);
  } finally {
    await srv.close();
  }
});
