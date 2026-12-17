import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { EventEmitter } from 'node:events';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import path from 'node:path';
import test from 'node:test';
import type { Request, Response } from 'express';
import { createPlatformApp } from '../app.js';
import {
  isLoopbackHost,
  isLoopbackMssqlHost,
  loadEnvironment,
  SERVICE_ROOT,
} from '../configuration/environment.js';
import { runPlatformMigrations } from '../database/migrations.js';
import { openSqliteDatabase } from '../database/sqliteConnection.js';
import { SynaptixAuthClient } from '../game-integration/synaptixAuthClient.js';
import { createIdempotencyMiddleware } from '../middlewares/idempotency.js';
import {
  createStoreSagaReconciler,
  getActiveAccountWalletLockCount,
  hasActiveStoreSaga,
  withAccountWalletLock,
} from '../modules/account/storeSagaReconciler.js';

const STRONG_JWT_SECRET = 'phase1-security-test-jwt-secret-0123456789abcdef';
const LEGACY_HARDCODED_DEV_SECRET =
  'reforged-faith-dev-jwt-secret-change-me-in-production-2026';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const MOCK_ACCOUNT_PASSWORD = 'MockPass#2026';
const EXTERNAL_SENTINEL = '$external$synaptix-auth$v1';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

function createMockMiddlewareExchange(options: {
  actorId?: string;
  method?: string;
  baseUrl?: string;
  path?: string;
  idempotencyKey?: string;
  body?: unknown;
}) {
  const headers = new Map<string, string>();
  if (options.idempotencyKey !== undefined) {
    headers.set('idempotency-key', options.idempotencyKey);
  }

  const responseHeaders = new Map<string, string>();
  const emitter = new EventEmitter();
  let jsonCalls = 0;
  let lastJsonBody: unknown = null;

  const req = {
    method: options.method ?? 'POST',
    baseUrl: options.baseUrl ?? '/api/v1/account',
    path: options.path ?? '/store/orders',
    body: options.body ?? { productId: 'prod_prem_1d', characterSerial: 1001, quantity: 1 },
    auth: { accountId: options.actorId ?? 'usr_crit03' },
    header(name: string) {
      return headers.get(name.toLowerCase());
    },
  } as unknown as Request;

  const res = Object.assign(emitter, {
    statusCode: 200,
    locals: {} as Record<string, unknown>,
    setHeader(name: string, value: string | number | readonly string[]) {
      responseHeaders.set(name.toLowerCase(), Array.isArray(value) ? value.join(', ') : String(value));
      return res;
    },
    getHeader(name: string) {
      return responseHeaders.get(name.toLowerCase());
    },
    status(code: number) {
      this.statusCode = code;
      return this;
    },
    json(body: unknown) {
      jsonCalls += 1;
      lastJsonBody = body;
      return this;
    },
  }) as unknown as Response & EventEmitter;

  return {
    req,
    res,
    getJsonCalls: () => jsonCalls,
    getLastJsonBody: () => lastJsonBody,
    getResponseHeader: (name: string) => responseHeaders.get(name.toLowerCase()),
  };
}

async function startTestServer(overrides: Partial<Record<string, string | undefined>> = {}) {
  const ctx = createPlatformApp({
    NODE_ENV: 'test',
    HOST: '127.0.0.1',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: STRONG_JWT_SECRET,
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

async function startMockAuthServer(options?: {
  validRecoveryCode?: string;
  initialCashBalance?: number;
  failWalletRefund?: boolean;
}) {
  let cashBalance = options?.initialCashBalance ?? 9999;
  let failWalletRefund = options?.failWalletRefund ?? false;
  const validRecoveryCode = options?.validRecoveryCode ?? 'VALID-REC-2026';
  const hits = {
    login: 0,
    resetPassword: 0,
    getBilling: 0,
    walletAdjustments: [] as Array<{
      serial: number;
      delta: number;
      tx_type?: string;
      reference_id?: string;
    }>,
  };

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
        if (parsed.account_id !== 'livehero' || parsed.password !== MOCK_ACCOUNT_PASSWORD) {
          reply(401, { code: 'auth.invalid', message: 'Invalid credentials' });
          return;
        }
        reply(200, {
          session_token: 'mock_lobby_token',
          account_id: 'livehero',
          account_serial: 4150,
          is_staff: false,
          billing_type: 1,
          cash_balance: cashBalance,
          worlds: [],
        });
        return;
      }

      if (req.method === 'POST' && req.url === '/api/v1/client/logout') {
        reply(200, { ok: true });
        return;
      }

      if (req.method === 'POST' && req.url === '/api/v1/client/reset-password') {
        hits.resetPassword += 1;
        const parsed = JSON.parse(raw || '{}') as {
          account_id?: string;
          code?: string;
          new_password?: string;
        };
        if (parsed.account_id === 'livehero' && parsed.code === validRecoveryCode) {
          reply(200, { ok: true, message: 'Password reset.' });
          return;
        }
        reply(400, { code: 'INVALID_RECOVERY_CODE', message: 'Invalid or expired recovery code.' });
        return;
      }

      const billingMatch = /^\/api\/v1\/billing\/(\d+)$/.exec(req.url ?? '');
      if (req.method === 'GET' && billingMatch) {
        hits.getBilling += 1;
        reply(200, {
          profile: {
            account_serial: Number(billingMatch[1]),
            cash_balance: cashBalance,
            votes: 12,
            premium_end_at: null,
          },
          transactions: [],
        });
        return;
      }

      const walletMatch = /^\/api\/v1\/billing\/(\d+)\/wallet$/.exec(req.url ?? '');
      if (req.method === 'POST' && walletMatch) {
        const parsed = JSON.parse(raw || '{}') as {
          delta?: number;
          tx_type?: string;
          reference_id?: string;
        };
        const delta = Number(parsed.delta ?? 0);
        hits.walletAdjustments.push({
          serial: Number(walletMatch[1]),
          delta,
          tx_type: parsed.tx_type,
          reference_id: parsed.reference_id,
        });
        if (failWalletRefund && delta > 0) {
          reply(500, { code: 'WALLET_UNAVAILABLE', message: 'Upstream billing error' });
          return;
        }
        cashBalance += delta;
        reply(200, {
          account_serial: Number(walletMatch[1]),
          cash_balance: cashBalance,
        });
        return;
      }

      reply(404, { code: 'NOT_FOUND', message: 'Not found' });
    });
  });

  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', () => resolve()));
  const port = (server.address() as AddressInfo).port;
  return {
    hits,
    url: `http://127.0.0.1:${port}`,
    setCashBalance(next: number) {
      cashBalance = next;
    },
    setFailWalletRefund(fail: boolean) {
      failWalletRefund = fail;
    },
    close: () =>
      new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      }),
  };
}

