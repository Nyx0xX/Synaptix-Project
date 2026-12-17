import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { performance } from 'node:perf_hooks';
import test from 'node:test';
import { ItemCategory } from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { loadEnvironment, parseTrustProxySetting } from '../configuration/environment.js';
import {
  EXTERNAL_AUTH_PASSWORD_SENTINEL,
  hashPassword,
  MAX_PASSWORD_BYTES,
  PBKDF2_ITERATIONS,
  verifyPassword,
} from '../database/passwordHashing.js';
import {
  getCatalogTotalCount,
  ItemCodeDecoder,
  warmCatalogIndexAsync,
} from '../game-integration/itemCodeDecoder.js';
import {
  BoundedAsyncSemaphore,
  buildCharacterDetailsConsolidatedSql,
  buildPublicArmoryLookupSql,
  MSSQL_POOL_MAX,
  SQLCMD_MAX_BUFFER_BYTES,
  SQLCMD_MAX_CONCURRENT,
  SQLCMD_MAX_QUEUE,
  SQLCMD_TIMEOUT_MS,
} from '../game-integration/mssqlGameDriver.js';
import { ServerDisplayReader } from '../game-integration/serverDisplayReader.js';
import { normalizeRateLimitIp } from '../middlewares/rateLimiter.js';
import { AppError } from '../middlewares/responseEnvelope.js';

const TEST_JWT_SECRET = 'phase2-security-perf-jwt-secret-0123456789-abcdef';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const TEST_ORIGIN = 'http://localhost:5173';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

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

  const server = await new Promise<http.Server>((resolve) => {
    const s = ctx.app.listen(0, '127.0.0.1', () => resolve(s));
  });
  const port = (server.address() as AddressInfo).port;

  return {
    baseUrl: `http://127.0.0.1:${port}/api/v1`,
    port,
    ctx,
    close: async () => {
      server.closeAllConnections?.();
      await new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      });
      await ctx.close();
    },
  };
}

function extractSessionCookie(res: Response): { header: string; value: string } {
  const raw = res.headers.get('set-cookie') ?? '';
  const pair = raw.split(';')[0] ?? '';
  const eqIdx = pair.indexOf('=');
  const value = eqIdx > 0 ? decodeURIComponent(pair.slice(eqIdx + 1)) : '';
  return { header: pair, value };
}

