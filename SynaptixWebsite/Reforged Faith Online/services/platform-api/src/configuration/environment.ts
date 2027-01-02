import crypto from 'node:crypto';
import fs from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import dotenv from 'dotenv';
import { z } from 'zod';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

// Resolve Website/services/platform-api and Website/ roots
export const SERVICE_ROOT = path.resolve(__dirname, '..', '..');
export const MONOREPO_ROOT = path.resolve(SERVICE_ROOT, '..', '..');

const envCandidates = [
  path.join(SERVICE_ROOT, '.env'),
  path.join(MONOREPO_ROOT, '.env'),
];

for (const candidate of envCandidates) {
  if (fs.existsSync(candidate)) {
    dotenv.config({ path: candidate });
  }
}

const emptyStringToUndefined = (value: unknown): unknown => {
  if (typeof value === 'string' && value.trim() === '') {
    return undefined;
  }
  return value;
};

const booleanFromString = z
  .union([z.boolean(), z.string()])
  .transform((value) => {
    if (typeof value === 'boolean') return value;
    return value.trim().toLowerCase() === 'true';
  });

const NAMED_TRUST_PROXY_VALUES = new Set(['loopback', 'linklocal', 'uniquelocal']);

function isValidProxyToken(token: string): boolean {
  const lower = token.toLowerCase();
  if (NAMED_TRUST_PROXY_VALUES.has(lower)) {
    return true;
  }
  if (net.isIP(token) !== 0) {
    return true;
  }
  const slashIndex = token.indexOf('/');
  if (slashIndex > 0 && slashIndex === token.lastIndexOf('/')) {
    const ipPart = token.slice(0, slashIndex).trim();
    const prefixRaw = token.slice(slashIndex + 1).trim();
    if (!/^\d+$/.test(prefixRaw)) return false;
    const prefix = Number.parseInt(prefixRaw, 10);
    const family = net.isIP(ipPart);
    if (family === 4) return prefix >= 0 && prefix <= 32;
    if (family === 6) return prefix >= 0 && prefix <= 128;
  }
  return false;
}

export function parseTrustProxySetting(
  raw: string,
  options?: { nodeEnv?: string },
): boolean | number | string | string[] {
  const trimmed = raw.trim();
  if (trimmed === '') {
    return false;
  }

  const lower = trimmed.toLowerCase();
  if (lower === 'false' || trimmed === '0') {
    return false;
  }

  if (lower === 'true') {
    if (options?.nodeEnv === 'production') {
      throw new Error(
        'Refusing unsafe TRUST_PROXY=true in production. Configure TRUST_PROXY=false, an explicit hop count (e.g. 1), or a trusted proxy IP/CIDR list (e.g. loopback, 10.0.0.0/8).',
      );
    }
    if (options?.nodeEnv !== 'test') {
      console.warn(
        '[platform-api] WARNING: TRUST_PROXY=true is unsafe (allows leftmost X-Forwarded-For spoofing); coercing to 1 hop. Configure an explicit hop count or trusted proxy CIDR.',
      );
    }
    return 1;
  }

  if (/^\d+$/.test(trimmed)) {
    const hops = Number.parseInt(trimmed, 10);
    if (!Number.isSafeInteger(hops) || hops < 0) {
      throw new Error(`Invalid TRUST_PROXY hop count: "${raw}".`);
    }
    return hops === 0 ? false : hops;
  }

  const tokens = trimmed
    .split(',')
    .map((part) => part.trim())
    .filter((part) => part.length > 0);

  if (tokens.length === 0) {
    return false;
  }

  for (const token of tokens) {
    if (!isValidProxyToken(token)) {
      throw new Error(
        `Invalid TRUST_PROXY entry "${token}". Expected "false", an integer hop count, named preset (loopback/linklocal/uniquelocal), IP, or CIDR.`,
      );
    }
  }

  return tokens.length === 1 ? tokens[0]! : tokens;
}

export function isLoopbackHost(host: string): boolean {
  const normalized = host.trim().toLowerCase().replace(/^\[|\]$/g, '');
  return (
    normalized === '127.0.0.1' ||
    normalized === 'localhost' ||
    normalized === '::1'
  );
}

export function isLoopbackMssqlHost(server: string): boolean {
  const normalized = server.trim().toLowerCase().replace(/^\[|\]$/g, '');
  const hostPart = normalized.split(',')[0]?.trim() ?? '';
  return (
    hostPart === 'localhost' ||
    hostPart === '127.0.0.1' ||
    hostPart === '.' ||
    hostPart === '(local)' ||
    hostPart === '::1' ||
    hostPart.startsWith('localhost\\') ||
    hostPart.startsWith('.\\') ||
    hostPart.startsWith('127.0.0.1\\') ||
    hostPart.startsWith('(local)\\')
  );
}

let ephemeralDevJwtSecret: string | null = null;

function getOrCreateEphemeralDevJwtSecret(): string {
  if (!ephemeralDevJwtSecret) {
    ephemeralDevJwtSecret = crypto.randomBytes(32).toString('hex');
  }
  return ephemeralDevJwtSecret;
}