// ============================================================================
// CRIT-04: Network Bindings & Production Fail-Closed Environment Defaults
// ============================================================================

test('CRIT-04: HOST defaults to 127.0.0.1, RF_MSSQL_USER defaults empty, and loopback helpers classify hosts accurately', () => {
  const unsetEnv = loadEnvironment({
    NODE_ENV: 'development',
    HOST: undefined,
    RF_ALLOW_LIVE_WRITES: 'false',
    RF_MSSQL_USER: undefined,
    JWT_SECRET: undefined,
  });
  assert.equal(unsetEnv.HOST, '127.0.0.1');
  assert.equal(unsetEnv.RF_MSSQL_USER, '');

  const blankHostEnv = loadEnvironment({
    NODE_ENV: 'development',
    HOST: '   ',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: '',
  });
  assert.equal(blankHostEnv.HOST, '127.0.0.1');

  assert.equal(isLoopbackHost('127.0.0.1'), true);
  assert.equal(isLoopbackHost('localhost'), true);
  assert.equal(isLoopbackHost('::1'), true);
  assert.equal(isLoopbackHost('[::1]'), true);
  assert.equal(isLoopbackHost('0.0.0.0'), false);
  assert.equal(isLoopbackHost('192.168.1.50'), false);

  assert.equal(isLoopbackMssqlHost('127.0.0.1'), true);
  assert.equal(isLoopbackMssqlHost('localhost'), true);
  assert.equal(isLoopbackMssqlHost('.'), true);
  assert.equal(isLoopbackMssqlHost('(local)'), true);
  assert.equal(isLoopbackMssqlHost('::1'), true);
  assert.equal(isLoopbackMssqlHost('localhost\\SQLEXPRESS'), true);
  assert.equal(isLoopbackMssqlHost('.\\SQLEXPRESS'), true);
  assert.equal(isLoopbackMssqlHost('127.0.0.1\\SQLEXPRESS'), true);
  assert.equal(isLoopbackMssqlHost('10.0.0.25'), false);
  assert.equal(isLoopbackMssqlHost('db.internal.lan\\SQLEXPRESS'), false);
});

test('CRIT-04: loadEnvironment fails closed on missing or weak JWT_SECRET in production, live-write, or non-loopback host modes', () => {
  for (const badSecret of [undefined, '', 'short-secret-under-32-chars']) {
    assert.throws(
      () =>
        loadEnvironment({
          NODE_ENV: 'production',
          HOST: '127.0.0.1',
          RF_GAME_DRIVER: 'sandbox',
          RF_ALLOW_LIVE_WRITES: 'false',
          JWT_SECRET: badSecret,
        }),
      /production.*JWT_SECRET/i,
    );

    assert.throws(
      () =>
        loadEnvironment({
          NODE_ENV: 'development',
          HOST: '127.0.0.1',
          RF_GAME_DRIVER: 'sandbox',
          RF_ALLOW_LIVE_WRITES: 'true',
          JWT_SECRET: badSecret,
        }),
      /RF_ALLOW_LIVE_WRITES=true.*JWT_SECRET/i,
    );

    assert.throws(
      () =>
        loadEnvironment({
          NODE_ENV: 'development',
          HOST: '0.0.0.0',
          RF_GAME_DRIVER: 'sandbox',
          RF_ALLOW_LIVE_WRITES: 'false',
          JWT_SECRET: badSecret,
        }),
      /non-loopback HOST.*JWT_SECRET/i,
    );
  }

  const nonLoopbackOk = loadEnvironment({
    NODE_ENV: 'development',
    HOST: '0.0.0.0',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: STRONG_JWT_SECRET,
  });
  assert.equal(nonLoopbackOk.HOST, '0.0.0.0');
  assert.equal(nonLoopbackOk.JWT_SECRET, STRONG_JWT_SECRET);
});