test('[HIGH-01 & HIGH-03] Cookie-only auth, CSRF double-submit + Origin enforcement, and production __Host- cookie', async () => {
  // Production COOKIE_NAME resolution
  const prodEnv = loadEnvironment({
    NODE_ENV: 'production',
    JWT_SECRET: TEST_JWT_SECRET,
    COOKIE_NAME: '',
    CORS_ORIGIN: 'https://reforgedfaith.example',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
    SYNAPTIX_AUTH_API_TOKEN: 'prod-token-placeholder',
  });
  assert.equal(prodEnv.COOKIE_NAME, '__Host-rfo_session');

  const prodLegacyDefaultEnv = loadEnvironment({
    NODE_ENV: 'production',
    JWT_SECRET: TEST_JWT_SECRET,
    COOKIE_NAME: 'rfo_session',
    CORS_ORIGIN: 'https://reforgedfaith.example',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
    SYNAPTIX_AUTH_API_TOKEN: 'prod-token-placeholder',
  });
  assert.equal(prodLegacyDefaultEnv.COOKIE_NAME, '__Host-rfo_session');

  const srv = await startTestServer();
  try {
    // 1. Login omits raw `token`, returns `csrfToken`, sets HttpOnly cookie
    const loginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'vanguard01', password: TEST_PLAYER_PASSWORD }),
    });
    assert.equal(loginRes.status, 200);
    const loginJson = (await loginRes.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal(loginJson.success, true);
    assert.equal('token' in loginJson.data, false, 'Login response must not expose raw JWT token');
    assert.equal(typeof loginJson.data['csrfToken'], 'string');
    assert.ok((loginJson.data['csrfToken'] as string).length >= 16);

    const setCookieHeader = loginRes.headers.get('set-cookie') ?? '';
    assert.match(setCookieHeader, /HttpOnly/i);
    const { header: cookieHeader, value: rawJwt } = extractSessionCookie(loginRes);
    assert.ok(rawJwt.length > 20);
    const csrfToken = loginJson.data['csrfToken'] as string;

    // 2. GET /auth/session omits raw `token` and returns `csrfToken`
    const sessionRes = await fetch(`${srv.baseUrl}/auth/session`, {
      headers: { Cookie: cookieHeader },
    });
    assert.equal(sessionRes.status, 200);
    const sessionJson = (await sessionRes.json()) as JsonEnvelope<{
      authenticated: boolean;
      session: Record<string, unknown> | null;
    }>;
    assert.equal(sessionJson.data.authenticated, true);
    assert.ok(sessionJson.data.session);
    assert.equal('token' in sessionJson.data.session, false);
    assert.equal(sessionJson.data.session['csrfToken'], csrfToken);

    // 3. Authorization: Bearer is rejected on user routes
    const bearerSessionRes = await fetch(`${srv.baseUrl}/auth/session`, {
      headers: { Authorization: `Bearer ${rawJwt}` },
    });
    assert.equal(bearerSessionRes.status, 200);
    const bearerSessionJson = (await bearerSessionRes.json()) as JsonEnvelope<{
      authenticated: boolean;
    }>;
    assert.equal(bearerSessionJson.data.authenticated, false);

    const bearerProtectedRes = await fetch(`${srv.baseUrl}/account/overview`, {
      headers: { Authorization: `Bearer ${rawJwt}` },
    });
    assert.equal(bearerProtectedRes.status, 401);

    // 4. Mutating request without Origin/Referer rejected 403
    const noOriginRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: { Cookie: cookieHeader, 'X-CSRF-Token': csrfToken },
    });
    assert.equal(noOriginRes.status, 403);
    const noOriginJson = (await noOriginRes.json()) as JsonEnvelope;
    assert.equal(noOriginJson.error?.code, 'CSRF_ORIGIN_MISSING');

    // 5. Mutating request with foreign Origin rejected 403
    const badOriginRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: {
        Cookie: cookieHeader,
        Origin: 'https://evil.attacker.invalid',
        'X-CSRF-Token': csrfToken,
      },
    });
    assert.equal(badOriginRes.status, 403);
    const badOriginJson = (await badOriginRes.json()) as JsonEnvelope;
    assert.equal(badOriginJson.error?.code, 'CSRF_ORIGIN_MISMATCH');

    // 6. Missing X-CSRF-Token rejected 403
    const missingCsrfRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: { Cookie: cookieHeader, Origin: TEST_ORIGIN },
    });
    assert.equal(missingCsrfRes.status, 403);
    const missingCsrfJson = (await missingCsrfRes.json()) as JsonEnvelope;
    assert.equal(missingCsrfJson.error?.code, 'CSRF_TOKEN_INVALID');

    // 7. Mismatched X-CSRF-Token rejected 403
    const wrongCsrfRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: {
        Cookie: cookieHeader,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': 'forged-csrf-token-value',
      },
    });
    assert.equal(wrongCsrfRes.status, 403);
    const wrongCsrfJson = (await wrongCsrfRes.json()) as JsonEnvelope;
    assert.equal(wrongCsrfJson.error?.code, 'CSRF_TOKEN_INVALID');

    // 8. Valid cookie + Origin + X-CSRF-Token succeeds on /auth/refresh and omits raw `token`
    const refreshRes = await fetch(`${srv.baseUrl}/auth/refresh`, {
      method: 'POST',
      headers: {
        Cookie: cookieHeader,
        Origin: TEST_ORIGIN,
        'X-CSRF-Token': csrfToken,
      },
    });
    assert.equal(refreshRes.status, 200);
    const refreshJson = (await refreshRes.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal(refreshJson.success, true);
    assert.equal('token' in refreshJson.data, false);
    assert.equal(typeof refreshJson.data['csrfToken'], 'string');
    assert.notEqual(refreshJson.data['csrfToken'], csrfToken, 'Refresh rotates session/CSRF token');

    // 9. Register omits raw `token` and returns `csrfToken`
    const regRes = await fetch(`${srv.baseUrl}/auth/register`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({
        username: 'p2user99',
        email: 'p2user99@reforgedfaith.example',
        password: 'ValidPass#2026',
      }),
    });
    assert.equal(regRes.status, 201);
    const regJson = (await regRes.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal('token' in regJson.data, false);
    assert.equal(typeof regJson.data['csrfToken'], 'string');
  } finally {
    await srv.close();
  }
});

