import fs from 'node:fs';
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

const booleanFromString = z
  .union([z.boolean(), z.string()])
  .transform((value) => {
    if (typeof value === 'boolean') return value;
    return value.trim().toLowerCase() === 'true';
  });

export const DEFAULT_DEV_JWT_SECRET =
  'reforged-faith-dev-jwt-secret-change-me-in-production-2026';

const EnvironmentSchema = z.object({
  NODE_ENV: z.enum(['development', 'production', 'test']).default('development'),
  PORT: z.coerce.number().int().positive().default(4150),
  CORS_ORIGIN: z
    .string()
    .default(
      'http://localhost:5173,http://127.0.0.1:5173,http://localhost:4150,http://127.0.0.1:4150',
    ),
  RF_GAME_DRIVER: z.enum(['sandbox', 'mssql', 'synaptix']).default('sandbox'),
  RF_ALLOW_LIVE_WRITES: booleanFromString.default(false),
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
  JWT_SECRET: z.string().min(16).default(DEFAULT_DEV_JWT_SECRET),
  JWT_EXPIRES_IN: z.string().default('7d'),
  COOKIE_NAME: z.string().default('rfo_session'),
  RATE_LIMIT_AUTH_MAX: z.coerce.number().int().positive().optional(),
  RATE_LIMIT_COMMERCE_MAX: z.coerce.number().int().positive().optional(),
  RATE_LIMIT_ADMIN_MAX: z.coerce.number().int().positive().optional(),
  RATE_LIMIT_PUBLIC_MAX: z.coerce.number().int().positive().optional(),
  RATE_LIMIT_ARMORY_MAX: z.coerce.number().int().positive().optional(),
  RATE_LIMIT_TICKET_MAX: z.coerce.number().int().positive().optional(),
  TICKET_MAX_OPEN_PER_ACCOUNT: z.coerce.number().int().positive().default(5),
  SSE_MAX_CONCURRENT_PER_IP: z.coerce.number().int().positive().default(8),
  PLATFORM_SQLITE_PATH: z
    .string()
    .default(path.join(SERVICE_ROOT, 'data', 'storage', 'platform.sqlite')),
  SANDBOX_SQLITE_PATH: z
    .string()
    .default(path.join(SERVICE_ROOT, 'data', 'storage', 'sandbox_rf_game.sqlite')),
  CATALOG_DIR: z
    .string()
    .default(path.join(SERVICE_ROOT, 'data', 'catalog')),
  SERVER_DISPLAY_INI_PATH: z.string().default(''),
  NEWS_IMAGE_ALLOWED_HOSTS: z.string().default(''),
  RF_MSSQL_HOST: z.string().default('127.0.0.1'),
  RF_MSSQL_PORT: z.coerce.number().int().positive().default(1433),
  RF_MSSQL_USER: z.string().default('sa'),
  RF_MSSQL_PASSWORD: z.string().default(''),
  RF_MSSQL_ENCRYPT: booleanFromString.default(false),
  RF_MSSQL_TRUST_SERVER_CERTIFICATE: booleanFromString.default(true),
  RF_DB_USER: z.string().default('RF_User'),
  RF_DB_WORLD: z.string().default('RF_WORLD'),
  RF_DB_BILLING: z.string().default('BILLING'),
  POPULATION_DISPLAY_ENABLED: booleanFromString.default(false),
  POPULATION_DUMMY_BASE: z.coerce.number().int().min(0).max(50000).default(0),
  POPULATION_LIVE_MULTIPLIER: z.coerce.number().min(1).max(100).default(1),
  STAFF_SSO_DEFAULT_ROLE: z
    .enum(['administrator', 'developer', 'game_master', 'customer_support', 'content_manager'])
    .default('customer_support'),
  STAFF_BOOTSTRAP_ADMIN_USERNAMES: z.string().default(''),
  TRUST_PROXY: z.string().default(''),
  SEED_DEV_DATA: booleanFromString.default(false),
  SEED_DEV_STAFF_PASSWORD: z.string().default(''),
  SEED_DEV_PLAYER_PASSWORD: z.string().default(''),
});

export type PlatformEnvironment = z.infer<typeof EnvironmentSchema>;

export function loadEnvironment(
  overrides: Partial<Record<string, string | undefined>> = {},
): PlatformEnvironment {
  const parsed = EnvironmentSchema.parse({
    ...process.env,
    ...overrides,
  });

  if (
    parsed.NODE_ENV === 'production' &&
    (parsed.JWT_SECRET === DEFAULT_DEV_JWT_SECRET || parsed.JWT_SECRET.length < 32)
  ) {
    throw new Error(
      'Refusing to start in production with default placeholder or weak JWT_SECRET.',
    );
  }

  if (
    parsed.RF_ALLOW_LIVE_WRITES &&
    (parsed.JWT_SECRET === DEFAULT_DEV_JWT_SECRET || parsed.JWT_SECRET.length < 32)
  ) {
    throw new Error(
      'Refusing to start with RF_ALLOW_LIVE_WRITES=true and a default or weak JWT_SECRET.',
    );
  }

  return parsed;
}

export const env: PlatformEnvironment = loadEnvironment();
