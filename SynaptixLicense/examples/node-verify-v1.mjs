#!/usr/bin/env node
/**
 * SynaptixLicense v1 — Zero-Dependency Node.js (v22+) Reference Verifier
 *
 * Reference implementation for Track 3 (SynaptixWebsite `platform-api`) and
 * cross-verification against `synaptix-license-cli` Ed25519 signatures.
 *
 * Security invariants:
 * - Ed25519 verification runs over exact raw JSON bytes before JSON.parse().
 * - Raw 32-byte Ed25519 public key is wrapped in RFC 8410 SPKI DER prefix
 *   `302a300506032b6570032100` for `node:crypto`.
 * - Salted SHA-256 uses `SYNAPTIX-LIC-V1|<salt>|<TRIMMED_UPPER_VALUE>`.
 * - Unknown JSON fields are ignored; any `schema !== 1` is rejected.
 * - Monotonic revision floor (`<stem>.rev`) prevents downgrade/rollback attacks.
 * - Offline grace cache (default 72h for server/website) re-verifies signature,
 *   checks clock rollback, enforces grace window and `expires_at`, and fails closed.
 *
 * CLI Usage:
 *   node SynaptixLicense/examples/node-verify-v1.mjs --self-test
 *   node SynaptixLicense/examples/node-verify-v1.mjs --verify <64-hex-pubkey> <path/to/file.json>
 */

import crypto from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

export const SCHEMA_VERSION = 1;
export const HASH_DOMAIN = "SYNAPTIX-LIC-V1";
export const DEFAULT_SERVER_GRACE_HOURS = 72;
export const DEFAULT_PAGES_BASE_URL = "https://nyx0xx.github.io/synaptix-licenses/v1";
export const FETCH_TIMEOUT_MS = 5_000;
export const MAX_LICENSE_JSON_BYTES = 256 * 1024;
export const MAX_SIG_BYTES = 256;

// RFC 8410 SubjectPublicKeyInfo (SPKI) DER prefix for raw 32-byte Ed25519 public keys.
const ED25519_SPKI_PREFIX = Buffer.from("302a300506032b6570032100", "hex");

export const VerifyOutcome = Object.freeze({
  VALID: "valid",
  VALID_CACHED: "valid_cached",
  EXPIRED: "expired",
  REVOKED: "revoked",
  SUSPENDED: "suspended",
  HWID_MISMATCH: "hwid_mismatch",
  INVALID_KEY: "invalid_key",
  SIGNATURE_INVALID: "signature_invalid",
  ROLLBACK_DETECTED: "rollback_detected",
  SCHEMA_UNSUPPORTED: "schema_unsupported",
  UNREACHABLE_NO_CACHE: "unreachable_no_cache",
});

export function isAllowedOutcome(outcome) {
  return outcome === VerifyOutcome.VALID || outcome === VerifyOutcome.VALID_CACHED;
}

export function nowUnix() {
  return Math.floor(Date.now() / 1000);
}

/**
 * Decodes a strict fixed-length hexadecimal string (trimming outer whitespace).
 * @param {string} hexStr
 * @param {number} expectedBytes
 * @returns {Buffer}
 */
export function decodeHexStrict(hexStr, expectedBytes) {
  if (typeof hexStr !== "string") {
    throw new Error("Hex input must be a string");
  }
  const trimmed = hexStr.trim();
  const expectedChars = expectedBytes * 2;
  if (trimmed.length !== expectedChars || !/^[0-9a-fA-F]+$/.test(trimmed)) {
    throw new Error(
      `Invalid hex string: expected ${expectedChars} hex chars, got ${trimmed.length}`
    );
  }
  return Buffer.from(trimmed, "hex");
}

/**
 * Wraps a 32-byte hex Ed25519 public key into a Node.js `KeyObject`.
 * @param {string} pubkeyHex
 * @returns {crypto.KeyObject}
 */
