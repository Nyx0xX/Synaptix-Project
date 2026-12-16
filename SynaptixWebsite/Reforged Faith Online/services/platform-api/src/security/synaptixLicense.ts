/**
 * SynaptixLicense v1 — Zero-Dependency Node.js (v22+) Ed25519 Verifier & Startup Gate
 *
 * Byte-for-byte TypeScript implementation matching `SynaptixLicense/examples/node-verify-v1.mjs`
 * and `SynaptixLicense` v1 cryptographic contract for `SynaptixWebsite` (`platform-api`).
 *
 * Security invariants:
 * - Ed25519 verification runs over exact raw JSON bytes BEFORE `JSON.parse()`.
 * - Raw 32-byte Ed25519 verifying key is wrapped in RFC 8410 SPKI DER prefix
 *   `302a300506032b6570032100` for `node:crypto`.
 * - Salted SHA-256 uses `SYNAPTIX-LIC-V1|<salt>|<TRIMMED_UPPER_VALUE>`.
 * - Unknown JSON fields are ignored; any `schema !== 1` is rejected.
 * - Monotonic revision floor (`<stem>.rev`) prevents downgrade/rollback attacks.
 * - Verified online payloads are persisted BEFORE status evaluation so remote revocations
 *   and suspensions immediately supersede any previously cached active license.
 * - Offline grace cache (default 72h for server/website) re-verifies signature,
 *   checks clock rollback, enforces grace window and `expires_at`, and fails closed.
 * - HTTP fetches enforce HTTPS-only (loopback HTTP strictly opt-in for unit tests),
 *   `redirect: 'error'`, 5s timeout, and stream-capped body reads (256 KiB JSON / 256 B sig).
 */

import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

/**
 * Official 32-byte Ed25519 verifying key from `SynaptixLicense/license_pubkey.hex`.
 * Raw 32-byte SHA-256 fingerprint prefix: `58aa000a9e0e64b1`.
 * Never embed private keys or GitHub PATs in any runtime artifact.
 */
export const OFFICIAL_LICENSE_PUBKEY_HEX =
  'fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501';

export const SCHEMA_VERSION = 1;
export const HASH_DOMAIN = 'SYNAPTIX-LIC-V1';
export const DEFAULT_SERVER_GRACE_HOURS = 72;
export const DEFAULT_PAGES_BASE_URL = 'https://nyx0xx.github.io/synaptix-licenses/v1';
export const FETCH_TIMEOUT_MS = 5_000;
export const MAX_LICENSE_JSON_BYTES = 256 * 1024;
export const MAX_SIG_BYTES = 256;

export const CUSTOMER_ID_PATTERN = /^[a-zA-Z0-9._-]+$/;

// RFC 8410 SubjectPublicKeyInfo (SPKI) DER prefix for raw 32-byte Ed25519 public keys.
const ED25519_SPKI_PREFIX = Buffer.from('302a300506032b6570032100', 'hex');

export const VerifyOutcome = Object.freeze({
  VALID: 'valid',
  VALID_CACHED: 'valid_cached',
  EXPIRED: 'expired',
  REVOKED: 'revoked',
  SUSPENDED: 'suspended',
  HWID_MISMATCH: 'hwid_mismatch',
  INVALID_KEY: 'invalid_key',
  SIGNATURE_INVALID: 'signature_invalid',
  ROLLBACK_DETECTED: 'rollback_detected',
  SCHEMA_UNSUPPORTED: 'schema_unsupported',
  UNREACHABLE_NO_CACHE: 'unreachable_no_cache',
} as const);

export type VerifyOutcomeValue = (typeof VerifyOutcome)[keyof typeof VerifyOutcome];

export type CustomerLicenseStatus = 'active' | 'revoked' | 'suspended';

export interface CustomerLicenseProducts {
  launcher?: {
    enabled?: boolean;
    message?: string;
    [key: string]: unknown;
  };
  auth_server?: {
    enabled?: boolean;
    max_users?: number;
    [key: string]: unknown;
  };
  guard_server?: {
    enabled?: boolean;
    allowed_mods?: string[];
    [key: string]: unknown;
  };
  website?: {
    enabled?: boolean;
    [key: string]: unknown;
  };
  [key: string]: unknown;
}