test('CRIT-04: local loopback sandbox generates unique per-process ephemeral JWT_SECRET without hardcoded fallback', () => {
  const first = loadEnvironment({
    NODE_ENV: 'development',
    HOST: '127.0.0.1',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: undefined,
  });
  const second = loadEnvironment({
    NODE_ENV: 'test',
    HOST: 'localhost',
    RF_GAME_DRIVER: 'sandbox',
    RF_ALLOW_LIVE_WRITES: 'false',
    JWT_SECRET: '',
  });

  assert.match(first.JWT_SECRET, /^[0-9a-f]{64}$/);
  assert.notEqual(first.JWT_SECRET, LEGACY_HARDCODED_DEV_SECRET);
  assert.equal(first.JWT_SECRET, second.JWT_SECRET);

  // Spawn an isolated Node process to verify a distinct ephemeral secret is generated per process.
  const envModuleUrl = new URL('../configuration/environment.ts', import.meta.url).href;
  const childSecret = execFileSync(
    process.execPath,
    [
      ...process.execArgv,
      '-e',
      `import(${JSON.stringify(envModuleUrl)}).then((m) => process.stdout.write(m.loadEnvironment({ NODE_ENV: 'development', HOST: '127.0.0.1', RF_GAME_DRIVER: 'sandbox', RF_ALLOW_LIVE_WRITES: 'false', JWT_SECRET: undefined }).JWT_SECRET))`,
    ],
    {
      cwd: SERVICE_ROOT,
      env: {
        ...process.env,
        JWT_SECRET: '',
        NODE_ENV: 'development',
        HOST: '127.0.0.1',
        RF_GAME_DRIVER: 'sandbox',
        RF_ALLOW_LIVE_WRITES: 'false',
      },
      encoding: 'utf8',
    },
  ).trim();

  assert.match(childSecret, /^[0-9a-f]{64}$/);
  assert.notEqual(childSecret, first.JWT_SECRET);
  assert.notEqual(childSecret, LEGACY_HARDCODED_DEV_SECRET);
});

test('CRIT-04: production MSSQL rejects sa account and enforces TLS verification on non-loopback hosts', () => {
  // Reject RF_MSSQL_USER=sa (case-insensitive / whitespace) in production synaptix mode
  for (const saValue of ['sa', 'SA', ' sa ']) {
    assert.throws(
      () =>
        loadEnvironment({
          NODE_ENV: 'production',
          HOST: '127.0.0.1',
          JWT_SECRET: STRONG_JWT_SECRET,
          RF_GAME_DRIVER: 'synaptix',
          RF_MSSQL_HOST: '127.0.0.1',
          RF_MSSQL_USER: saValue,
        }),
      /RF_MSSQL_USER=sa/i,
    );
  }

  // Reject unencrypted non-loopback MSSQL in production
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'production',
        HOST: '127.0.0.1',
        JWT_SECRET: STRONG_JWT_SECRET,
        RF_GAME_DRIVER: 'synaptix',
        RF_MSSQL_HOST: '10.0.0.25',
        RF_MSSQL_USER: 'rfo_web_reader',
        RF_MSSQL_ENCRYPT: 'false',
        RF_MSSQL_TRUST_SERVER_CERTIFICATE: 'false',
      }),
    /non-loopback MSSQL host.*TLS/i,
  );

  // Reject encrypted non-loopback MSSQL with TrustServerCertificate=true in production
  assert.throws(
    () =>
      loadEnvironment({
        NODE_ENV: 'production',
        HOST: '127.0.0.1',
        JWT_SECRET: STRONG_JWT_SECRET,
        RF_GAME_DRIVER: 'synaptix',
        RF_MSSQL_HOST: 'db.prod.internal',
        RF_MSSQL_USER: 'rfo_web_reader',
        RF_MSSQL_ENCRYPT: 'true',
        RF_MSSQL_TRUST_SERVER_CERTIFICATE: 'true',
      }),
    /non-loopback MSSQL host.*TLS/i,
  );

  // Allow non-loopback MSSQL in production when encrypted AND certificate is verified
  const hardenedRemote = loadEnvironment({
    NODE_ENV: 'production',
    HOST: '127.0.0.1',
    JWT_SECRET: STRONG_JWT_SECRET,
    RF_GAME_DRIVER: 'synaptix',
    RF_MSSQL_HOST: 'db.prod.internal',
    RF_MSSQL_USER: 'rfo_web_reader',
    RF_MSSQL_ENCRYPT: 'true',
    RF_MSSQL_TRUST_SERVER_CERTIFICATE: 'false',
  });
  assert.equal(hardenedRemote.RF_MSSQL_ENCRYPT, true);
  assert.equal(hardenedRemote.RF_MSSQL_TRUST_SERVER_CERTIFICATE, false);

  // Allow local loopback MSSQL instance in production with non-sa user
  const localInstance = loadEnvironment({
    NODE_ENV: 'production',
    HOST: '127.0.0.1',
    JWT_SECRET: STRONG_JWT_SECRET,
    RF_GAME_DRIVER: 'synaptix',
    RF_MSSQL_HOST: 'localhost\\SQLEXPRESS',
    RF_MSSQL_USER: 'rfo_web_reader',
    RF_MSSQL_ENCRYPT: 'false',
    RF_MSSQL_TRUST_SERVER_CERTIFICATE: 'true',
  });
  assert.equal(localInstance.RF_MSSQL_HOST, 'localhost\\SQLEXPRESS');
});