export function createEd25519PublicKeyFromHex(pubkeyHex) {
  const rawPub = decodeHexStrict(pubkeyHex, 32);
  const spkiDer = Buffer.concat([ED25519_SPKI_PREFIX, rawPub]);
  return crypto.createPublicKey({ key: spkiDer, format: "der", type: "spki" });
}

/**
 * Verifies a detached lowercase/uppercase hex Ed25519 signature over exact raw bytes.
 * @param {Buffer|Uint8Array} rawJsonBuf
 * @param {string} sigHex
 * @param {string} pubkeyHex
 * @returns {boolean}
 */
export function verifyDetachedSignature(rawJsonBuf, sigHex, pubkeyHex) {
  try {
    const pubKeyObj = createEd25519PublicKeyFromHex(pubkeyHex);
    const sigBuf = decodeHexStrict(sigHex, 64);
    const dataBuf = Buffer.isBuffer(rawJsonBuf) ? rawJsonBuf : Buffer.from(rawJsonBuf);
    return crypto.verify(null, dataBuf, pubKeyObj, sigBuf);
  } catch {
    return false;
  }
}

/**
 * Normalizes a license key or HWID: trim + ASCII uppercase.
 * @param {string} value
 * @returns {string}
 */
export function normalizeValue(value) {
  return String(value).trim().toUpperCase();
}

/**
 * Computes `hex_lower(SHA256("SYNAPTIX-LIC-V1|" + salt + "|" + normalizeValue(value)))`.
 * @param {string} salt
 * @param {string} value
 * @returns {string}
 */
export function saltedHash(salt, value) {
  const normalized = normalizeValue(value);
  return crypto
    .createHash("sha256")
    .update(`${HASH_DOMAIN}|${salt}|${normalized}`, "utf8")
    .digest("hex");
}

/**
 * Constant-time UTF-8 string comparison for hex digests.
 * @param {string} a
 * @param {string} b
 * @returns {boolean}
 */
export function constantTimeEq(a, b) {
  if (typeof a !== "string" || typeof b !== "string") return false;
  const bufA = Buffer.from(a, "utf8");
  const bufB = Buffer.from(b, "utf8");
  if (bufA.length !== bufB.length) return false;
  return crypto.timingSafeEqual(bufA, bufB);
}

/**
 * Signed local offline grace cache and monotonic revision floor (`<stem>.{json,sig,meta,rev}`).
 */
export class SignedCache {
  /**
   * @param {string} dir
   * @param {string} [stem="license"]
   */
  constructor(dir, stem = "license") {
    this.dir = dir;
    this.stem = stem;
  }

  get jsonPath() {
    return path.join(this.dir, `${this.stem}.json`);
  }

  get sigPath() {
    return path.join(this.dir, `${this.stem}.sig`);
  }

  get metaPath() {
    return path.join(this.dir, `${this.stem}.meta`);
  }

  get revPath() {
    return path.join(this.dir, `${this.stem}.rev`);
  }

  /**
   * Loads the persisted monotonic revision floor (`0` if absent). Throws on corruption.
   * @returns {number}
   */
  loadRevisionFloor() {
    if (!fs.existsSync(this.revPath)) {
      return 0;
    }
    const text = fs.readFileSync(this.revPath, "utf8").trim();
    if (!/^\d+$/.test(text)) {
      throw new Error("Corrupted revision floor file");
    }
    const rev = Number(text);
    if (!Number.isSafeInteger(rev) || rev < 0) {
      throw new Error("Invalid revision floor value");
    }
    return rev;
  }

  /**
   * Checks `revision >= persisted_floor`.
   * @param {number} revision
   * @returns {{ ok: boolean, floor?: number, error?: string }}
   */
  checkRevision(revision) {
    let floor;
    try {
      floor = this.loadRevisionFloor();
    } catch (err) {
      return { ok: false, error: err.message };
    }
    if (typeof revision !== "number" || !Number.isSafeInteger(revision) || revision < floor) {
      return {
        ok: false,
        floor,
        error: `License revision rollback detected: revision ${revision} < floor ${floor}`,
      };
    }
    return { ok: true, floor };
  }

