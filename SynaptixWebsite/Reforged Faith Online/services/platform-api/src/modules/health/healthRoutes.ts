import type { DatabaseSync } from 'node:sqlite';
import { Router, type RequestHandler } from 'express';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import type { ItemCodeDecoder } from '../../game-integration/itemCodeDecoder.js';
import { createAuthMiddleware } from '../../middlewares/authentication.js';
import { sendError, sendSuccess } from '../../middlewares/responseEnvelope.js';

export function createHealthRouter(deps: {
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  decoder: ItemCodeDecoder;
  platformDb?: DatabaseSync;
}) {
  const router = Router();
  const isProduction = deps.env.NODE_ENV === 'production';
  const optionalAuth: RequestHandler = deps.platformDb
    ? createAuthMiddleware(deps.platformDb, deps.env).optionalAuth
    : (_req, _res, next) => next();

  router.get('/health', (_req, res) => {
    if (isProduction) {
      sendSuccess(res, { status: 'ok' });
      return;
    }

    sendSuccess(res, {
      status: 'ok',
      service: '@reforged-faith/platform-api',
      environment: deps.env.NODE_ENV,
      gameDriver: deps.gameGateway.driverName,
      liveWritesAllowed: deps.env.RF_ALLOW_LIVE_WRITES,
      catalog: deps.decoder.getCatalogStats(),
      uptimeSeconds: Math.floor(process.uptime()),
    });
  });

  router.get('/openapi.json', optionalAuth, (req, res) => {
    if (isProduction && !req.auth?.staffRole) {
      sendError(res, 404, 'NOT_FOUND', 'API endpoint not found.');
      return;
    }

    res.json({
      openapi: '3.0.3',
      info: {
        title: 'Reforged Faith Online Platform API v1',
        version: '1.0.0',
        description:
          'Unified REST API for Public Portal, Auth, Game Control Panel (RF AoP 4.15), and Staff Administration.',
      },
      servers: [{ url: '/api/v1' }],
      components: {
        securitySchemes: {
          cookieAuth: { type: 'apiKey', in: 'cookie', name: deps.env.COOKIE_NAME },
        },
      },
      paths: {
        '/health': { get: { summary: 'Health check', tags: ['System'] } },
        '/public/server-status': { get: { summary: 'Live realm telemetry', tags: ['Public'] } },
        '/public/news': { get: { summary: 'List news dispatches', tags: ['Public'] } },
        '/public/news/{slug}': { get: { summary: 'Get news article by slug', tags: ['Public'] } },
        '/public/leaderboards/{category}': { get: { summary: 'Get rankings', tags: ['Public'] } },
        '/public/store/catalog': { get: { summary: 'List active store products', tags: ['Public'] } },
        '/auth/register': { post: { summary: 'Register new account', tags: ['Auth'] } },
        '/auth/login': { post: { summary: 'Sign in with credentials', tags: ['Auth'] } },
        '/auth/logout': { post: { summary: 'Revoke active session', tags: ['Auth'] } },
        '/auth/refresh': { post: { summary: 'Rotate session token', tags: ['Auth'] } },
        '/auth/me': { get: { summary: 'Current session and permissions', tags: ['Auth'] } },
        '/account/overview': { get: { summary: 'Account balance and status', tags: ['Account'] } },
        '/account/characters': { get: { summary: 'List owned characters', tags: ['Account'] } },
        '/account/characters/{serial}': { get: { summary: 'Full character gear, inventory, and trunk', tags: ['Account'] } },
        '/account/store/orders': {
          get: { summary: 'List account store orders', tags: ['Account'] },
          post: { summary: 'Purchase store product', tags: ['Account'] },
        },
        '/account/coupons/redeem': { post: { summary: 'Redeem coupon code', tags: ['Account'] } },
        '/account/tickets': {
          get: { summary: 'List support tickets', tags: ['Account'] },
          post: { summary: 'Create support ticket', tags: ['Account'] },
        },
        '/administration/overview': { get: { summary: 'Staff operations overview', tags: ['Admin'] } },
        '/administration/accounts': { get: { summary: 'Search player accounts', tags: ['Admin'] } },
        '/administration/accounts/currency': { post: { summary: 'Adjust player currency (Idempotent)', tags: ['Admin'] } },
        '/administration/accounts/moderate': { post: { summary: 'Suspend/Ban/Unban account (Idempotent)', tags: ['Admin'] } },
        '/administration/characters/items': { post: { summary: 'Distribute item to character (Idempotent)', tags: ['Admin'] } },
        '/administration/tickets': { get: { summary: 'List all support tickets', tags: ['Admin'] } },
        '/administration/news': { post: { summary: 'Publish news dispatch', tags: ['Admin'] } },
        '/administration/audit-logs': { get: { summary: 'Read immutable audit logs', tags: ['Admin'] } },
      },
    });
  });

  return router;
}