export interface CustomerLicenseV1 {
  schema: 1;
  customer_id: string;
  display_name?: string;
  status: CustomerLicenseStatus | string;
  revision: number;
  generated_at?: number;
  expires_at?: number;
  offline_grace_hours?: number;
  salt: string;
  server_hwid_hashes?: string[];
  products?: CustomerLicenseProducts;
  [key: string]: unknown;
}

export interface RevisionCheckResult {
  ok: boolean;
  floor?: number;
  error?: string;
}

export type CachedRawReadResult =
  | {
      ok: true;
      rawJsonBuf: Buffer;
      sigHex: string;
      fetchedAt: number;
    }
  | {
      ok: false;
      outcome: VerifyOutcomeValue;
      message: string;
    };

export type GraceWindowResult =
  | {
      ok: true;
    }
  | {
      ok: false;
      outcome: VerifyOutcomeValue;
      message: string;
    };

export type ParseCustomerLicenseResult =
  | {
      ok: true;
      license: CustomerLicenseV1;
    }
  | {
      ok: false;
      outcome: VerifyOutcomeValue;
      message: string;
    };

export interface FetchedSignedLicense {
  rawJsonBuf: Buffer;
  sigHex: string;
}

export interface LicenseVerificationResult {
  outcome: VerifyOutcomeValue;
  allowed: boolean;
  license: CustomerLicenseV1 | null;
  revision: number | null;
  cachedAt: number | null;
  message: string;
}

export interface ResolveCustomerLicenseOptions {
  fetched?: FetchedSignedLicense | null;
  pubkeyHex: string;
  expectedCustomerId?: string | null;
  serverHwid?: string | null;
  cache?: SignedCache | null;
  graceOverrideHours?: number | null;
  now?: number;
}

export interface FetchSignedLicenseOptions {
  allowLoopbackHttp?: boolean;
  timeoutMs?: number;
}

export interface VerifyWebsiteLicenseOnlineOptions {
  customerId: string;
  pubkeyHex?: string;
  cacheDir?: string | null;
  baseUrl?: string;
  graceHours?: number;
  allowLoopbackHttp?: boolean;
  timeoutMs?: number;
  now?: number;
  serverHwid?: string | null;
}

export interface StartupLicenseGateEnv {
  NODE_ENV: 'development' | 'production' | 'test';
  RF_GAME_DRIVER: 'sandbox' | 'mssql' | 'synaptix';
  RF_ALLOW_LIVE_WRITES: boolean;
  SYNAPTIX_CUSTOMER_ID: string;
  SYNAPTIX_LICENSE_CACHE_DIR: string;
  SYNAPTIX_LICENSE_BASE_URL: string;
}

export interface StartupLicenseGateOptions {
  pubkeyHex?: string;
  allowLoopbackHttp?: boolean;
  now?: number;
  logger?: Pick<Console, 'info' | 'warn'>;
}

export interface StartupLicenseGateResult {
  status: 'skipped' | 'verified';
  allowed: true;
  result: LicenseVerificationResult | null;
  message: string;
}

/**
 * Thrown when a configured license URL violates the HTTPS-only / loopback policy
 * or cannot be parsed as a valid URL. Never silently falls back to offline cache.
 */
export class LicenseUrlError extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'LicenseUrlError';
  }
}

export function isAllowedOutcome(outcome: VerifyOutcomeValue | string): boolean {
  return outcome === VerifyOutcome.VALID || outcome === VerifyOutcome.VALID_CACHED;
}

export function nowUnix(): number {
  return Math.floor(Date.now() / 1000);
}

/**
 * Validates that a customer ID contains only `[a-zA-Z0-9._-]` and cannot perform path traversal.
 */
export function isValidCustomerId(customerId: string): boolean {
  if (typeof customerId !== 'string') {
    return false;
  }
  if (customerId.length === 0 || customerId.length > 128) {
    return false;
  }
  if (!CUSTOMER_ID_PATTERN.test(customerId)) {
    return false;
  }
  if (customerId === '.' || customerId === '..' || customerId.includes('..')) {
    return false;
  }
  return true;
}

/**
 * Validates a license URL against the strict HTTPS-only policy.
 * Loopback `http://` (`127.0.0.1`, `localhost`, `[::1]`) is permitted ONLY when
 * `allowLoopbackHttp === true` (strictly for unit tests).
 */