  /**
   * Persists verified `(rawJsonBuf, sigHex, revision, fetchedAt)` to disk.
   * @param {Buffer} rawJsonBuf
   * @param {string} sigHex
   * @param {number} revision
   * @param {number} fetchedAt
   */
  writeVerified(rawJsonBuf, sigHex, revision, fetchedAt) {
    fs.mkdirSync(this.dir, { recursive: true });
    const floor = this.loadRevisionFloor();
    const nextFloor = Math.max(floor, revision);
    fs.writeFileSync(this.jsonPath, rawJsonBuf);
    fs.writeFileSync(this.sigPath, `${sigHex.trim()}\n`, "utf8");
    fs.writeFileSync(this.metaPath, `${JSON.stringify({ fetched_at: fetchedAt })}\n`, "utf8");
    fs.writeFileSync(this.revPath, `${nextFloor}\n`, "utf8");
  }

  /**
   * Reads and cryptographically re-verifies the cached payload.
   * @param {string} pubkeyHex
   * @param {number} now
   * @returns {{ ok: true, rawJsonBuf: Buffer, sigHex: string, fetchedAt: number } | { ok: false, outcome: string, message: string }}
   */
  readVerifiedRaw(pubkeyHex, now) {
    if (!fs.existsSync(this.jsonPath) || !fs.existsSync(this.sigPath) || !fs.existsSync(this.metaPath)) {
      return {
        ok: false,
        outcome: VerifyOutcome.UNREACHABLE_NO_CACHE,
        message: "Unable to reach license server and no valid offline cache is available.",
      };
    }

    let rawJsonBuf;
    let sigHex;
    let meta;
    try {
      rawJsonBuf = fs.readFileSync(this.jsonPath);
      sigHex = fs.readFileSync(this.sigPath, "utf8").trim();
      meta = JSON.parse(fs.readFileSync(this.metaPath, "utf8"));
    } catch (err) {
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: `Failed to read cached license: ${err.message}`,
      };
    }

    if (!verifyDetachedSignature(rawJsonBuf, sigHex, pubkeyHex)) {
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: "Cached license failed Ed25519 signature verification.",
      };
    }

    const fetchedAt = meta?.fetched_at;
    if (typeof fetchedAt !== "number" || !Number.isFinite(fetchedAt)) {
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: "Corrupted cache metadata: missing fetched_at.",
      };
    }

    if (now < fetchedAt) {
      return {
        ok: false,
        outcome: VerifyOutcome.ROLLBACK_DETECTED,
        message: `System clock rollback detected (now ${now} < cached fetched_at ${fetchedAt}).`,
      };
    }

    return { ok: true, rawJsonBuf, sigHex, fetchedAt };
  }
}

/**
 * Checks whether `now` falls within `graceHours` of `fetchedAt`.
 * @param {number} fetchedAt
 * @param {number} now
 * @param {number} graceHours
 * @returns {{ ok: boolean, outcome?: string, message?: string }}
 */
export function checkGraceWindow(fetchedAt, now, graceHours) {
  if (now < fetchedAt) {
    return {
      ok: false,
      outcome: VerifyOutcome.ROLLBACK_DETECTED,
      message: `System clock rollback detected (now ${now} < cached fetched_at ${fetchedAt}).`,
    };
  }
  const maxAgeSecs = Math.max(0, Number(graceHours)) * 3600;
  if (now - fetchedAt > maxAgeSecs) {
    return {
      ok: false,
      outcome: VerifyOutcome.EXPIRED,
      message: `Offline license grace window (${graceHours}h) has expired.`,
    };
  }
  return { ok: true };
}

/**
 * Parses and validates `schema === 1` on a raw CustomerLicenseV1 JSON buffer.
 * Unknown fields are intentionally ignored for forward compatibility.
 * @param {Buffer} rawJsonBuf
 */
