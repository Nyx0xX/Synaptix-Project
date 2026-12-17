import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import { DatabaseSync } from 'node:sqlite';
import test from 'node:test';
import jwt from 'jsonwebtoken';
import {
  CatalogItemSearchResponseSchema,
  CreateNewsDispatchSchema,
  isSafeNewsCoverImageUrl,
  NewsArticleSchema,
  NewsCoverImageUrlSchema,
  UpdateNewsDispatchSchema,
} from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';
import { runPlatformMigrations } from '../database/migrations.js';
import { sha256Hex } from '../database/passwordHashing.js';
import { recordAuditLog, verifyAuditLogChain } from '../modules/auditHelper.js';

const TEST_JWT_SECRET = 'phase3-audit-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';
const TEST_ORIGIN = 'http://localhost:5173';

interface JsonEnvelope<T = unknown> {
  success: boolean;
  data: T;
  error: { code: string; message: string } | null;
  timestamp: string;
}

interface TestSession {
  cookie: string;
  csrfToken: string;
  headers: () => Record<string, string>;
  mutatingHeaders: (extra?: Record<string, string>) => Record<string, string>;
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

async function loginAs(
  baseUrl: string,
  username: string,
  password: string,
): Promise<TestSession> {
  const res = await fetch(`${baseUrl}/auth/login`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
    body: JSON.stringify({ username, password }),
  });
  assert.equal(res.status, 200, `Login failed for ${username}: HTTP ${res.status}`);
  const body = (await res.json()) as JsonEnvelope<{ csrfToken: string }>;
  const cookie = (res.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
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

/**
 * Distinguishes a true full-table SCAN from an index-ordered SCAN
 * (e.g. `SCAN item_distributions USING INDEX idx_item_distributions_created_at`).
 */
function hasFullTableScan(planDetails: string[]): boolean {
  return planDetails.some(
    (detail) =>
      /\bSCAN\b/i.test(detail) &&
      !/\bUSING\s+(?:COVERING\s+)?INDEX\b/i.test(detail) &&
      !/\bUSING\s+INTEGER\s+PRIMARY\s+KEY\b/i.test(detail),
  );
}

function hasTempBTree(planDetails: string[]): boolean {
  return planDetails.some((detail) => /\bUSE\s+TEMP\s+B-TREE\b/i.test(detail));
}

function getQueryPlan(db: DatabaseSync, sql: string, params: Array<string | number | null>): string[] {
  const rows = db
    .prepare(`EXPLAIN QUERY PLAN ${sql}`)
    .all(...params) as Array<{ detail: string }>;
  return rows.map((r) => r.detail);
}

// ---------------------------------------------------------------------------
// 1. EXPLAIN QUERY PLAN Gate (Pentest Report Section 4.2 / MED-04)
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-04]: EXPLAIN QUERY PLAN gate verifies zero full-table SCAN and zero USE TEMP B-TREE on all hot queries', () => {
  const db = new DatabaseSync(':memory:');
  try {
    runPlatformMigrations(db);

    const nowBase = Date.parse('2026-12-17T00:00:00.000Z');
    const insertUser = db.prepare(
      `INSERT INTO platform_users (
        id, username, email, password_hash, account_serial, created_at, updated_at
      ) VALUES (?, ?, ?, 'hash', ?, ?, ?)`,
    );
    const insertSession = db.prepare(
      `INSERT INTO auth_sessions (
        id, account_id, token_hash, expires_at, created_at
      ) VALUES (?, ?, ?, ?, ?)`,
    );
    const insertProduct = db.prepare(
      `INSERT INTO store_products (
        id, item_code, name, description, category, price_cash_points, stack_quantity, created_at
      ) VALUES (?, ?, ?, 'desc', 0, 100, 1, ?)`,
    );
    const insertOrder = db.prepare(
      `INSERT INTO store_orders (
        id, account_id, character_serial, character_name, product_id, product_name,
        quantity, total_cash_points, status, created_at
      ) VALUES (?, ?, 2001, 'Aurelia', ?, 'Prod', 1, 100, 'DELIVERED', ?)`,
    );
    const insertTicket = db.prepare(
      `INSERT INTO support_tickets (
        id, account_id, username, category, subject, description, status, priority,
        discord_channel_id, created_at, updated_at
      ) VALUES (?, ?, ?, 'BUG_REPORT', 'Subj', 'Desc', ?, 'NORMAL', ?, ?, ?)`,
    );
    const insertMessage = db.prepare(
      `INSERT INTO support_messages (
        id, ticket_id, sender_account_id, sender_username, body, created_at
      ) VALUES (?, ?, ?, 'user', 'hello', ?)`,
    );
    const insertNotification = db.prepare(
      `INSERT INTO notifications (
        id, account_id, title, message, category, is_read, created_at
      ) VALUES (?, ?, 'Notice', 'Body', 'SYSTEM', 0, ?)`,
    );
    const insertDistribution = db.prepare(
      `INSERT INTO item_distributions (
        id, account_id, character_serial, item_code, quantity, reason, distributed_by, status, created_at
      ) VALUES (?, ?, 2001, 'iwswd01', 1, 'test', 'admin', 'DELIVERED', ?)`,
    );
    const insertFirewall = db.prepare(
      `INSERT INTO firewall_ip_blocks (ip_cidr, reason, expires_at, created_at)
       VALUES (?, 'test', ?, ?)`,
    );

    const isoAt = (offsetSec: number) => new Date(nowBase + offsetSec * 1000).toISOString();
    insertProduct.run('prod_eqp_1', 'iwswd01', 'Sample Blade', isoAt(0));

    for (let u = 1; u <= 10; u += 1) {
      const uid = `usr_eqp_${u}`;
      const uname = `player${u}`;
      insertUser.run(uid, uname, `${uname}@example.com`, 1000 + u, isoAt(u), isoAt(u));
      for (let i = 1; i <= 10; i += 1) {
        const ts = isoAt(u * 100 + i);
        insertSession.run(`sess_${u}_${i}`, uid, `th_${u}_${i}`, isoAt(999999), ts);
        insertOrder.run(`ord_${u}_${i}`, uid, 'prod_eqp_1', ts);
        insertNotification.run(`notif_${u}_${i}`, uid, ts);
        insertDistribution.run(`dist_${u}_${i}`, uid, ts);
        const tid = `TKT-${u}-${i}`;
        insertTicket.run(
          tid,
          uid,
          uname,
          i % 2 === 0 ? 'OPEN' : 'CLOSED',
          `1576000000000${u}${String(i).padStart(2, '0')}`,
          ts,
          ts,
        );
        for (let m = 1; m <= 5; m += 1) {
          insertMessage.run(`msg_${u}_${i}_${m}`, tid, uid, isoAt(u * 1000 + i * 10 + m));
        }
      }
      insertFirewall.run(`198.51.100.${u}/32`, isoAt(50000 + u * 60), isoAt(u));
    }

    for (let a = 0; a < 20; a += 1) {
      recordAuditLog(db, {
        actorAccountId: 'usr_eqp_1',
        actorUsername: 'player1',
        actorRole: 'administrator',
        action: 'EQP_TEST',
        targetType: 'SERVER',
        targetId: `target_${a}`,
        reason: `EQP audit row ${a}`,
      });
    }

    const hotQueries: Array<{ name: string; sql: string; params: Array<string | number | null> }> = [
      {
        name: 'support_messages by ticket_id ordered',
        sql: 'SELECT * FROM support_messages WHERE ticket_id = ? ORDER BY created_at ASC, id ASC',
        params: ['TKT-1-1'],
      },
      {
        name: 'support_tickets by discord_channel_id',
        sql: 'SELECT * FROM support_tickets WHERE discord_channel_id = ?',
        params: ['1576000000000101'],
      },
      {
        name: 'support_tickets by status ordered',
        sql: 'SELECT * FROM support_tickets WHERE status = ? ORDER BY updated_at DESC, id DESC LIMIT 50',
        params: ['OPEN'],
      },
      {
        name: 'support_tickets by account_id ordered',
        sql: 'SELECT * FROM support_tickets WHERE account_id = ? ORDER BY updated_at DESC, id DESC LIMIT 25',
        params: ['usr_eqp_1'],
      },
      {
        name: 'item_distributions ordered',
        sql: 'SELECT * FROM item_distributions ORDER BY created_at DESC, id DESC LIMIT 50',
        params: [],
      },
      {
        name: 'store_orders by account_id ordered',
        sql: 'SELECT * FROM store_orders WHERE account_id = ? ORDER BY created_at DESC, id DESC LIMIT 25',
        params: ['usr_eqp_1'],
      },
      {
        name: 'notifications by account_id ordered',
        sql: 'SELECT * FROM notifications WHERE account_id = ? ORDER BY created_at DESC, id DESC LIMIT 25',
        params: ['usr_eqp_1'],
      },
      {
        name: 'auth_sessions by account_id ordered',
        sql: 'SELECT * FROM auth_sessions WHERE account_id = ? ORDER BY created_at DESC, id DESC LIMIT 25',
        params: ['usr_eqp_1'],
      },
      {
        name: 'firewall_ip_blocks by expires_at',
        sql: 'SELECT * FROM firewall_ip_blocks WHERE expires_at > ?',
        params: [isoAt(0)],
      },
      {
        name: 'audit_logs keyset batch',
        sql: 'SELECT rowid, id, prev_hash, entry_hash FROM audit_logs WHERE rowid > ? ORDER BY rowid ASC LIMIT 1000',
        params: [0],
      },
    ];

    for (const q of hotQueries) {
      const plan = getQueryPlan(db, q.sql, q.params);
      assert.equal(
        hasFullTableScan(plan),
        false,
        `Expected ZERO full table SCAN for [${q.name}], got: ${plan.join(' | ')}`,
      );
      assert.equal(
        hasTempBTree(plan),
        false,
        `Expected ZERO USE TEMP B-TREE for [${q.name}], got: ${plan.join(' | ')}`,
      );
    }
  } finally {
    db.close();
  }
});