// ============================================================================
// CRIT-03: Idempotency Lock Survives Early Client Disconnect & Replays 201
// ============================================================================

test('CRIT-03: idempotency lock survives premature res close during async mutation, persists 201, and replays identically', async () => {
  const platformDb = openSqliteDatabase(':memory:');
  runPlatformMigrations(platformDb);
  try {
    const middleware = createIdempotencyMiddleware(platformDb);
    const idempotencyKey = 'crit03-disconnect-order-001';
    const payload = { productId: 'prod_prem_1d', characterSerial: 1001, quantity: 1 };
    let executionCount = 0;

    let finishAsyncMutation!: () => void;
    const mutationGate = new Promise<void>((resolve) => {
      finishAsyncMutation = resolve;
    });

    // 1. First request acquires status_code = 0 reservation and begins async mutation
    const first = createMockMiddlewareExchange({
      actorId: 'usr_crit03',
      idempotencyKey,
      body: payload,
    });
    let asyncWorkPromise: Promise<void> | null = null;
    middleware(first.req, first.res, () => {
      executionCount += 1;
      asyncWorkPromise = (async () => {
        await mutationGate;
        first.res.status(201).json({
          success: true,
          data: { orderId: 'ord_crit03_once', executionCount },
        });
      })();
    });

    assert.equal(executionCount, 1);

    // 2. Client socket disconnects prematurely BEFORE res.json is called
    first.res.emit('close');

    // Reservation row must STILL exist with status_code = 0
    const inFlightRow = platformDb
      .prepare('SELECT status_code FROM idempotency_keys WHERE actor_id = ?')
      .get('usr_crit03') as { status_code: number } | undefined;
    assert.equal(inFlightRow?.status_code, 0);

    // 3. Retry while mutation is still executing must be blocked with 409 IDEMPOTENCY_IN_PROGRESS
    const concurrentRetry = createMockMiddlewareExchange({
      actorId: 'usr_crit03',
      idempotencyKey,
      body: payload,
    });
    let concurrentNextCalled = false;
    middleware(concurrentRetry.req, concurrentRetry.res, () => {
      concurrentNextCalled = true;
    });
    assert.equal(concurrentNextCalled, false);
    assert.equal(concurrentRetry.res.statusCode, 409);
    assert.equal(
      (concurrentRetry.getLastJsonBody() as JsonEnvelope)?.error?.code,
      'IDEMPOTENCY_IN_PROGRESS',
    );
    assert.equal(executionCount, 1);

    // 4. Async mutation completes after client disconnect and calls res.status(201).json(...)
    finishAsyncMutation();
    await asyncWorkPromise;

    const storedRow = platformDb
      .prepare('SELECT status_code, response_json FROM idempotency_keys WHERE actor_id = ?')
      .get('usr_crit03') as { status_code: number; response_json: string } | undefined;
    assert.equal(storedRow?.status_code, 201);
    assert.deepEqual(JSON.parse(storedRow!.response_json), {
      success: true,
      data: { orderId: 'ord_crit03_once', executionCount: 1 },
    });

    // 5. Subsequent retry with the same Idempotency-Key replays the exact 201 without re-executing
    const replay = createMockMiddlewareExchange({
      actorId: 'usr_crit03',
      idempotencyKey,
      body: payload,
    });
    let replayNextCalled = false;
    middleware(replay.req, replay.res, () => {
      replayNextCalled = true;
    });
    assert.equal(replayNextCalled, false);
    assert.equal(replay.res.statusCode, 201);
    assert.equal(replay.getResponseHeader('x-idempotent-replay'), 'true');
    assert.deepEqual(replay.getLastJsonBody(), {
      success: true,
      data: { orderId: 'ord_crit03_once', executionCount: 1 },
    });
    assert.equal(executionCount, 1);

    // 6. Deterministic 4xx response releases reservation cleanly for fresh retry
    const failingKey = 'crit03-4xx-release-002';
    const failReq = createMockMiddlewareExchange({
      actorId: 'usr_crit03',
      idempotencyKey: failingKey,
      body: payload,
    });
    middleware(failReq.req, failReq.res, () => {
      failReq.res.status(400).json({
        success: false,
        data: null,
        error: { code: 'INSUFFICIENT_CASH_POINTS', message: 'Insufficient Cash Points.' },
      });
    });
    const releasedRow = platformDb
      .prepare('SELECT status_code FROM idempotency_keys WHERE key LIKE ?')
      .get(`%:${failingKey}`) as { status_code: number } | undefined;
    assert.equal(releasedRow, undefined);
  } finally {
    platformDb.close();
  }
});

