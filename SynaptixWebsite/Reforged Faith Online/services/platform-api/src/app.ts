import type { DatabaseSync } from 'node:sqlite';
import cors from 'cors';
import express, { type Express } from 'express';
import helmet from 'helmet';
import {
  loadEnvironment,
  parseTrustProxySetting,
  type PlatformEnvironment,
} from './configuration/environment.js';
import {
  runPlatformMigrations,
  runSandboxGameMigrations,
} from './database/migrations.js';
import {
  ensureDevelopmentPlatformStaffAndCatalog,
  seedDevelopmentDataIfEmpty,
} from './database/seedDevelopment.js';
import { openSqliteDatabase } from './database/sqliteConnection.js';
import type { IGameWorldGateway } from './game-integration/gameWorldGateway.js';
import { ItemCodeDecoder } from './game-integration/itemCodeDecoder.js';
import { MssqlAoP415GameDriver } from './game-integration/mssqlGameDriver.js';
import { SandboxGameDriver } from './game-integration/sandboxGameDriver.js';
import { ServerDisplayReader } from './game-integration/serverDisplayReader.js';
import { SynaptixAuthClient } from './game-integration/synaptixAuthClient.js';
import { DiscordTicketBridgeClient } from './game-integration/discordTicketBridgeClient.js';
import { createCsrfProtection } from './middlewares/csrfProtection.js';
import { pruneIdempotencyKeys } from './middlewares/idempotency.js';
import { createIpFirewall, type IpFirewall } from './middlewares/ipFirewall.js';
import {
  createLoginFailureTracker,
  createRateLimiter,
  createSseConnectionLimiter,
} from './middlewares/rateLimiter.js';
import {
  attachRequestId,
  errorHandler,
  sendError,
} from './middlewares/responseEnvelope.js';
import { createAccountRouter } from './modules/account/accountRoutes.js';
import {
  createStoreSagaReconciler,
  type StoreSagaReconcileSummary,
  type StoreSagaReconciler,
} from './modules/account/storeSagaReconciler.js';
import { createAdministrationRouter } from './modules/administration/administrationRoutes.js';
import { createAuthRouter } from './modules/auth/authRoutes.js';
import { createHealthRouter } from './modules/health/healthRoutes.js';
import { createInternalDiscordTicketsRouter } from './modules/internal/internalDiscordTicketsRoutes.js';
import { createInternalOwnerAuthRouter } from './modules/internal/internalOwnerAuthRoutes.js';
import { MidtransClient, type IMidtransClient } from './modules/payments/midtransClient.js';
import { createMidtransRouter } from './modules/payments/midtransRoutes.js';
import { createPublicRouter } from './modules/public/publicRoutes.js';

export interface PlatformAppContext {
  app: Express;
  env: PlatformEnvironment;
  platformDb: DatabaseSync;
  gameDb: DatabaseSync | null;
  gameGateway: IGameWorldGateway;
  ipFirewall: IpFirewall;
  storeSagaReconciler: StoreSagaReconciler;
  reconcileStoreSagas: () => Promise<StoreSagaReconcileSummary>;
  close: () => Promise<void>;
}

export interface CreatePlatformAppOptions {
  midtransClient?: IMidtransClient;
  authClient?: SynaptixAuthClient;
}

