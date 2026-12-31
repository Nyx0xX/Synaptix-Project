import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import jwt from 'jsonwebtoken';
import { createPlatformApp } from '../app.js';
import {
  buildSessionCookieOptions,
  loadEnvironment,
} from '../configuration/environment.js';
import { sha256Hex } from '../database/passwordHashing.js';
import {
  SynaptixAuthClient,
  type FetchLike,
  type LauncherHubNewsItem,
  type SynaptixAccountSummary,
} from '../game-integration/synaptixAuthClient.js';
import { deriveCsrfToken } from '../middlewares/csrfProtection.js';

const TEST_JWT_SECRET = 'owner-auth-and-news-sync-test-jwt-secret-0123456789abcdef';
const TEST_AUTH_TOKEN = 'test-authserver-bearer-token-never-logged';
const TEST_ORIGIN = 'https://reforgedfaith.id';

interface SessionFixture {
  accountId: string;
  cookieHeader: string;
  csrfToken: string;
}

function createDirectSessionFixture(
  platformDb: ReturnType<typeof createPlatformApp>['platformDb'],
  env: ReturnType<typeof createPlatformApp>['env'],
  input: {
    accountId: string;
    accountSerial: number;
    username: string;
    email: string;
    staffRole: string | null;
    accountStatus?: 'ACTIVE' | 'SUSPENDED' | 'BANNED';
    revoked?: boolean;
  },
): SessionFixture {
  const now = new Date().toISOString();
  const expiresAt = new Date(Date.now() + 3600_000).toISOString();
  const sessionId = `ses_${crypto.randomUUID()}`;

  platformDb
    .prepare(
      `INSERT INTO platform_users (
        id, account_serial, username, email, password_hash, account_status,
        cash_points, created_at, updated_at
      ) VALUES (?, ?, ?, ?, ?, ?, 0, ?, ?)`,
    )
    .run(
      input.accountId,
      input.accountSerial,
      input.username,
      input.email,
      'external-auth-managed',
      input.accountStatus ?? 'ACTIVE',
      now,
      now,
    );

  if (input.staffRole) {
    platformDb
      .prepare(
        `INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
         VALUES (?, ?, 'system', ?)`,
      )
      .run(input.accountId, input.staffRole, now);
  }

  const token = jwt.sign(
    {
      sub: input.accountId,
      serial: input.accountSerial,
      username: input.username,
      sid: sessionId,
    },
    env.JWT_SECRET,
    { algorithm: 'HS256', expiresIn: '1h' },
  );

  platformDb
    .prepare(
      `INSERT INTO auth_sessions (
        id, account_id, token_hash, ip_address, user_agent, created_at, expires_at, revoked_at
      ) VALUES (?, ?, ?, '127.0.0.1', 'test-agent', ?, ?, ?)`,
    )
    .run(
      sessionId,
      input.accountId,
      sha256Hex(token),
      now,
      expiresAt,
      input.revoked ? now : null,
    );

  const csrfToken = deriveCsrfToken(env.JWT_SECRET, sessionId);

  return {
    accountId: input.accountId,
    cookieHeader: `${env.COOKIE_NAME}=${token}`,
    csrfToken,
  };
}

test('COOKIE_DOMAIN RFC 6265bis invariant: __Secure- with Domain, __Host- without Domain', () => {
  const prodWithDomain = loadEnvironment({
    NODE_ENV: 'production',
    JWT_SECRET: TEST_JWT_SECRET,
    COOKIE_NAME: 'rfo_session',
    COOKIE_DOMAIN: '.reforgedfaith.id',
  });
  assert.equal(prodWithDomain.COOKIE_NAME, '__Secure-rfo_session');
  assert.equal(prodWithDomain.COOKIE_DOMAIN, '.reforgedfaith.id');
  assert.deepEqual(buildSessionCookieOptions(prodWithDomain), {
    httpOnly: true,
    sameSite: 'lax',
    secure: true,
    path: '/',
    domain: '.reforgedfaith.id',
  });

  const prodHostRewritten = loadEnvironment({
    NODE_ENV: 'production',
    JWT_SECRET: TEST_JWT_SECRET,
    COOKIE_NAME: '__Host-rfo_session',
    COOKIE_DOMAIN: '.reforgedfaith.id',
  });
  assert.equal(prodHostRewritten.COOKIE_NAME, '__Secure-rfo_session');
  assert.equal(prodHostRewritten.COOKIE_NAME.startsWith('__Host-'), false);

  const prodNoDomain = loadEnvironment({
    NODE_ENV: 'production',
    JWT_SECRET: TEST_JWT_SECRET,
    COOKIE_NAME: 'rfo_session',
    COOKIE_DOMAIN: '',
  });
  assert.equal(prodNoDomain.COOKIE_NAME, '__Host-rfo_session');
  assert.equal(prodNoDomain.COOKIE_DOMAIN, '');
  assert.deepEqual(buildSessionCookieOptions(prodNoDomain), {
    httpOnly: true,
    sameSite: 'lax',
    secure: true,
    path: '/',
  });
});