// ---------------------------------------------------------------------------
// 2. MED-02 Audit Log Canonical Hash v2, UNIQUE(prev_hash) & Keyset Verification
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-02]: Canonical hash_version=2 handles | delimiters, UNIQUE(prev_hash) blocks forks, and keyset verifyAuditLogChain verifies >1000 rows', () => {
  const db = new DatabaseSync(':memory:');
  try {
    runPlatformMigrations(db);

    const cols = (
      db.prepare('PRAGMA table_info(audit_logs)').all() as Array<{ name: string }>
    ).map((c) => c.name);
    assert.ok(cols.includes('hash_version'), 'audit_logs must have hash_version column');

    // Insert entries containing '|' inside targetId and reason
    const firstId = recordAuditLog(db, {
      actorAccountId: 'usr_admin',
      actorUsername: 'admin_synaptix',
      actorRole: 'administrator',
      action: 'MOD_TEST',
      targetType: 'ACCOUNT',
      targetId: 'acc|100',
      reason: 'pipe|inside|reason|field',
      metadata: { detail: 'a|b|c' },
    });

    const firstRow = db
      .prepare('SELECT hash_version, prev_hash, entry_hash FROM audit_logs WHERE id = ?')
      .get(firstId) as { hash_version: number; prev_hash: string; entry_hash: string };
    assert.equal(firstRow.hash_version, 2, 'New audit entries must use hash_version = 2');

    // Verify UNIQUE(prev_hash) blocks fork injection reusing an existing prev_hash
    assert.throws(
      () => {
        db.prepare(
          `INSERT INTO audit_logs (
            id, actor_account_id, actor_username, actor_role, action,
            target_type, target_id, reason, metadata_json, created_at,
            prev_hash, entry_hash, hash_version
          ) VALUES (?, 'usr_evil', 'evil', 'administrator', 'FORK',
                    'SERVER', 'fork', 'fork attempt', '{}', ?, ?, ?, 2)`,
        ).run(
          `aud_fork_${crypto.randomUUID()}`,
          new Date().toISOString(),
          firstRow.prev_hash,
          sha256Hex('fake-fork-hash'),
        );
      },
      /UNIQUE/i,
      'UNIQUE(prev_hash) must reject fork injection reusing an existing prev_hash',
    );

    // Multi-batch keyset verification (> 1000 rows)
    const totalRows = 1050;
    for (let i = 1; i < totalRows; i += 1) {
      recordAuditLog(db, {
        actorAccountId: 'usr_admin',
        actorUsername: 'admin_synaptix',
        actorRole: 'administrator',
        action: 'BATCH_AUDIT',
        targetType: 'SERVER',
        targetId: `srv|${i}`,
        reason: `batch|entry|${i}`,
      });
    }

    const okVerify = verifyAuditLogChain(db);
    assert.equal(okVerify.valid, true);
    assert.equal(okVerify.checkedCount, totalRows);
    assert.equal(okVerify.brokenAtId, null);

    // Pipe-boundary shift attack: keep `${target_id}|${reason}` string identical
    // ('acc|100' + '|' + 'pipe|inside|reason|field' === 'acc' + '|' + '100|pipe|inside|reason|field')
    // Canonical JSON v2 MUST detect this boundary shift!
    db.prepare('UPDATE audit_logs SET target_id = ?, reason = ? WHERE id = ?').run(
      'acc',
      '100|pipe|inside|reason|field',
      firstId,
    );
    const tamperedVerify = verifyAuditLogChain(db);
    assert.equal(tamperedVerify.valid, false);
    assert.equal(tamperedVerify.brokenAtId, firstId);
  } finally {
    db.close();
  }
});