export function validateLicenseUrl(rawUrl: string, allowLoopbackHttp = false): URL {
  let parsed: URL;
  try {
    parsed = new URL(rawUrl);
  } catch (err) {
    const detail = err instanceof Error ? err.message : String(err);
    throw new LicenseUrlError(`Invalid license URL: ${detail}`);
  }

  const isHttps = parsed.protocol === 'https:';
  const isLoopback =
    parsed.protocol === 'http:' &&
    (parsed.hostname === '127.0.0.1' ||
      parsed.hostname === 'localhost' ||
      parsed.hostname === '[::1]');

  if (!isHttps && !(allowLoopbackHttp === true && isLoopback)) {
    throw new LicenseUrlError(`Disallowed license URL scheme: ${parsed.protocol}`);
  }

  return parsed;
}

/**
 * Decodes a strict fixed-length hexadecimal string (trimming outer whitespace).
 */
export function decodeHexStrict(hexStr: string, expectedBytes: number): Buffer {
  if (typeof hexStr !== 'string') {
    throw new Error('Hex input must be a string');
  }
  const trimmed = hexStr.trim();
  const expectedChars = expectedBytes * 2;
  if (trimmed.length !== expectedChars || !/^[0-9a-fA-F]+$/.test(trimmed)) {
    throw new Error(
      `Invalid hex string: expected ${expectedChars} hex chars, got ${trimmed.length}`,
    );
  }
  return Buffer.from(trimmed, 'hex');
}

/**
 * Wraps a 32-byte hex Ed25519 public key into a Node.js `KeyObject`.
 */
export function createEd25519PublicKeyFromHex(pubkeyHex: string): crypto.KeyObject {
  const rawPub = decodeHexStrict(pubkeyHex, 32);
  const spkiDer = Buffer.concat([ED25519_SPKI_PREFIX, rawPub]);
  return crypto.createPublicKey({ key: spkiDer, format: 'der', type: 'spki' });
}

/**
 * Verifies a detached lowercase/uppercase hex Ed25519 signature over exact raw bytes.
 */
export function verifyDetachedSignature(
  rawJsonBuf: Buffer | Uint8Array,
  sigHex: string,
  pubkeyHex: string,
): boolean {
  try {
    const pubKeyObj = createEd25519PublicKeyFromHex(pubkeyHex);
    const sigBuf = decodeHexStrict(sigHex, 64);
    const dataBuf = Buffer.isBuffer(rawJsonBuf)
      ? rawJsonBuf
      : Buffer.from(rawJsonBuf.buffer, rawJsonBuf.byteOffset, rawJsonBuf.byteLength);
    return crypto.verify(null, dataBuf, pubKeyObj, sigBuf);
  } catch {
    return false;
  }
}

/**
 * Normalizes a license key or HWID: trim + ASCII uppercase.
 */
export function normalizeValue(value: string): string {
  return String(value).trim().toUpperCase();
}

/**
 * Computes `hex_lower(SHA256("SYNAPTIX-LIC-V1|" + salt + "|" + normalizeValue(value)))`.
 */
export function saltedHash(salt: string, value: string): string {
  const normalized = normalizeValue(value);
  return crypto
    .createHash('sha256')
    .update(`${HASH_DOMAIN}|${salt}|${normalized}`, 'utf8')
    .digest('hex');
}

/**
 * Constant-time UTF-8 string comparison for hex digests.
 */
export function constantTimeEq(a: string, b: string): boolean {
  if (typeof a !== 'string' || typeof b !== 'string') {
    return false;
  }
  const bufA = Buffer.from(a, 'utf8');
  const bufB = Buffer.from(b, 'utf8');
  if (bufA.length !== bufB.length) {
    return false;
  }
  return crypto.timingSafeEqual(bufA, bufB);
}

function writeFileAtomicSync(targetPath: string, data: Buffer | string): void {
  const dir = path.dirname(targetPath);
  const base = path.basename(targetPath);
  const tmpPath = path.join(
    dir,
    `.${base}.${process.pid}.${crypto.randomBytes(6).toString('hex')}.tmp`,
  );
  try {
    if (typeof data === 'string') {
      fs.writeFileSync(tmpPath, data, 'utf8');
    } else {
      fs.writeFileSync(tmpPath, data);
    }
    fs.renameSync(tmpPath, targetPath);
  } catch (err) {
    try {
      if (fs.existsSync(tmpPath)) {
        fs.unlinkSync(tmpPath);
      }
    } catch {
      // ignore temp cleanup failure
    }
    throw err;
  }
}