export function parseCustomerLicenseV1(rawJsonBuf) {
  let doc;
  try {
    doc = JSON.parse(rawJsonBuf.toString("utf8"));
  } catch (err) {
    return { ok: false, outcome: VerifyOutcome.SCHEMA_UNSUPPORTED, message: `Invalid JSON: ${err.message}` };
  }
  if (!doc || typeof doc !== "object" || doc.schema !== SCHEMA_VERSION) {
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: `Unsupported license schema version: expected ${SCHEMA_VERSION}, found ${doc?.schema}`,
    };
  }
  if (typeof doc.customer_id !== "string" || typeof doc.revision !== "number" || typeof doc.salt !== "string") {
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: "Missing required CustomerLicenseV1 fields (customer_id, revision, salt).",
    };
  }
  return { ok: true, license: doc };
}

function evaluateCustomerLicense(license, expectedCustomerId, serverHwid, now, cachedAt) {
  const revision = license.revision;

  if (expectedCustomerId && license.customer_id !== expectedCustomerId) {
    return {
      outcome: VerifyOutcome.INVALID_KEY,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: "Customer ID in signed license does not match expected customer.",
    };
  }

  if (license.status === "revoked") {
    return {
      outcome: VerifyOutcome.REVOKED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: "License has been revoked.",
    };
  }

  if (license.status === "suspended") {
    return {
      outcome: VerifyOutcome.SUSPENDED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: "License is currently suspended.",
    };
  }

  if (license.status !== "active") {
    return {
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: `Unsupported license status: ${license.status}`,
    };
  }

  const expiresAt = Number(license.expires_at ?? 0);
  if (expiresAt > 0 && now > expiresAt) {
    return {
      outcome: VerifyOutcome.EXPIRED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: "License has expired.",
    };
  }

  if (serverHwid != null) {
    const candidate = saltedHash(license.salt, serverHwid);
    const allowedHashes = Array.isArray(license.server_hwid_hashes) ? license.server_hwid_hashes : [];
    let matched = false;
    for (const allowedHash of allowedHashes) {
      if (constantTimeEq(String(allowedHash), candidate)) {
        matched = true;
      }
    }
    if (!matched) {
      return {
        outcome: VerifyOutcome.HWID_MISMATCH,
        allowed: false,
        license,
        revision,
        cachedAt,
        message: "Hardware ID does not match this license.",
      };
    }
  }

  const outcome = cachedAt != null ? VerifyOutcome.VALID_CACHED : VerifyOutcome.VALID;
  return {
    outcome,
    allowed: true,
    license,
    revision,
    cachedAt,
    message:
      outcome === VerifyOutcome.VALID_CACHED
        ? "License verified using signed offline grace cache."
        : "License verified online.",
  };
}

/**
 * Resolves a CustomerLicenseV1 from an online payload or falls back to signed offline cache.
 *
 * @param {object} opts
 * @param {{ rawJsonBuf: Buffer, sigHex: string } | null} opts.fetched
 * @param {string} opts.pubkeyHex
 * @param {string | null} [opts.expectedCustomerId=null]
 * @param {string | null} [opts.serverHwid=null]
 * @param {SignedCache | null} [opts.cache=null]
 * @param {number | null} [opts.graceOverrideHours=DEFAULT_SERVER_GRACE_HOURS]
 * @param {number} [opts.now=nowUnix()]
 */
