import type { DatabaseSync } from 'node:sqlite';
import type { StoreOrder } from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import type { IGameWorldGateway } from '../../game-integration/gameWorldGateway.js';
import type { SynaptixAuthClient } from '../../game-integration/synaptixAuthClient.js';
import { recordAuditLog } from '../auditHelper.js';

export type StoreSagaStatus =
  | 'INITIATED'
  | 'DEBITED'
  | 'DELIVERED'
  | 'REFUNDED'
  | 'RECONCILE_REQUIRED'
  | 'FAILED';

export const STORE_SAGA_LEASE_MS = 120_000;
export const STORE_SAGA_RECONCILE_INTERVAL_MS = 30_000;

const accountWalletLocks = new Map<string, Promise<void>>();

/**
 * Per-accountId FIFO async mutex serializing wallet-mutating operations
 * (store checkout, coupon redemption, and crash reconciliation).
 * Removes idle map entries immediately after the tail promise settles.
 */
export async function withAccountWalletLock<T>(
  accountId: string,
  fn: () => Promise<T>,
): Promise<T> {
  const previous = accountWalletLocks.get(accountId) ?? Promise.resolve();
  let releaseCurrent!: () => void;
  const current = new Promise<void>((resolve) => {
    releaseCurrent = resolve;
  });

  const tail = previous.then(() => current);
  accountWalletLocks.set(accountId, tail);

  await previous;
  try {
    return await fn();
  } finally {
    releaseCurrent();
    if (accountWalletLocks.get(accountId) === tail) {
      accountWalletLocks.delete(accountId);
    }
  }
}

export function getActiveAccountWalletLockCount(): number {
  return accountWalletLocks.size;
}

/**
 * Maps internal store saga states to the public StoreOrderSchema enum
 * (`PENDING | DELIVERED | FAILED | REFUNDED | REFUND_FAILED`).
 */
export function mapStoreSagaStatusToPublicStatus(status: string): StoreOrder['status'] {
  switch (status) {
    case 'INITIATED':
    case 'DEBITED':
    case 'PENDING':
      return 'PENDING';
    case 'DELIVERED':
      return 'DELIVERED';
    case 'REFUNDED':
      return 'REFUNDED';
    case 'RECONCILE_REQUIRED':
    case 'REFUND_FAILED':
      return 'REFUND_FAILED';
    case 'FAILED':
    default:
      return 'FAILED';
  }
}

/**
 * Bounded active-saga check used to avoid clobbering in-flight store debits
 * during upstream billing syncs without ever permanently freezing a wallet.
 */
export function hasActiveStoreSaga(
  platformDb: DatabaseSync,
  accountId: string,
  nowMs: number = Date.now(),
): boolean {
  const activeLeaseCutoff = new Date(nowMs - STORE_SAGA_LEASE_MS).toISOString();
  const row = platformDb
    .prepare(
      `SELECT 1 AS has_active FROM store_orders
       WHERE account_id = ?
         AND status IN ('INITIATED', 'DEBITED', 'PENDING')
         AND created_at >= ?
       LIMIT 1`,
    )
    .get(accountId, activeLeaseCutoff) as { has_active: number } | undefined;
  return Boolean(row);
}

export interface StoreSagaReconcileSummary {
  scanned: number;
  failedInitiated: number;
  refunded: number;
  reconcileRequired: number;
  skipped: number;
}

export interface StoreSagaReconciler {
  reconcileOnce(): Promise<StoreSagaReconcileSummary>;
  start(): void;
  stop(): Promise<void>;
}

export interface StoreSagaReconcilerDeps {
  platformDb: DatabaseSync;
  authClient?: SynaptixAuthClient | null;
  env: PlatformEnvironment;
  gameGateway?: IGameWorldGateway;
  staleThresholdMs?: number;
  intervalMs?: number;
}

interface StaleStoreOrderRow {
  id: string;
  account_id: string;
  character_serial: number;
  character_name: string;
  product_id: string;
  product_name: string;
  quantity: number;
  total_cash_points: number;
  status: string;
  created_at: string;
  account_serial: number | null;
  username: string | null;
  item_code: string | null;
}

