import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import type { SupportTicket } from '@reforged-faith/shared-contracts';
import type {
  DiscordBridgeMessage,
  DiscordTicketBridgeClient,
} from '../../game-integration/discordTicketBridgeClient.js';

export interface SupportTicketRow {
  id: string;
  account_id: string;
  username: string;
  character_name: string | null;
  category: SupportTicket['category'];
  subject: string;
  description: string;
  status: SupportTicket['status'];
  priority: SupportTicket['priority'];
  assigned_staff_name: string | null;
  discord_channel_id: string | null;
  discord_channel_name: string | null;
  linked_discord_user_id: string | null;
  created_at: string;
  updated_at: string;
}

export interface SupportMessageRow {
  id: string;
  ticket_id: string;
  sender_account_id: string;
  sender_username: string;
  sender_role: string | null;
  body: string;
  discord_message_id: string | null;
  source: string;
  created_at: string;
}

export function mapSupportTicketRow(row: SupportTicketRow): SupportTicket {
  return {
    id: row.id,
    accountId: row.account_id,
    username: row.username,
    characterName: row.character_name ?? null,
    category: row.category,
    subject: row.subject,
    description: row.description,
    status: row.status,
    priority: row.priority,
    assignedStaffName: row.assigned_staff_name,
    discordChannelId: row.discord_channel_id ?? null,
    discordChannelName: row.discord_channel_name ?? null,
    linkedDiscordUserId: row.linked_discord_user_id ?? null,
    createdAt: row.created_at,
    updatedAt: row.updated_at,
  };
}

/**
 * Generates an O(1) non-sequential CSPRNG ticket ID (~63 bits of entropy)
 * with strictly numeric suffix (`TKT-<19 digits>`) so Discord channel names
 * stay clean (`web-ticket-tkt-...`) without full table/index scans.
 */
export function generateNextTicketId(platformDb?: DatabaseSync): string {
  const checkStmt = platformDb
    ? platformDb.prepare('SELECT 1 FROM support_tickets WHERE id = ?')
    : null;

  for (let attempt = 0; attempt < 5; attempt += 1) {
    let digits = String(crypto.randomInt(1, 10));
    for (let i = 1; i < 19; i += 1) {
      digits += String(crypto.randomInt(0, 10));
    }
    const candidate = `TKT-${digits}`;
    if (!checkStmt || !checkStmt.get(candidate)) {
      return candidate;
    }
  }

  // Fallback with 20 CSPRNG digits if 5 consecutive 1-in-10^19 collisions ever occur
  let fallbackDigits = String(crypto.randomInt(1, 10));
  for (let i = 1; i < 20; i += 1) {
    fallbackDigits += String(crypto.randomInt(0, 10));
  }
  return `TKT-${fallbackDigits}`;
}

function extractDiscordMessageBody(msg: DiscordBridgeMessage): string {
  const content = (msg.content ?? '').trim();
  if (content) {
    return content;
  }
  if (Array.isArray(msg.embeds) && msg.embeds.length > 0) {
    const parts: string[] = [];
    for (const embed of msg.embeds) {
      const title = (embed.title ?? '').trim();
      const desc = (embed.description ?? '').trim();
      if (title && desc) {
        parts.push(`${title}\n${desc}`);
      } else if (desc) {
        parts.push(desc);
      } else if (title) {
        parts.push(title);
      }
    }
    return parts.join('\n\n').trim();
  }
  return '';
}

function isBotTicketBootstrapOrEcho(
  msg: DiscordBridgeMessage,
  ticket: SupportTicketRow,
  body: string,
): boolean {
  if (!msg.is_bot) {
    return false;
  }
  // Skip bot-generated opening card / web-reply relay embeds that mirror our own DB messages
  const normalizedBody = body.toLowerCase();
  if (normalizedBody.includes(ticket.id.toLowerCase())) {
    return true;
  }
  if (
    ticket.subject &&
    normalizedBody.includes(ticket.subject.trim().toLowerCase()) &&
    normalizedBody.includes(ticket.description.trim().slice(0, 40).toLowerCase())
  ) {
    return true;
  }
  // Bot messages without plain content (pure embed notifications/control panels) are system chrome
  if (!(msg.content ?? '').trim()) {
    return true;
  }
  return false;
}

export const SYNC_DEBOUNCE_MS = 20_000;
const MAX_DEBOUNCE_ENTRIES_PER_DB = 2_000;

interface SyncTicketPatch {
  status: SupportTicket['status'];
  assigned_staff_name: string | null;
  updated_at: string;
}