// ---------------------------------------------------------------------------
// 3. MED-05 Strict coverImageUrl Validation & SQLite LIKE Wildcard Escaping
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-05]: Shared contracts and News CMS reject unsafe coverImageUrl payloads and accept safe local media', async () => {
  const rejectedUrls = [
    'javascript:alert(1)',
    'data:image/svg+xml,<svg onload=alert(1)>',
    'http://tracker.evil/x.png',
    'https://evil.example/pixel.php?u=1',
    'https://evil.example/pixel.png?u=1',
    'https://user:pass@cdn.example.com/banner.webp',
    'file:///etc/passwd.png',
    '../secret.png',
    '/assets/media/../../secret.png',
    '//evil.example/banner.png',
  ];

  for (const bad of rejectedUrls) {
    assert.equal(isSafeNewsCoverImageUrl(bad), false, `isSafeNewsCoverImageUrl must reject: ${bad}`);
    assert.equal(
      NewsCoverImageUrlSchema.safeParse(bad).success,
      false,
      `NewsCoverImageUrlSchema must reject: ${bad}`,
    );
    assert.equal(
      CreateNewsDispatchSchema.safeParse({
        title: 'Security Validation Dispatch',
        category: 'ANNOUNCEMENT',
        summary: 'Summary long enough to satisfy minimum length.',
        contentMarkdown: 'Markdown body content long enough to satisfy minimum length.',
        coverImageUrl: bad,
      }).success,
      false,
      `CreateNewsDispatchSchema must reject coverImageUrl: ${bad}`,
    );
    assert.equal(
      UpdateNewsDispatchSchema.safeParse({ coverImageUrl: bad }).success,
      false,
      `UpdateNewsDispatchSchema must reject coverImageUrl: ${bad}`,
    );
  }

  // Valid fixtures must pass
  for (const good of [
    '',
    '/assets/media/patch-notes.webp',
    '/assets/media/TRANSPORT01.png',
    'https://cdn.reforgedfaith.online/news/banner-01.avif',
  ]) {
    assert.equal(isSafeNewsCoverImageUrl(good), true, `Expected valid coverImageUrl: ${good}`);
    assert.equal(NewsCoverImageUrlSchema.safeParse(good).success, true);
  }

  assert.equal(
    NewsArticleSchema.safeParse({
      id: 'news_1',
      slug: 'patch-notes',
      title: 'Patch Notes 4.15',
      category: 'PATCH_NOTES',
      summary: 'Summary for patch notes.',
      contentMarkdown: 'Detailed content for patch notes.',
      authorName: 'Synaptix',
      publishedAt: '2026-12-17T00:00:00.000Z',
      featured: false,
      coverImageUrl: '/assets/media/patch-notes.webp',
    }).success,
    true,
  );

  // Verify optional totalCatalogCount on CatalogItemSearchResponseSchema
  assert.equal(
    CatalogItemSearchResponseSchema.safeParse({ items: [], totalCatalogCount: 72831 }).success,
    true,
  );

  // Live HTTP verification against POST /api/v1/administration/news
  const srv = await startTestServer();
  try {
    const editor = await loginAs(srv.baseUrl, 'editor_ether', TEST_STAFF_PASSWORD);

    for (const bad of [
      'javascript:alert(1)',
      'data:image/svg+xml,<svg/>',
      'http://tracker.evil/x.png',
      'https://evil.example/pixel.php?u=1',
      '../secret.png',
    ]) {
      const res = await fetch(`${srv.baseUrl}/administration/news`, {
        method: 'POST',
        headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
        body: JSON.stringify({
          title: 'Rejected Cover Image Test Article',
          category: 'ANNOUNCEMENT',
          summary: 'Testing strict cover image URL validation via HTTP.',
          contentMarkdown: 'Body content long enough to pass validation rules cleanly.',
          coverImageUrl: bad,
        }),
      });
      assert.equal(res.status, 400, `Expected HTTP 400 for coverImageUrl="${bad}", got ${res.status}`);
    }

    const okRes = await fetch(`${srv.baseUrl}/administration/news`, {
      method: 'POST',
      headers: editor.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        title: 'Accepted Cover Image Patch Notes',
        category: 'PATCH_NOTES',
        summary: 'Testing valid local media cover image URL via HTTP.',
        contentMarkdown: 'Body content long enough to pass validation rules cleanly.',
        coverImageUrl: '/assets/media/patch-notes.webp',
      }),
    });
    assert.equal(okRes.status, 201);
  } finally {
    await srv.close();
  }
});

