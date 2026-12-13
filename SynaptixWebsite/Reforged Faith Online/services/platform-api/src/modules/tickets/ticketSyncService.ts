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
 * Generates human-friendly sequential ticket IDs (e.g. `TKT-1001`, `TKT-1002`)
 * so Discord channels are named cleanly (`web-ticket-tkt-1001`).
 */
export function generateNextTicketId(platformDb: DatabaseSync): string {
  const rows = platformDb
    .prepare("SELECT id FROM support_tickets WHERE id LIKE 'TKT-%'")
    .all() as Array<{ id: string }>;

  let maxNum = 1000;
  for (const row of rows) {
    const match = /^TKT-(\d+)$/i.exec(row.id);
    if (match && match[1]) {
      const parsed = Number.parseInt(match[1], 10);
      if (Number.isFinite(parsed) && parsed > maxNum) {
        maxNum = parsed;
      }
    }
  }

  return `TKT-${maxNum + 1}`;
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

export interface DiscordTicketSyncResult {
  discordSynced: boolean;
  discordOpen: boolean | null;
  importedCount: number;
  statusUpdated: boolean;
}

/**
 * Fetches live messages & open/closed status from the Discord Bot Ticket Bridge
 * and idempotently merges any new Discord replies into `support_messages`.
 * Gracefully degrades when the bridge is unconfigured or temporarily unreachable.
 */
export async function syncTicketWithDiscord(
  platformDb: DatabaseSync,
  discordBridge: DiscordTicketBridgeClient | undefined,
  ticket: SupportTicketRow,
): Promise<DiscordTicketSyncResult> {
  if (!discordBridge?.isConfigured || !ticket.discord_channel_id) {
    return {
      discordSynced: false,
      discordOpen: null,
      importedCount: 0,
      statusUpdated: false,
    };
  }

  let response;
  try {
    response = await discordBridge.getMessages(ticket.discord_channel_id);
  } catch (err) {
    console.warn(
      `[DiscordBridge] Failed to sync ticket ${ticket.id} (channel ${ticket.discord_channel_id}):`,
      err instanceof Error ? err.message : String(err),
    );
    return {
      discordSynced: false,
      discordOpen: null,
      importedCount: 0,
      statusUpdated: false,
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
    const senderUsername = msg.author_name?.trim() || (isLinkedPlayer ? ticket.username : 'Discord Staff');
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

  if (statusUpdated || importedCount > 0) {
    platformDb
      .prepare(
        `UPDATE support_tickets
         SET status = ?, assigned_staff_name = ?, updated_at = ?
         WHERE id = ?`,
      )
      .run(nextStatus, nextAssignedStaff, latestTimestamp, ticket.id);
    ticket.status = nextStatus;
    ticket.assigned_staff_name = nextAssignedStaff;
    ticket.updated_at = latestTimestamp;
  }

  return {
    discordSynced: true,
    discordOpen: response.open,
    importedCount,
    statusUpdated,
  };
}