export function resolveCustomerLicense({
  fetched = null,
  pubkeyHex,
  expectedCustomerId = null,
  serverHwid = null,
  cache = null,
  graceOverrideHours = DEFAULT_SERVER_GRACE_HOURS,
  now = nowUnix(),
}) {
  if (fetched) {
    if (!verifyDetachedSignature(fetched.rawJsonBuf, fetched.sigHex, pubkeyHex)) {
      return {
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        allowed: false,
        license: null,
        revision: null,
        cachedAt: null,
        message: "License signature verification failed.",
      };
    }

    const parsed = parseCustomerLicenseV1(fetched.rawJsonBuf);
    if (!parsed.ok) {
      return {
        outcome: parsed.outcome,
        allowed: false,
        license: null,
        revision: null,
        cachedAt: null,
        message: parsed.message,
      };
    }

    const license = parsed.license;
    if (cache) {
      const revCheck = cache.checkRevision(license.revision);
      if (!revCheck.ok) {
        return {
          outcome: VerifyOutcome.ROLLBACK_DETECTED,
          allowed: false,
          license: null,
          revision: license.revision,
          cachedAt: null,
          message: revCheck.error,
        };
      }
      // Persist authentic signed document before status evaluation so remote revocations
      // immediately supersede any previously cached active license.
      try {
        cache.writeVerified(fetched.rawJsonBuf, fetched.sigHex, license.revision, now);
      } catch {
        // Non-fatal if cache dir is read-only; online result still stands.
      }
    }

    return evaluateCustomerLicense(license, expectedCustomerId, serverHwid, now, null);
  }

  if (!cache) {
    return {
      outcome: VerifyOutcome.UNREACHABLE_NO_CACHE,
      allowed: false,
      license: null,
      revision: null,
      cachedAt: null,
      message: "Unable to reach license server and no valid offline cache is available.",
    };
  }

  const cached = cache.readVerifiedRaw(pubkeyHex, now);
  if (!cached.ok) {
    return {
      outcome: cached.outcome,
      allowed: false,
      license: null,
      revision: null,
      cachedAt: null,
      message: cached.message,
    };
  }

  const parsed = parseCustomerLicenseV1(cached.rawJsonBuf);
  if (!parsed.ok) {
    return {
      outcome: parsed.outcome,
      allowed: false,
      license: null,
      revision: null,
      cachedAt: cached.fetchedAt,
      message: parsed.message,
    };
  }

  const license = parsed.license;
  const revCheck = cache.checkRevision(license.revision);
  if (!revCheck.ok) {
    return {
      outcome: VerifyOutcome.ROLLBACK_DETECTED,
      allowed: false,
      license: null,
      revision: license.revision,
      cachedAt: cached.fetchedAt,
      message: revCheck.error,
    };
  }

  const graceHours =
    graceOverrideHours != null ? graceOverrideHours : Number(license.offline_grace_hours ?? DEFAULT_SERVER_GRACE_HOURS);
  const grace = checkGraceWindow(cached.fetchedAt, now, graceHours);
  if (!grace.ok) {
    return {
      outcome: grace.outcome,
      allowed: false,
      license: null,
      revision: license.revision,
      cachedAt: cached.fetchedAt,
      message: grace.message,
    };
  }

  return evaluateCustomerLicense(license, expectedCustomerId, serverHwid, now, cached.fetchedAt);
}

/**
 * Fetches `<jsonUrl>` and `<jsonUrl>.sig` over HTTPS with `redirect: "error"`, 5s timeout,
 * and a 256 KiB JSON cap. Zero external npm dependencies (uses Node.js v22+ built-in `fetch`).
 *
 * @param {string} jsonUrl
 * @param {{ allowLoopbackHttp?: boolean }} [options]
 * @returns {Promise<{ rawJsonBuf: Buffer, sigHex: string }>}
 */
