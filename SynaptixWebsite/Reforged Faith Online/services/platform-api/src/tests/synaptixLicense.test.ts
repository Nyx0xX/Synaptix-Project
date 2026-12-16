import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { loadEnvironment, SERVICE_ROOT } from '../configuration/environment.js';
import {
  createEd25519PublicKeyFromHex,
  decodeHexStrict,
  enforceStartupLicenseGate,
  fetchSignedLicense,
  LicenseUrlError,
  MAX_LICENSE_JSON_BYTES,
  OFFICIAL_LICENSE_PUBKEY_HEX,
  resolveCustomerLicense,
  SignedCache,
  type StartupLicenseGateEnv,
  VerifyOutcome,
  verifyWebsiteLicenseOnline,
} from '../security/synaptixLicense.js';

interface EphemeralKeyPair {
  privateKey: crypto.KeyObject;
  publicKey: crypto.KeyObject;
  pubkeyHex: string;
}

function generateEphemeralEd25519(): EphemeralKeyPair {
  const { publicKey, privateKey } = crypto.generateKeyPairSync('ed25519');
  const spkiDer = publicKey.export({ type: 'spki', format: 'der' });
  const rawPub = spkiDer.subarray(spkiDer.length - 32);
  return {
    privateKey,
    publicKey,
    pubkeyHex: rawPub.toString('hex'),
  };
}

function signPayload(doc: Record<string, unknown>, privateKey: crypto.KeyObject): {
  rawJsonBuf: Buffer;
  sigHex: string;
} {
  const rawJsonBuf = Buffer.from(`${JSON.stringify(doc, null, 2)}\n`, 'utf8');
  const sigHex = crypto.sign(null, rawJsonBuf, privateKey).toString('hex');
  return { rawJsonBuf, sigHex };
}

function makeBaseLicenseDoc(overrides: Record<string, unknown> = {}): Record<string, unknown> {
  const now = 1_800_000_000;
  return {
    schema: 1,
    customer_id: 'cust-alpha',
    display_name: 'Alpha Server',
    status: 'active',
    revision: 1,
    generated_at: now - 300,
    expires_at: now + 86_400 * 30,
    offline_grace_hours: 72,
    salt: 'test-salt-2026',
    products: {
      website: {
        enabled: true,
      },
    },
    ...overrides,
  };
}

function withTempCacheDir<T>(fn: (dir: string) => Promise<T> | T): Promise<T> {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rfo-lic-test-'));
  return Promise.resolve()
    .then(() => fn(dir))
    .finally(() => {
      fs.rmSync(dir, { recursive: true, force: true });
    });
}

async function startLicenseServer(
  handler: http.RequestListener,
): Promise<{ baseUrl: string; close: () => Promise<void> }> {
  const server = http.createServer(handler);
  await new Promise<void>((resolve, reject) => {
    server.once('error', reject);
    server.listen(0, '127.0.0.1', () => resolve());
  });
  const addr = server.address() as AddressInfo;
  const baseUrl = `http://127.0.0.1:${addr.port}/v1`;
  return {
    baseUrl,
    close: async () => {
      await new Promise<void>((resolve, reject) => {
        server.close((err) => (err ? reject(err) : resolve()));
      });
    },
  };
}

function createStaticLicenseHandler(
  customerId: string,
  getPayload: () => { rawJsonBuf: Buffer; sigHex: string } | null,
): http.RequestListener {
  return (req, res) => {
    const payload = getPayload();
    if (!payload) {
      res.writeHead(404);
      res.end('Not Found');
      return;
    }
    if (req.url === `/v1/customers/${customerId}.json`) {
      res.writeHead(200, { 'content-type': 'application/json' });
      res.end(payload.rawJsonBuf);
      return;
    }
    if (req.url === `/v1/customers/${customerId}.json.sig`) {
      res.writeHead(200, { 'content-type': 'text/plain' });
      res.end(`${payload.sigHex}\n`);
      return;
    }
    res.writeHead(404);
    res.end('Not Found');
  };
}