test('Production login with COOKIE_DOMAIN emits __Secure-rfo_session with Domain=.reforgedfaith.id', async () => {
  const mockFetch: FetchLike = async (url) => {
    const target = String(url);
    if (target.endsWith('/api/v1/client/login')) {
      return new Response(
        JSON.stringify({
          session_token: 'mock-lobby-tok',
          account_id: 'owner_nyx',
          account_serial: 2000000001,
          is_staff: true,
          billing_type: 1,
          cash_balance: 5000,
          worlds: [],
        }),
        { status: 200, headers: { 'Content-Type': 'application/json' } },
      );
    }
    if (target.endsWith('/api/v1/client/logout')) {
      return new Response(JSON.stringify({ ok: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    return new Response(JSON.stringify([]), {
      status: 200,
      headers: { 'Content-Type': 'application/json' },
    });
  };

  const authClient = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
    },
    mockFetch,
  );

  const ctx = createPlatformApp(
    {
      NODE_ENV: 'production',
      JWT_SECRET: TEST_JWT_SECRET,
      CORS_ORIGIN: TEST_ORIGIN,
      COOKIE_NAME: 'rfo_session',
      COOKIE_DOMAIN: '.reforgedfaith.id',
      RF_GAME_DRIVER: 'synaptix',
      RF_ALLOW_LIVE_WRITES: 'false',
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
      PLATFORM_SQLITE_PATH: ':memory:',
      SANDBOX_SQLITE_PATH: ':memory:',
    },
    { authClient },
  );

  const server = ctx.app.listen(0, '127.0.0.1');
  await new Promise<void>((resolve) => server.once('listening', resolve));
  const { port } = server.address() as AddressInfo;
  const baseUrl = `http://127.0.0.1:${port}`;

  try {
    const res = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Origin: TEST_ORIGIN,
      },
      body: JSON.stringify({ username: 'owner_nyx', password: 'StrongPassword#2026' }),
    });
    assert.equal(res.status, 200);
    const setCookie = res.headers.get('set-cookie') ?? '';
    assert.match(setCookie, /^__Secure-rfo_session=/);
    assert.doesNotMatch(setCookie, /__Host-/);
    assert.match(setCookie, /Domain=\.?reforgedfaith\.id/i);
    assert.match(setCookie, /HttpOnly/i);
    assert.match(setCookie, /Secure/i);
    assert.match(setCookie, /SameSite=Lax/i);
    assert.match(setCookie, /Path=\//i);
  } finally {
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await ctx.close();
  }
});