/**
 * Signed local offline grace cache and monotonic revision floor (`<stem>.{json,sig,meta,rev}`).
 */
export class SignedCache {
  public readonly dir: string;
  public readonly stem: string;

  constructor(dir: string, stem = 'license') {
    this.dir = dir;
    this.stem = stem;
  }

  get jsonPath(): string {
    return path.join(this.dir, `${this.stem}.json`);
  }

  get sigPath(): string {
    return path.join(this.dir, `${this.stem}.sig`);
  }

  get metaPath(): string {
    return path.join(this.dir, `${this.stem}.meta`);
  }

  get revPath(): string {
    return path.join(this.dir, `${this.stem}.rev`);
  }

  /**
   * Loads the persisted monotonic revision floor (`0` if absent). Throws on corruption.
   */
  loadRevisionFloor(): number {
    if (!fs.existsSync(this.revPath)) {
      return 0;
    }
    const text = fs.readFileSync(this.revPath, 'utf8').trim();
    if (!/^\d+$/.test(text)) {
      throw new Error('Corrupted revision floor file');
    }
    const rev = Number(text);
    if (!Number.isSafeInteger(rev) || rev < 0) {
      throw new Error('Invalid revision floor value');
    }
    return rev;
  }

  /**
   * Checks `revision >= persisted_floor`.
   */
  checkRevision(revision: number): RevisionCheckResult {
    let floor: number;
    try {
      floor = this.loadRevisionFloor();
    } catch (err) {
      return {
        ok: false,
        error: err instanceof Error ? err.message : String(err),
      };
    }
    if (
      typeof revision !== 'number' ||
      !Number.isSafeInteger(revision) ||
      revision < 0 ||
      revision < floor
    ) {
      return {
        ok: false,
        floor,
        error: `License revision rollback detected: revision ${revision} < floor ${floor}`,
      };
    }
    return { ok: true, floor };
  }

  /**
   * Atomically persists verified `(rawJsonBuf, sigHex, revision, fetchedAt)` to disk,
   * advancing `.rev` monotonically.
   */
  writeVerified(rawJsonBuf: Buffer, sigHex: string, revision: number, fetchedAt: number): void {
    if (!Number.isSafeInteger(revision) || revision < 0) {
      throw new Error(`Invalid revision value: ${revision}`);
    }
    if (!Number.isFinite(fetchedAt)) {
      throw new Error(`Invalid fetchedAt timestamp: ${fetchedAt}`);
    }

    fs.mkdirSync(this.dir, { recursive: true });
    const floor = this.loadRevisionFloor();
    const nextFloor = Math.max(floor, revision);

    writeFileAtomicSync(this.jsonPath, rawJsonBuf);
    writeFileAtomicSync(this.sigPath, `${sigHex.trim()}\n`);
    writeFileAtomicSync(this.metaPath, `${JSON.stringify({ fetched_at: fetchedAt })}\n`);
    writeFileAtomicSync(this.revPath, `${nextFloor}\n`);
  }

  /**
   * Reads and cryptographically re-verifies the cached payload, rejecting tampering
   * and system clock rollback (`now < fetchedAt`).
   */
  readVerifiedRaw(pubkeyHex: string, now: number): CachedRawReadResult {
    if (
      !fs.existsSync(this.jsonPath) ||
      !fs.existsSync(this.sigPath) ||
      !fs.existsSync(this.metaPath)
    ) {
      return {
        ok: false,
        outcome: VerifyOutcome.UNREACHABLE_NO_CACHE,
        message: 'Unable to reach license server and no valid offline cache is available.',
      };
    }

    let rawJsonBuf: Buffer;
    let sigHex: string;
    let meta: unknown;
    try {
      rawJsonBuf = fs.readFileSync(this.jsonPath);
      if (rawJsonBuf.length > MAX_LICENSE_JSON_BYTES) {
        return {
          ok: false,
          outcome: VerifyOutcome.SIGNATURE_INVALID,
          message: `Cached license JSON exceeded ${MAX_LICENSE_JSON_BYTES} bytes cap.`,
        };
      }
      const rawSigBuf = fs.readFileSync(this.sigPath);
      if (rawSigBuf.length > MAX_SIG_BYTES) {
        return {
          ok: false,
          outcome: VerifyOutcome.SIGNATURE_INVALID,
          message: `Cached license signature exceeded ${MAX_SIG_BYTES} bytes cap.`,
        };
      }
      sigHex = rawSigBuf.toString('utf8').trim();
      meta = JSON.parse(fs.readFileSync(this.metaPath, 'utf8'));
    } catch (err) {
      const detail = err instanceof Error ? err.message : String(err);
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: `Failed to read cached license: ${detail}`,
      };
    }