test('1. embedded official Ed25519 public key integrity and SHA-256 fingerprint', () => {
  assert.equal(OFFICIAL_LICENSE_PUBKEY_HEX.length, 64);
  assert.match(OFFICIAL_LICENSE_PUBKEY_HEX, /^[0-9a-f]{64}$/);

  const rawBytes = decodeHexStrict(OFFICIAL_LICENSE_PUBKEY_HEX, 32);
  assert.equal(rawBytes.length, 32);

  const keyObj = createEd25519PublicKeyFromHex(OFFICIAL_LICENSE_PUBKEY_HEX);
  assert.equal(keyObj.asymmetricKeyType, 'ed25519');
  assert.equal(keyObj.type, 'public');

  const fingerprintHex = crypto.createHash('sha256').update(rawBytes).digest('hex');
  assert.ok(
    fingerprintHex.startsWith('58aa000a9e0e64b1'),
    `Expected fingerprint prefix 58aa000a9e0e64b1, got ${fingerprintHex}`,
  );
});

test('2. online active license with website.enabled=true and unknown future fields populates signed cache + .rev floor', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;
  const doc = makeBaseLicenseDoc({
    customer_id: 'cust-online',
    revision: 7,
    future_unknown_field: { nested: true, version: 99 },
    products: {
      website: {
        enabled: true,
        future_website_flag: 'preview',
      },
      future_product: { enabled: true },
    },
  });
  const signed = signPayload(doc, keys.privateKey);

  await withTempCacheDir(async (cacheDir) => {
    const server = await startLicenseServer(
      createStaticLicenseHandler('cust-online', () => signed),
    );
    try {
      const result = await verifyWebsiteLicenseOnline({
        customerId: 'cust-online',
        pubkeyHex: keys.pubkeyHex,
        cacheDir,
        baseUrl: server.baseUrl,
        allowLoopbackHttp: true,
        now,
      });

      assert.equal(result.outcome, VerifyOutcome.VALID);
      assert.equal(result.allowed, true);
      assert.equal(result.revision, 7);
      assert.equal(result.cachedAt, null);
      assert.equal(result.license?.products?.website?.enabled, true);

      const cache = new SignedCache(cacheDir, 'customer-cust-online');
      assert.equal(fs.existsSync(cache.jsonPath), true);
      assert.equal(fs.existsSync(cache.sigPath), true);
      assert.equal(fs.existsSync(cache.metaPath), true);
      assert.equal(fs.existsSync(cache.revPath), true);
      assert.equal(cache.loadRevisionFloor(), 7);
    } finally {
      await server.close();
    }
  });
});

test('3. online active license with products.website.enabled=false or missing products.website fails closed', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;

  const cases: Array<{ label: string; doc: Record<string, unknown> }> = [
    {
      label: 'website.enabled=false',
      doc: makeBaseLicenseDoc({
        customer_id: 'cust-disabled',
        products: { website: { enabled: false } },
      }),
    },
    {
      label: 'missing products.website',
      doc: makeBaseLicenseDoc({
        customer_id: 'cust-disabled',
        products: { launcher: { enabled: true } },
      }),
    },
    {
      label: 'missing products object',
      doc: makeBaseLicenseDoc({
        customer_id: 'cust-disabled',
        products: undefined,
      }),
    },
  ];

  for (const testCase of cases) {
    const signed = signPayload(testCase.doc, keys.privateKey);
    await withTempCacheDir(async (cacheDir) => {
      const server = await startLicenseServer(
        createStaticLicenseHandler('cust-disabled', () => signed),
      );
      try {
        const result = await verifyWebsiteLicenseOnline({
          customerId: 'cust-disabled',
          pubkeyHex: keys.pubkeyHex,
          cacheDir,
          baseUrl: server.baseUrl,
          allowLoopbackHttp: true,
          now,
        });
        assert.equal(result.allowed, false, `Expected allowed=false for ${testCase.label}`);
      } finally {
        await server.close();
      }
    });
  }
});

