import assert from 'node:assert/strict';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import { RaceCode } from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { loadEnvironment } from '../configuration/environment.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const PLAYER_ACCOUNT_ID = 'usr_vanguard01';
const PREMIUM_PRODUCT_ID = 'prod_prem_1d';
const PREMIUM_PRICE = 250;
const ITEM_PRODUCT_ID = 'prod_skin_ether_cloak';
const ITEM_PRICE = 1200;
const CASH_PACK_PRODUCT_ID = 'prod_cc_1000';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

interface StoreOrderResult {
  id: string;
  status: string;
}

const baseOverrides = {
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
};

async function startTestServer(overrides: Partial<Record<string, string | undefined>> = {}) {
  const ctx = createPlatformApp({
    ...baseOverrides,
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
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

interface TestSession {
  cookie: string;
  csrfToken: string;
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
  return { cookie, csrfToken: body.data.csrfToken };
}

async function postJson(
  baseUrl: string,
  path: string,
  session: TestSession,
  body: unknown,
  idempotencyKey?: string,
): Promise<{ status: number; json: JsonEnvelope<any>; headers: Headers }> {
  const headers: Record<string, string> = {
    Cookie: session.cookie,
    Origin: TEST_ORIGIN,
    'X-CSRF-Token': session.csrfToken,
    'Content-Type': 'application/json',
  };
  if (idempotencyKey) headers['Idempotency-Key'] = idempotencyKey;
  const res = await fetch(`${baseUrl}${path}`, {
    method: 'POST',
    headers,
    body: JSON.stringify(body),
  });
  return { status: res.status, json: (await res.json()) as JsonEnvelope<any>, headers: res.headers };
}

function setPlayerCash(srv: Awaited<ReturnType<typeof startTestServer>>, cash: number): void {
  srv.ctx.platformDb
    .prepare('UPDATE platform_users SET cash_points = ? WHERE id = ?')
    .run(cash, PLAYER_ACCOUNT_ID);
}

function getPlayerCash(srv: Awaited<ReturnType<typeof startTestServer>>): number {
  const row = srv.ctx.platformDb
    .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
    .get(PLAYER_ACCOUNT_ID) as { cash_points: number };
  return row.cash_points;
}

function insertCoupon(
  srv: Awaited<ReturnType<typeof startTestServer>>,
  coupon: {
    id: string;
    code: string;
    cash?: number;
    itemCode?: string | null;
    maxRedemptions?: number;
  },
): void {
  srv.ctx.platformDb
    .prepare(
      `INSERT INTO coupons (
        id, code, title, description, reward_cash_points, reward_item_code,
        reward_item_quantity, reward_premium_days, max_redemptions, redemption_count,
        expires_at, active, created_at
      ) VALUES (?, ?, ?, ?, ?, ?, 1, 0, ?, 0, NULL, 1, ?)`,
    )
    .run(
      coupon.id,
      coupon.code,
      `Test ${coupon.code}`,
      `Test ${coupon.code}`,
      coupon.cash ?? 0,
      coupon.itemCode ?? null,
      coupon.maxRedemptions ?? 10,
      new Date().toISOString(),
    );
}

function patchGateway(
  srv: Awaited<ReturnType<typeof startTestServer>>,
  method: 'distributeItem',
  impl: () => Promise<never>,
): () => void {
  const gateway = srv.ctx.gameGateway as unknown as Record<string, unknown>;
  gateway[method] = impl;
  return () => {
    delete gateway[method];
  };
}

test('1. CASH_PACK order is rejected with 501 PAYMENT_GATEWAY_REQUIRED and balance is unchanged', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const before = getPlayerCash(srv);
    const res = await postJson(
      srv.baseUrl,
      '/account/store/orders',
      token,
      { productId: CASH_PACK_PRODUCT_ID, characterSerial: 2001, quantity: 1 },
      'cash-pack-1',
    );
    assert.equal(res.status, 501);
    assert.equal(res.json.error?.code, 'PAYMENT_GATEWAY_REQUIRED');
    assert.equal(getPlayerCash(srv), before);
    const orders = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM store_orders')
      .get() as { cnt: number };
    assert.equal(orders.cnt, 0);
  } finally {
    await srv.close();
  }
});

test('2. Store orders and coupon redemption require an Idempotency-Key', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const orderRes = await postJson(srv.baseUrl, '/account/store/orders', token, {
      productId: PREMIUM_PRODUCT_ID,
      characterSerial: 2001,
      quantity: 1,
    });
    assert.equal(orderRes.status, 400);
    assert.equal(orderRes.json.error?.code, 'IDEMPOTENCY_KEY_REQUIRED');

    const couponRes = await postJson(srv.baseUrl, '/account/coupons/redeem', token, {
      code: 'ETHER-WELCOME-2026',
      characterSerial: 2001,
    });
    assert.equal(couponRes.status, 400);
    assert.equal(couponRes.json.error?.code, 'IDEMPOTENCY_KEY_REQUIRED');
  } finally {
    await srv.close();
  }
});