// ============================================================================
// CRIT-01: Live Password Recovery Confirm Cooldown, Session Revocation & Sentinel
// ============================================================================

test('CRIT-01: password-recovery/confirm enforces per-account cooldown, revokes all active sessions, sets sentinel, and clears cookie', async () => {
  const mock = await startMockAuthServer({ validRecoveryCode: 'REC-LIVE-999' });
  const srv = await startTestServer({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    SYNAPTIX_AUTH_API_URL: mock.url,
    SYNAPTIX_AUTH_API_TOKEN: 'test-token',
    RATE_LIMIT_AUTH_MAX: '100',
  });

  const testOrigin = 'http://localhost:5173';
  try {
    // 1. Trigger per-account loginFailureTracker cooldown with 5 invalid recovery attempts
    for (let attempt = 0; attempt < 5; attempt += 1) {
      const bad = await fetch(`${srv.baseUrl}/auth/password-recovery/confirm`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Origin: testOrigin },
        body: JSON.stringify({
          accountId: 'cooldownuser',
          code: `WRONG-${attempt}`,
          newPassword: 'RecoveredPass#2026',
        }),
      });
      assert.equal(bad.status, 400);
    }

    const hitsBeforeBlocked = mock.hits.resetPassword;
    const blocked = await fetch(`${srv.baseUrl}/auth/password-recovery/confirm`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({
        accountId: 'COOLDOWNUSER',
        code: 'WRONG-6',
        newPassword: 'RecoveredPass#2026',
      }),
    });
    const blockedJson = (await blocked.json()) as JsonEnvelope;
    assert.equal(blocked.status, 429);
    assert.equal(blockedJson.error?.code, 'RATE_LIMITED');
    const retryAfter = Number(blocked.headers.get('retry-after'));
    assert.ok(Number.isFinite(retryAfter) && retryAfter > 0);
    // Upstream must not be called while account is cooled down
    assert.equal(mock.hits.resetPassword, hitsBeforeBlocked);

    // 2. Log in live user twice to establish 2 active auth_sessions rows + cookie
    const login1 = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({ username: 'livehero', password: MOCK_ACCOUNT_PASSWORD }),
    });
    assert.equal(login1.status, 200);
    const login1Json = (await login1.json()) as JsonEnvelope<{
      csrfToken: string;
      accountId: string;
      token?: unknown;
    }>;
    assert.equal('token' in login1Json.data, false);
    const cookie1 = (login1.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
    const accountId = login1Json.data.accountId;

    const login2 = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({ username: 'livehero', password: MOCK_ACCOUNT_PASSWORD }),
    });
    assert.equal(login2.status, 200);

    // Seed a legacy non-sentinel hash to verify recovery overwrites it with the sentinel
    srv.ctx.platformDb
      .prepare('UPDATE platform_users SET password_hash = ? WHERE id = ?')
      .run('legacy$stale$local$hash', accountId);

    const activeBefore = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM auth_sessions WHERE account_id = ? AND revoked_at IS NULL')
      .get(accountId) as { cnt: number };
    assert.equal(activeBefore.cnt, 2);

    // 3. Confirm live password recovery
    const confirmRes = await fetch(`${srv.baseUrl}/auth/password-recovery/confirm`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Origin: testOrigin,
        Cookie: cookie1,
      },
      body: JSON.stringify({
        accountId: 'livehero',
        code: 'REC-LIVE-999',
        newPassword: 'BrandNewLive#2026',
      }),
    });
    const confirmJson = (await confirmRes.json()) as JsonEnvelope<{ reset: boolean }>;
    assert.equal(confirmRes.status, 200);
    assert.equal(confirmJson.data.reset, true);

    // Session cookie must be cleared
    const setCookieHeader = confirmRes.headers.get('set-cookie') ?? '';
    assert.ok(
      setCookieHeader.includes(`${srv.ctx.env.COOKIE_NAME}=;`),
      `Expected cleared session cookie, got: ${setCookieHeader}`,
    );
    assert.ok(
      /Expires=Thu, 01 Jan 1970 00:00:00 GMT/i.test(setCookieHeader) ||
        /Max-Age=0/i.test(setCookieHeader),
      `Expected expired cookie directive, got: ${setCookieHeader}`,
    );

    // ALL active auth_sessions rows must be revoked
    const activeAfter = srv.ctx.platformDb
      .prepare('SELECT COUNT(*) AS cnt FROM auth_sessions WHERE account_id = ? AND revoked_at IS NULL')
      .get(accountId) as { cnt: number };
    assert.equal(activeAfter.cnt, 0);

    // Local platform_users.password_hash must be overwritten with external auth sentinel
    const userRow = srv.ctx.platformDb
      .prepare('SELECT password_hash FROM platform_users WHERE id = ?')
      .get(accountId) as { password_hash: string };
    assert.equal(userRow.password_hash, EXTERNAL_SENTINEL);

    // Previously issued session cookie must now be rejected with 401
    const revokedCheck = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: { Cookie: cookie1 },
    });
    assert.equal(revokedCheck.status, 401);
  } finally {
    await srv.close();
    await mock.close();
  }
});

