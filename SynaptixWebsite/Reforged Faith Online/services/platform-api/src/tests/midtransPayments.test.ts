import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import { createPlatformApp } from '../app.js';
import {
  isMatchingIdrGrossAmount,
  MIDTRANS_SANDBOX_SNAP_JS_URL,
  verifyMidtransSignature,
  type IMidtransClient,
  type MidtransCoreStatusResult,
  type MidtransSnapCreateInput,
  type MidtransSnapCreateResult,
} from '../modules/payments/midtransClient.js';

const TEST_JWT_SECRET = 'midtrans-test-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const TEST_ORIGIN = 'http://localhost:5173';
const TEST_MIDTRANS_SERVER_KEY = 'SB-Mid-server-TEST-MOCK-KEY-ONLY';
const TEST_MIDTRANS_CLIENT_KEY = 'SB-Mid-client-TEST-MOCK-KEY-ONLY';
const TEST_MIDTRANS_SIGNATURE_SECRET = 'midtrans-test-signature-secret-99887766';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
}

function signMidtransWebhook(
  orderId: string,
  statusCode: string,
  grossAmount: string,
  secret = TEST_MIDTRANS_SIGNATURE_SECRET,
): string {
  return crypto
    .createHash('sha512')
    .update(`${orderId}${statusCode}${grossAmount}${secret}`, 'utf8')
    .digest('hex');
}

class MockMidtransClient implements IMidtransClient {
  public readonly isProduction = false;
  public readonly snapJsUrl = MIDTRANS_SANDBOX_SNAP_JS_URL;
  public lastSnapInput: MidtransSnapCreateInput | null = null;
  public statusByOrder = new Map<string, MidtransCoreStatusResult>();
  public expiredOrderIds: string[] = [];

  public isConfigured(): boolean {
    return true;
  }

  public async createSnapTransaction(
    input: MidtransSnapCreateInput,
  ): Promise<MidtransSnapCreateResult> {
    this.lastSnapInput = input;
    return {
      token: `snap-token-${input.orderId}`,
      redirectUrl: `https://app.sandbox.midtrans.com/snap/v4/redirection/${input.orderId}`,
    };
  }

  public async getTransactionStatus(orderId: string): Promise<MidtransCoreStatusResult> {
    const mock = this.statusByOrder.get(orderId);
    if (!mock) {
      return {
        orderId,
        statusCode: '201',
        grossAmount: '10000.00',
        transactionStatus: 'pending',
        raw: { order_id: orderId, transaction_status: 'pending' },
      };
    }
    return mock;
  }

  public async expireTransaction(orderId: string): Promise<MidtransCoreStatusResult> {
    this.expiredOrderIds.push(orderId);
    return {
      orderId,
      statusCode: '407',
      grossAmount: '10000.00',
      transactionStatus: 'expire',
      raw: { order_id: orderId, transaction_status: 'expire' },
    };
  }
}

async function startMidtransTestServer(mockClient = new MockMidtransClient()) {
  const ctx = createPlatformApp(
    {
      NODE_ENV: 'test',
      PLATFORM_SQLITE_PATH: ':memory:',
      SANDBOX_SQLITE_PATH: ':memory:',
      RF_GAME_DRIVER: 'sandbox',
      RF_ALLOW_LIVE_WRITES: 'false',
      JWT_SECRET: TEST_JWT_SECRET,
      SEED_DEV_DATA: 'true',
      SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
      SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
      MIDTRANS_IS_PRODUCTION: 'false',
      MIDTRANS_SERVER_KEY: TEST_MIDTRANS_SERVER_KEY,
      MIDTRANS_CLIENT_KEY: TEST_MIDTRANS_CLIENT_KEY,
      MIDTRANS_SIGNATURE_SECRET_KEY: TEST_MIDTRANS_SIGNATURE_SECRET,
      DISCORD_BRIDGE_TOKEN: '',
      SYNAPTIX_AUTH_API_TOKEN: '',
    },
    { midtransClient: mockClient },
  );

  const server = await new Promise<ReturnType<typeof ctx.app.listen>>((resolve) => {
    const s = ctx.app.listen(0, '127.0.0.1', () => resolve(s));
  });
  const port = (server.address() as AddressInfo).port;
  const baseUrl = `http://127.0.0.1:${port}/api/v1`;

  return {
    baseUrl,
    ctx,
    mockClient,
    close: async () => {
      await new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      });
      await ctx.close();
    },
  };
}