test('Phase 3 Audit [MED-05]: SQLite LIKE queries escape % and _ wildcards in news and account search', async () => {
  const srv = await startTestServer();
  try {
    const admin = await loginAs(srv.baseUrl, 'admin_synaptix', TEST_STAFF_PASSWORD);

    // Public news search: '%' and '_' must not wildcard-match unrelated articles
    const pubPercentRes = await fetch(`${srv.baseUrl}/public/news?search=%25`);
    assert.equal(pubPercentRes.status, 200);
    const pubPercentJson = (await pubPercentRes.json()) as JsonEnvelope<unknown[]>;
    assert.equal(
      pubPercentJson.data.length,
      0,
      'Searching "%" in /public/news must not wildcard-match seeded articles',
    );

    const pubUnderscoreRes = await fetch(`${srv.baseUrl}/public/news?search=_`);
    assert.equal(pubUnderscoreRes.status, 200);
    const pubUnderscoreJson = (await pubUnderscoreRes.json()) as JsonEnvelope<unknown[]>;
    assert.equal(
      pubUnderscoreJson.data.length,
      0,
      'Searching "_" in /public/news must not wildcard-match seeded articles',
    );

    // Admin news search: '%' must not wildcard-match all dispatches
    const adminNewsPercent = await fetch(`${srv.baseUrl}/administration/news?search=%25`, {
      headers: admin.headers(),
    });
    assert.equal(adminNewsPercent.status, 200);
    const adminNewsJson = (await adminNewsPercent.json()) as JsonEnvelope<unknown[]>;
    assert.equal(
      adminNewsJson.data.length,
      0,
      'Searching "%" in /administration/news must not wildcard-match unrelated articles',
    );

    // Admin account search: '%' must not match all accounts, and 'vanguard_1' must not match 'vanguard01'
    const acctPercent = await fetch(`${srv.baseUrl}/administration/accounts?search=%25`, {
      headers: admin.headers(),
    });
    assert.equal(acctPercent.status, 200);
    const acctPercentJson = (await acctPercent.json()) as JsonEnvelope<unknown[]>;
    assert.equal(
      acctPercentJson.data.length,
      0,
      'Searching "%" in /administration/accounts must not wildcard-match accounts',
    );

    const acctUnderscore = await fetch(
      `${srv.baseUrl}/administration/accounts?search=vanguard_1`,
      { headers: admin.headers() },
    );
    assert.equal(acctUnderscore.status, 200);
    const acctUnderscoreJson = (await acctUnderscore.json()) as JsonEnvelope<
      Array<{ username: string }>
    >;
    assert.equal(
      acctUnderscoreJson.data.some((a) => a.username === 'vanguard01'),
      false,
      'Searching "vanguard_1" must not wildcard-match "vanguard01"',
    );
  } finally {
    await srv.close();
  }
});