test('[HIGH-02] Async PBKDF2 210k KDF, legacy 100k compat, >128-byte cap, and external sentinel upsert', async () => {
  // 1. Async 210k hash and verification
  const hashPromise = hashPassword('StrongPass#2026');
  assert.ok(hashPromise instanceof Promise, 'hashPassword must be async');
  const hash210k = await hashPromise;
  assert.ok(
    hash210k.startsWith(`pbkdf2$${PBKDF2_ITERATIONS}$`),
    `Expected pbkdf2$${PBKDF2_ITERATIONS}$ prefix, got ${hash210k.slice(0, 24)}`,
  );
  assert.equal(await verifyPassword('StrongPass#2026', hash210k), true);
  assert.equal(await verifyPassword('WrongPass#2026', hash210k), false);

  // 2. Legacy 100k hash still verifies
  const legacySalt = crypto.randomBytes(16).toString('hex');
  const legacyDerived = crypto
    .pbkdf2Sync('LegacyPass#2026', legacySalt, 100_000, 64, 'sha512')
    .toString('hex');
  const legacyHash = `pbkdf2$100000$${legacySalt}$${legacyDerived}`;
  assert.equal(await verifyPassword('LegacyPass#2026', legacyHash), true);
  assert.equal(await verifyPassword('NotLegacy#2026', legacyHash), false);

  // 3. Rejects > 128-byte passwords and $external$ sentinels
  const oversized = 'A'.repeat(MAX_PASSWORD_BYTES + 1);
  await assert.rejects(
    () => hashPassword(oversized),
    (err: unknown) => err instanceof AppError && err.statusCode === 400 && err.code === 'PASSWORD_TOO_LONG',
  );
  assert.equal(await verifyPassword(oversized, hash210k), false);
  assert.equal(await verifyPassword('anything', EXTERNAL_AUTH_PASSWORD_SENTINEL), false);
  assert.equal(await verifyPassword('anything', '$external$custom$v1'), false);

  // 4. Live login upsert writes $external$synaptix-auth$v1 without PBKDF2 delay
  const mockAuthServer = http.createServer((req, res) => {
    if (req.method === 'POST' && req.url === '/api/v1/client/login') {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          session_token: 'mock-lobby-session-token',
          account_serial: 77415,
          account_id: 'livehero01',
          is_staff: false,
          billing_type: 0,
          cash_balance: 2500,
          worlds: [],
        }),
      );
      return;
    }
    if (req.method === 'POST' && req.url === '/api/v1/client/logout') {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: true }));
      return;
    }
    res.writeHead(404, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ ok: false, error: 'not_found' }));
  });
  await new Promise<void>((resolve) => mockAuthServer.listen(0, '127.0.0.1', () => resolve()));
  const mockAuthPort = (mockAuthServer.address() as AddressInfo).port;

  const srv = await startTestServer({
    RF_GAME_DRIVER: 'synaptix',
    SYNAPTIX_AUTH_API_URL: `http://127.0.0.1:${mockAuthPort}`,
    SYNAPTIX_AUTH_API_TOKEN: 'test-internal-auth-token',
    SEED_DEV_DATA: 'false',
  });
  try {
    const t0 = performance.now();
    const loginRes = await fetch(`${srv.baseUrl}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'livehero01', password: 'LivePassword#2026' }),
    });
    const elapsedMs = performance.now() - t0;
    assert.equal(loginRes.status, 200);

    const stored = srv.ctx.platformDb
      .prepare('SELECT password_hash, account_serial FROM platform_users WHERE username = ?')
      .get('livehero01') as { password_hash: string; account_serial: number } | undefined;
    assert.ok(stored, 'Expected livehero01 to be upserted into platform_users');
    assert.equal(stored.password_hash, EXTERNAL_AUTH_PASSWORD_SENTINEL);
    assert.equal(stored.account_serial, 77415);
    assert.ok(
      elapsedMs < 500,
      `Live login upsert should not incur PBKDF2 delay (took ${elapsedMs.toFixed(1)} ms)`,
    );
  } finally {
    await srv.close();
    await new Promise<void>((resolve) => mockAuthServer.close(() => resolve()));
  }
});

test('[HIGH-04] TRUST_PROXY safety, IPv6 /64 normalization, and live IP firewall HTTP + SSE eviction', async () => {
  // 1. parseTrustProxySetting defaults false and never returns blind true
  const defaultEnv = loadEnvironment({ NODE_ENV: 'test', JWT_SECRET: TEST_JWT_SECRET, TRUST_PROXY: '' });
  assert.equal(defaultEnv.TRUST_PROXY, 'false');
  assert.equal(parseTrustProxySetting(defaultEnv.TRUST_PROXY), false);
  assert.equal(parseTrustProxySetting(''), false);
  assert.equal(parseTrustProxySetting('false'), false);
  assert.equal(parseTrustProxySetting('0'), false);
  assert.equal(parseTrustProxySetting('true', { nodeEnv: 'test' }), 1);
  assert.throws(() => parseTrustProxySetting('true', { nodeEnv: 'production' }), /TRUST_PROXY=true/);
  assert.equal(parseTrustProxySetting('2', { nodeEnv: 'production' }), 2);
  assert.deepEqual(
    parseTrustProxySetting('loopback, 10.0.0.0/8', { nodeEnv: 'production' }),
    ['loopback', '10.0.0.0/8'],
  );

  // 2. normalizeRateLimitIp groups IPv6 by /64 and unwraps ::ffff: IPv4-mapped
  const v6a = normalizeRateLimitIp('2001:db8:abcd:12::1');
  const v6b = normalizeRateLimitIp('2001:0db8:abcd:0012:ffff:1234:5678:9999');
  assert.equal(v6a, '2001:0db8:abcd:0012::/64');
  assert.equal(v6a, v6b);
  assert.equal(normalizeRateLimitIp('::ffff:198.51.100.7'), '198.51.100.7');

  // 3. ipFirewall blocks HTTP with 403 IP_BLOCKED and immediately evicts open SSE streams
  const srv = await startTestServer();
  try {
    let sseClosed = false;
    let sseConnectedStatus = 0;
    let sseGotInitialEvent = false;

    const ssePromise = new Promise<void>((resolve, reject) => {
      const req = http.get(`http://127.0.0.1:${srv.port}/api/v1/public/stream`, (res) => {
        sseConnectedStatus = res.statusCode ?? 0;
        res.setEncoding('utf8');
        res.on('data', (chunk: string) => {
          if (chunk.includes('event: status')) {
            sseGotInitialEvent = true;
            resolve();
          }
        });
        res.on('end', () => {
          sseClosed = true;
        });
        res.on('close', () => {
          sseClosed = true;
        });
      });
      req.on('error', (err) => {
        if (!sseGotInitialEvent) reject(err);
        sseClosed = true;
      });
    });

    await ssePromise;
    assert.equal(sseConnectedStatus, 200);
    assert.equal(sseGotInitialEvent, true);
    assert.equal(sseClosed, false);

    // Add CIDR block covering 127.0.0.1 and reload firewall
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO firewall_ip_blocks (ip_cidr, reason, expires_at, created_at)
         VALUES (?, ?, NULL, ?)`,
      )
      .run('127.0.0.1/32', 'Phase 2 firewall regression test', new Date().toISOString());

    const activeRuleCount = srv.ctx.ipFirewall.reload();
    assert.ok(activeRuleCount >= 1);

    // Wait briefly for socket close event propagation
    await new Promise<void>((resolve) => setTimeout(resolve, 100));
    assert.equal(sseClosed, true, 'Open SSE stream must be evicted immediately on IP block');

    // Subsequent HTTP request is blocked with 403 IP_BLOCKED
    const blockedRes = await fetch(`${srv.baseUrl}/public/server-status`);
    assert.equal(blockedRes.status, 403);
    const blockedJson = (await blockedRes.json()) as JsonEnvelope;
    assert.equal(blockedJson.error?.code, 'IP_BLOCKED');

    // Removing the block restores access
    srv.ctx.platformDb.prepare('DELETE FROM firewall_ip_blocks WHERE ip_cidr = ?').run('127.0.0.1/32');
    srv.ctx.ipFirewall.reload();
    const unblockedRes = await fetch(`${srv.baseUrl}/public/server-status`);
    assert.equal(unblockedRes.status, 200);
  } finally {
    await srv.close();
  }
});

test('[HIGH-05] GET /api/v1/public/stream emits X-Accel-Buffering: no and shares single async read across simultaneous subscribers', async () => {
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), 'rfo-phase2-sse-'));
  const iniPath = path.join(tempDir, 'ServerDisplay.ini');
  fs.writeFileSync(
    iniPath,
    [
      '[SERVICE]',
      'Open=1',
      'Service=1',
      'MaxUser=2532',
      '[USER]',
      'Total=415',
      'Bellato=140',
      'Cora=145',
      'Accretia=130',
    ].join('\n'),
    'utf8',
  );

  let readAsyncCalls = 0;
  let intervalSpawns = 0;
  const originalReadAsync = ServerDisplayReader.prototype.readAsync;
  const originalSetInterval = globalThis.setInterval;

  ServerDisplayReader.prototype.readAsync = function patchedReadAsync() {
    readAsyncCalls += 1;
    return originalReadAsync.call(this);
  };

  const srv = await startTestServer({
    SERVER_DISPLAY_INI_PATH: iniPath,
    SSE_MAX_CONCURRENT_PER_IP: '10',
  });

  globalThis.setInterval = ((...args: Parameters<typeof setInterval>) => {
    intervalSpawns += 1;
    return originalSetInterval(...args);
  }) as typeof setInterval;

  const openRequests: http.ClientRequest[] = [];
  try {
    const connectSubscriber = () =>
      new Promise<{ headers: http.IncomingHttpHeaders; firstChunk: string }>((resolve, reject) => {
        const req = http.get(`http://127.0.0.1:${srv.port}/api/v1/public/stream`, (res) => {
          res.setEncoding('utf8');
          let resolved = false;
          res.on('data', (chunk: string) => {
            if (!resolved && chunk.includes('event: status')) {
              resolved = true;
              resolve({ headers: res.headers, firstChunk: chunk });
            }
          });
        });
        req.on('error', reject);
        openRequests.push(req);
      });

    // Connect 3 simultaneous SSE subscribers
    const subscribers = await Promise.all([
      connectSubscriber(),
      connectSubscriber(),
      connectSubscriber(),
    ]);

    for (const sub of subscribers) {
      assert.equal(sub.headers['x-accel-buffering'], 'no');
      assert.match(String(sub.headers['content-type']), /text\/event-stream/i);
      assert.ok(sub.firstChunk.includes('event: status'));
    }

    // All 3 simultaneous subscribers share a single broadcast timer & single-flight frame build
    assert.equal(
      intervalSpawns,
      1,
      `Expected 1 shared singleton SSE broadcast interval across 3 concurrent clients, observed ${intervalSpawns}`,
    );
    assert.equal(
      readAsyncCalls,
      1,
      `Expected 1 shared async INI read across 3 concurrent SSE clients, observed ${readAsyncCalls}`,
    );
  } finally {
    for (const req of openRequests) {
      req.destroy();
    }
    globalThis.setInterval = originalSetInterval;
    ServerDisplayReader.prototype.readAsync = originalReadAsync;
    await srv.close();
    fs.rmSync(tempDir, { recursive: true, force: true });
  }
});

