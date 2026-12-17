import assert from 'node:assert/strict';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import {
  ItemCategory,
  TalicType,
  type AdminCoupon,
  type AuditVerifyResult,
  type CatalogSearchItem,
  type CharacterUnstuckResult,
  type PublicArmoryProfile,
  type WebSessionInfo,
  type WorldZoneAtlasEntry,
} from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { loadEnvironment } from '../configuration/environment.js';
import {
  isStackableItemCategory,
  ItemCodeDecoder,
} from '../game-integration/itemCodeDecoder.js';
import {
  buildItemChargeRows,
  type ItemChargeInsertRow,
  MssqlAoP415GameDriver,
} from '../game-integration/mssqlGameDriver.js';
import { ServerDisplayReader } from '../game-integration/serverDisplayReader.js';
import { verifyAuditLogChain } from '../modules/auditHelper.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

async function startTestServer(
  overrides: Partial<Record<string, string | undefined>> = {},
) {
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
    CORS_ORIGIN: 'http://localhost:5173,http://127.0.0.1:5173',
    ...overrides,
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
    headers: {
      'Content-Type': 'application/json',
      Origin: TEST_ORIGIN,
    },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string; token?: unknown }>;
  assert.equal(body.success, true);
  assert.equal('token' in body.data, false);
  assert.ok(typeof body.data.csrfToken === 'string' && body.data.csrfToken.length >= 16);
  const setCookie = res.headers.get('set-cookie') ?? '';
  const cookie = setCookie.split(';')[0] ?? '';
  const csrfToken = body.data.csrfToken;
  return {
    cookie,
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

test('1. CSRF origin check rejects cross-origin POST with 403 CSRF_ORIGIN_MISMATCH', async () => {
  const srv = await startTestServer();
  try {
    const evilRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Origin: 'https://evil.attacker',
      },
      body: JSON.stringify({ username: 'vanguard01', password: 'EtherFaith#2026' }),
    });
    assert.equal(evilRes.status, 403);
    const evilJson = (await evilRes.json()) as JsonEnvelope<null>;
    assert.equal(evilJson.error?.code, 'CSRF_ORIGIN_MISMATCH');

    const missingOriginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({ username: 'vanguard01', password: 'EtherFaith#2026' }),
    });
    assert.equal(missingOriginRes.status, 403);
    const missingOriginJson = (await missingOriginRes.json()) as JsonEnvelope<null>;
    assert.equal(missingOriginJson.error?.code, 'CSRF_ORIGIN_MISSING');

    const allowedOriginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Origin: TEST_ORIGIN,
      },
      body: JSON.stringify({ username: 'vanguard01', password: 'EtherFaith#2026' }),
    });
    assert.equal(allowedOriginRes.status, 200);
  } finally {
    await srv.close();
  }
});