async function loginPlayer(baseUrl: string) {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username: 'vanguard01', password: TEST_PLAYER_PASSWORD }),
  });
  assert.equal(res.status, 200);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string; accountId: string }>;
  const cookie = (res.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
  return {
    accountId: body.data.accountId,
    headers: () => ({ Cookie: cookie }),
    mutatingHeaders: (extra: Record<string, string> = {}) => ({
      Cookie: cookie,
      Origin: TEST_ORIGIN,
      'X-CSRF-Token': body.data.csrfToken,
      'Content-Type': 'application/json',
      ...extra,
    }),
  };
}

function getPlayerCashPoints(
  ctx: ReturnType<typeof createPlatformApp>,
  accountId: string,
): number {
  const row = ctx.platformDb
    .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
    .get(accountId) as { cash_points: number };
  return row.cash_points;
}

test('1. Midtrans SHA-512 signature & gross_amount helpers validate strictly', () => {
  const sig = signMidtransWebhook('RFO-1001', '200', '10000.00');
  assert.equal(
    verifyMidtransSignature({
      orderId: 'RFO-1001',
      statusCode: '200',
      grossAmount: '10000.00',
      signatureKey: sig,
      secret: TEST_MIDTRANS_SIGNATURE_SECRET,
    }),
    true,
  );
  assert.equal(
    verifyMidtransSignature({
      orderId: 'RFO-1001',
      statusCode: '200',
      grossAmount: '10000.00',
      signatureKey: sig.replace(/^./, sig.startsWith('a') ? 'b' : 'a'),
      secret: TEST_MIDTRANS_SIGNATURE_SECRET,
    }),
    false,
  );
  assert.equal(isMatchingIdrGrossAmount('10000.00', 10_000), true);
  assert.equal(isMatchingIdrGrossAmount('10000', 10_000), true);
  assert.equal(isMatchingIdrGrossAmount('10000.01', 10_000), false);
  assert.equal(isMatchingIdrGrossAmount('9999.00', 10_000), false);
});

test('2. Config endpoint exposes clientKey/packages safely without leaking secrets, and checkout enforces server-authoritative pricing', async () => {
  const srv = await startMidtransTestServer();
  try {
    const cfgRes = await fetch(`${srv.baseUrl}/payments/midtrans/config`);
    assert.equal(cfgRes.status, 200);
    const cfgText = await cfgRes.text();
    assert.equal(cfgText.includes(TEST_MIDTRANS_SERVER_KEY), false);
    assert.equal(cfgText.includes(TEST_MIDTRANS_SIGNATURE_SECRET), false);
    const cfg = JSON.parse(cfgText) as JsonEnvelope<{
      enabled: boolean;
      isProduction: boolean;
      clientKey: string;
      snapJsUrl: string;
      packages: Array<{ id: string; idrAmount: number; cashCoinAmount: number }>;
    }>;
    assert.equal(cfg.data.enabled, true);
    assert.equal(cfg.data.isProduction, false);
    assert.equal(cfg.data.clientKey, TEST_MIDTRANS_CLIENT_KEY);
    assert.equal(cfg.data.snapJsUrl, MIDTRANS_SANDBOX_SNAP_JS_URL);
    assert.ok(cfg.data.packages.some((p) => p.id === 'cc_10k' && p.idrAmount === 10_000));

    const player = await loginPlayer(srv.baseUrl);

    // Unknown packageId rejected with 400
    const badPkgRes = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Idempotency-Key': 'idem-bad-pkg-1' }),
      body: JSON.stringify({ packageId: 'nonexistent_999m' }),
    });
    assert.equal(badPkgRes.status, 400);
    const badPkgBody = (await badPkgRes.json()) as JsonEnvelope;
    assert.equal(badPkgBody.error?.code, 'INVALID_PACKAGE');

    // Client-supplied amount/price is completely ignored; server uses cc_10k = 10,000 IDR -> 1,000 CC
    const okRes = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Idempotency-Key': 'idem-ok-pkg-1' }),
      body: JSON.stringify({
        packageId: 'cc_10k',
        idrAmount: 1,
        gross_amount: 1,
        cashCoinAmount: 999_999,
      }),
    });
    assert.equal(okRes.status, 201);
    const okBody = (await okRes.json()) as JsonEnvelope<{
      orderId: string;
      snapToken: string;
      idrAmount: number;
      cashCoinAmount: number;
    }>;
    assert.equal(okBody.data.idrAmount, 10_000);
    assert.equal(okBody.data.cashCoinAmount, 1_000);
    assert.equal(srv.mockClient.lastSnapInput?.grossAmountIdr, 10_000);
  } finally {
    await srv.close();
  }
});

