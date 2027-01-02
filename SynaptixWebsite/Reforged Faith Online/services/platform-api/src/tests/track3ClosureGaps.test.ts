import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import type { AddressInfo } from 'node:net';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import zlib from 'node:zlib';
import { createPlatformApp } from '../app.js';
import {
  DiscordTicketBridgeClient,
  type DiscordCloseTicketResponse,
  type DiscordGetMessagesResponse,
} from '../game-integration/discordTicketBridgeClient.js';
import {
  SynaptixAuthClient,
  type FetchLike,
  type SynaptixAccountSummary,
} from '../game-integration/synaptixAuthClient.js';
import {
  decodeSyxdWebArtifact,
  loadSyxdManifest,
  loadSyxdWebStrings,
  loadSyxdWebTable,
  probeOptionalSyxdWebCatalog,
  SYXD_HEADER_BYTES,
  SYXD_MAGIC,
  SYXD_TARGET_CLIENT,
  SYXD_TARGET_SERVER,
  SYXD_TARGET_WEB,
  SYXD_VERSION,
  SyxdFormatError,
} from '../game-integration/syxdCatalogLoader.js';

const TEST_JWT_SECRET = 'track3-closure-test-jwt-secret-0123456789-abcdef';
const TEST_AUTH_TOKEN = 'track3-test-authserver-bearer-token';
const TEST_ORIGIN = 'https://reforgedfaith.id';

function extractCookiePair(setCookie: string | null, cookieName: string): string {
  assert.ok(setCookie, 'Expected Set-Cookie header');
  const first = setCookie.split(';')[0] ?? '';
  assert.ok(first.startsWith(`${cookieName}=`), `Expected cookie ${cookieName} in ${setCookie}`);
  return first;
}

// Minimal MessagePack encoder for test fixtures only (matches rmp_serde::to_vec_named output)
function encodeMsgPack(value: unknown): Buffer {
  if (value === null || value === undefined) return Buffer.from([0xc0]);
  if (value === false) return Buffer.from([0xc2]);
  if (value === true) return Buffer.from([0xc3]);
  if (typeof value === 'number') {
    if (Number.isInteger(value) && value >= 0 && value <= 0x7f) {
      return Buffer.from([value]);
    }
    if (Number.isInteger(value) && value >= 0 && value <= 0xffffffff) {
      const b = Buffer.allocUnsafe(5);
      b[0] = 0xce;
      b.writeUInt32BE(value, 1);
      return b;
    }
    const b = Buffer.allocUnsafe(9);
    b[0] = 0xcb;
    b.writeDoubleBE(value, 1);
    return b;
  }
  if (typeof value === 'bigint') {
    const b = Buffer.allocUnsafe(9);
    b[0] = 0xcf;
    b.writeBigUInt64BE(value, 1);
    return b;
  }
  if (typeof value === 'string') {
    const strBuf = Buffer.from(value, 'utf8');
    if (strBuf.length <= 31) {
      return Buffer.concat([Buffer.from([0xa0 | strBuf.length]), strBuf]);
    }
    const hdr = Buffer.allocUnsafe(3);
    hdr[0] = 0xda;
    hdr.writeUInt16BE(strBuf.length, 1);
    return Buffer.concat([hdr, strBuf]);
  }
  if (Array.isArray(value)) {
    const hdr =
      value.length <= 15
        ? Buffer.from([0x90 | value.length])
        : (() => {
            const h = Buffer.allocUnsafe(3);
            h[0] = 0xdc;
            h.writeUInt16BE(value.length, 1);
            return h;
          })();
    return Buffer.concat([hdr, ...value.map(encodeMsgPack)]);
  }
  if (typeof value === 'object') {
    const entries = Object.entries(value as Record<string, unknown>);
    const hdr =
      entries.length <= 15
        ? Buffer.from([0x80 | entries.length])
        : (() => {
            const h = Buffer.allocUnsafe(3);
            h[0] = 0xde;
            h.writeUInt16BE(entries.length, 1);
            return h;
          })();
    const parts: Buffer[] = [hdr];
    for (const [k, v] of entries) {
      parts.push(encodeMsgPack(k), encodeMsgPack(v));
    }
    return Buffer.concat(parts);
  }
  throw new Error(`Unsupported test fixture value type: ${typeof value}`);
}