// ============================================================================
// CRIT-02: Wallet Mutex, Store Saga Crash Reconciler & Bounded Pending Lease
// ============================================================================

test('CRIT-02: withAccountWalletLock serializes concurrent same-account purchases and cleans up idle locks', async () => {
  const events: string[] = [];
  const delay = (ms: number) => new Promise<void>((resolve) => setTimeout(resolve, ms));

  await Promise.all([
    withAccountWalletLock('acct_alpha', async () => {
      events.push('alpha-1:start');
      await delay(35);
      events.push('alpha-1:end');
    }),
    withAccountWalletLock('acct_alpha', async () => {
      events.push('alpha-2:start');
      await delay(10);
      events.push('alpha-2:end');
    }),
    withAccountWalletLock('acct_beta', async () => {
      events.push('beta-1:start');
      await delay(5);
      events.push('beta-1:end');
    }),
  ]);

  // Same-account operations must never interleave
  assert.ok(events.indexOf('alpha-1:end') < events.indexOf('alpha-2:start'));
  // Different-account operation can run while alpha-1 holds its lock
  assert.ok(events.indexOf('beta-1:start') < events.indexOf('alpha-1:end'));
  // Zero memory leak after locks drain
  assert.equal(getActiveAccountWalletLockCount(), 0);

  // End-to-end concurrent distinct-key store checkout serialization: wallet can afford only 1 order
  const srv = await startTestServer();
  const testOrigin = 'http://localhost:5173';
  try {
    const loginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({ username: 'vanguard01', password: TEST_PLAYER_PASSWORD }),
    });
    assert.equal(loginRes.status, 200);
    const loginJson = (await loginRes.json()) as JsonEnvelope<{
      csrfToken: string;
      accountId: string;
      token?: unknown;
    }>;
    assert.equal('token' in loginJson.data, false);
    const cookie = (loginRes.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
    const csrfToken = loginJson.data.csrfToken;
    const accountId = loginJson.data.accountId;

    // Set exact balance for 1x prod_prem_1d (250 CC)
    srv.ctx.platformDb
      .prepare('UPDATE platform_users SET cash_points = 250 WHERE id = ?')
      .run(accountId);

    const charsRes = await fetch(`${srv.baseUrl}/account/characters`, {
      headers: { Cookie: cookie },
    });
    const charsJson = (await charsRes.json()) as JsonEnvelope<Array<{ serial: number }>>;
    const characterSerial = charsJson.data[0]!.serial;

    const [resA, resB] = await Promise.all([
      fetch(`${srv.baseUrl}/account/store/orders`, {
        method: 'POST',
        headers: {
          Cookie: cookie,
          Origin: testOrigin,
          'X-CSRF-Token': csrfToken,
          'Content-Type': 'application/json',
          'Idempotency-Key': 'crit02-concurrent-key-a',
        },
        body: JSON.stringify({ productId: 'prod_prem_1d', characterSerial, quantity: 1 }),
      }),
      fetch(`${srv.baseUrl}/account/store/orders`, {
        method: 'POST',
        headers: {
          Cookie: cookie,
          Origin: testOrigin,
          'X-CSRF-Token': csrfToken,
          'Content-Type': 'application/json',
          'Idempotency-Key': 'crit02-concurrent-key-b',
        },
        body: JSON.stringify({ productId: 'prod_prem_1d', characterSerial, quantity: 1 }),
      }),
    ]);

    const statuses = [resA.status, resB.status].sort((a, b) => a - b);
    assert.deepEqual(statuses, [201, 400]);

    const balanceRow = srv.ctx.platformDb
      .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
      .get(accountId) as { cash_points: number };
    assert.equal(balanceRow.cash_points, 0);
  } finally {
    await srv.close();
  }
});