test('3. Webhook rejects invalid signature (403) and gross_amount tampering (400), and credits settlement strictly once on replay', async () => {
  const srv = await startMidtransTestServer();
  try {
    const player = await loginPlayer(srv.baseUrl);
    const beforeBalance = getPlayerCashPoints(srv.ctx, player.accountId);

    const checkoutRes = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Idempotency-Key': 'idem-settle-1' }),
      body: JSON.stringify({ packageId: 'cc_10k' }),
    });
    assert.equal(checkoutRes.status, 201);
    const { orderId } = ((await checkoutRes.json()) as JsonEnvelope<{ orderId: string }>).data;

    // 3a. Invalid signature rejected (403), zero credit
    const badSigRes = await fetch(`${srv.baseUrl}/payments/midtrans/webhook`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        order_id: orderId,
        status_code: '200',
        gross_amount: '10000.00',
        transaction_status: 'settlement',
        signature_key: '0'.repeat(128),
      }),
    });
    assert.equal(badSigRes.status, 403);
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance);

    // 3b. Valid signature but tampered gross_amount rejected (400), zero credit
    const tamperAmount = '5000.00';
    const tamperRes = await fetch(`${srv.baseUrl}/payments/midtrans/webhook`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        order_id: orderId,
        status_code: '200',
        gross_amount: tamperAmount,
        transaction_status: 'settlement',
        signature_key: signMidtransWebhook(orderId, '200', tamperAmount),
      }),
    });
    assert.equal(tamperRes.status, 400);
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance);

    // 3c. Valid settlement webhook credits strictly once
    const validPayload = {
      order_id: orderId,
      status_code: '200',
      gross_amount: '10000.00',
      transaction_status: 'settlement',
      payment_type: 'qris',
      transaction_id: 'mid-tx-001',
      signature_key: signMidtransWebhook(orderId, '200', '10000.00'),
    };
    const settle1 = await fetch(`${srv.baseUrl}/payments/midtrans/webhook`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(validPayload),
    });
    assert.equal(settle1.status, 200);
    const settle1Body = (await settle1.json()) as JsonEnvelope<{ status: string; credited: boolean }>;
    assert.equal(settle1Body.data.status, 'credited');
    assert.equal(settle1Body.data.credited, true);
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance + 1_000);

    // 3d. Replayed settlement webhook returns 200 OK with ZERO double-credit
    const settle2 = await fetch(`${srv.baseUrl}/payments/midtrans/webhook`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(validPayload),
    });
    assert.equal(settle2.status, 200);
    const settle2Body = (await settle2.json()) as JsonEnvelope<{ status: string; credited: boolean }>;
    assert.equal(settle2Body.data.status, 'credited');
    assert.equal(settle2Body.data.credited, false);
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance + 1_000);
  } finally {
    await srv.close();
  }
});

test('4. Webhook fraud_status=challenge and expire/cancel/deny do NOT credit Cash Coins', async () => {
  const srv = await startMidtransTestServer();
  try {
    const player = await loginPlayer(srv.baseUrl);
    const beforeBalance = getPlayerCashPoints(srv.ctx, player.accountId);

    const cases: Array<{
      idem: string;
      txStatus: string;
      fraudStatus?: string;
      expectedStatus: string;
    }> = [
      { idem: 'idem-challenge', txStatus: 'capture', fraudStatus: 'challenge', expectedStatus: 'challenge' },
      { idem: 'idem-expire', txStatus: 'expire', expectedStatus: 'expired' },
      { idem: 'idem-cancel', txStatus: 'cancel', expectedStatus: 'failed' },
      { idem: 'idem-deny', txStatus: 'deny', expectedStatus: 'failed' },
    ];

    for (const c of cases) {
      const ck = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
        method: 'POST',
        headers: player.mutatingHeaders({ 'Idempotency-Key': c.idem }),
        body: JSON.stringify({ packageId: 'cc_10k' }),
      });
      assert.equal(ck.status, 201);
      const { orderId } = ((await ck.json()) as JsonEnvelope<{ orderId: string }>).data;

      const wh = await fetch(`${srv.baseUrl}/payments/midtrans/webhook`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          order_id: orderId,
          status_code: '200',
          gross_amount: '10000.00',
          transaction_status: c.txStatus,
          ...(c.fraudStatus ? { fraud_status: c.fraudStatus } : {}),
          signature_key: signMidtransWebhook(orderId, '200', '10000.00'),
        }),
      });
      assert.equal(wh.status, 200);
      const whBody = (await wh.json()) as JsonEnvelope<{ status: string; credited: boolean }>;
      assert.equal(whBody.data.status, c.expectedStatus);
      assert.equal(whBody.data.credited, false);
    }

    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance);
  } finally {
    await srv.close();
  }
});