export async function fetchSignedLicense(jsonUrl, { allowLoopbackHttp = false } = {}) {
  const parsed = new URL(jsonUrl);
  const isHttps = parsed.protocol === "https:";
  const isLoopback =
    parsed.protocol === "http:" &&
    (parsed.hostname === "127.0.0.1" || parsed.hostname === "localhost" || parsed.hostname === "[::1]");
  if (!isHttps && !(allowLoopbackHttp && isLoopback)) {
    throw new Error(`Disallowed license URL scheme: ${parsed.protocol}`);
  }

  const sigUrl = `${jsonUrl}.sig`;
  const [jsonRes, sigRes] = await Promise.all([
    fetch(jsonUrl, { redirect: "error", signal: AbortSignal.timeout(FETCH_TIMEOUT_MS) }),
    fetch(sigUrl, { redirect: "error", signal: AbortSignal.timeout(FETCH_TIMEOUT_MS) }),
  ]);

  if (!jsonRes.ok) {
    throw new Error(`License JSON HTTP ${jsonRes.status}`);
  }
  if (!sigRes.ok) {
    throw new Error(`License signature HTTP ${sigRes.status}`);
  }

  const rawJsonBuf = Buffer.from(await jsonRes.arrayBuffer());
  if (rawJsonBuf.length > MAX_LICENSE_JSON_BYTES) {
    throw new Error(`License JSON exceeded ${MAX_LICENSE_JSON_BYTES} bytes cap`);
  }

  const rawSigBuf = Buffer.from(await sigRes.arrayBuffer());
  if (rawSigBuf.length > MAX_SIG_BYTES) {
    throw new Error(`License signature exceeded ${MAX_SIG_BYTES} bytes cap`);
  }

  return { rawJsonBuf, sigHex: rawSigBuf.toString("utf8").trim() };
}

/**
 * High-level helper for `SynaptixWebsite/platform-api` startup verification.
 * Checks customer entitlement + `products.website.enabled === true`.
 */
export async function verifyWebsiteLicenseOnline({
  customerId,
  pubkeyHex,
  cacheDir,
  baseUrl = DEFAULT_PAGES_BASE_URL,
  graceHours = DEFAULT_SERVER_GRACE_HOURS,
}) {
  const url = `${baseUrl.replace(/\/+$/, "")}/customers/${customerId}.json`;
  const cache = cacheDir ? new SignedCache(cacheDir, `customer-${customerId}`) : null;
  let fetched = null;
  try {
    fetched = await fetchSignedLicense(url);
  } catch {
    fetched = null;
  }

  const result = resolveCustomerLicense({
    fetched,
    pubkeyHex,
    expectedCustomerId: customerId,
    serverHwid: null,
    cache,
    graceOverrideHours: graceHours,
  });

  if (result.allowed && !result.license?.products?.website?.enabled) {
    return {
      ...result,
      allowed: false,
      outcome: VerifyOutcome.SUSPENDED,
      message: "Website module is not enabled for this customer license.",
    };
  }
  return result;
}

// ---------------------------------------------------------------------------
// CLI: --self-test and --verify <pubkey-hex> <json-file>
// ---------------------------------------------------------------------------

function assertEq(actual, expected, label) {
  if (actual !== expected) {
    throw new Error(`Assertion failed [${label}]: expected ${JSON.stringify(expected)}, got ${JSON.stringify(actual)}`);
  }
}