function buildSyxdArtifact(target: number, payload: unknown, version = SYXD_VERSION): {
  bytes: Buffer;
  sha256: string;
  compressedBytes: number;
  uncompressedBytes: number;
} {
  const raw = encodeMsgPack(payload);
  const compressed = zlib.zstdCompressSync(raw);
  const header = Buffer.allocUnsafe(SYXD_HEADER_BYTES);
  header.write(SYXD_MAGIC, 0, 4, 'ascii');
  header.writeUInt16LE(version, 4);
  header.writeUInt8(target, 6);
  header.writeBigUInt64LE(BigInt(raw.length), 7);
  header.writeBigUInt64LE(BigInt(compressed.length), 15);
  const bytes = Buffer.concat([header, compressed]);
  const sha256 = crypto.createHash('sha256').update(bytes).digest('hex');
  return {
    bytes,
    sha256,
    compressedBytes: compressed.length,
    uncompressedBytes: raw.length,
  };
}

test('Gap 1: fresh grade >= 4 AuthServer login maps/upgrades to administrator and passes verify-owner with 200 OK', async () => {
  const gradeByUser = new Map<string, number>([
    ['!nyxserver', 4],
    ['owner_direct_grade', 4],
    ['gm_grade2', 2],
    ['legacy_upgraded_owner', 4],
  ]);

  const accounts: SynaptixAccountSummary[] = [
    {
      serial: 2000000001,
      account_id: '!nyxserver',
      is_staff: true,
      grade: 4,
      total_log_min: 100,
      last_login_ip: '127.0.0.1',
      last_login_time: '2027-01-01T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 2000000002,
      account_id: 'owner_direct_grade',
      is_staff: true,
      grade: 4,
      total_log_min: 50,
      last_login_ip: '127.0.0.1',
      last_login_time: '2027-01-01T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 2000000003,
      account_id: 'gm_grade2',
      is_staff: true,
      grade: 2,
      total_log_min: 20,
      last_login_ip: '127.0.0.1',
      last_login_time: '2027-01-01T00:00:00Z',
      is_banned: false,
    },
    {
      serial: 2000000004,
      account_id: 'legacy_upgraded_owner',
      is_staff: true,
      grade: 4,
      total_log_min: 80,
      last_login_ip: '127.0.0.1',
      last_login_time: '2027-01-01T00:00:00Z',
      is_banned: false,
    },
  ];

  const mockFetch: FetchLike = async (url, init) => {
    const target = String(url);
    if (target.endsWith('/api/v1/client/login')) {
      const body = JSON.parse(String(init?.body ?? '{}')) as { account_id: string };
      const acc = accounts.find((a) => a.account_id === body.account_id);
      if (!acc) {
        return new Response(JSON.stringify({ code: 'login.invalid', message: 'Bad login' }), {
          status: 401,
          headers: { 'Content-Type': 'application/json' },
        });
      }
      // Simulate real AuthServer omitting grade on `!nyxserver` login, while direct user includes it
      const includeGradeInLogin = body.account_id === 'owner_direct_grade';
      return new Response(
        JSON.stringify({
          session_token: `tok-${acc.account_id}`,
          account_id: acc.account_id,
          account_serial: acc.serial,
          is_staff: acc.is_staff,
          ...(includeGradeInLogin ? { grade: gradeByUser.get(acc.account_id) } : {}),
          billing_type: 1,
          cash_balance: 0,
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
    if (target.includes('/api/v1/accounts?q=')) {
      const q = new URL(target).searchParams.get('q')?.toLowerCase() ?? '';
      const matched = accounts
        .filter((a) => a.account_id.toLowerCase().includes(q))
        .map((a) => ({ ...a, grade: gradeByUser.get(a.account_id) ?? a.grade }));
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
      STAFF_SSO_DEFAULT_ROLE: 'customer_support',
      STAFF_BOOTSTRAP_ADMIN_USERNAMES: '',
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
    // 1. Fresh `!nyxserver` login (grade 4 resolved via searchAccounts) -> administrator & verify-owner 200
    const nyxLogin = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: '!nyxserver', password: 'StrongPassword#2026' }),
    });
    assert.equal(nyxLogin.status, 200);
    const nyxBody = (await nyxLogin.json()) as { data: { accountId: string; staffRole: string } };
    assert.equal(nyxBody.data.staffRole, 'administrator');

    const nyxCookie = extractCookiePair(nyxLogin.headers.get('set-cookie'), ctx.env.COOKIE_NAME);
    const verifyNyx = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: nyxCookie },
    });
    assert.equal(verifyNyx.status, 200);
    assert.deepEqual(await verifyNyx.json(), {
      ok: true,
      accountId: nyxBody.data.accountId,
      grade: 4,
    });

    // 2. Direct grade=4 in login response -> administrator & verify-owner 200
    const directLogin = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'owner_direct_grade', password: 'StrongPassword#2026' }),
    });
    assert.equal(directLogin.status, 200);
    const directBody = (await directLogin.json()) as { data: { staffRole: string } };
    assert.equal(directBody.data.staffRole, 'administrator');

    // 3. Lower staff (grade 2) maps to STAFF_SSO_DEFAULT_ROLE and gets 403 on verify-owner
    const gmLogin = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'gm_grade2', password: 'StrongPassword#2026' }),
    });
    assert.equal(gmLogin.status, 200);
    const gmBody = (await gmLogin.json()) as { data: { staffRole: string } };
    assert.equal(gmBody.data.staffRole, 'customer_support');
    const gmCookie = extractCookiePair(gmLogin.headers.get('set-cookie'), ctx.env.COOKIE_NAME);
    const verifyGm = await fetch(`${baseUrl}/api/v1/internal/auth/verify-owner`, {
      headers: { Cookie: gmCookie },
    });
    assert.equal(verifyGm.status, 403);

    // 4. Existing synaptix-sso customer_support row upgrades cleanly to administrator on grade=4 login
    const now = new Date().toISOString();
    ctx.platformDb
      .prepare(
        `INSERT INTO platform_users (id, account_serial, username, email, password_hash, account_status, cash_points, created_at, updated_at)
         VALUES ('acc_legacy_owner', 2000000004, 'legacy_upgraded_owner', 'legacy@reforgedfaith.id', 'external-auth-managed', 'ACTIVE', 0, ?, ?)`,
      )
      .run(now, now);
    ctx.platformDb
      .prepare(
        `INSERT INTO staff_role_assignments (account_id, role, assigned_by, assigned_at)
         VALUES ('acc_legacy_owner', 'customer_support', 'synaptix-sso', ?)`,
      )
      .run(now);

    const upgradedLogin = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'legacy_upgraded_owner', password: 'StrongPassword#2026' }),
    });
    assert.equal(upgradedLogin.status, 200);
    const upgradedBody = (await upgradedLogin.json()) as { data: { staffRole: string } };
    assert.equal(upgradedBody.data.staffRole, 'administrator');

    // 5. Existing administrator is NEVER downgraded if upstream grade subsequently drops to 3
    gradeByUser.set('!nyxserver', 3);
    const secondNyxLogin = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: '!nyxserver', password: 'StrongPassword#2026' }),
    });
    assert.equal(secondNyxLogin.status, 200);
    const secondNyxBody = (await secondNyxLogin.json()) as { data: { staffRole: string } };
    assert.equal(secondNyxBody.data.staffRole, 'administrator');
  } finally {
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await ctx.close();
  }
});