test('4. revoked, suspended, and expired licenses fail closed, and remote revocation supersedes cached active license offline', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;

  const statusCases: Array<{
    doc: Record<string, unknown>;
    expectedOutcome: string;
  }> = [
    {
      doc: makeBaseLicenseDoc({ customer_id: 'cust-status', status: 'revoked', revision: 2 }),
      expectedOutcome: VerifyOutcome.REVOKED,
    },
    {
      doc: makeBaseLicenseDoc({ customer_id: 'cust-status', status: 'suspended', revision: 2 }),
      expectedOutcome: VerifyOutcome.SUSPENDED,
    },
    {
      doc: makeBaseLicenseDoc({
        customer_id: 'cust-status',
        status: 'active',
        revision: 2,
        expires_at: now - 10,
      }),
      expectedOutcome: VerifyOutcome.EXPIRED,
    },
  ];

  for (const sc of statusCases) {
    const signed = signPayload(sc.doc, keys.privateKey);
    const result = resolveCustomerLicense({
      fetched: signed,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-status',
      now,
    });
    assert.equal(result.allowed, false);
    assert.equal(result.outcome, sc.expectedOutcome);
  }

  // Remote revocation at higher revision must immediately overwrite previously cached active license.
  await withTempCacheDir(async (cacheDir) => {
    let currentPayload = signPayload(
      makeBaseLicenseDoc({ customer_id: 'cust-revoke', status: 'active', revision: 3 }),
      keys.privateKey,
    );

    const server = await startLicenseServer(
      createStaticLicenseHandler('cust-revoke', () => currentPayload),
    );
    const closedUrl = server.baseUrl;

    try {
      const onlineActive = await verifyWebsiteLicenseOnline({
        customerId: 'cust-revoke',
        pubkeyHex: keys.pubkeyHex,
        cacheDir,
        baseUrl: closedUrl,
        allowLoopbackHttp: true,
        now,
      });
      assert.equal(onlineActive.outcome, VerifyOutcome.VALID);
      assert.equal(onlineActive.allowed, true);

      // Server publishes revocation at revision 4.
      currentPayload = signPayload(
        makeBaseLicenseDoc({ customer_id: 'cust-revoke', status: 'revoked', revision: 4 }),
        keys.privateKey,
      );

      const onlineRevoked = await verifyWebsiteLicenseOnline({
        customerId: 'cust-revoke',
        pubkeyHex: keys.pubkeyHex,
        cacheDir,
        baseUrl: closedUrl,
        allowLoopbackHttp: true,
        now: now + 60,
      });
      assert.equal(onlineRevoked.outcome, VerifyOutcome.REVOKED);
      assert.equal(onlineRevoked.allowed, false);
    } finally {
      await server.close();
    }

    // Now server is offline — offline evaluation MUST remain revoked and MUST NOT resurrect rev 3.
    const offlineAfterRevoke = await verifyWebsiteLicenseOnline({
      customerId: 'cust-revoke',
      pubkeyHex: keys.pubkeyHex,
      cacheDir,
      baseUrl: closedUrl,
      allowLoopbackHttp: true,
      now: now + 120,
    });
    assert.equal(offlineAfterRevoke.outcome, VerifyOutcome.REVOKED);
    assert.equal(offlineAfterRevoke.allowed, false);
    assert.equal(offlineAfterRevoke.revision, 4);
  });
});

test('5. offline grace cache within 72h (+71h) returns valid_cached and allowed=true', async () => {
  const keys = generateEphemeralEd25519();
  const t0 = 1_800_000_000;
  const signed = signPayload(
    makeBaseLicenseDoc({
      customer_id: 'cust-grace-ok',
      revision: 2,
      expires_at: t0 + 86_400 * 30,
    }),
    keys.privateKey,
  );

  await withTempCacheDir(async (cacheDir) => {
    const server = await startLicenseServer(
      createStaticLicenseHandler('cust-grace-ok', () => signed),
    );
    const serverUrl = server.baseUrl;
    try {
      const online = await verifyWebsiteLicenseOnline({
        customerId: 'cust-grace-ok',
        pubkeyHex: keys.pubkeyHex,
        cacheDir,
        baseUrl: serverUrl,
        allowLoopbackHttp: true,
        now: t0,
      });
      assert.equal(online.outcome, VerifyOutcome.VALID);
      assert.equal(online.allowed, true);
    } finally {
      await server.close();
    }

    const offline71h = await verifyWebsiteLicenseOnline({
      customerId: 'cust-grace-ok',
      pubkeyHex: keys.pubkeyHex,
      cacheDir,
      baseUrl: serverUrl,
      allowLoopbackHttp: true,
      now: t0 + 71 * 3600,
    });
    assert.equal(offline71h.outcome, VerifyOutcome.VALID_CACHED);
    assert.equal(offline71h.allowed, true);
    assert.equal(offline71h.cachedAt, t0);
  });
});