test('2. Cookie-authenticated POST requires Origin + session-bound X-CSRF-Token and Web Session Management works', async () => {
  const srv = await startTestServer();
  try {
    // Anonymous GET /auth/session returns 200 { authenticated: false, session: null } (zero 401 console noise)
    const anonSessionRes = await fetch(`${srv.baseUrl}/auth/session`);
    assert.equal(anonSessionRes.status, 200);
    const anonSessionJson = (await anonSessionRes.json()) as JsonEnvelope<{
      authenticated: boolean;
      session: unknown;
    }>;
    assert.equal(anonSessionJson.data.authenticated, false);
    assert.equal(anonSessionJson.data.session, null);

    const firstLogin = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    const secondLogin = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');

    // Cookie-authenticated GET /auth/session returns 200 { authenticated: true, session } with csrfToken & no raw token
    const authedSessionRes = await fetch(`${srv.baseUrl}/auth/session`, {
      headers: secondLogin.headers(),
    });
    assert.equal(authedSessionRes.status, 200);
    const authedSessionJson = (await authedSessionRes.json()) as JsonEnvelope<{
      authenticated: boolean;
      session: { username: string; csrfToken?: string; token?: unknown } | null;
    }>;
    assert.equal(authedSessionJson.data.authenticated, true);
    assert.equal(authedSessionJson.data.session?.username, 'vanguard01');
    assert.equal(authedSessionJson.data.session?.csrfToken, secondLogin.csrfToken);
    assert.equal('token' in (authedSessionJson.data.session ?? {}), false);

    // Cookie POST without Origin/Referer must be blocked with 403 CSRF_ORIGIN_MISSING
    const missingOriginRes = await fetch(`${srv.baseUrl}/account/sessions/revoke-others`, {
      method: 'POST',
      headers: {
        Cookie: secondLogin.cookie,
      },
    });
    assert.equal(missingOriginRes.status, 403);
    const missingOriginJson = (await missingOriginRes.json()) as JsonEnvelope<null>;
    assert.equal(missingOriginJson.error?.code, 'CSRF_ORIGIN_MISSING');

    // Cookie POST with Origin but without X-CSRF-Token must be blocked with 403 CSRF_TOKEN_INVALID
    const missingCsrfRes = await fetch(`${srv.baseUrl}/account/sessions/revoke-others`, {
      method: 'POST',
      headers: {
        Cookie: secondLogin.cookie,
        Origin: TEST_ORIGIN,
      },
    });
    assert.equal(missingCsrfRes.status, 403);
    const missingCsrfJson = (await missingCsrfRes.json()) as JsonEnvelope<null>;
    assert.equal(missingCsrfJson.error?.code, 'CSRF_TOKEN_INVALID');

    // Cookie POST with another session's X-CSRF-Token must be blocked with 403 CSRF_TOKEN_INVALID
    const wrongCsrfRes = await fetch(`${srv.baseUrl}/account/sessions/revoke-others`, {
      method: 'POST',
      headers: {
        Cookie: secondLogin.cookie,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': firstLogin.csrfToken,
      },
    });
    assert.equal(wrongCsrfRes.status, 403);
    const wrongCsrfJson = (await wrongCsrfRes.json()) as JsonEnvelope<null>;
    assert.equal(wrongCsrfJson.error?.code, 'CSRF_TOKEN_INVALID');

    // Active sessions list includes both active sessions and marks current session
    const listRes = await fetch(`${srv.baseUrl}/account/sessions`, {
      headers: secondLogin.headers(),
    });
    assert.equal(listRes.status, 200);
    const listJson = (await listRes.json()) as JsonEnvelope<WebSessionInfo[]>;
    assert.equal(listJson.data.length, 2);
    assert.equal(listJson.data[0]?.isCurrent, true);

    // Cookie POST with Origin + matching session-bound X-CSRF-Token succeeds
    const revokeOthersRes = await fetch(`${srv.baseUrl}/account/sessions/revoke-others`, {
      method: 'POST',
      headers: secondLogin.mutatingHeaders(),
    });
    assert.equal(revokeOthersRes.status, 200);
    const revokeOthersJson = (await revokeOthersRes.json()) as JsonEnvelope<{
      revokedCount: number;
    }>;
    assert.equal(revokeOthersJson.data.revokedCount, 1);

    // First session cookie is now revoked (401)
    const oldMeRes = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: firstLogin.headers(),
    });
    assert.equal(oldMeRes.status, 401);
  } finally {
    await srv.close();
  }
});

test('3. Login brute-force cooldown and tier rate limiter return 429 with Retry-After', async () => {
  const srv = await startTestServer();
  try {
    for (let attempt = 1; attempt <= 5; attempt += 1) {
      const badRes = await fetch(`${srv.baseUrl}/auth/login`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
        body: JSON.stringify({ username: 'vanguard01', password: 'WrongPassword!99' }),
      });
      assert.equal(badRes.status, 401);
    }

    // 6th attempt within 5 minutes hits 60s ACCOUNT_COOLDOWN (429 + Retry-After)
    const cooldownRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'vanguard01', password: 'EtherFaith#2026' }),
    });
    assert.equal(cooldownRes.status, 429);
    const retryAfter = Number(cooldownRes.headers.get('retry-after') ?? '0');
    assert.ok(retryAfter > 0 && retryAfter <= 60);
    const cooldownJson = (await cooldownRes.json()) as JsonEnvelope<null>;
    assert.equal(cooldownJson.error?.code, 'ACCOUNT_COOLDOWN');
  } finally {
    await srv.close();
  }

  // Also verify IP bucket rate limiter returns 429 RATE_LIMITED + Retry-After
  const strictSrv = await startTestServer({ RATE_LIMIT_AUTH_MAX: '2' });
  try {
    for (let i = 0; i < 2; i += 1) {
      const r = await fetch(`${strictSrv.baseUrl}/auth/me`);
      assert.equal(r.status, 401);
    }
    const limitedRes = await fetch(`${strictSrv.baseUrl}/auth/me`);
    assert.equal(limitedRes.status, 429);
    assert.ok(Number(limitedRes.headers.get('retry-after') ?? '0') >= 1);
    const limitedJson = (await limitedRes.json()) as JsonEnvelope<null>;
    assert.equal(limitedJson.error?.code, 'RATE_LIMITED');
  } finally {
    await strictSrv.close();
  }
});