const RawEnvironmentSchema = z.object({
  NODE_ENV: z.preprocess(
    emptyStringToUndefined,
    z.enum(['development', 'production', 'test']).default('development'),
  ),
  HOST: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('127.0.0.1'),
  ),
  PORT: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().default(4150),
  ),
  CORS_ORIGIN: z
    .string()
    .default(
      'http://localhost:5173,http://127.0.0.1:5173,http://localhost:4150,http://127.0.0.1:4150',
    ),
  RF_GAME_DRIVER: z.preprocess(
    emptyStringToUndefined,
    z.enum(['sandbox', 'mssql', 'synaptix']).default('sandbox'),
  ),
  RF_ALLOW_LIVE_WRITES: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(false),
  ),
  SYNAPTIX_AUTH_API_URL: z.string().default('http://127.0.0.1:28080'),
  SYNAPTIX_AUTH_API_TOKEN: z.string().default(''),
  SYNAPTIX_CUSTOMER_ID: z.string().trim().default(''),
  SYNAPTIX_LICENSE_CACHE_DIR: z
    .string()
    .default('')
    .transform(
      (value) =>
        value.trim() ||
        path.join(SERVICE_ROOT, 'data', 'storage', 'license-cache'),
    ),
  SYNAPTIX_LICENSE_BASE_URL: z.string().trim().default(''),
  DISCORD_BRIDGE_URL: z.string().default('http://127.0.0.1:28085'),
  DISCORD_BRIDGE_TOKEN: z.string().default(''),
  MIDTRANS_IS_PRODUCTION: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(false),
  ),
  MIDTRANS_SERVER_KEY: z.string().trim().default(''),
  MIDTRANS_SIGNATURE_SECRET_KEY: z.string().trim().default(''),
  MIDTRANS_CLIENT_KEY: z.string().trim().default(''),
  JWT_SECRET: z.preprocess(emptyStringToUndefined, z.string().trim().optional()),
  JWT_EXPIRES_IN: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('7d'),
  ),
  COOKIE_NAME: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('rfo_session'),
  ),
  COOKIE_DOMAIN: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().default(''),
  ),
  RATE_LIMIT_AUTH_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  RATE_LIMIT_COMMERCE_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  RATE_LIMIT_ADMIN_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  RATE_LIMIT_PUBLIC_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  RATE_LIMIT_ARMORY_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  RATE_LIMIT_TICKET_MAX: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().optional(),
  ),
  TICKET_MAX_OPEN_PER_ACCOUNT: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().default(5),
  ),
  SSE_MAX_CONCURRENT_PER_IP: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().default(8),
  ),
  PLATFORM_SQLITE_PATH: z.preprocess(
    emptyStringToUndefined,
    z
      .string()
      .default(path.join(SERVICE_ROOT, 'data', 'storage', 'platform.sqlite')),
  ),
  SANDBOX_SQLITE_PATH: z.preprocess(
    emptyStringToUndefined,
    z
      .string()
      .default(path.join(SERVICE_ROOT, 'data', 'storage', 'sandbox_rf_game.sqlite')),
  ),
  CATALOG_DIR: z.preprocess(
    emptyStringToUndefined,
    z.string().default(path.join(SERVICE_ROOT, 'data', 'catalog')),
  ),
  SYXD_WEB_CATALOG_DIR: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().default(''),
  ),
  SERVER_DISPLAY_INI_PATH: z.string().default(''),
  NEWS_IMAGE_ALLOWED_HOSTS: z.string().default(''),
  RF_MSSQL_HOST: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('127.0.0.1'),
  ),
  RF_MSSQL_PORT: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().positive().default(1433),
  ),
  RF_MSSQL_USER: z.string().trim().default(''),
  RF_MSSQL_PASSWORD: z.string().default(''),
  RF_MSSQL_ENCRYPT: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(false),
  ),
  RF_MSSQL_TRUST_SERVER_CERTIFICATE: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(true),
  ),
  RF_DB_USER: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('RF_User'),
  ),
  RF_DB_WORLD: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('RF_WORLD'),
  ),
  RF_DB_BILLING: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().min(1).default('BILLING'),
  ),
  POPULATION_DISPLAY_ENABLED: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(false),
  ),
  POPULATION_DUMMY_BASE: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().int().min(0).max(50000).default(0),
  ),
  POPULATION_LIVE_MULTIPLIER: z.preprocess(
    emptyStringToUndefined,
    z.coerce.number().min(1).max(100).default(1),
  ),
  STAFF_SSO_DEFAULT_ROLE: z.preprocess(
    emptyStringToUndefined,
    z
      .enum(['administrator', 'developer', 'game_master', 'customer_support', 'content_manager'])
      .default('customer_support'),
  ),
  STAFF_BOOTSTRAP_ADMIN_USERNAMES: z.string().default(''),
  TRUST_PROXY: z.preprocess(
    emptyStringToUndefined,
    z.string().trim().default('false'),
  ),
  SEED_DEV_DATA: z.preprocess(
    emptyStringToUndefined,
    booleanFromString.default(false),
  ),
  SEED_DEV_STAFF_PASSWORD: z.string().default(''),
  SEED_DEV_PLAYER_PASSWORD: z.string().default(''),
});