test('3. Parallel orders cannot double-spend: exactly one succeeds and balance never goes negative', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    setPlayerCash(srv, PREMIUM_PRICE);

    const results = await Promise.all(
      Array.from({ length: 5 }, (_, i) =>
        postJson(
          srv.baseUrl,
          '/account/store/orders',
          token,
          { productId: PREMIUM_PRODUCT_ID, characterSerial: 2001, quantity: 1 },
          `race-order-${i}`,
        ),
      ),
    );

    const created = results.filter((r) => r.status === 201);
    const rejected = results.filter((r) => r.status === 400);
    assert.equal(created.length, 1);
    assert.equal(rejected.length, 4);
    assert.ok(rejected.every((r) => r.json.error?.code === 'INSUFFICIENT_CASH_POINTS'));
    assert.equal(getPlayerCash(srv), 0);

    const orders = srv.ctx.platformDb
      .prepare('SELECT status FROM store_orders WHERE account_id = ?')
      .all(PLAYER_ACCOUNT_ID) as Array<{ status: string }>;
    assert.equal(orders.length, 1);
    assert.equal(orders[0]?.status, 'DELIVERED');
  } finally {
    await srv.close();
  }
});

test('4. Same Idempotency-Key in parallel creates one order; later repeat replays the 201', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const payload = { productId: PREMIUM_PRODUCT_ID, characterSerial: 2001, quantity: 1 };

    const [first, second] = await Promise.all([
      postJson(srv.baseUrl, '/account/store/orders', token, payload, 'same-key-1'),
      postJson(srv.baseUrl, '/account/store/orders', token, payload, 'same-key-1'),
    ]);

    const statuses = [first, second].map((r) => r.status).sort();
    assert.ok(statuses.includes(201));
    for (const res of [first, second]) {
      if (res.status === 201) continue;
      const isInProgress = res.status === 409 && res.json.error?.code === 'IDEMPOTENCY_IN_PROGRESS';
      const isReplay = res.headers.get('x-idempotent-replay') === 'true';
      assert.ok(isInProgress || isReplay, `unexpected duplicate response ${res.status}`);
    }

    const orders = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM store_orders WHERE account_id = ?')
      .get(PLAYER_ACCOUNT_ID) as { cnt: number };
    assert.equal(orders.cnt, 1);

    const replay = await postJson(srv.baseUrl, '/account/store/orders', token, payload, 'same-key-1');
    assert.equal(replay.status, 201);
    assert.equal(replay.headers.get('x-idempotent-replay'), 'true');
    const originalOrder = [first, second].find((r) => r.status === 201)!.json
      .data as StoreOrderResult;
    assert.equal((replay.json.data as StoreOrderResult).id, originalOrder.id);

    const afterReplay = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM store_orders WHERE account_id = ?')
      .get(PLAYER_ACCOUNT_ID) as { cnt: number };
    assert.equal(afterReplay.cnt, 1);
  } finally {
    await srv.close();
  }
});

