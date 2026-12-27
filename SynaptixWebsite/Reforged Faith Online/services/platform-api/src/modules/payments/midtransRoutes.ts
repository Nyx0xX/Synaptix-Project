import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import { Router, type RequestHandler } from 'express';
import {
  MidtransCheckoutRequestSchema,
  type MidtransCheckoutResponse,
  type MidtransConfigResponse,
  type PaymentOrder,
  type PaymentOrderStatus,
} from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import { createAuthMiddleware } from '../../middlewares/authentication.js';
import { createIdempotencyMiddleware } from '../../middlewares/idempotency.js';
import { AppError, sendSuccess } from '../../middlewares/responseEnvelope.js';
import { withAccountWalletLock } from '../account/storeSagaReconciler.js';
import { recordAuditLog } from '../auditHelper.js';
import {
  isMatchingIdrGrossAmount,
  MidtransApiError,
  verifyMidtransSignature,
  type IMidtransClient,
} from './midtransClient.js';
import { findMidtransPackage, MIDTRANS_TOPUP_PACKAGES } from './midtransPackages.js';

export interface MidtransRouterDependencies {
  platformDb: DatabaseSync;
  env: PlatformEnvironment;
  gameGateway: IGameWorldGateway;
  midtransClient: IMidtransClient;
  commerceRateLimiter: RequestHandler;
  webhookRateLimiter: RequestHandler;
}

interface PaymentOrderRow {
  order_id: string;
  user_id: string;
  game_account_serial: number;
  package_id: string;
  idr_amount: number;
  cash_coin_amount: number;
  provider: string;
  status: PaymentOrderStatus;
  snap_token: string | null;
  redirect_url: string | null;
  payment_type: string | null;
  provider_transaction_id: string | null;
  idempotency_key: string | null;
  credited_at: string | null;
  raw_status_json: string | null;
  created_at: string;
  updated_at: string;
}

interface MidtransStatusUpdate {
  transactionStatus: string;
  fraudStatus?: string;
  paymentType?: string;
  transactionId?: string;
  rawPayload: Record<string, unknown>;
  source: 'webhook' | 'reconcile';
  actorAccountId: string;
  actorUsername: string;
  actorRole: 'system' | 'player' | 'administrator' | 'developer' | 'game_master' | 'customer_support' | 'content_manager';
}

function mapPaymentOrderRow(row: PaymentOrderRow): PaymentOrder {
  const pkg = findMidtransPackage(row.package_id);
  return {
    orderId: row.order_id,
    packageId: row.package_id,
    packageName: pkg?.name ?? `${row.cash_coin_amount.toLocaleString('en-US')} Cash Coin`,
    idrAmount: row.idr_amount,
    cashCoinAmount: row.cash_coin_amount,
    provider: row.provider,
    status: row.status,
    snapToken: row.snap_token,
    redirectUrl: row.redirect_url,
    paymentType: row.payment_type,
    providerTransactionId: row.provider_transaction_id,
    creditedAt: row.credited_at,
    createdAt: row.created_at,
    updatedAt: row.updated_at,
  };
}

function generatePaymentOrderId(): string {
  const randomPart = crypto.randomBytes(4).toString('hex').toUpperCase();
  return `RFO-${Date.now()}-${randomPart}`;
}

function isOrderPrivilegedStaff(role: string | null | undefined): boolean {
  return role === 'administrator' || role === 'customer_support' || role === 'developer';
}

/**
 * Shared idempotent payment state machine used by both webhook and manual reconcile.
 * Serialized per user via `withAccountWalletLock` so concurrent webhook/reconcile calls
 * can never double-credit Cash Coins.
 */