// ---------------------------------------------------------------------------
// 4. MED-06 Production CSP, /api/v1/health Redaction & /api/v1/openapi.json Gate
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-06]: Production strips loopback CSP connect-src, redacts /health to { status: "ok" }, and gates /openapi.json to staff', async () => {
  const prodSecret = 'production-only-super-secret-jwt-key-0123456789-xyz';
  const srv = await startTestServer({
    NODE_ENV: 'production',
    JWT_SECRET: prodSecret,
    SEED_DEV_DATA: 'false',
    CORS_ORIGIN: 'https://reforgedfaith.online',
  });

  try {
    // 1. GET /api/v1/health in production -> strictly { status: 'ok' } + hardened CSP
    const healthRes = await fetch(`${srv.baseUrl}/health`);
    assert.equal(healthRes.status, 200);
    const healthJson = (await healthRes.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal(healthJson.success, true);
    assert.deepEqual(healthJson.data, { status: 'ok' });
    assert.equal('environment' in healthJson.data, false);
    assert.equal('gameDriver' in healthJson.data, false);
    assert.equal('liveWritesAllowed' in healthJson.data, false);
    assert.equal('uptimeSeconds' in healthJson.data, false);
    assert.equal('service' in healthJson.data, false);

    const csp = healthRes.headers.get('content-security-policy') ?? '';
    assert.ok(csp.includes("connect-src 'self'"), `Expected connect-src 'self', got: ${csp}`);
    assert.equal(csp.includes('localhost'), false, `Production CSP must not include localhost: ${csp}`);
    assert.equal(csp.includes('127.0.0.1'), false, `Production CSP must not include 127.0.0.1: ${csp}`);

    // 2. Unauthenticated GET /api/v1/openapi.json -> 404 NOT_FOUND
    const unauthOpenApi = await fetch(`${srv.baseUrl}/openapi.json`);
    assert.equal(unauthOpenApi.status, 404);
    const unauthBody = (await unauthOpenApi.json()) as JsonEnvelope<null>;
    assert.equal(unauthBody.error?.code, 'NOT_FOUND');

    // 3. Authenticated non-staff player -> 404; authenticated staff -> 200
    const nowIso = new Date().toISOString();
    const expIso = new Date(Date.now() + 3600_000).toISOString();
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO platform_users (id, username, email, password_hash, account_serial, created_at, updated_at)
         VALUES ('usr_prod_player', 'prodplayer', 'player@reforgedfaith.online', 'x', 5001, ?, ?),
                ('usr_prod_staff', 'prodadmin', 'admin@reforgedfaith.online', 'x', 5002, ?, ?)`,
      )
      .run(nowIso, nowIso, nowIso, nowIso);
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
         VALUES ('usr_prod_staff', 'administrator', 'bootstrap', ?)`,
      )
      .run(nowIso);

    const playerToken = jwt.sign(
      { sub: 'usr_prod_player', serial: 5001, username: 'prodplayer', sid: 'sid_prod_player' },
      prodSecret,
      { algorithm: 'HS256', expiresIn: '1h' },
    );
    const staffToken = jwt.sign(
      { sub: 'usr_prod_staff', serial: 5002, username: 'prodadmin', sid: 'sid_prod_staff' },
      prodSecret,
      { algorithm: 'HS256', expiresIn: '1h' },
    );
    srv.ctx.platformDb
      .prepare(
        `INSERT INTO auth_sessions (id, account_id, token_hash, expires_at, created_at)
         VALUES ('sid_prod_player', 'usr_prod_player', ?, ?, ?),
                ('sid_prod_staff', 'usr_prod_staff', ?, ?, ?)`,
      )
      .run(sha256Hex(playerToken), expIso, nowIso, sha256Hex(staffToken), expIso, nowIso);

    const cookieName = srv.ctx.env.COOKIE_NAME;
    const playerOpenApi = await fetch(`${srv.baseUrl}/openapi.json`, {
      headers: { Cookie: `${cookieName}=${encodeURIComponent(playerToken)}` },
    });
    assert.equal(playerOpenApi.status, 404);

    const staffOpenApi = await fetch(`${srv.baseUrl}/openapi.json`, {
      headers: { Cookie: `${cookieName}=${encodeURIComponent(staffToken)}` },
    });
    assert.equal(staffOpenApi.status, 200);
    const spec = (await staffOpenApi.json()) as { openapi: string };
    assert.equal(spec.openapi, '3.0.3');
  } finally {
    await srv.close();
  }

  // Non-production preserves diagnostic /health and unauthenticated /openapi.json
  const devSrv = await startTestServer({ NODE_ENV: 'test' });
  try {
    const devHealth = await fetch(`${devSrv.baseUrl}/health`);
    assert.equal(devHealth.status, 200);
    const devHealthJson = (await devHealth.json()) as JsonEnvelope<Record<string, unknown>>;
    assert.equal(devHealthJson.data['environment'], 'test');
    assert.equal(devHealthJson.data['gameDriver'], 'sandbox');

    const devOpenApi = await fetch(`${devSrv.baseUrl}/openapi.json`);
    assert.equal(devOpenApi.status, 200);
  } finally {
    await devSrv.close();
  }
});