test('5. Delivery failure refunds the balance, marks the order FAILED and releases the key', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    const payload = { productId: ITEM_PRODUCT_ID, characterSerial: 2001, quantity: 1 };
    const before = getPlayerCash(srv);
    assert.ok(before >= ITEM_PRICE);
    const walletBefore = await srv.ctx.gameGateway.getAccountBalance(1001);

    const restore = patchGateway(srv, 'distributeItem', async () => {
      throw new Error('simulated delivery failure');
    });
    try {
      const failed = await postJson(
        srv.baseUrl,
        '/account/store/orders',
        token,
        payload,
        'retry-key-1',
      );
      assert.equal(failed.status, 502);
      assert.equal(failed.json.error?.code, 'ORDER_DELIVERY_FAILED');
    } finally {
      restore();
    }

    assert.equal(getPlayerCash(srv), before);
    const walletAfter = await srv.ctx.gameGateway.getAccountBalance(1001);
    assert.equal(walletAfter?.cashPoints, walletBefore?.cashPoints);
    const orders = srv.ctx.platformDb
      .prepare('SELECT status, delivered_at FROM store_orders WHERE account_id = ?')
      .all(PLAYER_ACCOUNT_ID) as Array<{ status: string; delivered_at: string | null }>;
    assert.equal(orders.length, 1);
    assert.equal(orders[0]?.status, 'FAILED');
    assert.equal(orders[0]?.delivered_at, null);

    const retried = await postJson(
      srv.baseUrl,
      '/account/store/orders',
      token,
      payload,
      'retry-key-1',
    );
    assert.equal(retried.status, 201);
    assert.equal(retried.headers.get('x-idempotent-replay'), null);
    assert.equal((retried.json.data as StoreOrderResult).status, 'DELIVERED');
    assert.equal(getPlayerCash(srv), before - ITEM_PRICE);
  } finally {
    await srv.close();
  }
});

test('6. Coupon reward failure does not consume the coupon and can be retried', async () => {
  const srv = await startTestServer();
  try {
    const token = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);
    insertCoupon(srv, {
      id: 'cpn_test_item_only',
      code: 'TEST-ITEM-ONLY',
      itemCode: 'tlkeen01',
    });
    const payload = { code: 'TEST-ITEM-ONLY', characterSerial: 2001 };

    const restore = patchGateway(srv, 'distributeItem', async () => {
      throw new Error('simulated delivery failure');
    });
    try {
      const failed = await postJson(
        srv.baseUrl,
        '/account/coupons/redeem',
        token,
        payload,
        'coupon-fail-1',
      );
      assert.equal(failed.status, 502);
      assert.equal(failed.json.error?.code, 'COUPON_REWARD_FAILED');
    } finally {
      restore();
    }

    const redemptions = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM coupon_redemptions WHERE coupon_id = ?')
      .get('cpn_test_item_only') as { cnt: number };
    assert.equal(redemptions.cnt, 0);
    const coupon = srv.ctx.platformDb
      .prepare('SELECT redemption_count FROM coupons WHERE id = ?')
      .get('cpn_test_item_only') as { redemption_count: number };
    assert.equal(coupon.redemption_count, 0);

    const retried = await postJson(
      srv.baseUrl,
      '/account/coupons/redeem',
      token,
      payload,
      'coupon-fail-2',
    );
    assert.equal(retried.status, 200);
    assert.equal(retried.json.data.redeemed, true);
    const afterRetry = srv.ctx.platformDb
      .prepare('SELECT redemption_count FROM coupons WHERE id = ?')
      .get('cpn_test_item_only') as { redemption_count: number };
    assert.equal(afterRetry.redemption_count, 1);
  } finally {
    await srv.close();
  }
});

