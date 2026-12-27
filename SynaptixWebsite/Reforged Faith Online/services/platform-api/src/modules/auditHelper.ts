import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import type { AuditVerifyResult, StaffRole } from '@reforged-faith/shared-contracts';
import { sha256Hex } from '../database/passwordHashing.js';

export const AUDIT_GENESIS_HASH = 'GENESIS';
export const AUDIT_HASH_VERSION = 2;
const AUDIT_VERIFY_BATCH_SIZE = 1000;

export interface AuditLogInput {
  actorAccountId: string;
  actorUsername: string;
  actorRole: StaffRole | 'player' | 'system';
  action: string;
  targetType: 'ACCOUNT' | 'CHARACTER' | 'STORE' | 'SERVER' | 'TICKET' | 'PAYMENT';
  targetId: string;
  reason: string;
  metadata?: Record<string, unknown>;
}

export function computeAuditEntryHash(params: {
  hashVersion?: 1 | 2;
  prevHash: string;
  id: string;
  actorAccountId: string;
  actorUsername?: string;
  actorRole?: string;
  action: string;
  targetType: string;
  targetId: string;
  reason: string;
  metadataJson: string;
  now: string;
}): string {
  const {
    hashVersion = AUDIT_HASH_VERSION,
    prevHash,
    id,
    actorAccountId,
    actorUsername = '',
    actorRole = '',
    action,
    targetType,
    targetId,
    reason,
    metadataJson,
    now,
  } = params;

  if (hashVersion === 1) {
    return sha256Hex(
      `${prevHash}|${id}|${actorAccountId}|${action}|${targetType}|${targetId}|${reason}|${metadataJson}|${now}`,
    );
  }

  return sha256Hex(
    JSON.stringify([
      prevHash,
      id,
      actorAccountId,
      actorUsername,
      actorRole,
      action,
      targetType,
      targetId,
      reason,
      metadataJson,
      now,
    ]),
  );
}

export function recordAuditLog(platformDb: DatabaseSync, input: AuditLogInput): string {
  const id = `aud_${crypto.randomUUID()}`;
  const now = new Date().toISOString();
  const metadataJson = JSON.stringify(input.metadata ?? {});

  platformDb.exec('SAVEPOINT audit_log_append');
  try {
    const prevRow = platformDb
      .prepare('SELECT entry_hash FROM audit_logs ORDER BY rowid DESC LIMIT 1')
      .get() as { entry_hash: string | null } | undefined;

    const prevHash = prevRow?.entry_hash ?? AUDIT_GENESIS_HASH;
    const entryHash = computeAuditEntryHash({
      hashVersion: AUDIT_HASH_VERSION,
      prevHash,
      id,
      actorAccountId: input.actorAccountId,
      actorUsername: input.actorUsername,
      actorRole: input.actorRole,
      action: input.action,
      targetType: input.targetType,
      targetId: input.targetId,
      reason: input.reason,
      metadataJson,
      now,
    });

    platformDb
      .prepare(
        `INSERT INTO audit_logs (
          id, actor_account_id, actor_username, actor_role, action,
          target_type, target_id, reason, metadata_json, created_at,
          prev_hash, entry_hash, hash_version
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      )
      .run(
        id,
        input.actorAccountId,
        input.actorUsername,
        input.actorRole,
        input.action,
        input.targetType,
        input.targetId,
        input.reason,
        metadataJson,
        now,
        prevHash,
        entryHash,
        AUDIT_HASH_VERSION,
      );

    platformDb.exec('RELEASE SAVEPOINT audit_log_append');
    return id;
  } catch (err) {
    try {
      platformDb.exec('ROLLBACK TO SAVEPOINT audit_log_append');
      platformDb.exec('RELEASE SAVEPOINT audit_log_append');
    } catch {
      // Ignore savepoint rollback cleanup errors if connection already aborted
    }
    throw err;
  }
}

export function verifyAuditLogChain(platformDb: DatabaseSync): AuditVerifyResult {
  const batchStmt = platformDb.prepare(
    `SELECT rowid, id, actor_account_id, actor_username, actor_role, action,
            target_type, target_id, reason, metadata_json, created_at,
            prev_hash, entry_hash, COALESCE(hash_version, 1) AS hash_version
     FROM audit_logs
     WHERE rowid > ?
     ORDER BY rowid ASC
     LIMIT ?`,
  );

  let lastRowId = 0;
  let expectedPrevHash = AUDIT_GENESIS_HASH;
  let headHash: string | null = null;
  let checkedCount = 0;

  while (true) {
    const rows = batchStmt.all(lastRowId, AUDIT_VERIFY_BATCH_SIZE) as Array<{
      rowid: number;
      id: string;
      actor_account_id: string;
      actor_username: string;
      actor_role: string;
      action: string;
      target_type: string;
      target_id: string;
      reason: string;
      metadata_json: string;
      created_at: string;
      prev_hash: string | null;
      entry_hash: string | null;
      hash_version: number;
    }>;

    if (rows.length === 0) {
      break;
    }

    for (const row of rows) {
      checkedCount += 1;
      lastRowId = Number(row.rowid);
      const version: 1 | 2 = Number(row.hash_version) === 2 ? 2 : 1;
      const expectedEntryHash = computeAuditEntryHash({
        hashVersion: version,
        prevHash: expectedPrevHash,
        id: row.id,
        actorAccountId: row.actor_account_id,
        actorUsername: row.actor_username,
        actorRole: row.actor_role,
        action: row.action,
        targetType: row.target_type,
        targetId: row.target_id,
        reason: row.reason,
        metadataJson: row.metadata_json,
        now: row.created_at,
      });

      if (row.prev_hash !== expectedPrevHash || row.entry_hash !== expectedEntryHash) {
        return {
          valid: false,
          checkedCount,
          headHash,
          brokenAtId: row.id,
        };
      }

      expectedPrevHash = row.entry_hash;
      headHash = row.entry_hash;
    }

    if (rows.length < AUDIT_VERIFY_BATCH_SIZE) {
      break;
    }
  }

  return {
    valid: true,
    checkedCount,
    headHash,
    brokenAtId: null,
  };
}