test('4. Security headers (CSP, X-Frame-Options, nosniff) and production JWT_SECRET guard', async () => {
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'production',
        JWT_SECRET: undefined,
      }),
    /JWT_SECRET/,
  );
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'production',
        JWT_SECRET: 'short-but-not-32-chars',
      }),
    /JWT_SECRET/,
  );

  const srv = await startTestServer();
  try {
    const res = await fetch(`${srv.baseUrl}/health`);
    assert.equal(res.status, 200);
    assert.equal(res.headers.get('x-frame-options'), 'DENY');
    assert.equal(res.headers.get('x-content-type-options'), 'nosniff');
    assert.equal(res.headers.get('referrer-policy'), 'strict-origin-when-cross-origin');
    const csp = res.headers.get('content-security-policy') ?? '';
    assert.ok(csp.includes("default-src 'self'"));
    assert.ok(csp.includes("frame-ancestors 'none'"));
  } finally {
    await srv.close();
  }
});

test('5. Public Armory strictly strips private wealth/inventory, World Atlas & HQ Unstuck work', async () => {
  const srv = await startTestServer();
  try {
    // Case-insensitive lookup for Aurelia
    const armoryRes = await fetch(`${srv.baseUrl}/public/armory/aurelia`);
    assert.equal(armoryRes.status, 200);
    const armoryJson = (await armoryRes.json()) as JsonEnvelope<
      PublicArmoryProfile & Record<string, unknown>
    >;
    const profile = armoryJson.data;
    assert.equal(profile.name, 'Aurelia');
    assert.equal(profile.level, 65);
    assert.ok(profile.pvpPoints > 0);
    assert.ok(profile.equipped.length >= 8);

    // Strictly verify ZERO private wealth, inventory, trunk, or account linkage, and zero unknown_sprite.png URLs
    assert.equal(profile['inventory'], undefined);
    assert.equal(profile['trunk'], undefined);
    assert.equal(profile['dalant'], undefined);
    assert.equal(profile['gold'], undefined);
    assert.equal(profile['accountSerial'], undefined);
    assert.ok(
      profile.equipped.every((slot) => !slot.spriteUrl || !slot.spriteUrl.includes('unknown_sprite')),
    );

    // Verify synced custom EDF items (EK0=7461, EK6=10426) resolve real names & sprites,
    // while truly out-of-range indices (e.g. 60000, 9999) fall back cleanly with spriteUrl=undefined
    const extDecoder = new ItemCodeDecoder(srv.ctx.env.CATALOG_DIR);
    const extSlots = extDecoder.decodeEquipment({
      baseK: [(0 << 16) | 7461, (1 << 16) | 60000, -1, -1, -1, -1, (6 << 16) | 10426, -1],
      baseU: Array(8).fill(0x0fffffff),
      generalK: [(8 << 16) | 9999, -1, (9 << 16) | 8888, -1, (10 << 16) | 7777, -1],
      generalU: Array(6).fill(0x0fffffff),
      supplementK6: (7 << 16) | 6666,
      supplementU6: 0x0fffffff,
    });
    assert.equal(extSlots.find((s) => s.slotIndex === 0)?.category, ItemCategory.UPPER_ARMOR);
    assert.equal(extSlots.find((s) => s.slotIndex === 0)?.itemName, 'Dimensional Armor Cora');
    assert.ok(extSlots.find((s) => s.slotIndex === 0)?.spriteUrl);
    assert.equal(extSlots.find((s) => s.slotIndex === 1)?.category, ItemCategory.LOWER_ARMOR);
    assert.equal(extSlots.find((s) => s.slotIndex === 1)?.itemName, 'Lower Armor #60000');
    assert.equal(extSlots.find((s) => s.slotIndex === 1)?.spriteUrl, undefined);
    assert.equal(extSlots.find((s) => s.slotIndex === 6)?.category, ItemCategory.WEAPON);
    assert.equal(extSlots.find((s) => s.slotIndex === 6)?.itemName, 'Beelzebub Staff [Type D]');
    assert.ok(extSlots.find((s) => s.slotIndex === 6)?.spriteUrl);
    assert.equal(extSlots.find((s) => s.slotIndex === 8)?.category, ItemCategory.RING);
    assert.equal(extSlots.find((s) => s.slotIndex === 10)?.category, ItemCategory.AMULET);
    assert.equal(extSlots.find((s) => s.slotIndex === 12)?.category, ItemCategory.BULLET);
    assert.equal(extSlots.find((s) => s.slotIndex === 14)?.category, ItemCategory.BULLET);

    // World Atlas returns all 7 Planet Novus zones
    const atlasRes = await fetch(`${srv.baseUrl}/public/world-atlas`);
    assert.equal(atlasRes.status, 200);
    const atlasJson = (await atlasRes.json()) as JsonEnvelope<WorldZoneAtlasEntry[]>;
    assert.equal(atlasJson.data.length, 7);
    assert.ok(atlasJson.data.every((z) => z.imageUrl.startsWith('/assets/media/')));

    // Emergency HQ Unstuck: online character (2001 Aurelia) -> 409 CHARACTER_ONLINE
    const player = await loginAs(srv.baseUrl, 'vanguard01', 'EtherFaith#2026');
    const onlineUnstuckRes = await fetch(`${srv.baseUrl}/account/characters/2001/unstuck`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
    });
    assert.equal(onlineUnstuckRes.status, 409);
    const onlineErr = (await onlineUnstuckRes.json()) as JsonEnvelope<null>;
    assert.equal(onlineErr.error?.code, 'CHARACTER_ONLINE');

    // Offline character (2004 Lyra in Crag Mine Field) -> relocated to Bellato HQ + 30m cooldown
    const offlineUnstuckRes = await fetch(`${srv.baseUrl}/account/characters/2004/unstuck`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
    });
    assert.equal(offlineUnstuckRes.status, 200);
    const unstuckJson = (await offlineUnstuckRes.json()) as JsonEnvelope<CharacterUnstuckResult>;
    assert.equal(unstuckJson.data.name, 'Lyra');
    assert.equal(unstuckJson.data.relocatedMapName, 'Bellato HQ');

    const repeatUnstuckRes = await fetch(`${srv.baseUrl}/account/characters/2004/unstuck`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
    });
    assert.equal(repeatUnstuckRes.status, 429);
  } finally {
    await srv.close();
  }
});