test('6. offline grace cache beyond 72h (+73h) fails expired and clock rollback (now < fetchedAt) fails rollback_detected', async () => {
  const keys = generateEphemeralEd25519();
  const t0 = 1_800_000_000;
  const signed = signPayload(
    makeBaseLicenseDoc({
      customer_id: 'cust-grace-exp',
      revision: 2,
      expires_at: t0 + 86_400 * 30,
    }),
    keys.privateKey,
  );

  await withTempCacheDir(async (cacheDir) => {
    const cache = new SignedCache(cacheDir, 'customer-cust-grace-exp');
    cache.writeVerified(signed.rawJsonBuf, signed.sigHex, 2, t0);

    const expired73h = resolveCustomerLicense({
      fetched: null,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-grace-exp',
      cache,
      now: t0 + 73 * 3600,
    });
    assert.equal(expired73h.outcome, VerifyOutcome.EXPIRED);
    assert.equal(expired73h.allowed, false);

    const clockRollback = resolveCustomerLicense({
      fetched: null,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-grace-exp',
      cache,
      now: t0 - 60,
    });
    assert.equal(clockRollback.outcome, VerifyOutcome.ROLLBACK_DETECTED);
    assert.equal(clockRollback.allowed, false);
  });
});

test('7. tampered JSON payload, tampered .sig, wrong public key, and tampered offline cache JSON fail signature_invalid', async () => {
  const keys = generateEphemeralEd25519();
  const wrongKeys = generateEphemeralEd25519();
  const now = 1_800_000_000;
  const doc = makeBaseLicenseDoc({ customer_id: 'cust-tamper', revision: 1 });
  const signed = signPayload(doc, keys.privateKey);

  // Tampered JSON payload (single byte change after signing).
  const tamperedJsonBuf = Buffer.from(
    signed.rawJsonBuf.toString('utf8').replace('Alpha Server', 'Alpha Hacked'),
    'utf8',
  );
  const resTamperedJson = resolveCustomerLicense({
    fetched: { rawJsonBuf: tamperedJsonBuf, sigHex: signed.sigHex },
    pubkeyHex: keys.pubkeyHex,
    expectedCustomerId: 'cust-tamper',
    now,
  });
  assert.equal(resTamperedJson.outcome, VerifyOutcome.SIGNATURE_INVALID);
  assert.equal(resTamperedJson.allowed, false);

  // Tampered .sig (flip first hex nibble).
  const firstNibble = signed.sigHex[0] === '0' ? '1' : '0';
  const tamperedSigHex = `${firstNibble}${signed.sigHex.slice(1)}`;
  const resTamperedSig = resolveCustomerLicense({
    fetched: { rawJsonBuf: signed.rawJsonBuf, sigHex: tamperedSigHex },
    pubkeyHex: keys.pubkeyHex,
    expectedCustomerId: 'cust-tamper',
    now,
  });
  assert.equal(resTamperedSig.outcome, VerifyOutcome.SIGNATURE_INVALID);
  assert.equal(resTamperedSig.allowed, false);

  // Wrong public key.
  const resWrongKey = resolveCustomerLicense({
    fetched: signed,
    pubkeyHex: wrongKeys.pubkeyHex,
    expectedCustomerId: 'cust-tamper',
    now,
  });
  assert.equal(resWrongKey.outcome, VerifyOutcome.SIGNATURE_INVALID);
  assert.equal(resWrongKey.allowed, false);

  // Tampered offline cache JSON.
  await withTempCacheDir(async (cacheDir) => {
    const cache = new SignedCache(cacheDir, 'customer-cust-tamper');
    cache.writeVerified(signed.rawJsonBuf, signed.sigHex, 1, now);
    fs.writeFileSync(cache.jsonPath, tamperedJsonBuf);

    const resTamperedCache = resolveCustomerLicense({
      fetched: null,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-tamper',
      cache,
      now: now + 60,
    });
    assert.equal(resTamperedCache.outcome, VerifyOutcome.SIGNATURE_INVALID);
    assert.equal(resTamperedCache.allowed, false);
  });
});