export type PlatformEnvironment = Omit<
  z.infer<typeof RawEnvironmentSchema>,
  'JWT_SECRET'
> & {
  JWT_SECRET: string;
};

export function loadEnvironment(
  overrides: Partial<Record<string, string | undefined>> = {},
): PlatformEnvironment {
  const parsed = RawEnvironmentSchema.parse({
    ...process.env,
    ...overrides,
  });

  const rawJwtSecret = parsed.JWT_SECRET;
  const loopbackHost = isLoopbackHost(parsed.HOST);

  if (
    parsed.NODE_ENV === 'production' &&
    (!rawJwtSecret || rawJwtSecret.length < 32)
  ) {
    throw new Error(
      'Refusing to start in production without a strong JWT_SECRET (minimum 32 characters).',
    );
  }

  if (
    parsed.RF_ALLOW_LIVE_WRITES &&
    (!rawJwtSecret || rawJwtSecret.length < 32)
  ) {
    throw new Error(
      'Refusing to start with RF_ALLOW_LIVE_WRITES=true without a strong JWT_SECRET (minimum 32 characters).',
    );
  }

  if (!loopbackHost && (!rawJwtSecret || rawJwtSecret.length < 32)) {
    throw new Error(
      `Refusing to bind non-loopback HOST (${parsed.HOST}) without a strong JWT_SECRET (minimum 32 characters).`,
    );
  }

  if (rawJwtSecret !== undefined && rawJwtSecret.length < 16) {
    throw new Error(
      'JWT_SECRET must be at least 16 characters (32+ characters required in production, live-write, or non-loopback mode).',
    );
  }

  const resolvedJwtSecret = rawJwtSecret ?? getOrCreateEphemeralDevJwtSecret();

  const usesMssqlDriver =
    parsed.RF_GAME_DRIVER === 'synaptix' || parsed.RF_GAME_DRIVER === 'mssql';
  if (parsed.NODE_ENV === 'production' && usesMssqlDriver) {
    if (parsed.RF_MSSQL_USER.trim().toLowerCase() === 'sa') {
      throw new Error(
        'Refusing to start in production with MSSQL sysadmin account (RF_MSSQL_USER=sa). Configure a least-privilege SQL login.',
      );
    }

    if (
      !isLoopbackMssqlHost(parsed.RF_MSSQL_HOST) &&
      (!parsed.RF_MSSQL_ENCRYPT || parsed.RF_MSSQL_TRUST_SERVER_CERTIFICATE)
    ) {
      throw new Error(
        `Refusing to connect to non-loopback MSSQL host (${parsed.RF_MSSQL_HOST}) in production without TLS verification (require RF_MSSQL_ENCRYPT=true and RF_MSSQL_TRUST_SERVER_CERTIFICATE=false).`,
      );
    }
  }

  // Validate TRUST_PROXY eagerly (rejects unsafe TRUST_PROXY=true in production and malformed values)
  parseTrustProxySetting(parsed.TRUST_PROXY, { nodeEnv: parsed.NODE_ENV });

  const normalizedCookieDomain = parsed.COOKIE_DOMAIN.trim();
  if (
    normalizedCookieDomain.length > 0 &&
    !/^\.?[a-zA-Z0-9-]+(\.[a-zA-Z0-9-]+)+$/.test(normalizedCookieDomain)
  ) {
    throw new Error(
      `Invalid COOKIE_DOMAIN "${parsed.COOKIE_DOMAIN}". Expected a valid domain such as ".reforgedfaith.id".`,
    );
  }

  // RFC 6265bis invariant: __Host- cookies MUST NOT include a Domain attribute.
  // When COOKIE_DOMAIN is set in production, upgrade to __Secure-rfo_session instead.
  let resolvedCookieName = parsed.COOKIE_NAME;
  if (normalizedCookieDomain.length > 0) {
    if (
      (parsed.NODE_ENV === 'production' && resolvedCookieName === 'rfo_session') ||
      resolvedCookieName.startsWith('__Host-')
    ) {
      resolvedCookieName = '__Secure-rfo_session';
    }
  } else if (parsed.NODE_ENV === 'production' && resolvedCookieName === 'rfo_session') {
    resolvedCookieName = '__Host-rfo_session';
  }

  return {
    ...parsed,
    COOKIE_NAME: resolvedCookieName,
    COOKIE_DOMAIN: normalizedCookieDomain,
    JWT_SECRET: resolvedJwtSecret,
  };
}

export function buildSessionCookieOptions(
  envConfig: Pick<PlatformEnvironment, 'NODE_ENV' | 'COOKIE_DOMAIN'>,
): {
  httpOnly: true;
  sameSite: 'lax';
  secure: boolean;
  path: '/';
  domain?: string;
} {
  return {
    httpOnly: true,
    sameSite: 'lax' as const,
    secure: envConfig.NODE_ENV === 'production',
    path: '/',
    ...(envConfig.COOKIE_DOMAIN ? { domain: envConfig.COOKIE_DOMAIN } : {}),
  };
}

export const env: PlatformEnvironment = loadEnvironment();