    if (!verifyDetachedSignature(rawJsonBuf, sigHex, pubkeyHex)) {
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: 'Cached license failed Ed25519 signature verification.',
      };
    }

    const fetchedAt =
      meta !== null && typeof meta === 'object' && 'fetched_at' in meta
        ? (meta as { fetched_at?: unknown }).fetched_at
        : undefined;

    if (typeof fetchedAt !== 'number' || !Number.isFinite(fetchedAt)) {
      return {
        ok: false,
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        message: 'Corrupted cache metadata: missing fetched_at.',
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
 * Fails closed on clock rollback, non-finite grace duration, or expiry.
 */
export function checkGraceWindow(
  fetchedAt: number,
  now: number,
  graceHours: number,
): GraceWindowResult {
  if (!Number.isFinite(fetchedAt) || !Number.isFinite(now)) {
    return {
      ok: false,
      outcome: VerifyOutcome.ROLLBACK_DETECTED,
      message: 'Invalid timestamp for offline grace window evaluation.',
    };
  }
  if (now < fetchedAt) {
    return {
      ok: false,
      outcome: VerifyOutcome.ROLLBACK_DETECTED,
      message: `System clock rollback detected (now ${now} < cached fetched_at ${fetchedAt}).`,
    };
  }
  const normalizedGrace = Number(graceHours);
  if (!Number.isFinite(normalizedGrace)) {
    return {
      ok: false,
      outcome: VerifyOutcome.EXPIRED,
      message: 'Invalid offline license grace window configuration.',
    };
  }
  const maxAgeSecs = Math.max(0, normalizedGrace) * 3600;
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
 */
export function parseCustomerLicenseV1(rawJsonBuf: Buffer): ParseCustomerLicenseResult {
  let doc: unknown;
  try {
    doc = JSON.parse(rawJsonBuf.toString('utf8'));
  } catch (err) {
    const detail = err instanceof Error ? err.message : String(err);
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: `Invalid JSON: ${detail}`,
    };
  }

  if (doc === null || typeof doc !== 'object' || Array.isArray(doc)) {
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: `Unsupported license schema version: expected ${SCHEMA_VERSION}, found non-object`,
    };
  }

  const record = doc as Record<string, unknown>;
  if (record['schema'] !== SCHEMA_VERSION) {
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: `Unsupported license schema version: expected ${SCHEMA_VERSION}, found ${String(record['schema'])}`,
    };
  }

  const customerId = record['customer_id'];
  const revision = record['revision'];
  const salt = record['salt'];
  if (
    typeof customerId !== 'string' ||
    typeof revision !== 'number' ||
    !Number.isSafeInteger(revision) ||
    revision < 0 ||
    typeof salt !== 'string'
  ) {
    return {
      ok: false,
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      message: 'Missing required CustomerLicenseV1 fields (customer_id, revision, salt).',
    };
  }

  return { ok: true, license: record as CustomerLicenseV1 };
}

function evaluateCustomerLicense(
  license: CustomerLicenseV1,
  expectedCustomerId: string | null,
  serverHwid: string | null,
  now: number,
  cachedAt: number | null,
): LicenseVerificationResult {
  const revision = license.revision;

  if (expectedCustomerId && license.customer_id !== expectedCustomerId) {
    return {
      outcome: VerifyOutcome.INVALID_KEY,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: 'Customer ID in signed license does not match expected customer.',
    };
  }

  if (license.status === 'revoked') {
    return {
      outcome: VerifyOutcome.REVOKED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: 'License has been revoked.',
    };
  }

  if (license.status === 'suspended') {
    return {
      outcome: VerifyOutcome.SUSPENDED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: 'License is currently suspended.',
    };
  }

  if (license.status !== 'active') {
    return {
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: `Unsupported license status: ${String(license.status)}`,
    };
  }

  const expiresAt = Number(license.expires_at ?? 0);
  if (!Number.isFinite(expiresAt) || expiresAt < 0) {
    return {
      outcome: VerifyOutcome.SCHEMA_UNSUPPORTED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: `Invalid license expires_at value: ${String(license.expires_at)}`,
    };
  }
  if (expiresAt > 0 && now > expiresAt) {
    return {
      outcome: VerifyOutcome.EXPIRED,
      allowed: false,
      license,
      revision,
      cachedAt,
      message: 'License has expired.',
    };
  }

  if (serverHwid != null) {
    const candidate = saltedHash(license.salt, serverHwid);
    const allowedHashes = Array.isArray(license.server_hwid_hashes)
      ? license.server_hwid_hashes
      : [];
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
        message: 'Hardware ID does not match this license.',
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
        ? 'License verified using signed offline grace cache.'
        : 'License verified online.',
  };
}