test('GET /api/v1/internal/auth/verify-owner enforces Owner grade == 4 and fail-closed checks', async () => {
  let failAuthLookup = false;
  const remoteAccounts: SynaptixAccountSummary[] = [
    {
      serial: 2000000001,
      account_id: 'owner_nyx',
      is_staff: true,
      grade: 4,
      total_log_min: 120,
      last_login_ip: '127.0.0.1',
      last_login_time: '2026-12-27T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 2000000002,
      account_id: 'admin_low_grade',
      is_staff: true,
      grade: 3,
      total_log_min: 60,
      last_login_ip: '127.0.0.1',
      last_login_time: '2026-12-27T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 2000000003,
      account_id: 'gm_staff',
      is_staff: true,
      grade: 2,
      total_log_min: 45,
      last_login_ip: '127.0.0.1',
      last_login_time: '2026-12-27T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 100001,
      account_id: 'normal_player',
      is_staff: false,
      grade: 0,
      total_log_min: 15,
      last_login_ip: '127.0.0.1',
      last_login_time: '2026-12-27T00:00:00Z',
      is_banned: false,
    },
  ];

  const mockFetch: FetchLike = async (url) => {
    const target = String(url);
    if (target.includes('/api/v1/accounts?q=')) {
      if (failAuthLookup) {
        return new Response(JSON.stringify({ message: 'AuthServer DB offline' }), {
          status: 503,
          headers: { 'Content-Type': 'application/json' },
        });
      }
      const query = new URL(target).searchParams.get('q')?.toLowerCase() ?? '';
      const matched = remoteAccounts.filter((acc) =>
        acc.account_id.toLowerCase().includes(query),
      );
      return new Response(JSON.stringify(matched), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }
    return new Response(JSON.stringify({ ok: true }), {
      status: 200,
      headers: { 'Content-Type': 'application/json' },
    });
  };

  const authClient = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
    },
    mockFetch,
  );

  const ctx = createPlatformApp(
    {
      NODE_ENV: 'production',
      JWT_SECRET: TEST_JWT_SECRET,
      CORS_ORIGIN: TEST_ORIGIN,
      COOKIE_NAME: 'rfo_session',
      COOKIE_DOMAIN: '.reforgedfaith.id',
      RF_GAME_DRIVER: 'synaptix',
      RF_ALLOW_LIVE_WRITES: 'false',
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
      PLATFORM_SQLITE_PATH: ':memory:',
      SANDBOX_SQLITE_PATH: ':memory:',
    },
    { authClient },
  );

  const ownerSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_owner',
    accountSerial: 2000000001,
    username: 'owner_nyx',
    email: 'owner@reforgedfaith.id',
    staffRole: 'administrator',
  });
  const ownerSessionUncached = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_owner_2',
    accountSerial: 2000000004,
    username: 'owner_nyx_2',
    email: 'owner2@reforgedfaith.id',
    staffRole: 'administrator',
  });
  const adminLowGradeSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_admin_g3',
    accountSerial: 2000000002,
    username: 'admin_low_grade',
    email: 'admin3@reforgedfaith.id',
    staffRole: 'administrator',
  });
  const gmSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_gm',
    accountSerial: 2000000003,
    username: 'gm_staff',
    email: 'gm@reforgedfaith.id',
    staffRole: 'game_master',
  });
  const playerSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_player',
    accountSerial: 100001,
    username: 'normal_player',
    email: 'player@reforgedfaith.id',
    staffRole: null,
  });
  const revokedOwnerSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_revoked',
    accountSerial: 2000000005,
    username: 'owner_revoked',
    email: 'revoked@reforgedfaith.id',
    staffRole: 'administrator',
    revoked: true,
  });

  const server = ctx.app.listen(0, '127.0.0.1');
  await new Promise<void>((resolve) => server.once('listening', resolve));
  const { port } = server.address() as AddressInfo;
  const baseUrl = `http://127.0.0.1:${port}`;

  try {
    // 1. Unauthenticated -> 401
    const unauthRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`);
    assert.equal(unauthRes.status, 401);

    // 2. Revoked session -> 401
    const revokedRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: revokedOwnerSession.cookieHeader },
    });
    assert.equal(revokedRes.status, 401);

    // 3. Normal player -> 403
    const playerRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: playerSession.cookieHeader },
    });
    assert.equal(playerRes.status, 403);

    // 4. Staff with non-owner local role (grade 2) -> 403
    const gmRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: gmSession.cookieHeader },
    });
    assert.equal(gmRes.status, 403);

    // 5. Local administrator whose upstream grade is 3 (< 4) -> 403
    const lowGradeRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: adminLowGradeSession.cookieHeader },
    });
    assert.equal(lowGradeRes.status, 403);

    // 6. Verified Owner (administrator + grade 4) -> 200
    const ownerRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: ownerSession.cookieHeader },
    });
    assert.equal(ownerRes.status, 200);
    const ownerBody = (await ownerRes.json()) as {
      ok: boolean;
      accountId: string;
      grade: number;
    };
    assert.deepEqual(ownerBody, {
      ok: true,
      accountId: 'acc_owner',
      grade: 4,
    });

    // 7. Fail-closed on upstream AuthServer error -> 403 (never 200, no internal leaks)
    failAuthLookup = true;
    const failClosedRes = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: ownerSessionUncached.cookieHeader },
    });
    assert.equal(failClosedRes.status, 403);
    const failText = await failClosedRes.text();
    assert.doesNotMatch(failText, /SynaptixAuthServer|AuthServer DB offline/i);
  } finally {
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await ctx.close();
  }
});

test('News publish/edit/delete auto-syncs latest 5 published articles to Launcher Hub and preserves config on fallback', async () => {
  let patchMode: 'ok' | '404' | '500' = 'ok';
  const patchCalls: LauncherHubNewsItem[][] = [];
  const putCalls: Array<Record<string, unknown>> = [];

  const existingHubConfig: Record<string, unknown> = {
    patch_url: 'https://patch.reforgedfaith.id/manifest.json',
    launcher_version: '2.4.1',
    launcher_update: {
      mandatory: false,
      download_url: 'https://patch.reforgedfaith.id/launcher.exe',
    },
    gates: [{ name: 'Novus Prime', host: 'play.reforgedfaith.id', port: 27780 }],
    news: [{ tag: 'Old', date: '2025-01-01', title: 'Stale', body: 'Old', url: 'https://old' }],
  };

  const mockFetch: FetchLike = async (url, init) => {
    const target = String(url);
    const method = (init?.method ?? 'GET').toUpperCase();

    if (target.endsWith('/api/v1/launcher-hub/news') && method === 'PATCH') {
      if (patchMode === '404') {
        return new Response(JSON.stringify({ message: 'Not Found' }), {
          status: 404,
          headers: { 'Content-Type': 'application/json' },
        });
      }
      if (patchMode === '500') {
        return new Response(JSON.stringify({ message: 'Upstream failure' }), {
          status: 500,
          headers: { 'Content-Type': 'application/json' },
        });
      }
      const parsed = JSON.parse(String(init?.body ?? '{}')) as {
        news: LauncherHubNewsItem[];
      };
      patchCalls.push(parsed.news);
      return new Response(JSON.stringify({ ok: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }

    if (target.endsWith('/api/v1/launcher-hub') && method === 'GET') {
      return new Response(JSON.stringify(existingHubConfig), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }

    if (target.endsWith('/api/v1/launcher-hub/config') && method === 'PUT') {
      const parsed = JSON.parse(String(init?.body ?? '{}')) as Record<string, unknown>;
      putCalls.push(parsed);
      return new Response(JSON.stringify({ ok: true }), {
        status: 200,
        headers: { 'Content-Type': 'application/json' },
      });
    }

    return new Response(JSON.stringify({ ok: true }), {
      status: 200,
      headers: { 'Content-Type': 'application/json' },
    });
  };

  const authClient = new SynaptixAuthClient(
    {
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
    },
    mockFetch,
  );

  const ctx = createPlatformApp(
    {
      NODE_ENV: 'test',
      JWT_SECRET: TEST_JWT_SECRET,
      CORS_ORIGIN: `${TEST_ORIGIN},http://localhost:5173`,
      RF_GAME_DRIVER: 'synaptix',
      RF_ALLOW_LIVE_WRITES: 'false',
      SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:28080',
      SYNAPTIX_AUTH_API_TOKEN: TEST_AUTH_TOKEN,
      PLATFORM_SQLITE_PATH: ':memory:',
      SANDBOX_SQLITE_PATH: ':memory:',
    },
    { authClient },
  );

  const adminSession = createDirectSessionFixture(ctx.platformDb, ctx.env, {
    accountId: 'acc_admin_cms',
    accountSerial: 2000000001,
    username: 'owner_nyx',
    email: 'owner@reforgedfaith.id',
    staffRole: 'administrator',
  });

  const server = ctx.app.listen(0, '127.0.0.1');
  await new Promise<void>((resolve) => server.once('listening', resolve));
  const { port } = server.address() as AddressInfo;
  const baseUrl = `http://127.0.0.1:${port}`;

  const adminHeaders = {
    'Content-Type': 'application/json',
    Origin: TEST_ORIGIN,
    Cookie: adminSession.cookieHeader,
    'X-CSRF-Token': adminSession.csrfToken,
  };

  try {
    // Seed 6 published articles + 1 draft to verify strict 5-item cap & PUBLISHED filter
    const createdIds: string[] = [];
    for (let i = 1; i <= 6; i++) {
      const res = await fetch(`${baseUrl}/api/v1/administration/news`, {
        method: 'POST',
        headers: adminHeaders,
        body: JSON.stringify({
          title: `Dispatch #${i}`,
          slug: `dispatch-${i}`,
          category: 'PATCH_NOTES',
          summary: `**Summary** for dispatch #${i} with [notes](https://example.com).`,
          contentMarkdown: `Full detailed markdown content for dispatch #${i} on Novus.`,
          status: 'PUBLISHED',
          tags: ['patch'],
        }),
      });
      assert.equal(res.status, 201);
      const body = (await res.json()) as { data: { id: string } };
      createdIds.push(body.data.id);
      // Ensure distinct ISO timestamps for deterministic DESC ordering
      ctx.platformDb
        .prepare('UPDATE news_dispatches SET published_at = ? WHERE id = ?')
        .run(`2026-12-0${i}T12:00:00.000Z`, body.data.id);
    }

    // Create a DRAFT article (should trigger sync, but MUST NOT appear in published top 5)
    const draftRes = await fetch(`${baseUrl}/api/v1/administration/news`, {
      method: 'POST',
      headers: adminHeaders,
      body: JSON.stringify({
        title: 'Secret Draft',
        slug: 'secret-draft',
        category: 'DEV_BLOG',
        summary: 'Draft summary that must stay unpublished.',
        contentMarkdown: 'Draft body with sufficient length for validation.',
        status: 'DRAFT',
        tags: [],
      }),
    });
    assert.equal(draftRes.status, 201);

    const latestPatch = patchCalls[patchCalls.length - 1];
    assert.ok(latestPatch, 'Expected PATCH /api/v1/launcher-hub/news to be called');
    assert.equal(latestPatch.length, 5);
    assert.equal(latestPatch[0]?.title, 'Dispatch #6');
    assert.equal(latestPatch[0]?.tag, 'Patch Notes');
    assert.equal(latestPatch[0]?.date, '2026-12-06');
    assert.equal(latestPatch[0]?.body, 'Summary for dispatch #6 with notes.');
    assert.equal(latestPatch[0]?.url, 'https://reforgedfaith.id/news/dispatch-6');
    assert.equal(
      latestPatch.some((item) => item.title === 'Secret Draft' || item.title === 'Dispatch #1'),
      false,
    );

    // Edit Dispatch #6 while PATCH returns 404 -> must fallback to GET + PUT preserving gates & launcher_update
    patchMode = '404';
    const editRes = await fetch(`${baseUrl}/api/v1/administration/news/${createdIds[5]}`, {
      method: 'PATCH',
      headers: adminHeaders,
      body: JSON.stringify({
        title: 'Dispatch #6 Updated',
        summary: 'Updated concise summary.',
      }),
    });
    assert.equal(editRes.status, 200);
    assert.equal(putCalls.length, 1);

    const putPayload = putCalls[0]!;
    assert.deepEqual(putPayload['gates'], existingHubConfig['gates']);
    assert.deepEqual(putPayload['launcher_update'], existingHubConfig['launcher_update']);
    assert.equal(putPayload['patch_url'], existingHubConfig['patch_url']);
    assert.equal(putPayload['launcher_version'], existingHubConfig['launcher_version']);
    const putNews = putPayload['news'] as LauncherHubNewsItem[];
    assert.equal(putNews.length, 5);
    assert.equal(putNews[0]?.title, 'Dispatch #6 Updated');
    assert.equal(putNews[0]?.body, 'Updated concise summary.');

    // Delete Dispatch #6 -> Dispatch #1 re-enters top 5
    patchMode = 'ok';
    const delRes = await fetch(`${baseUrl}/api/v1/administration/news/${createdIds[5]}`, {
      method: 'DELETE',
      headers: adminHeaders,
    });
    assert.equal(delRes.status, 200);
    const afterDeletePatch = patchCalls[patchCalls.length - 1]!;
    assert.equal(afterDeletePatch.length, 5);
    assert.equal(afterDeletePatch[0]?.title, 'Dispatch #5');
    assert.equal(afterDeletePatch[4]?.title, 'Dispatch #1');

    // Sync failure (500) must NOT fail or roll back CMS write
    patchMode = '500';
    const resilientRes = await fetch(`${baseUrl}/api/v1/administration/news`, {
      method: 'POST',
      headers: adminHeaders,
      body: JSON.stringify({
        title: 'Resilient Dispatch',
        slug: 'resilient-dispatch',
        category: 'EVENT',
        summary: 'Persists even when launcher hub sync fails.',
        contentMarkdown: 'Full event details with enough markdown length to pass validation.',
        status: 'PUBLISHED',
        tags: ['event'],
      }),
    });
    assert.equal(resilientRes.status, 201);
    const persisted = ctx.platformDb
      .prepare('SELECT title FROM news_dispatches WHERE slug = ?')
      .get('resilient-dispatch') as { title: string } | undefined;
    assert.equal(persisted?.title, 'Resilient Dispatch');
  } finally {
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await ctx.close();
  }
});