function runSelfTest() {
  const { publicKey, privateKey } = crypto.generateKeyPairSync("ed25519");
  const spkiDer = publicKey.export({ format: "der", type: "spki" });
  const pubkeyHex = spkiDer.subarray(spkiDer.length - 32).toString("hex");

  const { publicKey: wrongPub } = crypto.generateKeyPairSync("ed25519");
  const wrongSpkiDer = wrongPub.export({ format: "der", type: "spki" });
  const wrongPubkeyHex = wrongSpkiDer.subarray(wrongSpkiDer.length - 32).toString("hex");

  const signJson = (obj) => {
    const rawJsonBuf = Buffer.from(`${JSON.stringify(obj, null, 2)}\n`, "utf8");
    const sigHex = crypto.sign(null, rawJsonBuf, privateKey).toString("hex");
    return { rawJsonBuf, sigHex };
  };

  const salt = "0123456789abcdef0123456789abcdef";
  const serverHwid = "MB-VPS-998877";
  const baseNow = 1_765_000_000;

  const makeCustomer = (overrides = {}) => ({
    schema: 1,
    customer_id: "rf_alpha",
    display_name: "RF Alpha",
    status: "active",
    revision: 5,
    generated_at: baseNow - 60,
    expires_at: baseNow + 86_400 * 30,
    offline_grace_hours: 72,
    salt,
    server_hwid_hashes: [saltedHash(salt, serverHwid)],
    products: {
      launcher: { enabled: true, message: "" },
      auth_server: { enabled: true, max_users: 1000 },
      guard_server: { enabled: true, allowed_mods: ["fps_unlock"] },
      website: { enabled: true },
    },
    future_unknown_field: { ignored: true },
    ...overrides,
  });

  // 1. Salted hash normalization check
  assertEq(
    saltedHash(salt, " mb-vps-998877 "),
    saltedHash(salt, "MB-VPS-998877"),
    "saltedHash normalization"
  );

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "synaptix-node-verify-"));
  try {
    const cache = new SignedCache(tmpDir, "customer-rf_alpha");

    // 2. Valid online + populates signed cache and revision floor (rev=5)
    const validDoc = signJson(makeCustomer({ revision: 5 }));
    const r1 = resolveCustomerLicense({
      fetched: validDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid: " mb-vps-998877 ",
      cache,
      graceOverrideHours: 72,
      now: baseNow,
    });
    assertEq(r1.outcome, VerifyOutcome.VALID, "valid online");
    assertEq(r1.allowed, true, "valid online allowed");

    // 3. Offline grace cache valid at +71h
    const rOfflineOk = resolveCustomerLicense({
      fetched: null,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      cache,
      graceOverrideHours: 72,
      now: baseNow + 71 * 3600,
    });
    assertEq(rOfflineOk.outcome, VerifyOutcome.VALID_CACHED, "offline grace valid at 71h");
    assertEq(rOfflineOk.allowed, true, "offline grace allowed");

    // 4. Offline grace cache expired at +73h
    const rOfflineExpired = resolveCustomerLicense({
      fetched: null,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      cache,
      graceOverrideHours: 72,
      now: baseNow + 73 * 3600,
    });
    assertEq(rOfflineExpired.outcome, VerifyOutcome.EXPIRED, "offline grace expired at 73h");
    assertEq(rOfflineExpired.allowed, false, "offline grace expired denied");

    // 5. Tampered JSON bytes
    const tamperedBuf = Buffer.from(
      validDoc.rawJsonBuf.toString("utf8").replace("RF Alpha", "RF Hacked"),
      "utf8"
    );
    const rTampered = resolveCustomerLicense({
      fetched: { rawJsonBuf: tamperedBuf, sigHex: validDoc.sigHex },
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      now: baseNow,
    });
    assertEq(rTampered.outcome, VerifyOutcome.SIGNATURE_INVALID, "tampered payload");

    // 6. Wrong public key
    const rWrongKey = resolveCustomerLicense({
      fetched: validDoc,
      pubkeyHex: wrongPubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      now: baseNow,
    });
    assertEq(rWrongKey.outcome, VerifyOutcome.SIGNATURE_INVALID, "wrong public key");

    // 7. Expired license
    const expiredDoc = signJson(makeCustomer({ revision: 6, expires_at: baseNow - 10 }));
    const rExpired = resolveCustomerLicense({
      fetched: expiredDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      now: baseNow,
    });
    assertEq(rExpired.outcome, VerifyOutcome.EXPIRED, "expired license");

    // 8. Rollback detection (revision 4 < persisted floor 5)
    const rollbackDoc = signJson(makeCustomer({ revision: 4 }));
    const rRollback = resolveCustomerLicense({
      fetched: rollbackDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      cache,
      now: baseNow + 60,
    });
    assertEq(rRollback.outcome, VerifyOutcome.ROLLBACK_DETECTED, "rollback detected");

    // 9. Unsupported schema != 1
    const badSchemaDoc = signJson(makeCustomer({ schema: 2, revision: 6 }));
    const rBadSchema = resolveCustomerLicense({
      fetched: badSchemaDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      now: baseNow,
    });
    assertEq(rBadSchema.outcome, VerifyOutcome.SCHEMA_UNSUPPORTED, "schema != 1 rejected");

    // 10. Revoked remote license supersedes cached active license (rev=6)
    const revokedDoc = signJson(makeCustomer({ revision: 6, status: "revoked" }));
    const rRevoked = resolveCustomerLicense({
      fetched: revokedDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      cache,
      now: baseNow + 120,
    });
    assertEq(rRevoked.outcome, VerifyOutcome.REVOKED, "revoked license");
    assertEq(rRevoked.allowed, false, "revoked denied");

    // Subsequent offline read must still be revoked (never reverts to rev 5 active)
    const rRevokedCached = resolveCustomerLicense({
      fetched: null,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid,
      cache,
      now: baseNow + 180,
    });
    assertEq(rRevokedCached.outcome, VerifyOutcome.REVOKED, "cached revocation persisted");

    // 11. HWID mismatch
    const rHwidMismatch = resolveCustomerLicense({
      fetched: validDoc,
      pubkeyHex,
      expectedCustomerId: "rf_alpha",
      serverHwid: "WRONG-HWID-000",
      now: baseNow,
    });
    assertEq(rHwidMismatch.outcome, VerifyOutcome.HWID_MISMATCH, "hwid mismatch");

    console.log(
      `[PASS] node-verify-v1.mjs self-test passed (11/11 checks, ephemeral pubkey=${pubkeyHex.slice(0, 12)}...)`
    );
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
}