test('[HIGH-06] Async pre-indexed 72,831-item catalog searches in < 5 ms and MSSQL queries are SARGable & bounded', async () => {
  // 1. Async warmup loads all 72,831 catalog items
  const env = loadEnvironment({ NODE_ENV: 'test' });
  await warmCatalogIndexAsync(env.CATALOG_DIR);

  const totalCount = getCatalogTotalCount(env.CATALOG_DIR);
  assert.equal(totalCount, 72_831, `Expected 72,831 catalog items, got ${totalCount}`);

  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);
  await decoder.warmCatalogIndexAsync();
  assert.equal(decoder.getCatalogTotalCount(), 72_831);

  // Warm V8 JIT once, then measure every representative query
  const benchmarkQueries = [
    'iw',
    'iy',
    'sword',
    'relic',
    'iyelf01',
    'bellato',
    'potion',
    'shield',
  ];
  for (const q of benchmarkQueries) {
    decoder.searchCatalogItems(q, 20);
  }

  let maxMeasuredMs = 0;
  let totalMeasuredMs = 0;
  for (const q of benchmarkQueries) {
    const start = performance.now();
    const hits = decoder.searchCatalogItems(q, 20);
    const elapsedMs = performance.now() - start;
    totalMeasuredMs += elapsedMs;
    if (elapsedMs > maxMeasuredMs) maxMeasuredMs = elapsedMs;

    assert.ok(hits.length > 0, `Expected search hits for '${q}'`);
    assert.ok(
      elapsedMs < 5,
      `Catalog search for '${q}' took ${elapsedMs.toFixed(3)} ms (must be < 5 ms)`,
    );
  }

  // Exact code hit ranked #1
  const exactHits = decoder.searchCatalogItems('iyelf01', 10);
  assert.equal(exactHits[0]?.code.toLowerCase(), 'iyelf01');

  // Category-filtered search (3-arg overload) returns only matching category in < 5 ms
  const catStart = performance.now();
  const weaponSwords = decoder.searchCatalogItems('sword', ItemCategory.WEAPON, 15);
  const catElapsedMs = performance.now() - catStart;
  assert.ok(weaponSwords.length > 0);
  assert.ok(weaponSwords.every((item) => item.category === ItemCategory.WEAPON));
  assert.ok(
    catElapsedMs < 5,
    `Category-filtered catalog search took ${catElapsedMs.toFixed(3)} ms (must be < 5 ms)`,
  );

  // Verify backward-compatible 2-arg call still works identically
  const twoArgHits = decoder.searchCatalogItems('iw', 10);
  assert.equal(twoArgHits.length, 10);
  assert.ok(twoArgHits.every((item) => item.code.toLowerCase().startsWith('iw')));

  // 2. MSSQL bounded configuration constants
  assert.equal(SQLCMD_TIMEOUT_MS, 5_000);
  assert.equal(SQLCMD_MAX_BUFFER_BYTES, 2 * 1024 * 1024);
  assert.equal(SQLCMD_MAX_CONCURRENT, 6);
  assert.equal(SQLCMD_MAX_QUEUE, 32);
  assert.equal(MSSQL_POOL_MAX, 24);

  // 3. SARGable Armory tbl_base lookup SQL (zero LOWER/LTRIM/RTRIM wrapping b.Name)
  const armorySql = buildPublicArmoryLookupSql('RF_WORLD', 'TestHero');
  const expectedHex = Buffer.from('TestHero', 'utf8').toString('hex');
  assert.ok(
    armorySql.includes(`b.Name = CAST(0x${expectedHex} AS VARCHAR(64))`),
    'Armory lookup must use SARGable b.Name = CAST(0x<hex> AS VARCHAR(64))',
  );
  assert.equal(/LOWER\s*\(/i.test(armorySql), false, 'Armory lookup must not wrap b.Name in LOWER()');
  assert.equal(/LTRIM\s*\(/i.test(armorySql), false, 'Armory lookup must not wrap b.Name in LTRIM()');
  assert.equal(/RTRIM\s*\(/i.test(armorySql), false, 'Armory lookup must not wrap b.Name in RTRIM()');
  assert.throws(() => buildPublicArmoryLookupSql('RF_WORLD; DROP TABLE tbl_base', 'TestHero'));

  // 4. Consolidated 1-query getCharacterDetails SQL
  const consolidatedSql = buildCharacterDetailsConsolidatedSql('RF_WORLD', true);
  assert.match(consolidatedSql, /FOR JSON PATH,\s*WITHOUT_ARRAY_WRAPPER/i);
  assert.match(consolidatedSql, /\)\s*AS\s+result\b/i);
  assert.ok(consolidatedSql.includes('[RF_WORLD].[dbo].[tbl_base]'));
  assert.ok(consolidatedSql.includes('[RF_WORLD].[dbo].[tbl_general]'));
  assert.ok(consolidatedSql.includes('[RF_WORLD].[dbo].[tbl_inven]'));
  assert.ok(consolidatedSql.includes('[RF_WORLD].[dbo].[tbl_AccountTrunk]'));
  assert.ok(consolidatedSql.includes('[RF_WORLD].[dbo].[tbl_Synaptix_DB_ModMountSystem]'));
  assert.ok(consolidatedSql.includes('@serial'));
  assert.ok(consolidatedSql.includes('@accountSerial'));

  // 5. 6-slot FIFO semaphore caps concurrency at 6 and rejects overflow (> 32 queued) with 503 GAME_DB_BUSY
  const sem = new BoundedAsyncSemaphore(6, 32);
  const releases: Array<() => void> = [];
  const executionOrder: number[] = [];

  // Occupy all 6 active slots + all 32 queue slots = 38 in-flight tasks
  const tasks: Array<Promise<void>> = [];
  for (let i = 0; i < 38; i += 1) {
    tasks.push(
      sem.run(async () => {
        executionOrder.push(i);
        assert.ok(sem.getActiveCount() <= 6, 'Active concurrency must never exceed 6');
        await new Promise<void>((resolve) => {
          releases.push(resolve);
        });
      }),
    );
  }

  assert.equal(sem.getActiveCount(), 6);
  assert.equal(sem.getQueuedCount(), 32);

  // 39th concurrent call must reject immediately with 503 GAME_DB_BUSY
  await assert.rejects(
    () => sem.run(async () => 'should-reject'),
    (err: unknown) => err instanceof AppError && err.statusCode === 503 && err.code === 'GAME_DB_BUSY',
  );

  // Drain all 38 tasks in FIFO order
  while (releases.length > 0 || sem.getActiveCount() > 0 || sem.getQueuedCount() > 0) {
    const fn = releases.shift();
    if (fn) fn();
    await new Promise<void>((resolve) => setImmediate(resolve));
  }
  await Promise.all(tasks);

  assert.equal(sem.getActiveCount(), 0);
  assert.equal(sem.getQueuedCount(), 0);
  assert.deepEqual(
    executionOrder,
    Array.from({ length: 38 }, (_, i) => i),
    'Semaphore must grant queued slots in strict FIFO order',
  );

  // Ensure benchmark summary stays well below threshold
  const avgMs = totalMeasuredMs / benchmarkQueries.length;
  assert.ok(
    avgMs < 2,
    `Average catalog search latency ${avgMs.toFixed(3)} ms (max ${maxMeasuredMs.toFixed(3)} ms) exceeded target`,
  );
});