test('8. revision rollback (revision < persisted .rev floor) fails rollback_detected both online and offline', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;
  const rev5 = signPayload(
    makeBaseLicenseDoc({ customer_id: 'cust-rev', revision: 5 }),
    keys.privateKey,
  );
  const rev4 = signPayload(
    makeBaseLicenseDoc({ customer_id: 'cust-rev', revision: 4 }),
    keys.privateKey,
  );

  await withTempCacheDir(async (cacheDir) => {
    const cache = new SignedCache(cacheDir, 'customer-cust-rev');
    cache.writeVerified(rev5.rawJsonBuf, rev5.sigHex, 5, now);
    assert.equal(cache.loadRevisionFloor(), 5);

    // Online rollback attempt (validly signed rev 4 < floor 5).
    const onlineRollback = resolveCustomerLicense({
      fetched: rev4,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-rev',
      cache,
      now: now + 60,
    });
    assert.equal(onlineRollback.outcome, VerifyOutcome.ROLLBACK_DETECTED);
    assert.equal(onlineRollback.allowed, false);

    // Offline rollback attempt (replace cached json/sig with validly signed rev 4 while .rev remains 5).
    fs.writeFileSync(cache.jsonPath, rev4.rawJsonBuf);
    fs.writeFileSync(cache.sigPath, `${rev4.sigHex}\n`, 'utf8');

    const offlineRollback = resolveCustomerLicense({
      fetched: null,
      pubkeyHex: keys.pubkeyHex,
      expectedCustomerId: 'cust-rev',
      cache,
      now: now + 120,
    });
    assert.equal(offlineRollback.outcome, VerifyOutcome.ROLLBACK_DETECTED);
    assert.equal(offlineRollback.allowed, false);
  });
});

test('9. unsupported schema (schema: 2) fails schema_unsupported', () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;
  const signed = signPayload(
    makeBaseLicenseDoc({ customer_id: 'cust-schema2', schema: 2, revision: 1 }),
    keys.privateKey,
  );

  const result = resolveCustomerLicense({
    fetched: signed,
    pubkeyHex: keys.pubkeyHex,
    expectedCustomerId: 'cust-schema2',
    now,
  });
  assert.equal(result.outcome, VerifyOutcome.SCHEMA_UNSUPPORTED);
  assert.equal(result.allowed, false);
});

test('10. HTTP fetch security hardening: non-HTTPS rejected without cache fallback, 302 redirect rejected, oversized payload rejected', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;

  // 10a. Non-HTTPS URL rejected when allowLoopbackHttp is false (no silent cache fallback).
  await withTempCacheDir(async (cacheDir) => {
    const signed = signPayload(
      makeBaseLicenseDoc({ customer_id: 'cust-http', revision: 1 }),
      keys.privateKey,
    );
    const cache = new SignedCache(cacheDir, 'customer-cust-http');
    cache.writeVerified(signed.rawJsonBuf, signed.sigHex, 1, now);

    await assert.rejects(
      () => fetchSignedLicense('http://127.0.0.1:18080/v1/customers/cust-http.json'),
      (err: unknown) => err instanceof LicenseUrlError,
    );

    await assert.rejects(
      () =>
        verifyWebsiteLicenseOnline({
          customerId: 'cust-http',
          pubkeyHex: keys.pubkeyHex,
          cacheDir,
          baseUrl: 'http://127.0.0.1:18080/v1',
          allowLoopbackHttp: false,
          now: now + 60,
        }),
      (err: unknown) => err instanceof LicenseUrlError,
    );
  });

  // 10b. HTTP 302 redirect rejected (redirect: 'error').
  const redirectServer = await startLicenseServer((req, res) => {
    res.writeHead(302, { location: '/v1/customers/other.json' });
    res.end();
  });
  try {
    await assert.rejects(() =>
      fetchSignedLicense(`${redirectServer.baseUrl}/customers/cust-redir.json`, {
        allowLoopbackHttp: true,
      }),
    );
  } finally {
    await redirectServer.close();
  }

  // 10c. Oversized payload (> 256 KiB) rejected (stream-capped without Content-Length).
  const oversizedChunk = Buffer.alloc(64 * 1024, 0x61); // 64 KiB
  const oversizedServer = await startLicenseServer((req, res) => {
    if (req.url?.endsWith('.sig')) {
      res.writeHead(200, { 'content-type': 'text/plain' });
      res.end(`${'a'.repeat(128)}\n`);
      return;
    }
    res.writeHead(200, { 'content-type': 'application/json' });
    const chunksNeeded = Math.ceil((MAX_LICENSE_JSON_BYTES + 1024) / oversizedChunk.length);
    for (let i = 0; i < chunksNeeded; i += 1) {
      res.write(oversizedChunk);
    }
    res.end();
  });
  try {
    await assert.rejects(
      () =>
        fetchSignedLicense(`${oversizedServer.baseUrl}/customers/cust-big.json`, {
          allowLoopbackHttp: true,
        }),
      /exceeded 262144 bytes cap/,
    );
  } finally {
    await oversizedServer.close();
  }
});