interface SyncDebounceEntry {
  inFlight: Promise<{ result: DiscordTicketSyncResult; patch: SyncTicketPatch | null }> | null;
  lastSyncedAtMs: number;
  lastDiscordSynced: boolean;
  lastDiscordOpen: boolean | null;
}

interface DbDebounceState {
  epoch: number;
  entries: Map<string, SyncDebounceEntry>;
}

let debounceCacheEpoch = 0;
const debounceStateByDb = new WeakMap<DatabaseSync, DbDebounceState>();

function getDbDebounceEntries(platformDb: DatabaseSync): Map<string, SyncDebounceEntry> {
  let state = debounceStateByDb.get(platformDb);
  if (!state || state.epoch !== debounceCacheEpoch) {
    state = { epoch: debounceCacheEpoch, entries: new Map() };
    debounceStateByDb.set(platformDb, state);
  }
  return state.entries;
}

function sweepDbDebounceEntries(entries: Map<string, SyncDebounceEntry>, nowMs: number): void {
  if (entries.size < MAX_DEBOUNCE_ENTRIES_PER_DB) return;
  for (const [key, entry] of entries) {
    if (!entry.inFlight && nowMs - entry.lastSyncedAtMs >= SYNC_DEBOUNCE_MS) {
      entries.delete(key);
    }
  }
  while (entries.size >= MAX_DEBOUNCE_ENTRIES_PER_DB) {
    const oldestKey = entries.keys().next().value;
    if (oldestKey === undefined) break;
    entries.delete(oldestKey);
  }
}

export function resetTicketSyncDebounceCache(): void {
  debounceCacheEpoch += 1;
}

export function invalidateTicketSyncDebounce(platformDb: DatabaseSync, ticketId: string): void {
  const entries = getDbDebounceEntries(platformDb);
  const existing = entries.get(ticketId);
  if (!existing) return;
  if (existing.inFlight) {
    existing.lastSyncedAtMs = 0;
  } else {
    entries.delete(ticketId);
  }
}

export interface DiscordTicketSyncResult {
  discordSynced: boolean;
  discordOpen: boolean | null;
  importedCount: number;
  statusUpdated: boolean;
}

export interface SyncTicketOptions {
  force?: boolean;
}

/**
 * Fetches live messages & open/closed status from the Discord Bot Ticket Bridge
 * and idempotently merges any new Discord replies into `support_messages`.
 * Applies a 20-second single-flight per-ticket debounce to prevent poll amplification.
 * Gracefully degrades when the bridge is unconfigured or temporarily unreachable.
 */