// ---------------------------------------------------------------------------
// 5. MED-01 Failed-Coupon Lockout (8 Invalid Attempts -> 429 + Retry-After)
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-01]: 8 failed coupon redemptions trigger per-account 429 cooldown with Retry-After', async () => {
  const srv = await startTestServer({ RATE_LIMIT_COMMERCE_MAX: '200' });
  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);

    let lockedOnAttempt = -1;
    let lockedRetryAfter = 0;

    for (let attempt = 1; attempt <= 9; attempt += 1) {
      const res = await fetch(`${srv.baseUrl}/account/coupons/redeem`, {
        method: 'POST',
        headers: player.mutatingHeaders({
          'Content-Type': 'application/json',
          'Idempotency-Key': `coupon-brute-${attempt}`,
        }),
        body: JSON.stringify({
          code: `INVALID-CODE-${attempt}`,
          characterSerial: 2001,
        }),
      });

      if (attempt < 8) {
        assert.notEqual(
          res.status,
          429,
          `Account should not be locked before 8 failed attempts (got 429 on attempt ${attempt})`,
        );
      }

      if (res.status === 429) {
        lockedOnAttempt = attempt;
        lockedRetryAfter = Number.parseInt(res.headers.get('retry-after') ?? '0', 10);
        break;
      }
    }

    assert.ok(
      lockedOnAttempt === 8 || lockedOnAttempt === 9,
      `Expected 429 coupon cooldown after 8 failed attempts, got lockedOnAttempt=${lockedOnAttempt}`,
    );
    assert.ok(
      Number.isFinite(lockedRetryAfter) && lockedRetryAfter > 0,
      `Expected positive Retry-After header on 429 coupon lockout, got ${lockedRetryAfter}`,
    );
  } finally {
    await srv.close();
  }
});