test('11. enforceStartupLicenseGate and loadEnvironment policy checks', async () => {
  const keys = generateEphemeralEd25519();
  const now = 1_800_000_000;
  const expectedDefaultCacheDir = path.join(SERVICE_ROOT, 'data', 'storage', 'license-cache');

  // 11a. loadEnvironment handles unset AND blank license env vars without zod errors.
  const unsetEnv = loadEnvironment({
    NODE_ENV: 'test',
    SYNAPTIX_CUSTOMER_ID: undefined,
    SYNAPTIX_LICENSE_CACHE_DIR: undefined,
    SYNAPTIX_LICENSE_BASE_URL: undefined,
  });
  assert.equal(unsetEnv.SYNAPTIX_CUSTOMER_ID, '');
  assert.equal(unsetEnv.SYNAPTIX_LICENSE_CACHE_DIR, expectedDefaultCacheDir);
  assert.equal(unsetEnv.SYNAPTIX_LICENSE_BASE_URL, '');

  const blankEnv = loadEnvironment({
    NODE_ENV: 'test',
    SYNAPTIX_CUSTOMER_ID: '',
    SYNAPTIX_LICENSE_CACHE_DIR: '   ',
    SYNAPTIX_LICENSE_BASE_URL: '',
  });
  assert.equal(blankEnv.SYNAPTIX_CUSTOMER_ID, '');
  assert.equal(blankEnv.SYNAPTIX_LICENSE_CACHE_DIR, expectedDefaultCacheDir);
  assert.equal(blankEnv.SYNAPTIX_LICENSE_BASE_URL, '');

  // Helper to capture logger output cleanly without polluting test output.
  const makeSilentLogger = () => {
    const warnings: string[] = [];
    const infos: string[] = [];
    return {
      warnings,
      infos,
      logger: {
        warn: (msg: string) => warnings.push(String(msg)),
        info: (msg: string) => infos.push(String(msg)),
      },
    };
  };

  // 11b. Local non-prod sandbox with empty SYNAPTIX_CUSTOMER_ID -> logs warning & skips.
  {
    const sink = makeSilentLogger();
    const devSandboxEnv: StartupLicenseGateEnv = {
      NODE_ENV: 'development',
      RF_GAME_DRIVER: 'sandbox',
      RF_ALLOW_LIVE_WRITES: false,
      SYNAPTIX_CUSTOMER_ID: '',
      SYNAPTIX_LICENSE_CACHE_DIR: expectedDefaultCacheDir,
      SYNAPTIX_LICENSE_BASE_URL: '',
    };
    const gateRes = await enforceStartupLicenseGate(devSandboxEnv, {
      logger: sink.logger,
    });
    assert.equal(gateRes.status, 'skipped');
    assert.equal(gateRes.allowed, true);
    assert.equal(gateRes.result, null);
    assert.equal(sink.warnings.length, 1);
  }

  // 11c. NODE_ENV=production with empty SYNAPTIX_CUSTOMER_ID -> rejects fail-closed.
  await assert.rejects(
    () =>
      enforceStartupLicenseGate(
        {
          NODE_ENV: 'production',
          RF_GAME_DRIVER: 'sandbox',
          RF_ALLOW_LIVE_WRITES: false,
          SYNAPTIX_CUSTOMER_ID: '',
          SYNAPTIX_LICENSE_CACHE_DIR: expectedDefaultCacheDir,
          SYNAPTIX_LICENSE_BASE_URL: '',
        },
        { logger: makeSilentLogger().logger },
      ),
    /SYNAPTIX_CUSTOMER_ID is required/,
  );

  // 11d. RF_ALLOW_LIVE_WRITES=true with empty SYNAPTIX_CUSTOMER_ID -> rejects fail-closed.
  await assert.rejects(
    () =>
      enforceStartupLicenseGate(
        {
          NODE_ENV: 'development',
          RF_GAME_DRIVER: 'mssql',
          RF_ALLOW_LIVE_WRITES: true,
          SYNAPTIX_CUSTOMER_ID: '',
          SYNAPTIX_LICENSE_CACHE_DIR: expectedDefaultCacheDir,
          SYNAPTIX_LICENSE_BASE_URL: '',
        },
        { logger: makeSilentLogger().logger },
      ),
    /SYNAPTIX_CUSTOMER_ID is required/,
  );

  // 11e. Path-traversal SYNAPTIX_CUSTOMER_ID='../evil' -> rejects fail-closed.
  await assert.rejects(
    () =>
      enforceStartupLicenseGate(
        {
          NODE_ENV: 'development',
          RF_GAME_DRIVER: 'sandbox',
          RF_ALLOW_LIVE_WRITES: false,
          SYNAPTIX_CUSTOMER_ID: '../evil',
          SYNAPTIX_LICENSE_CACHE_DIR: expectedDefaultCacheDir,
          SYNAPTIX_LICENSE_BASE_URL: '',
        },
        { logger: makeSilentLogger().logger },
      ),
    /invalid SYNAPTIX_CUSTOMER_ID/,
  );

  // 11f. SYNAPTIX_CUSTOMER_ID set in dev/sandbox -> enforces gate (verified vs website.enabled=false vs revoked).
  await withTempCacheDir(async (cacheDir) => {
    let currentPayload = signPayload(
      makeBaseLicenseDoc({
        customer_id: 'cust-gate',
        status: 'active',
        revision: 1,
        products: { website: { enabled: true } },
      }),
      keys.privateKey,
    );

    const server = await startLicenseServer(
      createStaticLicenseHandler('cust-gate', () => currentPayload),
    );

    try {
      const gateEnv: StartupLicenseGateEnv = {
        NODE_ENV: 'development',
        RF_GAME_DRIVER: 'sandbox',
        RF_ALLOW_LIVE_WRITES: false,
        SYNAPTIX_CUSTOMER_ID: 'cust-gate',
        SYNAPTIX_LICENSE_CACHE_DIR: cacheDir,
        SYNAPTIX_LICENSE_BASE_URL: server.baseUrl,
      };

      const sink = makeSilentLogger();
      const verified = await enforceStartupLicenseGate(gateEnv, {
        pubkeyHex: keys.pubkeyHex,
        allowLoopbackHttp: true,
        now,
        logger: sink.logger,
      });
      assert.equal(verified.status, 'verified');
      assert.equal(verified.allowed, true);
      assert.equal(verified.result?.outcome, VerifyOutcome.VALID);
      assert.equal(sink.infos.length, 1);

      // website.enabled = false at revision 2 -> rejects fail-closed.
      currentPayload = signPayload(
        makeBaseLicenseDoc({
          customer_id: 'cust-gate',
          status: 'active',
          revision: 2,
          products: { website: { enabled: false } },
        }),
        keys.privateKey,
      );
      await assert.rejects(
        () =>
          enforceStartupLicenseGate(gateEnv, {
            pubkeyHex: keys.pubkeyHex,
            allowLoopbackHttp: true,
            now: now + 60,
            logger: makeSilentLogger().logger,
          }),
        /SynaptixLicense verification failed/,
      );

      // status = revoked at revision 3 -> rejects fail-closed.
      currentPayload = signPayload(
        makeBaseLicenseDoc({
          customer_id: 'cust-gate',
          status: 'revoked',
          revision: 3,
          products: { website: { enabled: true } },
        }),
        keys.privateKey,
      );
      await assert.rejects(
        () =>
          enforceStartupLicenseGate(gateEnv, {
            pubkeyHex: keys.pubkeyHex,
            allowLoopbackHttp: true,
            now: now + 120,
            logger: makeSilentLogger().logger,
          }),
        /outcome=revoked/,
      );
    } finally {
      await server.close();
    }
  });
});