test('7. Concurrent redemptions of a single-use coupon by two accounts yield exactly one success', async () => {
  const srv = await startTestServer();
  try {
    const playerOne = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);

    const registerRes = await fetch(`${srv.baseUrl}/auth/register`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({
        username: 'racer02',
        email: 'racer02@reforgedfaith.online',
        password: 'RacerPass#2026',
      }),
    });
    assert.equal(registerRes.status, 201);
    const registered = (await registerRes.json()) as JsonEnvelope<{
      csrfToken: string;
      token?: unknown;
    }>;
    assert.equal('token' in registered.data, false);
    const playerTwo: TestSession = {
      cookie: (registerRes.headers.get('set-cookie') ?? '').split(';')[0] ?? '',
      csrfToken: registered.data.csrfToken,
    };
    const racerRow = srv.ctx.platformDb
      .prepare('SELECT account_serial FROM platform_users WHERE username = ?')
      .get('racer02') as { account_serial: number };

    srv.ctx.gameDb!
      .prepare(
        `INSERT INTO tbl_base (Serial, AccountSerial, Name, Race, Class, Lv)
         VALUES (?, ?, ?, ?, ?, ?)`,
      )
      .run(2101, racerRow.account_serial, 'RacerOne', RaceCode.BELMALE, 'BWS1', 10);

    insertCoupon(srv, {
      id: 'cpn_test_single_use',
      code: 'TEST-SINGLE-USE',
      cash: 100,
      maxRedemptions: 1,
    });

    const [a, b] = await Promise.all([
      postJson(
        srv.baseUrl,
        '/account/coupons/redeem',
        playerOne,
        { code: 'TEST-SINGLE-USE', characterSerial: 2001 },
        'single-use-a',
      ),
      postJson(
        srv.baseUrl,
        '/account/coupons/redeem',
        playerTwo,
        { code: 'TEST-SINGLE-USE', characterSerial: 2101 },
        'single-use-b',
      ),
    ]);

    const successes = [a, b].filter((r) => r.status === 200);
    const exhausted = [a, b].filter((r) => r.status === 409);
    assert.equal(successes.length, 1);
    assert.equal(exhausted.length, 1);
    assert.equal(exhausted[0]?.json.error?.code, 'COUPON_EXHAUSTED');

    const coupon = srv.ctx.platformDb
      .prepare('SELECT redemption_count FROM coupons WHERE id = ?')
      .get('cpn_test_single_use') as { redemption_count: number };
    assert.equal(coupon.redemption_count, 1);
    const redemptions = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM coupon_redemptions WHERE coupon_id = ?')
      .get('cpn_test_single_use') as { cnt: number };
    assert.equal(redemptions.cnt, 1);
  } finally {
    await srv.close();
  }
});

test('8. Coupon creation requires store:coupons:manage, typed confirmation, idempotency key and bounded rewards', async () => {
  const srv = await startTestServer();
  try {
    const editor = await loginAs(srv.baseUrl, 'editor_ether', TEST_STAFF_PASSWORD);
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);
    const validPayload = {
      code: 'PHASE1-VALID',
      title: 'Phase 1 Valid Coupon',
      rewardCashPoints: 500,
      rewardPremiumDays: 0,
      maxRedemptions: 50,
      confirmationPhrase: 'CONFIRM_COUPON_CREATE',
    };

    const forbidden = await postJson(
      srv.baseUrl,
      '/administration/coupons',
      editor,
      validPayload,
      'coupon-create-editor',
    );
    assert.equal(forbidden.status, 403);

    const editorList = await fetch(`${srv.baseUrl}/administration/coupons`, {
      headers: { Cookie: editor.cookie },
    });
    assert.equal(editorList.status, 403);

    const noPhrase = await postJson(
      srv.baseUrl,
      '/administration/coupons',
      admin,
      { ...validPayload, confirmationPhrase: undefined },
      'coupon-create-nophrase',
    );
    assert.equal(noPhrase.status, 400);
    assert.equal(noPhrase.json.error?.code, 'CONFIRMATION_PHRASE_REQUIRED');

    const noKey = await postJson(srv.baseUrl, '/administration/coupons', admin, validPayload);
    assert.equal(noKey.status, 400);
    assert.equal(noKey.json.error?.code, 'IDEMPOTENCY_KEY_REQUIRED');

    const tooRich = await postJson(
      srv.baseUrl,
      '/administration/coupons',
      admin,
      { ...validPayload, rewardCashPoints: 100001 },
      'coupon-create-rich',
    );
    assert.equal(tooRich.status, 400);
    assert.equal(tooRich.json.error?.code, 'VALIDATION_ERROR');

    const unknownItem = await postJson(
      srv.baseUrl,
      '/administration/coupons',
      admin,
      { ...validPayload, rewardItemCode: 'no_such_item_code' },
      'coupon-create-unknown-item',
    );
    assert.equal(unknownItem.status, 400);
    assert.equal(unknownItem.json.error?.code, 'VALIDATION_ERROR');

    const created = await postJson(
      srv.baseUrl,
      '/administration/coupons',
      admin,
      validPayload,
      'coupon-create-ok',
    );
    assert.equal(created.status, 201);
    assert.equal(created.json.data.code, 'PHASE1-VALID');
  } finally {
    await srv.close();
  }
});