export function createPlatformApp(
  envOverrides: Partial<Record<string, string | undefined>> = {},
  options: CreatePlatformAppOptions = {},
): PlatformAppContext {
  const env = loadEnvironment(envOverrides);

  const platformDb = openSqliteDatabase(env.PLATFORM_SQLITE_PATH);
  runPlatformMigrations(platformDb);
  pruneIdempotencyKeys(platformDb);
  const seedAllowed = env.NODE_ENV !== 'production' && env.SEED_DEV_DATA;

  const decoder = new ItemCodeDecoder(env.CATALOG_DIR);
  const serverDisplayReader = new ServerDisplayReader(env.SERVER_DISPLAY_INI_PATH);
  const authClient = options.authClient ?? new SynaptixAuthClient(env);
  const discordBridge = new DiscordTicketBridgeClient(env);
  const midtransClient = options.midtransClient ?? new MidtransClient(env);

  let gameDb: DatabaseSync | null = null;
  let gameGateway: IGameWorldGateway;

  if (env.RF_GAME_DRIVER === 'mssql' || env.RF_GAME_DRIVER === 'synaptix') {
    gameGateway = new MssqlAoP415GameDriver(env, decoder, serverDisplayReader, authClient);
    if (env.RF_ALLOW_LIVE_WRITES && env.NODE_ENV === 'development') {
      console.warn(
        '[platform-api] WARNING: live game writes are enabled while NODE_ENV=development. Set NODE_ENV=production for any internet-reachable deployment.',
      );
    }
    if (seedAllowed) {
      ensureDevelopmentPlatformStaffAndCatalog(platformDb, env.SEED_DEV_STAFF_PASSWORD);
    }
  } else {
    gameDb = openSqliteDatabase(env.SANDBOX_SQLITE_PATH);
    runSandboxGameMigrations(gameDb);
    gameGateway = new SandboxGameDriver(gameDb, decoder, serverDisplayReader);
    if (seedAllowed) {
      seedDevelopmentDataIfEmpty(platformDb, gameDb, {
        staff: env.SEED_DEV_STAFF_PASSWORD,
        player: env.SEED_DEV_PLAYER_PASSWORD,
      });
    }
  }

  const app = express();
  app.set('trust proxy', parseTrustProxySetting(env.TRUST_PROXY, { nodeEnv: env.NODE_ENV }));
  const midtransScriptHosts = env.MIDTRANS_IS_PRODUCTION
    ? ['https://app.midtrans.com']
    : ['https://app.sandbox.midtrans.com', 'https://app.midtrans.com'];
  const midtransConnectHosts = env.MIDTRANS_IS_PRODUCTION
    ? ['https://app.midtrans.com', 'https://api.midtrans.com']
    : [
        'https://app.sandbox.midtrans.com',
        'https://api.sandbox.midtrans.com',
        'https://app.midtrans.com',
        'https://api.midtrans.com',
      ];
  const connectSrc =
    env.NODE_ENV === 'production'
      ? ["'self'", ...midtransConnectHosts]
      : [
          "'self'",
          ...midtransConnectHosts,
          'http://localhost:4150',
          'http://127.0.0.1:4150',
          'http://localhost:5173',
          'ws://localhost:5173',
        ];

  app.use(
    helmet({
      crossOriginResourcePolicy: false,
      frameguard: { action: 'deny' },
      noSniff: true,
      referrerPolicy: { policy: 'strict-origin-when-cross-origin' },
      contentSecurityPolicy: {
        directives: {
          defaultSrc: ["'self'"],
          scriptSrc: ["'self'", ...midtransScriptHosts],
          styleSrc: ["'self'", "'unsafe-inline'", 'https://fonts.googleapis.com'],
          fontSrc: ["'self'", 'https://fonts.gstatic.com', 'data:'],
          imgSrc: ["'self'", 'data:', 'blob:'],
          connectSrc,
          frameSrc: ["'self'", ...midtransScriptHosts],
          workerSrc: ["'self'", 'blob:'],
          frameAncestors: ["'none'"],
        },
      },
    }),
  );

  const ipFirewall = createIpFirewall(platformDb);
  app.use(attachRequestId);
  app.use(ipFirewall.middleware);

  const allowedOrigins = env.CORS_ORIGIN.split(',')
    .map((s) => s.trim())
    .filter(Boolean);
  app.use(
    cors({
      origin: allowedOrigins,
      credentials: true,
    }),
  );
  app.use(express.json({ limit: '1mb' }));
  const csrfProtection = createCsrfProtection(env);
  app.use((req, res, next) => {
    if (
      req.path.startsWith('/api/v1/internal/') ||
      req.path === '/api/v1/payments/midtrans/webhook'
    ) {
      next();
      return;
    }
    csrfProtection(req, res, next);
  });

  // 4-Tier Rate & Concurrency Limiters
  const authRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_AUTH_MAX ?? (env.NODE_ENV === 'production' ? 25 : 300),
    keyPrefix: 'auth',
  });
  const loginFailureTracker = createLoginFailureTracker();

  const commerceRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_COMMERCE_MAX ?? (env.NODE_ENV === 'production' ? 30 : 300),
    keyPrefix: 'commerce',
  });

  const adminRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_ADMIN_MAX ?? (env.NODE_ENV === 'production' ? 120 : 600),
    keyPrefix: 'admin',
  });

  const publicRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_PUBLIC_MAX ?? (env.NODE_ENV === 'production' ? 180 : 1200),
    keyPrefix: 'public',
  });

  const armoryRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_ARMORY_MAX ?? (env.NODE_ENV === 'production' ? 30 : 600),
    keyPrefix: 'armory',
  });

  const ticketRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.RATE_LIMIT_TICKET_MAX ?? (env.NODE_ENV === 'production' ? 10 : 300),
    keyPrefix: 'ticket',
    keyFn: (req) => req.auth?.accountId ?? req.ip ?? 'unknown',
  });

  const webhookRateLimiter = createRateLimiter({
    windowMs: 60_000,
    maxRequests: env.NODE_ENV === 'production' ? 120 : 600,
    keyPrefix: 'midtrans-webhook',
  });

  const sseLimiter = createSseConnectionLimiter({
    maxConcurrentPerIp: env.SSE_MAX_CONCURRENT_PER_IP,
  });

  const publicRouter = createPublicRouter({
    platformDb,
    env,
    gameGateway,
    serverDisplayReader,
    authClient,
    sseLimiter,
    ipFirewall,
  });

  app.use('/api/v1', createHealthRouter({ env, gameGateway, decoder, platformDb }));
  app.use('/api/v1/public/armory', armoryRateLimiter);
  app.use('/api/v1/public', publicRateLimiter, publicRouter);
  app.use(
    '/api/v1/auth',
    authRateLimiter,
    createAuthRouter({
      platformDb,
      gameDb,
      env,
      gameGateway,
      authClient,
      loginFailureTracker,
    }),
  );
  app.use('/api/v1/account/store', commerceRateLimiter);
  app.use('/api/v1/account/coupons', commerceRateLimiter);
  app.use('/api/v1/account/reset-pin', authRateLimiter);
  app.use('/api/v1/account/password', authRateLimiter);
  app.use(
    '/api/v1/account',
    createAccountRouter({
      platformDb,
      env,
      gameGateway,
      authClient,
      discordBridge,
      loginFailureTracker,
      ticketRateLimiter,
    }),
  );
  app.use(
    '/api/v1/administration',
    adminRateLimiter,
    createAdministrationRouter({
      platformDb,
      gameDb,
      env,
      gameGateway,
      decoder,
      authClient,
      discordBridge,
      ipFirewall,
    }),
  );
  app.use('/api/v1/internal', createInternalDiscordTicketsRouter({ platformDb, env }));
  app.use(
    '/api/v1/internal',
    createInternalOwnerAuthRouter({ platformDb, env, authClient }),
  );
  app.use(
    '/api/v1/payments/midtrans',
    createMidtransRouter({
      platformDb,
      env,
      gameGateway,
      midtransClient,
      commerceRateLimiter,
      webhookRateLimiter,
    }),
  );

  app.use((_req, res) => {
    sendError(res, 404, 'NOT_FOUND', 'API endpoint not found.');
  });
  app.use(errorHandler);

  const storeSagaReconciler = createStoreSagaReconciler({
    platformDb,
    authClient,
    env,
    gameGateway,
  });
  if (env.NODE_ENV !== 'test') {
    storeSagaReconciler.start();
  }

  let closed = false;
  return {
    app,
    env,
    platformDb,
    gameDb,
    gameGateway,
    ipFirewall,
    storeSagaReconciler,
    reconcileStoreSagas: () => storeSagaReconciler.reconcileOnce(),
    close: async () => {
      if (closed) return;
      closed = true;
      publicRouter.dispose();
      try {
        await storeSagaReconciler.stop();
      } finally {
        try {
          await gameGateway.close?.();
        } finally {
          platformDb.close();
          gameDb?.close();
        }
      }
    },
  };
}