test('CRIT-02: storeSagaReconciler fails stale INITIATED orders, refunds stale DEBITED/PENDING orders, and handles live refund failures', async () => {
  // 1. Sandbox reconciler: stale INITIATED -> FAILED; stale DEBITED & PENDING -> REFUNDED; fresh untouched
  const srv = await startTestServer();
  try {
    const accountId = 'usr_vanguard01';
    srv.ctx.platformDb
      .prepare('UPDATE platform_users SET cash_points = 500 WHERE id = ?')
      .run(accountId);

    const staleIso = new Date(Date.now() - 5 * 60_000).toISOString();
    const freshIso = new Date().toISOString();

    // Insert stale INITIATED (never debited) -> should become FAILED, no refund
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES (?, ?, 1001, 'AegisBlade', 'prod_prem_1d', 'Premium 1D', 1, 250, 'INITIATED', ?)`,
      )
      .run('ord_stale_init', accountId, staleIso);

    // Insert stale legacy PENDING -> should refund +300 CC and mark REFUNDED
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES (?, ?, 1001, 'AegisBlade', 'prod_prem_1d', 'Premium 1D', 1, 300, 'PENDING', ?)`,
      )
      .run('ord_stale_pending', accountId, staleIso);

    const pass1 = await srv.ctx.reconcileStoreSagas();
    assert.equal(pass1.failedInitiated, 1);
    assert.equal(pass1.refunded, 1);

    // Now insert stale DEBITED -> should refund +450 CC and mark REFUNDED
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES (?, ?, 1001, 'AegisBlade', 'prod_prem_1d', 'Premium 1D', 1, 450, 'DEBITED', ?)`,
      )
      .run('ord_stale_debited', accountId, staleIso);

    const pass2 = await srv.ctx.reconcileStoreSagas();
    assert.equal(pass2.refunded, 1);

    // Insert fresh INITIATED order (< 120s old) -> must NOT be reconciled
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES (?, ?, 1001, 'AegisBlade', 'prod_prem_1d', 'Premium 1D', 1, 250, 'INITIATED', ?)`,
      )
      .run('ord_fresh_init', accountId, freshIso);

    const pass3 = await srv.ctx.reconcileStoreSagas();
    assert.equal(pass3.scanned, 0);

    const getOrder = (id: string) =>
      srv.ctx.platformDb
        .prepare('SELECT status, failure_reason FROM store_orders WHERE id = ?')
        .get(id) as { status: string; failure_reason: string | null };

    assert.equal(getOrder('ord_stale_init').status, 'FAILED');
    assert.equal(getOrder('ord_stale_init').failure_reason, 'SAGA_INTERRUPTED_BEFORE_DEBIT');
    assert.equal(getOrder('ord_stale_pending').status, 'REFUNDED');
    assert.equal(getOrder('ord_stale_debited').status, 'REFUNDED');
    assert.equal(getOrder('ord_fresh_init').status, 'INITIATED');

    // Wallet should be 500 + 300 (PENDING) + 450 (DEBITED) = 1250 (INITIATED was not refunded)
    const walletRow = srv.ctx.platformDb
      .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
      .get(accountId) as { cash_points: number };
    assert.equal(walletRow.cash_points, 1250);
  } finally {
    await srv.close();
  }

  // 2. Live mode reconciler: upstream wallet refund success -> REFUNDED, upstream error -> RECONCILE_REQUIRED
  const mock = await startMockAuthServer({ initialCashBalance: 1000 });
  const liveDb = openSqliteDatabase(':memory:');
  runPlatformMigrations(liveDb);
  try {
    const liveEnv = loadEnvironment({
      NODE_ENV: 'test',
      HOST: '127.0.0.1',
      JWT_SECRET: STRONG_JWT_SECRET,
      RF_GAME_DRIVER: 'synaptix',
      RF_ALLOW_LIVE_WRITES: 'true',
      SYNAPTIX_AUTH_API_URL: mock.url,
      SYNAPTIX_AUTH_API_TOKEN: 'test-token',
    });
    const authClient = new SynaptixAuthClient(liveEnv);
    const reconciler = createStoreSagaReconciler({
      platformDb: liveDb,
      authClient,
      env: liveEnv,
    });

    const staleIso = new Date(Date.now() - 5 * 60_000).toISOString();
    liveDb
      .prepare(
        `INSERT INTO platform_users (
          id, account_serial, username, email, password_hash,
          cash_points, vote_points, account_status, created_at, updated_at
        ) VALUES ('usr_live_rec', 4150, 'livehero', 'livehero@test.local', ?, 1000, 0, 'ACTIVE', ?, ?)`,
      )
      .run(EXTERNAL_SENTINEL, staleIso, staleIso);

    liveDb
      .prepare(
        `INSERT INTO store_products (
          id, item_code, name, description, category, price_cash_points,
          stack_quantity, product_kind, duration_days, created_at
        ) VALUES ('prod_prem_1d', 'PREM1D', 'Premium 1D', '1-day premium pass', 1, 250, 1, 'PREMIUM', 1, ?)`,
      )
      .run(staleIso);

    // Refund succeeds -> REFUNDED
    liveDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES ('ord_live_ok', 'usr_live_rec', 4150, 'Hero', 'prod_prem_1d', 'Premium 1D', 1, 250, 'DEBITED', ?)`,
      )
      .run(staleIso);

    const okSummary = await reconciler.reconcileOnce();
    assert.equal(okSummary.refunded, 1);
    assert.equal(mock.hits.walletAdjustments.length, 1);
    assert.equal(mock.hits.walletAdjustments[0]!.delta, 250);
    assert.equal(
      mock.hits.walletAdjustments[0]!.reference_id,
      'store_saga_reconcile_refund:ord_live_ok',
    );
    const okOrder = liveDb
      .prepare('SELECT status FROM store_orders WHERE id = ?')
      .get('ord_live_ok') as { status: string };
    assert.equal(okOrder.status, 'REFUNDED');

    // Refund fails -> RECONCILE_REQUIRED (never leaves wallet permanently frozen)
    mock.setFailWalletRefund(true);
    liveDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES ('ord_live_fail', 'usr_live_rec', 4150, 'Hero', 'prod_prem_1d', 'Premium 1D', 1, 250, 'DEBITED', ?)`,
      )
      .run(staleIso);

    const failSummary = await reconciler.reconcileOnce();
    assert.equal(failSummary.reconcileRequired, 1);
    const failOrder = liveDb
      .prepare('SELECT status FROM store_orders WHERE id = ?')
      .get('ord_live_fail') as { status: string };
    assert.equal(failOrder.status, 'RECONCILE_REQUIRED');

    await reconciler.stop();
  } finally {
    liveDb.close();
    await mock.close();
  }
});