// ---------------------------------------------------------------------------
// 6. MED-03 Discord Ticket Sync 20s Single-Flight Debounce
// ---------------------------------------------------------------------------

test('Phase 3 Audit [MED-03]: Rapid repeated GET /account/tickets/:id within 20s hits Discord bridge only once', async () => {
  let getMessagesCalls = 0;

  const bridge = http.createServer((req, res) => {
    let raw = '';
    req.on('data', (chunk) => {
      raw += String(chunk);
    });
    req.on('end', () => {
      const url = req.url ?? '';
      if (req.method === 'POST' && url === '/internal/tickets') {
        res.writeHead(201, { 'Content-Type': 'application/json' });
        res.end(
          JSON.stringify({
            ok: true,
            discord_channel_id: '157600000000099901',
            channel_name: 'web-ticket-debounce-test',
            linked_discord_user_id: null,
          }),
        );
        return;
      }
      if (req.method === 'GET' && url.includes('/messages')) {
        getMessagesCalls += 1;
        res.writeHead(200, { 'Content-Type': 'application/json' });
        res.end(
          JSON.stringify({
            ok: true,
            open: true,
            messages: [
              {
                id: 'disc_msg_debounce_1',
                author_id: '999001',
                author_name: 'GM_Novus',
                is_bot: false,
                content: 'Investigating your report now.',
                timestamp: new Date().toISOString(),
              },
            ],
          }),
        );
        return;
      }
      res.writeHead(404, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ error: 'Not found' }));
    });
  });

  await new Promise<void>((resolve) => bridge.listen(0, '127.0.0.1', () => resolve()));
  const bridgePort = (bridge.address() as AddressInfo).port;

  const srv = await startTestServer({
    DISCORD_BRIDGE_URL: `http://127.0.0.1:${bridgePort}`,
    DISCORD_BRIDGE_TOKEN: 'debounce-bridge-token',
    TICKET_MAX_OPEN_PER_ACCOUNT: '10',
  });

  try {
    const player = await loginAs(srv.baseUrl, 'vanguard01', TEST_PLAYER_PASSWORD);

    const createRes = await fetch(`${srv.baseUrl}/account/tickets`, {
      method: 'POST',
      headers: player.mutatingHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({
        category: 'TECHNICAL',
        subject: 'Discord debounce verification ticket',
        description: 'Ensuring rapid 8s polls do not amplify outbound Discord API fetches.',
        priority: 'NORMAL',
      }),
    });
    assert.equal(createRes.status, 201);
    const created = (await createRes.json()) as JsonEnvelope<{ id: string }>;
    const ticketId = created.data.id;

    // Fire 5 rapid GETs (both sequential and concurrent) well inside the 20s debounce window
    const firstGet = await fetch(`${srv.baseUrl}/account/tickets/${ticketId}`, {
      headers: player.headers(),
    });
    assert.equal(firstGet.status, 200);

    const burst = await Promise.all(
      Array.from({ length: 4 }, () =>
        fetch(`${srv.baseUrl}/account/tickets/${ticketId}`, {
          headers: player.headers(),
        }),
      ),
    );
    for (const r of burst) {
      assert.equal(r.status, 200);
    }

    assert.equal(
      getMessagesCalls,
      1,
      `Expected Discord bridge getMessages to be called ONCE within 20s debounce window, got ${getMessagesCalls}`,
    );
  } finally {
    await srv.close();
    await new Promise<void>((resolve, reject) => {
      bridge.close((err) => (err ? reject(err) : resolve()));
    });
  }
});