test('6. isStackableItemCategory & non-stackable tbl_ItemCharge row logic + SQL identifier validation', async () => {
  // Equipment & jewelry (0..9) are non-stackable
  assert.equal(isStackableItemCategory(ItemCategory.UPPER_ARMOR), false);
  assert.equal(isStackableItemCategory(ItemCategory.WEAPON), false);
  assert.equal(isStackableItemCategory(ItemCategory.SHIELD), false);
  assert.equal(isStackableItemCategory(ItemCategory.CLOAK), false);
  assert.equal(isStackableItemCategory(ItemCategory.RING), false);
  assert.equal(isStackableItemCategory(ItemCategory.AMULET), false);

  // Potions, bullets, ores/booty, boxes are stackable
  assert.equal(isStackableItemCategory(ItemCategory.POTION), true);
  assert.equal(isStackableItemCategory(ItemCategory.BULLET), true);
  assert.equal(isStackableItemCategory(ItemCategory.ORE), true);
  assert.equal(isStackableItemCategory(ItemCategory.RESOURCE), true);
  assert.equal(isStackableItemCategory(ItemCategory.BOOTY), true);
  assert.equal(isStackableItemCategory(ItemCategory.BOX), true);

  // Pure row builder test: Weapon x3 -> 3 rows with nItemCode_D = 0; Potion x25 -> 1 row with nItemCode_D = 25
  const weaponRows = buildItemChargeRows(
    { id: (ItemCategory.WEAPON << 16) | 12, category: ItemCategory.WEAPON },
    {
      characterSerial: 2001,
      itemCode: 'iwbtest01',
      quantity: 3,
      upgradeSlots: 7,
      talics: Array(7).fill(TalicType.KEEN),
    },
  );
  assert.equal(weaponRows.length, 3);
  assert.ok(weaponRows.every((r) => r.itemD === 0 && r.avatorSerial === 2001));

  const potionRows = buildItemChargeRows(
    { id: (ItemCategory.POTION << 16) | 5, category: ItemCategory.POTION },
    {
      characterSerial: 2001,
      itemCode: 'ipcs01',
      quantity: 25,
      upgradeSlots: 0,
      talics: [],
    },
  );
  assert.equal(potionRows.length, 1);
  assert.equal(potionRows[0]?.itemD, 25);

  // End-to-end MssqlAoP415GameDriver.distributeItem test using real 56k catalog + captured executor
  const env = loadEnvironment({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    JWT_SECRET: TEST_JWT_SECRET,
    RF_DB_WORLD: 'RF_WORLD',
  });
  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);
  const weaponItem = decoder
    .searchCatalogItems('iw', 25)
    .find((item) => item.category === ItemCategory.WEAPON);
  const potionItem = decoder
    .searchCatalogItems('ip', 25)
    .find((item) => item.category === ItemCategory.POTION);
  assert.ok(weaponItem, 'Expected weapon item in 56k catalog');
  assert.ok(potionItem, 'Expected potion item in 56k catalog');

  const capturedBatches: ItemChargeInsertRow[][] = [];
  const driver = new MssqlAoP415GameDriver(
    env,
    decoder,
    new ServerDisplayReader(env.SERVER_DISPLAY_INI_PATH),
    undefined,
    async (_worldDb, rows) => {
      capturedBatches.push(rows);
      return rows.map((_, idx) => 900 + idx);
    },
  );

  await driver.distributeItem({
    characterSerial: 2001,
    itemCode: weaponItem.code,
    quantity: 2,
    upgradeSlots: 5,
    talics: Array(5).fill(TalicType.KEEN),
  });
  assert.equal(capturedBatches[0]?.length, 2);
  assert.ok(capturedBatches[0]?.every((r) => r.itemD === 0));

  await driver.distributeItem({
    characterSerial: 2001,
    itemCode: potionItem.code,
    quantity: 50,
    upgradeSlots: 0,
    talics: [],
  });
  assert.equal(capturedBatches[1]?.length, 1);
  assert.equal(capturedBatches[1]?.[0]?.itemD, 50);

  // Unsafe RF_DB_WORLD identifier must be rejected before interpolation
  const badEnv = loadEnvironment({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    JWT_SECRET: TEST_JWT_SECRET,
    RF_DB_WORLD: 'RF_WORLD]; DROP TABLE tbl_base; --',
  });
  const badDriver = new MssqlAoP415GameDriver(
    badEnv,
    decoder,
    new ServerDisplayReader(badEnv.SERVER_DISPLAY_INI_PATH),
  );
  await assert.rejects(
    () =>
      badDriver.distributeItem({
        characterSerial: 2001,
        itemCode: potionItem.code,
        quantity: 1,
        upgradeSlots: 0,
        talics: [],
      }),
    /Invalid RF_DB_WORLD/,
  );
});