test('CRIT-02: stale (>120s) PENDING order no longer freezes hasPendingStoreOrder or /auth/me cash sync', async () => {
  const mock = await startMockAuthServer({ initialCashBalance: 9999 });
  const srv = await startTestServer({
    RF_GAME_DRIVER: 'synaptix',
    RF_ALLOW_LIVE_WRITES: 'true',
    SYNAPTIX_AUTH_API_URL: mock.url,
    SYNAPTIX_AUTH_API_TOKEN: 'test-token',
  });

  // Avoid real MSSQL queries in unit test while keeping live AuthServer billing sync intact
  srv.ctx.gameGateway.getCharactersByAccount = async () => [];

  const testOrigin = 'http://localhost:5173';
  try {
    const loginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({ username: 'livehero', password: MOCK_ACCOUNT_PASSWORD }),
    });
    assert.equal(loginRes.status, 200);
    const loginJson = (await loginRes.json()) as JsonEnvelope<{
      csrfToken: string;
      accountId: string;
      token?: unknown;
    }>;
    assert.equal('token' in loginJson.data, false);
    const cookie = (loginRes.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
    const accountId = loginJson.data.accountId;

    // Set stale cached balance and insert a stale (>120s) PENDING order
    srv.ctx.platformDb
      .prepare('UPDATE platform_users SET cash_points = 100 WHERE id = ?')
      .run(accountId);
    const staleIso = new Date(Date.now() - 5 * 60_000).toISOString();
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES ('ord_stale_freeze', ?, 4150, 'Hero', 'prod_prem_1d', 'Premium 1D', 1, 250, 'PENDING', ?)`,
      )
      .run(accountId, staleIso);

    // Bounded helper must ignore stale (>120s) PENDING orders
    assert.equal(hasActiveStoreSaga(srv.ctx.platformDb, accountId), false);

    // GET /auth/me must sync upstream cash_balance=9999 instead of freezing at 100
    const meRes = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: { Cookie: cookie },
    });
    assert.equal(meRes.status, 200);
    const meJson = (await meRes.json()) as JsonEnvelope<{ overview: { cashPoints: number } }>;
    assert.equal(meJson.data.overview.cashPoints, 9999);

    const syncedRow = srv.ctx.platformDb
      .prepare('SELECT cash_points FROM platform_users WHERE id = ?')
      .get(accountId) as { cash_points: number };
    assert.equal(syncedRow.cash_points, 9999);

    // Conversely, an active (<120s) DEBITED order pauses upstream overwrite during the short lease
    mock.setCashBalance(1234);
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO store_orders (
          id, account_id, character_serial, character_name, product_id, product_name,
          quantity, total_cash_points, status, created_at
        ) VALUES ('ord_active_lease', ?, 4150, 'Hero', 'prod_prem_1d', 'Premium 1D', 1, 250, 'DEBITED', ?)`,
      )
      .run(accountId, new Date().toISOString());

    assert.equal(hasActiveStoreSaga(srv.ctx.platformDb, accountId), true);

    const meDuringLease = await fetch(`${srv.baseUrl}/auth/me`, {
      headers: { Cookie: cookie },
    });
    assert.equal(meDuringLease.status, 200);
    const leaseJson = (await meDuringLease.json()) as JsonEnvelope<{
      overview: { cashPoints: number };
    }>;
    assert.equal(leaseJson.data.overview.cashPoints, 9999);
  } finally {
    await srv.close();
    await mock.close();
  }
});

// Ensure unused path import isn't left behind if refactored; sanity check SERVICE_ROOT
test('CRIT-04: SERVICE_ROOT resolves to platform-api package directory', () => {
  assert.equal(path.basename(SERVICE_ROOT), 'platform-api');
});