async function applyMidtransStatusTransition(
  deps: Pick<MidtransRouterDependencies, 'platformDb' | 'env' | 'gameGateway'>,
  orderId: string,
  update: MidtransStatusUpdate,
): Promise<{ order: PaymentOrder; creditedNow: boolean }> {
  const initialRow = deps.platformDb
    .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
    .get(orderId) as PaymentOrderRow | undefined;

  if (!initialRow) {
    throw new AppError(404, 'PAYMENT_ORDER_NOT_FOUND', 'Payment order not found.');
  }

  return withAccountWalletLock(initialRow.user_id, async () => {
    const order = deps.platformDb
      .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
      .get(orderId) as PaymentOrderRow | undefined;

    if (!order) {
      throw new AppError(404, 'PAYMENT_ORDER_NOT_FOUND', 'Payment order not found.');
    }

    // Terminal already-credited guard: zero double-credit on replayed webhooks or reconciles.
    if (order.status === 'credited') {
      return { order: mapPaymentOrderRow(order), creditedNow: false };
    }

    const txStatus = update.transactionStatus.trim().toLowerCase();
    const fraudStatus = (update.fraudStatus ?? '').trim().toLowerCase();
    const nowIso = new Date().toISOString();
    const rawJson = JSON.stringify(update.rawPayload);

    const isPaidAndAccepted =
      txStatus === 'settlement' || (txStatus === 'capture' && fraudStatus === 'accept');
    const isChallenge =
      (txStatus === 'capture' && fraudStatus === 'challenge') || fraudStatus === 'challenge';
    const isExpired = txStatus === 'expire';
    const isFailed = txStatus === 'cancel' || txStatus === 'deny' || txStatus === 'failure';

    if (isPaidAndAccepted) {
      // Atomically claim transition to 'paid' before executing wallet credit.
      const claimed = deps.platformDb
        .prepare(
          `UPDATE payment_orders
           SET status = 'paid',
               payment_type = COALESCE(?, payment_type),
               provider_transaction_id = COALESCE(?, provider_transaction_id),
               raw_status_json = ?,
               updated_at = ?
           WHERE order_id = ? AND status IN ('pending', 'challenge', 'paid') AND credited_at IS NULL`,
        )
        .run(
          update.paymentType ?? null,
          update.transactionId ?? null,
          rawJson,
          nowIso,
          order.order_id,
        );

      if (claimed.changes === 0) {
        const refreshed = deps.platformDb
          .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
          .get(order.order_id) as unknown as PaymentOrderRow;
        return { order: mapPaymentOrderRow(refreshed), creditedNow: false };
      }

      const isSandboxDriver = deps.env.RF_GAME_DRIVER === 'sandbox';
      const liveWritesEnabled = deps.env.RF_ALLOW_LIVE_WRITES;
      let liveWritesSkipped = false;

      if (isSandboxDriver) {
        await deps.gameGateway.adjustCashPoints(
          order.game_account_serial,
          order.cash_coin_amount,
          {
            referenceId: order.order_id,
            txType: 'TOPUP',
          },
        );
        deps.platformDb
          .prepare(
            'UPDATE platform_users SET cash_points = cash_points + ?, updated_at = ? WHERE id = ?',
          )
          .run(order.cash_coin_amount, nowIso, order.user_id);
      } else if (liveWritesEnabled) {
        const newLiveBalance = await deps.gameGateway.adjustCashPoints(
          order.game_account_serial,
          order.cash_coin_amount,
          {
            referenceId: order.order_id,
            txType: 'TOPUP',
          },
        );
        deps.platformDb
          .prepare('UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?')
          .run(newLiveBalance, nowIso, order.user_id);
      } else {
        // Live driver with RF_ALLOW_LIVE_WRITES=false: credit local platform ledger cleanly without crashing.
        liveWritesSkipped = true;
        deps.platformDb
          .prepare(
            'UPDATE platform_users SET cash_points = cash_points + ?, updated_at = ? WHERE id = ?',
          )
          .run(order.cash_coin_amount, nowIso, order.user_id);
      }

      const creditedAt = new Date().toISOString();
      deps.platformDb
        .prepare(
          `UPDATE payment_orders
           SET status = 'credited',
               credited_at = ?,
               updated_at = ?
           WHERE order_id = ?`,
        )
        .run(creditedAt, creditedAt, order.order_id);

      recordAuditLog(deps.platformDb, {
        actorAccountId: update.actorAccountId,
        actorUsername: update.actorUsername,
        actorRole: update.actorRole,
        action: 'PAYMENT_CREDITED',
        targetType: 'PAYMENT',
        targetId: order.order_id,
        reason: `Credited ${order.cash_coin_amount} Cash Coin via Midtrans (${update.source})`,
        metadata: {
          orderId: order.order_id,
          userId: order.user_id,
          accountSerial: order.game_account_serial,
          packageId: order.package_id,
          idrAmount: order.idr_amount,
          cashCoinAmount: order.cash_coin_amount,
          paymentType: update.paymentType ?? null,
          providerTransactionId: update.transactionId ?? null,
          source: update.source,
          liveWritesSkipped,
        },
      });

      const finalRow = deps.platformDb
        .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
        .get(order.order_id) as unknown as PaymentOrderRow;
      return { order: mapPaymentOrderRow(finalRow), creditedNow: true };
    }

    let nextStatus: PaymentOrderStatus = order.status;
    if (isChallenge) {
      nextStatus = 'challenge';
    } else if (isExpired) {
      nextStatus = 'expired';
    } else if (isFailed) {
      nextStatus = 'failed';
    } else if (txStatus === 'pending') {
      nextStatus = 'pending';
    }

    deps.platformDb
      .prepare(
        `UPDATE payment_orders
         SET status = ?,
             payment_type = COALESCE(?, payment_type),
             provider_transaction_id = COALESCE(?, provider_transaction_id),
             raw_status_json = ?,
             updated_at = ?
         WHERE order_id = ? AND status != 'credited'`,
      )
      .run(
        nextStatus,
        update.paymentType ?? null,
        update.transactionId ?? null,
        rawJson,
        nowIso,
        order.order_id,
      );

    const updatedRow = deps.platformDb
      .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
      .get(order.order_id) as unknown as PaymentOrderRow;
    return { order: mapPaymentOrderRow(updatedRow), creditedNow: false };
  });
}