test('7. Tamper-evident SHA-256 audit log chain + Staff Coupon Studio & Catalog Search', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', 'StaffEther#2026');

    // Catalog search endpoint returns matching items with sprites
    const searchRes = await fetch(
      `${srv.baseUrl}/administration/catalog/items?q=potion&limit=10`,
      { headers: admin.headers() },
    );
    assert.equal(searchRes.status, 200);
    const searchJson = (await searchRes.json()) as JsonEnvelope<CatalogSearchItem[]>;
    assert.ok(searchJson.data.length > 0);

    // Create & toggle promo coupon via Staff Studio (generates 2 chained audit log entries)
    const createCouponRes = await fetch(`${srv.baseUrl}/administration/coupons`, {
      method: 'POST',
      headers: admin.mutatingHeaders({
        'Content-Type': 'application/json',
        'Idempotency-Key': 'coupon-create-wave2-sec-test',
      }),
      body: JSON.stringify({
        code: 'WAVE2-SEC-TEST',
        title: 'Wave 2 Security Verification Drop',
        rewardCashPoints: 750,
        rewardPremiumDays: 3,
        maxRedemptions: 250,
        confirmationPhrase: 'CONFIRM_COUPON_CREATE',
      }),
    });
    assert.equal(createCouponRes.status, 201);
    const createdCoupon = ((await createCouponRes.json()) as JsonEnvelope<AdminCoupon>).data;
    assert.equal(createdCoupon.code, 'WAVE2-SEC-TEST');
    assert.equal(createdCoupon.active, true);

    const toggleCouponRes = await fetch(
      `${srv.baseUrl}/administration/coupons/${createdCoupon.id}/toggle`,
      {
        method: 'PATCH',
        headers: admin.mutatingHeaders({
          'Content-Type': 'application/json',
        }),
        body: JSON.stringify({}),
      },
    );
    assert.equal(toggleCouponRes.status, 200);
    const toggledCoupon = ((await toggleCouponRes.json()) as JsonEnvelope<AdminCoupon>).data;
    assert.equal(toggledCoupon.active, false);

    // Verify audit chain is valid via HTTP endpoint & direct helper
    const verifyRes = await fetch(`${srv.baseUrl}/administration/audit-logs/verify`, {
      headers: admin.headers(),
    });
    assert.equal(verifyRes.status, 200);
    const verifyJson = (await verifyRes.json()) as JsonEnvelope<AuditVerifyResult>;
    assert.equal(verifyJson.data.valid, true);
    assert.equal(verifyJson.data.checkedCount, 2);
    assert.equal(verifyJson.data.brokenAtId, null);
    assert.ok(verifyJson.data.headHash && verifyJson.data.headHash.length === 64);

    // Tamper directly with the first row in SQLite and confirm brokenAtId detection
    const firstRow = srv.ctx.platformDb
      .prepare('SELECT id FROM audit_logs ORDER BY rowid ASC LIMIT 1')
      .get() as { id: string };
    srv.ctx.platformDb
      .prepare("UPDATE audit_logs SET reason = 'TAMPERED_REASON' WHERE id = ?")
      .run(firstRow.id);

    const brokenResult = verifyAuditLogChain(srv.ctx.platformDb);
    assert.equal(brokenResult.valid, false);
    assert.equal(brokenResult.brokenAtId, firstRow.id);
  } finally {
    await srv.close();
  }
});

