import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import type { AuditVerifyResult, StaffRole } from '@reforged-faith/shared-contracts';
import { sha256Hex } from '../database/passwordHashing.js';

export const AUDIT_GENESIS_HASH = 'GENESIS';

export interface AuditLogInput {
  actorAccountId: string;
  actorUsername: string;
  actorRole: StaffRole;
  action: string;
  targetType: 'ACCOUNT' | 'CHARACTER' | 'STORE' | 'SERVER' | 'TICKET';
  targetId: string;
  reason: string;
  metadata?: Record<string, unknown>;
}

export function computeAuditEntryHash(params: {
  prevHash: string;
  id: string;
  actorAccountId: string;
  action: string;
  targetType: string;
  targetId: string;
  reason: string;
  metadataJson: string;
  now: string;
}): string {
  const { prevHash, id, actorAccountId, action, targetType, targetId, reason, metadataJson, now } =
    params;
  return sha256Hex(
    `${prevHash}|${id}|${actorAccountId}|${action}|${targetType}|${targetId}|${reason}|${metadataJson}|${now}`,
  );
}

export function recordAuditLog(platformDb: DatabaseSync, input: AuditLogInput): string {
  const id = `aud_${crypto.randomUUID()}`;
  const now = new Date().toISOString();
  const metadataJson = JSON.stringify(input.metadata ?? {});

  const prevRow = platformDb
    .prepare('SELECT entry_hash FROM audit_logs ORDER BY rowid DESC LIMIT 1')
    .get() as { entry_hash: string | null } | undefined;

  const prevHash = prevRow?.entry_hash ?? AUDIT_GENESIS_HASH;
  const entryHash = computeAuditEntryHash({
    prevHash,
    id,
    actorAccountId: input.actorAccountId,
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
        prev_hash, entry_hash
      ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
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
    );
  return id;
}

export function verifyAuditLogChain(platformDb: DatabaseSync): AuditVerifyResult {
  const rows = platformDb
    .prepare(
      `SELECT id, actor_account_id, action, target_type, target_id,
              reason, metadata_json, created_at, prev_hash, entry_hash
       FROM audit_logs
       ORDER BY rowid ASC`,
    )
    .all() as Array<{
    id: string;
    actor_account_id: string;
    action: string;
    target_type: string;
    target_id: string;
    reason: string;
    metadata_json: string;
    created_at: string;
    prev_hash: string | null;
    entry_hash: string | null;
  }>;

  let expectedPrevHash = AUDIT_GENESIS_HASH;
  let headHash: string | null = null;
  let checkedCount = 0;

  for (const row of rows) {
    checkedCount += 1;
    const expectedEntryHash = computeAuditEntryHash({
      prevHash: expectedPrevHash,
      id: row.id,
      actorAccountId: row.actor_account_id,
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

  return {
    valid: true,
    checkedCount,
    headHash,
    brokenAtId: null,
  };
}