test('Gap 2 (CTR-006): RF_ALLOW_LIVE_WRITES=false rejects password, reset-pin, and password-recovery uniformly with 403', async () => {
  const mockFetch: FetchLike = async (url) => {
    const target = String(url);
    if (target.endsWith('/api/v1/client/login')) {
      return new Response(
        JSON.stringify({
          session_token: 'tok-player',
          account_id: 'player_one',
          account_serial: 100001,
          is_staff: false,
          billing_type: 1,
          cash_balance: 0,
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
    throw new Error(`Unexpected live write upstream call to ${target}`);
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
      CORS_ORIGIN: TEST_ORIGIN,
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
    const loginRes = await fetch(`${baseUrl}/api/v1/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ username: 'player_one', password: 'Password#2026' }),
    });
    assert.equal(loginRes.status, 200);
    const loginJson = (await loginRes.json()) as { data: { csrfToken: string } };
    const cookie = extractCookiePair(loginRes.headers.get('set-cookie'), ctx.env.COOKIE_NAME);
    const authedHeaders = {
      'Content-Type': 'application/json',
      Origin: TEST_ORIGIN,
      Cookie: cookie,
      'X-CSRF-Token': loginJson.data.csrfToken,
    };

    const pwRes = await fetch(`${baseUrl}/api/v1/account/password`, {
      method: 'POST',
      headers: authedHeaders,
      body: JSON.stringify({ currentPassword: 'Password#2026', newPassword: 'NewPassword#2026' }),
    });
    assert.equal(pwRes.status, 403);
    assert.equal(((await pwRes.json()) as { error: { code: string } }).error.code, 'LIVE_WRITES_DISABLED');

    const pinRes = await fetch(`${baseUrl}/api/v1/account/reset-pin`, {
      method: 'POST',
      headers: authedHeaders,
      body: JSON.stringify({ password: 'Password#2026' }),
    });
    assert.equal(pinRes.status, 403);
    assert.equal(((await pinRes.json()) as { error: { code: string } }).error.code, 'LIVE_WRITES_DISABLED');

    const reqRes = await fetch(`${baseUrl}/api/v1/auth/password-recovery/request`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({ identifier: 'player_one' }),
    });
    assert.equal(reqRes.status, 403);
    assert.equal(((await reqRes.json()) as { error: { code: string } }).error.code, 'LIVE_WRITES_DISABLED');

    const confirmRes = await fetch(`${baseUrl}/api/v1/auth/password-recovery/confirm`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: TEST_ORIGIN },
      body: JSON.stringify({
        accountId: 'player_one',
        code: '123456',
        newPassword: 'NewPassword#2026',
      }),
    });
    assert.equal(confirmRes.status, 403);
    assert.equal(
      ((await confirmRes.json()) as { error: { code: string } }).error.code,
      'LIVE_WRITES_DISABLED',
    );

    // DiscordBridgeClient response typing supports `archived` & `already_closing`
    const bridge = new DiscordTicketBridgeClient(
      { DISCORD_BRIDGE_URL: 'http://127.0.0.1:28085', DISCORD_BRIDGE_TOKEN: 'bridge-tok' },
      {
        fetchImpl: async (u) => {
          if (String(u).endsWith('/messages')) {
            const payload: DiscordGetMessagesResponse = {
              ok: true,
              open: false,
              archived: true,
              messages: [],
            };
            return new Response(JSON.stringify(payload), { status: 200 });
          }
          const payload: DiscordCloseTicketResponse = {
            ok: true,
            already_closing: true,
            transcript_messages: 0,
          };
          return new Response(JSON.stringify(payload), { status: 200 });
        },
      },
    );
    const msgs = await bridge.getMessages('ch-1');
    assert.equal(msgs.archived, true);
    const closed = await bridge.closeTicketChannel('ch-1', { closed_by: 'player_one' });
    assert.equal(closed.already_closing, true);
  } finally {
    await new Promise<void>((resolve) => server.close(() => resolve()));
    await ctx.close();
  }
});

test('Gap 3 (T-002): SYXD v1 Web catalog loader verifies header, target, SHA-256, zstd, and falls back cleanly', () => {
  assert.equal(probeOptionalSyxdWebCatalog(''), null);
  assert.equal(probeOptionalSyxdWebCatalog(path.join(os.tmpdir(), 'does-not-exist-syxd-xyz')), null);

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'syxd-web-test-'));
  try {
    const webTablePayload = {
      table_name: 'AmuletItem',
      schema_version: 1,
      rows: [
        {
          id: 9007199254740999n,
          fields: { code: 'iaa001', level: 50, tradeable: true },
        },
      ],
    };
    const webStringsPayload = {
      locale: 'en-ph',
      table_name: 'AmuletItem',
      schema_version: 1,
      entries: [
        {
          id: 9007199254740999n,
          field_path: 'name',
          locale: 'en-ph',
          text: 'Astral Amulet',
        },
      ],
    };

    const tableArt = buildSyxdArtifact(SYXD_TARGET_WEB, webTablePayload);
    const stringsArt = buildSyxdArtifact(SYXD_TARGET_WEB, webStringsPayload);
    const serverArt = buildSyxdArtifact(SYXD_TARGET_SERVER, { secret: true });
    const clientArt = buildSyxdArtifact(SYXD_TARGET_CLIENT, { clientOnly: true });

    fs.mkdirSync(path.join(tmpDir, 'web', 'strings', 'en-ph'), { recursive: true });
    fs.writeFileSync(path.join(tmpDir, 'web', 'AmuletItem.msgpack.zst'), tableArt.bytes);
    fs.writeFileSync(
      path.join(tmpDir, 'web', 'strings', 'en-ph', 'AmuletItem.msgpack.zst'),
      stringsArt.bytes,
    );

    const manifest = {
      schema_version: 1,
      format: 'syxd-msgpack-zstd-v1',
      product: 'Reforged Faith Online',
      engine: 'Synaptix',
      artifacts: [
        {
          relative_path: 'web/AmuletItem.msgpack.zst',
          table: 'AmuletItem',
          target: 'web',
          compressed_bytes: tableArt.compressedBytes,
          uncompressed_bytes: tableArt.uncompressedBytes,
          record_count: 1,
          sha256: tableArt.sha256,
        },
        {
          relative_path: 'web/strings/en-ph/AmuletItem.msgpack.zst',
          table: 'AmuletItem',
          target: 'web',
          compressed_bytes: stringsArt.compressedBytes,
          uncompressed_bytes: stringsArt.uncompressedBytes,
          record_count: 1,
          sha256: stringsArt.sha256,
        },
      ],
    };
    fs.writeFileSync(path.join(tmpDir, 'manifest.json'), JSON.stringify(manifest));

    const probed = probeOptionalSyxdWebCatalog(tmpDir);
    assert.ok(probed);
    assert.equal(probed.webTables.length, 1);

    const loadedManifest = loadSyxdManifest(tmpDir);
    const table = loadSyxdWebTable(tmpDir, loadedManifest, 'AmuletItem');
    assert.ok(table);
    assert.equal(table.table_name, 'AmuletItem');
    assert.equal(table.rows.length, 1);
    assert.equal(table.rows[0]?.id, 9007199254740999n);
    assert.equal(table.rows[0]?.fields['code'], 'iaa001');

    const strings = loadSyxdWebStrings(tmpDir, loadedManifest, 'en-ph', 'AmuletItem');
    assert.ok(strings);
    assert.equal(strings.entries[0]?.text, 'Astral Amulet');

    // Reject non-Web targets (Client & Server)
    assert.throws(
      () => decodeSyxdWebArtifact(serverArt.bytes, serverArt.sha256),
      (err: unknown) => err instanceof SyxdFormatError && err.code === 'SYXD_TARGET_MISMATCH',
    );
    assert.throws(
      () => decodeSyxdWebArtifact(clientArt.bytes, clientArt.sha256),
      (err: unknown) => err instanceof SyxdFormatError && err.code === 'SYXD_TARGET_MISMATCH',
    );

    // Reject tampered payload via SHA-256 mismatch
    const tampered = Buffer.from(tableArt.bytes);
    tampered[tampered.length - 1] = tampered[tampered.length - 1]! ^ 0xff;
    assert.throws(
      () => decodeSyxdWebArtifact(tampered, tableArt.sha256),
      (err: unknown) => err instanceof SyxdFormatError && err.code === 'SYXD_SHA256_MISMATCH',
    );

    // Reject unsupported version
    const badVer = buildSyxdArtifact(SYXD_TARGET_WEB, webTablePayload, 2);
    assert.throws(
      () => decodeSyxdWebArtifact(badVer.bytes, badVer.sha256),
      (err: unknown) => err instanceof SyxdFormatError && err.code === 'SYXD_UNSUPPORTED_VERSION',
    );
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
});