function runCliVerify(pubkeyHex, jsonPath) {
  const sigPath = `${jsonPath}.sig`;
  if (!fs.existsSync(jsonPath)) {
    console.error(`[FAIL] JSON file not found: ${jsonPath}`);
    process.exit(1);
  }
  if (!fs.existsSync(sigPath)) {
    console.error(`[FAIL] Detached signature file not found: ${sigPath}`);
    process.exit(1);
  }

  const rawJsonBuf = fs.readFileSync(jsonPath);
  const sigHex = fs.readFileSync(sigPath, "utf8").trim();

  if (!verifyDetachedSignature(rawJsonBuf, sigHex, pubkeyHex)) {
    console.error(`[FAIL] Ed25519 signature verification failed for ${jsonPath}`);
    process.exit(1);
  }

  let doc;
  try {
    doc = JSON.parse(rawJsonBuf.toString("utf8"));
  } catch (err) {
    console.error(`[FAIL] Invalid JSON in ${jsonPath}: ${err.message}`);
    process.exit(1);
  }

  if (!doc || typeof doc !== "object" || doc.schema !== SCHEMA_VERSION) {
    console.error(
      `[FAIL] Unsupported schema version in ${jsonPath}: expected ${SCHEMA_VERSION}, found ${doc?.schema}`
    );
    process.exit(1);
  }

  const kind = doc.product === "studio" ? "StudioRegistryV1" : doc.customer_id ? "CustomerLicenseV1" : "UnknownV1";
  const detail =
    kind === "StudioRegistryV1"
      ? `entries=${Array.isArray(doc.entries) ? doc.entries.length : 0}`
      : kind === "CustomerLicenseV1"
        ? `customer_id=${doc.customer_id} status=${doc.status}`
        : "";
  console.log(
    `[OK] Verified ${kind} (schema=${doc.schema}, revision=${doc.revision}${detail ? `, ${detail}` : ""}) bytes=${rawJsonBuf.length}`
  );
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const args = process.argv.slice(2);
  if (args.includes("--self-test")) {
    try {
      runSelfTest();
      process.exit(0);
    } catch (err) {
      console.error(`[FAIL] ${err.stack || err.message}`);
      process.exit(1);
    }
  } else if (args[0] === "--verify" && args.length === 3) {
    runCliVerify(args[1], args[2]);
    process.exit(0);
  } else {
    console.error(
      "Usage:\n  node node-verify-v1.mjs --self-test\n  node node-verify-v1.mjs --verify <64-hex-pubkey> <json-file>"
    );
    process.exit(2);
  }
}