/**
 * Resolves a CustomerLicenseV1 from an online payload or falls back to signed offline cache.
 * Persists verified online payloads + monotonic `.rev` BEFORE status evaluation so remote
 * revocations/suspensions immediately supersede previously cached active licenses.
 */
export function resolveCustomerLicense(
  opts: ResolveCustomerLicenseOptions,
): LicenseVerificationResult {
  const {
    fetched = null,
    pubkeyHex,
    expectedCustomerId = null,
    serverHwid = null,
    cache = null,
    graceOverrideHours = DEFAULT_SERVER_GRACE_HOURS,
    now = nowUnix(),
  } = opts;

  if (fetched) {
    if (!verifyDetachedSignature(fetched.rawJsonBuf, fetched.sigHex, pubkeyHex)) {
      return {
        outcome: VerifyOutcome.SIGNATURE_INVALID,
        allowed: false,
        license: null,
        revision: null,
        cachedAt: null,
        message: 'License signature verification failed.',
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
    if (expectedCustomerId && license.customer_id !== expectedCustomerId) {
      return {
        outcome: VerifyOutcome.INVALID_KEY,
        allowed: false,
        license,
        revision: license.revision,
        cachedAt: null,
        message: 'Customer ID in signed license does not match expected customer.',
      };
    }

    if (cache) {
      const revCheck = cache.checkRevision(license.revision);
      if (!revCheck.ok) {
        return {
          outcome: VerifyOutcome.ROLLBACK_DETECTED,
          allowed: false,
          license: null,
          revision: license.revision,
          cachedAt: null,
          message: revCheck.error ?? 'License revision rollback detected.',
        };
      }
      // Persist authentic signed document before status evaluation so remote revocations
      // and suspensions immediately supersede any previously cached active license.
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
      message: 'Unable to reach license server and no valid offline cache is available.',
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
      message: revCheck.error ?? 'License revision rollback detected.',
    };
  }

  const graceHours =
    graceOverrideHours != null
      ? graceOverrideHours
      : Number(license.offline_grace_hours ?? DEFAULT_SERVER_GRACE_HOURS);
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

async function cancelResponseBody(response: Response): Promise<void> {
  try {
    if (response.body && !response.bodyUsed) {
      await response.body.cancel();
    }
  } catch {
    // ignore stream cancellation errors
  }
}

async function readResponseBufferWithCap(
  response: Response,
  maxBytes: number,
  label: string,
): Promise<Buffer> {
  const contentLengthHeader = response.headers.get('content-length');
  if (contentLengthHeader !== null) {
    const trimmed = contentLengthHeader.trim();
    if (trimmed.length > 0) {
      const declaredLength = Number(trimmed);
      if (Number.isFinite(declaredLength) && declaredLength > maxBytes) {
        await cancelResponseBody(response);
        throw new Error(
          `${label} exceeded ${maxBytes} bytes cap (Content-Length: ${declaredLength})`,
        );
      }
    }
  }

  if (!response.body) {
    const buf = Buffer.from(await response.arrayBuffer());
    if (buf.length > maxBytes) {
      throw new Error(`${label} exceeded ${maxBytes} bytes cap`);
    }
    return buf;
  }

  const reader = response.body.getReader();
  const chunks: Buffer[] = [];
  let totalBytes = 0;

  try {
    while (true) {
      const { done, value } = await reader.read();
      if (done) {
        break;
      }
      if (!value || value.byteLength === 0) {
        continue;
      }
      totalBytes += value.byteLength;
      if (totalBytes > maxBytes) {
        try {
          await reader.cancel();
        } catch {
          // ignore cancel errors
        }
        throw new Error(`${label} exceeded ${maxBytes} bytes cap`);
      }
      chunks.push(Buffer.from(value.buffer, value.byteOffset, value.byteLength));
    }
  } finally {
    reader.releaseLock();
  }

  return Buffer.concat(chunks, totalBytes);
}

/**
 * Fetches `<jsonUrl>` and `<jsonUrl>.sig` over HTTPS with `redirect: 'error'`,
 * `AbortSignal.timeout(timeoutMs)` (default 5s), and stream-capped body reads
 * (`256 KiB` JSON / `256 B` signature).
 *
 * Loopback `http://` is permitted ONLY when `options?.allowLoopbackHttp === true`.
 */
export async function fetchSignedLicense(
  jsonUrl: string,
  options?: FetchSignedLicenseOptions,
): Promise<FetchedSignedLicense> {
  const allowLoopbackHttp = options?.allowLoopbackHttp === true;
  validateLicenseUrl(jsonUrl, allowLoopbackHttp);

  const timeoutMs = options?.timeoutMs ?? FETCH_TIMEOUT_MS;
  if (!Number.isFinite(timeoutMs) || timeoutMs <= 0) {
    throw new Error(`Invalid license fetch timeoutMs: ${timeoutMs}`);
  }

  const sigUrl = `${jsonUrl}.sig`;
  const [jsonSettled, sigSettled] = await Promise.allSettled([
    fetch(jsonUrl, {
      method: 'GET',
      redirect: 'error',
      signal: AbortSignal.timeout(timeoutMs),
    }),
    fetch(sigUrl, {
      method: 'GET',
      redirect: 'error',
      signal: AbortSignal.timeout(timeoutMs),
    }),
  ]);

  if (jsonSettled.status === 'rejected') {
    if (sigSettled.status === 'fulfilled') {
      await cancelResponseBody(sigSettled.value);
    }
    throw jsonSettled.reason;
  }
  if (sigSettled.status === 'rejected') {
    await cancelResponseBody(jsonSettled.value);
    throw sigSettled.reason;
  }

  const jsonRes = jsonSettled.value;
  const sigRes = sigSettled.value;

  if (!jsonRes.ok) {
    await Promise.all([cancelResponseBody(jsonRes), cancelResponseBody(sigRes)]);
    throw new Error(`License JSON HTTP ${jsonRes.status}`);
  }
  if (!sigRes.ok) {
    await Promise.all([cancelResponseBody(jsonRes), cancelResponseBody(sigRes)]);
    throw new Error(`License signature HTTP ${sigRes.status}`);
  }

  let rawJsonBuf: Buffer;
  try {
    rawJsonBuf = await readResponseBufferWithCap(jsonRes, MAX_LICENSE_JSON_BYTES, 'License JSON');
  } catch (err) {
    await cancelResponseBody(sigRes);
    throw err;
  }

  const rawSigBuf = await readResponseBufferWithCap(sigRes, MAX_SIG_BYTES, 'License signature');
  return {
    rawJsonBuf,
    sigHex: rawSigBuf.toString('utf8').trim(),
  };
}

/**
 * High-level verifier for `SynaptixWebsite/platform-api`.
 * Validates `customerId` and `baseUrl` strictly up-front, fetches `<baseUrl>/customers/<customerId>.json`
 * + `.sig`, falls back to `SignedCache(cacheDir, 'customer-' + customerId)` on network error,
 * and enforces `products.website.enabled === true`.
 */
export async function verifyWebsiteLicenseOnline(
  opts: VerifyWebsiteLicenseOnlineOptions,
): Promise<LicenseVerificationResult> {
  const {
    customerId,
    pubkeyHex = OFFICIAL_LICENSE_PUBKEY_HEX,
    cacheDir = null,
    baseUrl = DEFAULT_PAGES_BASE_URL,
    graceHours = DEFAULT_SERVER_GRACE_HOURS,
    allowLoopbackHttp = false,
    timeoutMs = FETCH_TIMEOUT_MS,
    now = nowUnix(),
    serverHwid = null,
  } = opts;

  if (!isValidCustomerId(customerId)) {
    throw new Error(
      `Invalid customerId "${String(customerId)}": must match /^[a-zA-Z0-9._-]+$/ without path traversal.`,
    );
  }

  const normalizedBaseUrl = (baseUrl || DEFAULT_PAGES_BASE_URL).trim().replace(/\/+$/, '');
  validateLicenseUrl(normalizedBaseUrl, allowLoopbackHttp === true);

  const url = `${normalizedBaseUrl}/customers/${customerId}.json`;
  validateLicenseUrl(url, allowLoopbackHttp === true);

  const cache = cacheDir ? new SignedCache(cacheDir, `customer-${customerId}`) : null;
  let fetched: FetchedSignedLicense | null = null;
  try {
    fetched = await fetchSignedLicense(url, {
      allowLoopbackHttp: allowLoopbackHttp === true,
      timeoutMs,
    });
  } catch (err) {
    if (err instanceof LicenseUrlError) {
      throw err;
    }
    fetched = null;
  }

  const result = resolveCustomerLicense({
    fetched,
    pubkeyHex,
    expectedCustomerId: customerId,
    serverHwid,
    cache,
    graceOverrideHours: graceHours,
    now,
  });

  if (result.allowed && result.license?.products?.website?.enabled !== true) {
    return {
      ...result,
      allowed: false,
      outcome: VerifyOutcome.SUSPENDED,
      message: 'Website module is not enabled for this customer license.',
    };
  }

  return result;
}

/**
 * Startup fail-closed gate for `platform-api`.
 *
 * Enforcement policy:
 * - Required whenever `SYNAPTIX_CUSTOMER_ID` is non-empty, `NODE_ENV === 'production'`,
 *   or `RF_ALLOW_LIVE_WRITES === true`.
 * - Skipped with a warning ONLY in local non-production sandbox mode when
 *   `SYNAPTIX_CUSTOMER_ID` is empty and `RF_ALLOW_LIVE_WRITES === false`.
 * - Validates `SYNAPTIX_CUSTOMER_ID` and `SYNAPTIX_LICENSE_BASE_URL` scheme fail-closed
 *   before any network/cache access.
 */
export async function enforceStartupLicenseGate(
  env: StartupLicenseGateEnv,
  options?: StartupLicenseGateOptions,
): Promise<StartupLicenseGateResult> {
  const logger = options?.logger ?? console;
  const customerId = env.SYNAPTIX_CUSTOMER_ID.trim();
  const mustEnforce =
    customerId.length > 0 || env.NODE_ENV === 'production' || env.RF_ALLOW_LIVE_WRITES;

  if (!mustEnforce) {
    const message =
      'SynaptixLicense startup gate skipped in non-production sandbox mode (SYNAPTIX_CUSTOMER_ID is empty).';
    logger.warn(`[platform-api] ${message}`);
    return {
      status: 'skipped',
      allowed: true,
      result: null,
      message,
    };
  }

  if (customerId.length === 0) {
    throw new Error(
      'Refusing to start: SYNAPTIX_CUSTOMER_ID is required in production or when RF_ALLOW_LIVE_WRITES=true.',
    );
  }

  if (!isValidCustomerId(customerId)) {
    throw new Error(
      `Refusing to start: invalid SYNAPTIX_CUSTOMER_ID "${customerId}". Must match /^[a-zA-Z0-9._-]+$/ without path traversal.`,
    );
  }

  const allowLoopbackHttp = options?.allowLoopbackHttp === true;
  const baseUrl = env.SYNAPTIX_LICENSE_BASE_URL.trim() || DEFAULT_PAGES_BASE_URL;
  // Validate URL scheme fail-closed up-front so disallowed schemes never silently fall back to cache.
  validateLicenseUrl(baseUrl, allowLoopbackHttp);

  const result = await verifyWebsiteLicenseOnline({
    customerId,
    pubkeyHex: options?.pubkeyHex ?? OFFICIAL_LICENSE_PUBKEY_HEX,
    cacheDir: env.SYNAPTIX_LICENSE_CACHE_DIR,
    baseUrl,
    graceHours: DEFAULT_SERVER_GRACE_HOURS,
    allowLoopbackHttp,
    now: options?.now,
  });

  if (!result.allowed || result.license?.products?.website?.enabled !== true) {
    throw new Error(
      `Refusing to start: SynaptixLicense verification failed for customer "${customerId}" (outcome=${result.outcome}): ${result.message}`,
    );
  }

  const source =
    result.outcome === VerifyOutcome.VALID_CACHED ? 'signed offline cache' : 'online';
  logger.info(
    `[platform-api] SynaptixLicense verified (${source}, customer=${customerId}, revision=${result.revision ?? 'unknown'}, outcome=${result.outcome}).`,
  );

  return {
    status: 'verified',
    allowed: true,
    result,
    message: result.message,
  };
}