test('5. Reconcile transitions stuck pending -> credited once, Expire cancels pending order, and payment_orders query uses covering index', async () => {
  const srv = await startMidtransTestServer();
  try {
    const player = await loginPlayer(srv.baseUrl);
    const beforeBalance = getPlayerCashPoints(srv.ctx, player.accountId);

    // Create order A and reconcile via mocked Core API status=settlement
    const ckA = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Idempotency-Key': 'idem-reconcile-a' }),
      body: JSON.stringify({ packageId: 'cc_25k' }),
    });
    assert.equal(ckA.status, 201);
    const { orderId: orderA } = ((await ckA.json()) as JsonEnvelope<{ orderId: string }>).data;

    srv.mockClient.statusByOrder.set(orderA, {
      orderId: orderA,
      statusCode: '200',
      grossAmount: '25000.00',
      transactionStatus: 'settlement',
      paymentType: 'bank_transfer',
      transactionId: 'mid-core-a',
      raw: { order_id: orderA, transaction_status: 'settlement' },
    });

    const recRes1 = await fetch(`${srv.baseUrl}/payments/midtrans/orders/${orderA}/reconcile`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
      body: JSON.stringify({}),
    });
    assert.equal(recRes1.status, 200);
    const rec1Body = (await recRes1.json()) as JsonEnvelope<{ status: string; cashCoinAmount: number }>;
    assert.equal(rec1Body.data.status, 'credited');
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance + 2_600);

    // Second reconcile must NOT double-credit
    const recRes2 = await fetch(`${srv.baseUrl}/payments/midtrans/orders/${orderA}/reconcile`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
      body: JSON.stringify({}),
    });
    assert.equal(recRes2.status, 200);
    assert.equal(getPlayerCashPoints(srv.ctx, player.accountId), beforeBalance + 2_600);

    // Create order B and expire it cleanly
    const ckB = await fetch(`${srv.baseUrl}/payments/midtrans/checkout`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Idempotency-Key': 'idem-expire-b' }),
      body: JSON.stringify({ packageId: 'cc_10k' }),
    });
    assert.equal(ckB.status, 201);
    const { orderId: orderB } = ((await ckB.json()) as JsonEnvelope<{ orderId: string }>).data;

    const expRes = await fetch(`${srv.baseUrl}/payments/midtrans/orders/${orderB}/expire`, {
      method: 'POST',
      headers: player.mutatingHeaders(),
      body: JSON.stringify({}),
    });
    assert.equal(expRes.status, 200);
    const expBody = (await expRes.json()) as JsonEnvelope<{ status: string }>;
    assert.equal(expBody.data.status, 'expired');
    assert.ok(srv.mockClient.expiredOrderIds.includes(orderB));

    // User order history returns both orders
    const histRes = await fetch(`${srv.baseUrl}/payments/midtrans/orders`, {
      headers: player.headers(),
    });
    assert.equal(histRes.status, 200);
    const histBody = (await histRes.json()) as JsonEnvelope<Array<{ orderId: string }>>;
    assert.equal(histBody.data.length, 2);

    // EXPLAIN QUERY PLAN check: zero full table SCAN & zero USE TEMP B-TREE
    const plan = srv.ctx.platformDb
      .prepare(
        `EXPLAIN QUERY PLAN
         SELECT * FROM payment_orders
         WHERE user_id = ?
         ORDER BY created_at DESC, order_id DESC
         LIMIT 25`,
      )
      .all(player.accountId) as Array<{ detail: string }>;
    const detailStr = plan.map((r) => r.detail).join(' | ');
    assert.match(detailStr, /idx_payment_orders_user_created/);
    assert.equal(detailStr.includes('USE TEMP B-TREE'), false);
  } finally {
    await srv.close();
  }
});