function runImmediateTransaction<T>(db: DatabaseSync, work: () => T): T {
  db.exec('BEGIN IMMEDIATE');
  try {
    const result = work();
    db.exec('COMMIT');
    return result;
  } catch (err) {
    db.exec('ROLLBACK');
    throw err;
  }
}

function truncateReason(value: string, maxLen = 240): string {
  return value.length <= maxLen ? value : `${value.slice(0, maxLen - 3)}...`;
}

export function createStoreSagaReconciler(deps: StoreSagaReconcilerDeps): StoreSagaReconciler {
  const staleThresholdMs = deps.staleThresholdMs ?? STORE_SAGA_LEASE_MS;
  const intervalMs = deps.intervalMs ?? STORE_SAGA_RECONCILE_INTERVAL_MS;
  const isLiveMode =
    (deps.env.RF_GAME_DRIVER === 'mssql' || deps.env.RF_GAME_DRIVER === 'synaptix') &&
    Boolean(deps.authClient);

  let intervalHandle: ReturnType<typeof setInterval> | null = null;
  let stopped = false;
  let activeRun: Promise<StoreSagaReconcileSummary> | null = null;

  const executeReconcilePass = async (): Promise<StoreSagaReconcileSummary> => {
    const summary: StoreSagaReconcileSummary = {
      scanned: 0,
      failedInitiated: 0,
      refunded: 0,
      reconcileRequired: 0,
      skipped: 0,
    };

    if (stopped) {
      return summary;
    }

    const cutoffIso = new Date(Date.now() - staleThresholdMs).toISOString();
    const staleOrders = deps.platformDb
      .prepare(
        `SELECT o.id, o.account_id, o.character_serial, o.character_name, o.product_id,
                o.product_name, o.quantity, o.total_cash_points, o.status, o.created_at,
                u.account_serial, u.username, p.item_code
         FROM store_orders o
         LEFT JOIN platform_users u ON u.id = o.account_id
         LEFT JOIN store_products p ON p.id = o.product_id
         WHERE o.status IN ('INITIATED', 'DEBITED', 'PENDING')
           AND o.created_at <= ?
         ORDER BY o.created_at ASC`,
      )
      .all(cutoffIso) as unknown as StaleStoreOrderRow[];

    summary.scanned = staleOrders.length;

    for (const order of staleOrders) {
      if (stopped) break;

      await withAccountWalletLock(order.account_id, async () => {
        if (stopped) return;

        const current = deps.platformDb
          .prepare('SELECT status FROM store_orders WHERE id = ?')
          .get(order.id) as { status: string } | undefined;

        if (!current) {
          summary.skipped += 1;
          return;
        }

        if (current.status === 'INITIATED') {
          const nowIso = new Date().toISOString();
          const result = runImmediateTransaction(deps.platformDb, () =>
            deps.platformDb
              .prepare(
                `UPDATE store_orders
                 SET status = 'FAILED', updated_at = ?, failure_reason = 'SAGA_INTERRUPTED_BEFORE_DEBIT'
                 WHERE id = ? AND status = 'INITIATED'`,
              )
              .run(nowIso, order.id),
          );
          if (Number(result.changes) === 1) {
            summary.failedInitiated += 1;
          } else {
            summary.skipped += 1;
          }
          return;
        }

        if (current.status !== 'DEBITED' && current.status !== 'PENDING') {
          summary.skipped += 1;
          return;
        }

        const totalCost = Math.max(0, Math.trunc(Number(order.total_cash_points) || 0));

        if (totalCost === 0) {
          const nowIso = new Date().toISOString();
          const result = runImmediateTransaction(deps.platformDb, () =>
            deps.platformDb
              .prepare(
                `UPDATE store_orders
                 SET status = 'FAILED', updated_at = ?, failure_reason = 'SAGA_INTERRUPTED_ZERO_COST'
                 WHERE id = ? AND status IN ('DEBITED', 'PENDING')`,
              )
              .run(nowIso, order.id),
          );
          if (Number(result.changes) === 1) {
            summary.failedInitiated += 1;
          } else {
            summary.skipped += 1;
          }
          return;
        }

        if (isLiveMode && deps.authClient) {
          if (!deps.env.RF_ALLOW_LIVE_WRITES) {
            summary.skipped += 1;
            return;
          }

          const refundReference = `store_saga_reconcile_refund:${order.id}`;

          if (order.account_serial === null || order.account_serial === undefined) {
            const nowIso = new Date().toISOString();
            runImmediateTransaction(deps.platformDb, () => {
              const updated = deps.platformDb
                .prepare(
                  `UPDATE store_orders
                   SET status = 'RECONCILE_REQUIRED', updated_at = ?, failure_reason = 'SAGA_RECONCILE_MISSING_ACCOUNT_SERIAL'
                   WHERE id = ? AND status IN ('DEBITED', 'PENDING')`,
                )
                .run(nowIso, order.id);
              if (Number(updated.changes) === 1) {
                recordAuditLog(deps.platformDb, {
                  actorAccountId: 'system:store-saga-reconciler',
                  actorUsername: 'system',
                  actorRole: 'administrator',
                  action: 'STORE_SAGA_RECONCILE_REQUIRED',
                  targetType: 'STORE',
                  targetId: order.id,
                  reason: refundReference,
                  metadata: {
                    accountId: order.account_id,
                    previousStatus: current.status,
                    totalCashPoints: totalCost,
                    error: 'Missing account_serial for upstream refund',
                  },
                });
              }
            });
            summary.reconcileRequired += 1;
            return;
          }

          try {
            const refundResult = await deps.authClient.adjustWallet(order.account_serial, {
              tx_type: 'TOPUP',
              delta: totalCost,
              reference_id: refundReference,
              character_name: order.character_name,
              ...(order.item_code ? { item_code: order.item_code } : {}),
            });

            const nowIso = new Date().toISOString();
            runImmediateTransaction(deps.platformDb, () => {
              const updated = deps.platformDb
                .prepare(
                  `UPDATE store_orders
                   SET status = 'REFUNDED', updated_at = ?, failure_reason = 'SAGA_RECONCILED_REFUND'
                   WHERE id = ? AND status IN ('DEBITED', 'PENDING')`,
                )
                .run(nowIso, order.id);

              if (Number(updated.changes) === 1) {
                deps.platformDb
                  .prepare(
                    'UPDATE platform_users SET cash_points = ?, updated_at = ? WHERE id = ?',
                  )
                  .run(refundResult.cash_balance, nowIso, order.account_id);

                recordAuditLog(deps.platformDb, {
                  actorAccountId: 'system:store-saga-reconciler',
                  actorUsername: 'system',
                  actorRole: 'administrator',
                  action: 'STORE_SAGA_RECONCILE_REFUNDED',
                  targetType: 'STORE',
                  targetId: order.id,
                  reason: refundReference,
                  metadata: {
                    accountId: order.account_id,
                    accountSerial: order.account_serial,
                    previousStatus: current.status,
                    totalCashPoints: totalCost,
                    refundedBalance: refundResult.cash_balance,
                  },
                });
              }
            });

            summary.refunded += 1;
          } catch (err) {
            const errMsg = err instanceof Error ? err.message : String(err);
            const nowIso = new Date().toISOString();
            runImmediateTransaction(deps.platformDb, () => {
              const updated = deps.platformDb
                .prepare(
                  `UPDATE store_orders
                   SET status = 'RECONCILE_REQUIRED', updated_at = ?, failure_reason = ?
                   WHERE id = ? AND status IN ('DEBITED', 'PENDING')`,
                )
                .run(nowIso, truncateReason(`SAGA_RECONCILE_REFUND_FAILED: ${errMsg}`), order.id);

              if (Number(updated.changes) === 1) {
                recordAuditLog(deps.platformDb, {
                  actorAccountId: 'system:store-saga-reconciler',
                  actorUsername: 'system',
                  actorRole: 'administrator',
                  action: 'STORE_SAGA_RECONCILE_REQUIRED',
                  targetType: 'STORE',
                  targetId: order.id,
                  reason: refundReference,
                  metadata: {
                    accountId: order.account_id,
                    accountSerial: order.account_serial,
                    previousStatus: current.status,
                    totalCashPoints: totalCost,
                    error: errMsg,
                  },
                });
              }
            });

            console.error(
              `[platform-api] Store saga reconciler failed to refund order ${order.id} (account ${order.account_id}); marked RECONCILE_REQUIRED:`,
              errMsg,
            );
            summary.reconcileRequired += 1;
          }
          return;
        }

        // Sandbox mode: atomically refund local platform_users.cash_points and mark REFUNDED
        const nowIso = new Date().toISOString();
        const refundedLocally = runImmediateTransaction(deps.platformDb, () => {
          const updated = deps.platformDb
            .prepare(
              `UPDATE store_orders
               SET status = 'REFUNDED', updated_at = ?, failure_reason = 'SAGA_RECONCILED_REFUND'
               WHERE id = ? AND status IN ('DEBITED', 'PENDING')`,
            )
            .run(nowIso, order.id);

          if (Number(updated.changes) !== 1) {
            return false;
          }

          deps.platformDb
            .prepare(
              'UPDATE platform_users SET cash_points = cash_points + ?, updated_at = ? WHERE id = ?',
            )
            .run(totalCost, nowIso, order.account_id);

          recordAuditLog(deps.platformDb, {
            actorAccountId: 'system:store-saga-reconciler',
            actorUsername: 'system',
            actorRole: 'administrator',
            action: 'STORE_SAGA_RECONCILE_REFUNDED',
            targetType: 'STORE',
            targetId: order.id,
            reason: `store_saga_reconcile_refund:${order.id}`,
            metadata: {
              accountId: order.account_id,
              accountSerial: order.account_serial,
              previousStatus: current.status,
              totalCashPoints: totalCost,
              mode: 'sandbox',
            },
          });
          return true;
        });

        if (refundedLocally) {
          if (deps.gameGateway && order.account_serial !== null && order.account_serial !== undefined) {
            try {
              await deps.gameGateway.adjustCashPoints(order.account_serial, totalCost, {
                referenceId: `store_saga_reconcile_refund:${order.id}`,
                txType: 'TOPUP',
                characterName: order.character_name,
                itemCode: order.item_code ?? undefined,
              });
            } catch {
              // Best-effort sync for sandbox game DB
            }
          }
          summary.refunded += 1;
        } else {
          summary.skipped += 1;
        }
      });
    }

    return summary;
  };

  const reconcileOnce = (): Promise<StoreSagaReconcileSummary> => {
    if (activeRun) {
      return activeRun;
    }
    const run = executeReconcilePass().finally(() => {
      if (activeRun === run) {
        activeRun = null;
      }
    });
    activeRun = run;
    return run;
  };

  const start = (): void => {
    if (intervalHandle) return;
    stopped = false;

    void reconcileOnce().catch((err) => {
      console.error(
        '[platform-api] Store saga startup reconciliation error:',
        err instanceof Error ? err.message : String(err),
      );
    });

    intervalHandle = setInterval(() => {
      if (stopped) return;
      void reconcileOnce().catch((err) => {
        console.error(
          '[platform-api] Store saga scheduled reconciliation error:',
          err instanceof Error ? err.message : String(err),
        );
      });
    }, intervalMs);
    intervalHandle.unref();
  };

  const stop = async (): Promise<void> => {
    stopped = true;
    if (intervalHandle) {
      clearInterval(intervalHandle);
      intervalHandle = null;
    }
    if (activeRun) {
      try {
        await activeRun;
      } catch {
        // Already logged by caller
      }
    }
  };

  return {
    reconcileOnce,
    start,
    stop,
  };
}