export async function syncTicketWithDiscord(
  platformDb: DatabaseSync,
  discordBridge: DiscordTicketBridgeClient | undefined,
  ticket: SupportTicketRow,
  options?: SyncTicketOptions,
): Promise<DiscordTicketSyncResult> {
  if (!discordBridge?.isConfigured || !ticket.discord_channel_id) {
    return {
      discordSynced: false,
      discordOpen: null,
      importedCount: 0,
      statusUpdated: false,
    };
  }

  const entries = getDbDebounceEntries(platformDb);
  const nowMs = Date.now();
  const force = Boolean(options?.force);
  let entry = entries.get(ticket.id);

  if (!force && entry) {
    if (entry.inFlight) {
      const outcome = await entry.inFlight;
      if (outcome.patch) {
        ticket.status = outcome.patch.status;
        ticket.assigned_staff_name = outcome.patch.assigned_staff_name;
        ticket.updated_at = outcome.patch.updated_at;
      }
      return outcome.result;
    }
    if (entry.lastSyncedAtMs > 0 && nowMs - entry.lastSyncedAtMs < SYNC_DEBOUNCE_MS) {
      return {
        discordSynced: entry.lastDiscordSynced,
        discordOpen: entry.lastDiscordOpen,
        importedCount: 0,
        statusUpdated: false,
      };
    }
  }

  if (!entry) {
    sweepDbDebounceEntries(entries, nowMs);
    entry = {
      inFlight: null,
      lastSyncedAtMs: 0,
      lastDiscordSynced: false,
      lastDiscordOpen: null,
    };
    entries.set(ticket.id, entry);
  }

  const activeEntry = entry;
  const runSync = async (): Promise<{
    result: DiscordTicketSyncResult;
    patch: SyncTicketPatch | null;
  }> => {
    let response;
    try {
      response = await discordBridge.getMessages(ticket.discord_channel_id!);
    } catch (err) {
      console.warn(
        `[DiscordBridge] Failed to sync ticket ${ticket.id} (channel ${ticket.discord_channel_id}):`,
        err instanceof Error ? err.message : String(err),
      );
      return {
        result: {
          discordSynced: false,
          discordOpen: null,
          importedCount: 0,
          statusUpdated: false,
        },
        patch: null,
      };
    }

    const existingIds = new Set(
      (
        platformDb
          .prepare(
            'SELECT discord_message_id FROM support_messages WHERE ticket_id = ? AND discord_message_id IS NOT NULL',
          )
          .all(ticket.id) as Array<{ discord_message_id: string }>
      ).map((r) => r.discord_message_id),
    );

    const insertStmt = platformDb.prepare(
      `INSERT OR IGNORE INTO support_messages (
        id, ticket_id, sender_account_id, sender_username, sender_role, body,
        discord_message_id, source, created_at
      ) VALUES (?, ?, ?, ?, ?, ?, ?, 'discord', ?)`,
    );

    let importedCount = 0;
    let latestTimestamp = ticket.updated_at;
    let latestStaffAuthor: string | null = null;

    for (const msg of response.messages ?? []) {
      if (!msg.id || existingIds.has(msg.id)) {
        continue;
      }

      const body = extractDiscordMessageBody(msg);
      if (!body) {
        continue;
      }

      if (isBotTicketBootstrapOrEcho(msg, ticket, body)) {
        continue;
      }

      const isLinkedPlayer =
        Boolean(ticket.linked_discord_user_id) &&
        msg.author_id === ticket.linked_discord_user_id;

      const senderRole = isLinkedPlayer ? null : 'discord_staff';
      const senderAccountId = isLinkedPlayer
        ? ticket.account_id
        : `discord:${msg.author_id || 'staff'}`;
      const senderUsername =
        msg.author_name?.trim() || (isLinkedPlayer ? ticket.username : 'Discord Staff');
      const createdAt =
        msg.timestamp && !Number.isNaN(Date.parse(msg.timestamp))
          ? new Date(msg.timestamp).toISOString()
          : new Date().toISOString();

      const result = insertStmt.run(
        `msg_${crypto.randomUUID()}`,
        ticket.id,
        senderAccountId,
        senderUsername,
        senderRole,
        body,
        msg.id,
        createdAt,
      );

      if (Number(result.changes ?? 0) > 0) {
        existingIds.add(msg.id);
        importedCount += 1;
        if (createdAt > latestTimestamp) {
          latestTimestamp = createdAt;
        }
        if (!isLinkedPlayer) {
          latestStaffAuthor = senderUsername;
        }
      }
    }

    let statusUpdated = false;
    let nextStatus = ticket.status;
    let nextAssignedStaff = ticket.assigned_staff_name;

    if (response.open === false && ticket.status !== 'CLOSED' && ticket.status !== 'RESOLVED') {
      nextStatus = 'CLOSED';
      statusUpdated = true;
      latestTimestamp = new Date().toISOString();
    } else if (latestStaffAuthor && ticket.status === 'OPEN') {
      nextStatus = 'IN_PROGRESS';
      nextAssignedStaff = nextAssignedStaff ?? latestStaffAuthor;
      statusUpdated = true;
    } else if (latestStaffAuthor && !nextAssignedStaff) {
      nextAssignedStaff = latestStaffAuthor;
    }

    let patch: SyncTicketPatch | null = null;
    if (statusUpdated || importedCount > 0) {
      platformDb
        .prepare(
          `UPDATE support_tickets
           SET status = ?, assigned_staff_name = ?, updated_at = ?
           WHERE id = ?`,
        )
        .run(nextStatus, nextAssignedStaff, latestTimestamp, ticket.id);
      patch = {
        status: nextStatus,
        assigned_staff_name: nextAssignedStaff,
        updated_at: latestTimestamp,
      };
      ticket.status = nextStatus;
      ticket.assigned_staff_name = nextAssignedStaff;
      ticket.updated_at = latestTimestamp;
    }

    activeEntry.lastSyncedAtMs = Date.now();
    activeEntry.lastDiscordSynced = true;
    activeEntry.lastDiscordOpen = response.open;

    return {
      result: {
        discordSynced: true,
        discordOpen: response.open,
        importedCount,
        statusUpdated,
      },
      patch,
    };
  };

  const promise = runSync().finally(() => {
    if (activeEntry.inFlight === promise) {
      activeEntry.inFlight = null;
    }
  });
  activeEntry.inFlight = promise;

  const outcome = await promise;
  return outcome.result;
}

export const syncTicketMessagesFromDiscord = syncTicketWithDiscord;