export function createMidtransRouter(deps: MidtransRouterDependencies): Router {
  const router = Router();
  const { requireAuth } = createAuthMiddleware(deps.platformDb, deps.env);
  const requireIdempotencyKey = createIdempotencyMiddleware(deps.platformDb);

  /**
   * Public/authenticated safe Midtrans configuration endpoint.
   * Never exposes server keys or signature secrets.
   */
  router.get('/config', (_req, res) => {
    const config: MidtransConfigResponse = {
      enabled: deps.midtransClient.isConfigured(),
      isProduction: deps.midtransClient.isProduction,
      clientKey: deps.midtransClient.isConfigured() ? deps.env.MIDTRANS_CLIENT_KEY : '',
      snapJsUrl: deps.midtransClient.snapJsUrl,
      packages: [...MIDTRANS_TOPUP_PACKAGES],
    };
    sendSuccess(res, config);
  });

  /**
   * Create a Midtrans Snap checkout session for a server-authoritative packageId.
   */
  router.post(
    '/checkout',
    requireAuth,
    deps.commerceRateLimiter,
    requireIdempotencyKey,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        if (!deps.midtransClient.isConfigured()) {
          next(
            new AppError(
              503,
              'PAYMENT_GATEWAY_UNAVAILABLE',
              'Top-up payment gateway is not currently enabled.',
            ),
          );
          return;
        }

        const parsed = MidtransCheckoutRequestSchema.safeParse(req.body);
        if (!parsed.success) {
          next(
            new AppError(
              400,
              'VALIDATION_ERROR',
              parsed.error.issues[0]?.message ?? 'Invalid top-up package selection.',
            ),
          );
          return;
        }

        const pkg = findMidtransPackage(parsed.data.packageId);
        if (!pkg) {
          next(new AppError(400, 'INVALID_PACKAGE', 'Selected Cash Coin package does not exist.'));
          return;
        }

        const rawIdempotencyKey = req.header('idempotency-key')?.trim() ?? null;
        if (rawIdempotencyKey) {
          const existingByKey = deps.platformDb
            .prepare(
              `SELECT * FROM payment_orders
               WHERE user_id = ? AND idempotency_key = ?`,
            )
            .get(auth.accountId, rawIdempotencyKey) as PaymentOrderRow | undefined;

          if (existingByKey && existingByKey.snap_token) {
            const replay: MidtransCheckoutResponse = {
              orderId: existingByKey.order_id,
              snapToken: existingByKey.snap_token,
              redirectUrl: existingByKey.redirect_url ?? '',
              packageId: existingByKey.package_id,
              idrAmount: existingByKey.idr_amount,
              cashCoinAmount: existingByKey.cash_coin_amount,
              status: existingByKey.status,
            };
            sendSuccess(res, replay, 200);
            return;
          }
        }

        const orderId = generatePaymentOrderId();
        const nowIso = new Date().toISOString();

        deps.platformDb
          .prepare(
            `INSERT INTO payment_orders (
              order_id, user_id, game_account_serial, package_id,
              idr_amount, cash_coin_amount, provider, status,
              idempotency_key, created_at, updated_at
            ) VALUES (?, ?, ?, ?, ?, ?, 'midtrans', 'pending', ?, ?, ?)`,
          )
          .run(
            orderId,
            auth.accountId,
            auth.accountSerial,
            pkg.id,
            pkg.idrAmount,
            pkg.cashCoinAmount,
            rawIdempotencyKey,
            nowIso,
            nowIso,
          );

        let snapResult: { token: string; redirectUrl: string };
        try {
          snapResult = await deps.midtransClient.createSnapTransaction({
            orderId,
            grossAmountIdr: pkg.idrAmount,
            packageId: pkg.id,
            packageName: pkg.name,
            customerUsername: auth.username,
            customerEmail: auth.email,
          });
        } catch (err) {
          const failedAt = new Date().toISOString();
          deps.platformDb
            .prepare(
              `UPDATE payment_orders
               SET status = 'failed', updated_at = ?
               WHERE order_id = ?`,
            )
            .run(failedAt, orderId);

          if (err instanceof MidtransApiError) {
            next(new AppError(err.status, err.code, err.message));
            return;
          }
          next(
            new AppError(
              502,
              'PAYMENT_PROVIDER_ERROR',
              'Unable to initialize payment checkout. Please try again.',
            ),
          );
          return;
        }

        const updatedAt = new Date().toISOString();
        deps.platformDb
          .prepare(
            `UPDATE payment_orders
             SET snap_token = ?, redirect_url = ?, updated_at = ?
             WHERE order_id = ?`,
          )
          .run(snapResult.token, snapResult.redirectUrl, updatedAt, orderId);

        recordAuditLog(deps.platformDb, {
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole ?? 'player',
          action: 'PAYMENT_CHECKOUT_CREATED',
          targetType: 'PAYMENT',
          targetId: orderId,
          reason: `Created Midtrans Snap checkout for ${pkg.id} (${pkg.idrAmount} IDR -> ${pkg.cashCoinAmount} CC)`,
          metadata: {
            orderId,
            packageId: pkg.id,
            idrAmount: pkg.idrAmount,
            cashCoinAmount: pkg.cashCoinAmount,
            isProduction: deps.midtransClient.isProduction,
          },
        });

        const responsePayload: MidtransCheckoutResponse = {
          orderId,
          snapToken: snapResult.token,
          redirectUrl: snapResult.redirectUrl,
          packageId: pkg.id,
          idrAmount: pkg.idrAmount,
          cashCoinAmount: pkg.cashCoinAmount,
          status: 'pending',
        };
        sendSuccess(res, responsePayload, 201);
      } catch (err) {
        next(err);
      }
    },
  );

  /**
   * Public Midtrans HTTP notification webhook (CSRF-exempt in app.ts/csrfProtection.ts).
   * Strictly verifies SHA-512 signature_key via timingSafeEqual and gross_amount parity.
   */
  router.post('/webhook', deps.webhookRateLimiter, async (req, res, next) => {
    try {
      const secret = deps.env.MIDTRANS_SIGNATURE_SECRET_KEY.trim();
      if (!secret) {
        next(
          new AppError(
            503,
            'PAYMENT_GATEWAY_UNAVAILABLE',
            'Payment webhook verification is not configured.',
          ),
        );
        return;
      }

      const body = (req.body ?? {}) as Record<string, unknown>;
      const orderId = typeof body['order_id'] === 'string' ? body['order_id'].trim() : '';
      const statusCode =
        body['status_code'] !== undefined && body['status_code'] !== null
          ? String(body['status_code']).trim()
          : '';
      const grossAmount =
        body['gross_amount'] !== undefined && body['gross_amount'] !== null
          ? String(body['gross_amount']).trim()
          : '';
      const signatureKey =
        typeof body['signature_key'] === 'string' ? body['signature_key'].trim() : '';
      const transactionStatus =
        typeof body['transaction_status'] === 'string'
          ? body['transaction_status'].trim().toLowerCase()
          : '';
      const fraudStatus =
        typeof body['fraud_status'] === 'string'
          ? body['fraud_status'].trim().toLowerCase()
          : undefined;
      const paymentType =
        typeof body['payment_type'] === 'string' ? body['payment_type'].trim() : undefined;
      const transactionId =
        typeof body['transaction_id'] === 'string' ? body['transaction_id'].trim() : undefined;

      const signatureOk = verifyMidtransSignature({
        orderId,
        statusCode,
        grossAmount,
        signatureKey,
        secret,
      });

      if (!signatureOk) {
        recordAuditLog(deps.platformDb, {
          actorAccountId: 'system_midtrans',
          actorUsername: 'midtrans_webhook',
          actorRole: 'system',
          action: 'PAYMENT_WEBHOOK_REJECTED',
          targetType: 'PAYMENT',
          targetId: orderId || 'unknown',
          reason: 'Rejected Midtrans webhook due to invalid signature_key',
          metadata: {
            orderId: orderId || null,
            statusCode: statusCode || null,
            transactionStatus: transactionStatus || null,
          },
        });
        next(new AppError(403, 'INVALID_PAYMENT_SIGNATURE', 'Invalid payment webhook signature.'));
        return;
      }

      const order = deps.platformDb
        .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
        .get(orderId) as PaymentOrderRow | undefined;

      if (!order) {
        recordAuditLog(deps.platformDb, {
          actorAccountId: 'system_midtrans',
          actorUsername: 'midtrans_webhook',
          actorRole: 'system',
          action: 'PAYMENT_WEBHOOK_REJECTED',
          targetType: 'PAYMENT',
          targetId: orderId,
          reason: 'Rejected Midtrans webhook for unknown order_id',
          metadata: { orderId, transactionStatus },
        });
        next(new AppError(404, 'PAYMENT_ORDER_NOT_FOUND', 'Payment order not found.'));
        return;
      }

      if (!isMatchingIdrGrossAmount(grossAmount, order.idr_amount)) {
        recordAuditLog(deps.platformDb, {
          actorAccountId: 'system_midtrans',
          actorUsername: 'midtrans_webhook',
          actorRole: 'system',
          action: 'PAYMENT_WEBHOOK_REJECTED',
          targetType: 'PAYMENT',
          targetId: order.order_id,
          reason: 'Rejected Midtrans webhook due to gross_amount mismatch',
          metadata: {
            orderId: order.order_id,
            expectedIdrAmount: order.idr_amount,
            receivedGrossAmount: grossAmount,
          },
        });
        next(new AppError(400, 'PAYMENT_AMOUNT_MISMATCH', 'Payment amount does not match order.'));
        return;
      }

      recordAuditLog(deps.platformDb, {
        actorAccountId: 'system_midtrans',
        actorUsername: 'midtrans_webhook',
        actorRole: 'system',
        action: 'PAYMENT_WEBHOOK_VERIFIED',
        targetType: 'PAYMENT',
        targetId: order.order_id,
        reason: `Verified Midtrans webhook (${transactionStatus}${fraudStatus ? `/${fraudStatus}` : ''})`,
        metadata: {
          orderId: order.order_id,
          transactionStatus,
          fraudStatus: fraudStatus ?? null,
          paymentType: paymentType ?? null,
          providerTransactionId: transactionId ?? null,
        },
      });

      const result = await applyMidtransStatusTransition(deps, order.order_id, {
        transactionStatus,
        fraudStatus,
        paymentType,
        transactionId,
        rawPayload: body,
        source: 'webhook',
        actorAccountId: 'system_midtrans',
        actorUsername: 'midtrans_webhook',
        actorRole: 'system',
      });

      sendSuccess(res, {
        orderId: result.order.orderId,
        status: result.order.status,
        credited: result.creditedNow,
      });
    } catch (err) {
      next(err);
    }
  });

  /**
   * Authenticated user's top-up order history (bounded LIMIT, indexed by user_id + created_at DESC).
   */
  router.get('/orders', requireAuth, (req, res) => {
    const auth = req.auth!;
    const rawLimit = Number(req.query['limit'] ?? 25);
    const limit = Number.isFinite(rawLimit) ? Math.min(100, Math.max(1, Math.trunc(rawLimit))) : 25;

    const rows = deps.platformDb
      .prepare(
        `SELECT * FROM payment_orders
         WHERE user_id = ?
         ORDER BY created_at DESC, order_id DESC
         LIMIT ?`,
      )
      .all(auth.accountId, limit) as unknown as PaymentOrderRow[];

    sendSuccess(res, rows.map(mapPaymentOrderRow));
  });

  /**
   * Reconcile a stuck pending/challenge order against Midtrans Core API GET /v2/{order_id}/status.
   */
  router.post(
    '/orders/:orderId/reconcile',
    requireAuth,
    deps.commerceRateLimiter,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const orderId = String(req.params['orderId'] ?? '').trim();
        if (!orderId) {
          next(new AppError(400, 'INVALID_ORDER_ID', 'Order ID is required.'));
          return;
        }

        const order = deps.platformDb
          .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
          .get(orderId) as PaymentOrderRow | undefined;

        if (!order) {
          next(new AppError(404, 'PAYMENT_ORDER_NOT_FOUND', 'Payment order not found.'));
          return;
        }

        if (order.user_id !== auth.accountId && !isOrderPrivilegedStaff(auth.staffRole)) {
          next(new AppError(403, 'FORBIDDEN', 'You do not have permission to inspect this order.'));
          return;
        }

        if (order.status === 'credited') {
          sendSuccess(res, mapPaymentOrderRow(order));
          return;
        }

        if (!deps.midtransClient.isConfigured()) {
          next(
            new AppError(
              503,
              'PAYMENT_GATEWAY_UNAVAILABLE',
              'Top-up payment gateway is not currently enabled.',
            ),
          );
          return;
        }

        let coreStatus;
        try {
          coreStatus = await deps.midtransClient.getTransactionStatus(order.order_id);
        } catch (err) {
          if (err instanceof MidtransApiError) {
            next(new AppError(err.status, err.code, err.message));
            return;
          }
          next(
            new AppError(
              502,
              'PAYMENT_PROVIDER_ERROR',
              'Could not check payment status right now. Please try again.',
            ),
          );
          return;
        }

        if (
          coreStatus.grossAmount &&
          !isMatchingIdrGrossAmount(coreStatus.grossAmount, order.idr_amount)
        ) {
          next(
            new AppError(
              400,
              'PAYMENT_AMOUNT_MISMATCH',
              'Provider transaction amount does not match order.',
            ),
          );
          return;
        }

        const result = await applyMidtransStatusTransition(deps, order.order_id, {
          transactionStatus: coreStatus.transactionStatus,
          fraudStatus: coreStatus.fraudStatus,
          paymentType: coreStatus.paymentType,
          transactionId: coreStatus.transactionId,
          rawPayload: coreStatus.raw,
          source: 'reconcile',
          actorAccountId: auth.accountId,
          actorUsername: auth.username,
          actorRole: auth.staffRole ?? 'player',
        });

        sendSuccess(res, result.order);
      } catch (err) {
        next(err);
      }
    },
  );

  /**
   * Cancel/expire an open pending order via Midtrans Core API POST /v2/{order_id}/expire.
   */
  router.post(
    '/orders/:orderId/expire',
    requireAuth,
    deps.commerceRateLimiter,
    async (req, res, next) => {
      try {
        const auth = req.auth!;
        const orderId = String(req.params['orderId'] ?? '').trim();
        if (!orderId) {
          next(new AppError(400, 'INVALID_ORDER_ID', 'Order ID is required.'));
          return;
        }

        const order = deps.platformDb
          .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
          .get(orderId) as PaymentOrderRow | undefined;

        if (!order) {
          next(new AppError(404, 'PAYMENT_ORDER_NOT_FOUND', 'Payment order not found.'));
          return;
        }

        if (order.user_id !== auth.accountId && !isOrderPrivilegedStaff(auth.staffRole)) {
          next(new AppError(403, 'FORBIDDEN', 'You do not have permission to cancel this order.'));
          return;
        }

        if (order.status !== 'pending') {
          next(
            new AppError(
              409,
              'ORDER_NOT_PENDING',
              'Only pending payment orders can be cancelled.',
            ),
          );
          return;
        }

        if (!deps.midtransClient.isConfigured()) {
          next(
            new AppError(
              503,
              'PAYMENT_GATEWAY_UNAVAILABLE',
              'Top-up payment gateway is not currently enabled.',
            ),
          );
          return;
        }

        let expiredStatus;
        try {
          expiredStatus = await deps.midtransClient.expireTransaction(order.order_id);
        } catch (err) {
          if (err instanceof MidtransApiError) {
            next(new AppError(err.status, err.code, err.message));
            return;
          }
          next(
            new AppError(
              502,
              'PAYMENT_PROVIDER_ERROR',
              'Could not expire payment order right now. Please try again.',
            ),
          );
          return;
        }

        const nowIso = new Date().toISOString();
        deps.platformDb
          .prepare(
            `UPDATE payment_orders
             SET status = 'expired',
                 raw_status_json = ?,
                 updated_at = ?
             WHERE order_id = ? AND status = 'pending'`,
          )
          .run(JSON.stringify(expiredStatus.raw), nowIso, order.order_id);

        const updatedRow = deps.platformDb
          .prepare('SELECT * FROM payment_orders WHERE order_id = ?')
          .get(order.order_id) as unknown as PaymentOrderRow;

        sendSuccess(res, mapPaymentOrderRow(updatedRow));
      } catch (err) {
        next(err);
      }
    },
  );

  return router;
}