test('8. Live synaptix mode supports local dev staff fallback and assigned_at SSO staff sync', async () => {
  const mockAuthServer = http.createServer((req, res) => {
    if (req.method === 'POST' && req.url === '/api/v1/client/login') {
      let body = '';
      req.on('data', (chunk) => {
        body += String(chunk);
      });
      req.on('end', () => {
        const parsed = JSON.parse(body || '{}') as { account_id?: string };
        if (parsed.account_id === '!livegm') {
          res.writeHead(200, { 'Content-Type': 'application/json' });
          res.end(
            JSON.stringify({
              session_token: 'mock_live_staff_tok',
              account_id: '!livegm',
              account_serial: 2_000_000_005,
              is_staff: true,
              billing_type: 1,
              cash_balance: 9000,
              worlds: [],
            }),
          );
          return;
        }
        res.writeHead(401, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ code: 'auth.invalid', message: 'Invalid credentials' }));
      });
      return;
    }

    if (req.method === 'POST' && req.url === '/api/v1/client/logout') {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: true }));
      return;
    }

    res.writeHead(404, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ code: 'not.found', message: 'Not found' }));
  });

  await new Promise<void>((resolve) => {
    mockAuthServer.listen(0, '127.0.0.1', () => resolve());
  });
  const mockPort = (mockAuthServer.address() as AddressInfo).port;

  const srv = await startTestServer({
    RF_GAME_DRIVER: 'synaptix',
    STAFF_BOOTSTRAP_ADMIN_USERNAMES: 'livegm',
    SYNAPTIX_AUTH_API_URL: `http://127.0.0.1:${mockPort}`,
    SYNAPTIX_AUTH_API_TOKEN: 'test-token',
  });
  try {
    // 1) Local seeded staff fallback (`admin_synaptix`) succeeds when AuthServer returns 401
    const fallbackRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'admin_synaptix', password: 'StaffEther#2026' }),
    });
    assert.equal(fallbackRes.status, 200);
    const fallbackJson = (await fallbackRes.json()) as JsonEnvelope<{
      username: string;
      staffRole: string | null;
    }>;
    assert.equal(fallbackJson.data.username, 'admin_synaptix');
    assert.equal(fallbackJson.data.staffRole, 'administrator');

    // 2) Live Synaptix SSO staff account (`!livegm`) inserts `assigned_at` cleanly without 500
    const ssoRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: '!livegm', password: 'LiveStaffPassword#1' }),
    });
    assert.equal(ssoRes.status, 200);
    const ssoJson = (await ssoRes.json()) as JsonEnvelope<{
      username: string;
      staffRole: string | null;
    }>;
    assert.equal(ssoJson.data.username, '!livegm');
    assert.equal(ssoJson.data.staffRole, 'administrator');
  } finally {
    await srv.close();
    await new Promise<void>((resolve, reject) => {
      mockAuthServer.close((err) => (err ? reject(err) : resolve()));
    });
  }
});