test('9. Password recovery request never returns a preview token', async () => {
  const srv = await startTestServer();
  try {
    const res = await fetch(`${srv.baseUrl}/auth/password-recovery/request`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ email: 'vanguard01@reforgedfaith.online' }),
    });
    assert.equal(res.status, 200);
    const json = (await res.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal(json.data['requested'], true);
    assert.ok(!('devPreviewToken' in json.data));
    assert.ok(!JSON.stringify(json).includes('devPreviewToken'));

    const stored = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM password_recovery_tokens')
      .get() as { cnt: number };
    assert.equal(stored.cnt, 1);
  } finally {
    await srv.close();
  }
});

test('10. Development seeding only runs outside production and when SEED_DEV_DATA is enabled', async () => {
  const countUsers = (ctx: ReturnType<typeof createPlatformApp>): number =>
    (
      ctx.platformDb.prepare('SELECT COUNT(*) AS cnt FROM platform_users').get() as {
        cnt: number;
      }
    ).cnt;

  const unseeded = createPlatformApp({ ...baseOverrides });
  try {
    assert.equal(countUsers(unseeded), 0);
  } finally {
    await unseeded.close();
  }

  const production = createPlatformApp({
    ...baseOverrides,
    NODE_ENV: 'production',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
  });
  try {
    assert.equal(countUsers(production), 0);
  } finally {
    await production.close();
  }

  assert.throws(
    () =>
      createPlatformApp({
        ...baseOverrides,
        SEED_DEV_DATA: 'true',
        SEED_DEV_STAFF_PASSWORD: '',
        SEED_DEV_PLAYER_PASSWORD: '',
      }),
    /SEED_DEV_DATA=true requires SEED_DEV_STAFF_PASSWORD and SEED_DEV_PLAYER_PASSWORD/,
  );

  const seeded = createPlatformApp({
    ...baseOverrides,
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
  });
  try {
    assert.ok(countUsers(seeded) > 0);
  } finally {
    await seeded.close();
  }
});

test('11. Live writes are refused with an unset or weak JWT secret', () => {
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'test',
        RF_ALLOW_LIVE_WRITES: 'true',
        JWT_SECRET: undefined,
      }),
    /Refusing to start with RF_ALLOW_LIVE_WRITES=true/,
  );
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'test',
        RF_ALLOW_LIVE_WRITES: 'true',
        JWT_SECRET: 'short-but-16-chars',
      }),
    /Refusing to start with RF_ALLOW_LIVE_WRITES=true/,
  );
  assert.doesNotThrow(() =>
    loadEnvironment({
      NODE_ENV: 'test',
      RF_ALLOW_LIVE_WRITES: 'true',
      JWT_SECRET: TEST_JWT_SECRET,
    }),
  );
});
