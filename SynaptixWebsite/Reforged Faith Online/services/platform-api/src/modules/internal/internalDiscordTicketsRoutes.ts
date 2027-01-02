import crypto from 'node:crypto';
import type { DatabaseSync } from 'node:sqlite';
import { Router } from 'express';
import { z } from 'zod';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import { sendError, sendSuccess } from '../../middlewares/responseEnvelope.js';

export interface InternalDiscordTicketsRouterDeps {
  platformDb: DatabaseSync;
  env: Pick<PlatformEnvironment, 'DISCORD_BRIDGE_TOKEN'>;
}

const DiscordTicketEventSchema = z
  .object({
    event: z.enum(['ticket_closed', 'message_created']),
    ticket_id: z.string().trim().min(1).max(128).optional(),
    discord_channel_id: z.string().trim().min(1).max(128).optional(),
    closed_by: z.string().trim().min(1).max(128).optional(),
    resolution: z.string().trim().max(4000).optional(),
    transcript_messages: z.number().int().nonnegative().optional(),
    message: z
      .object({
        id: z.string().trim().min(1).max(128).optional(),
        author: z.string().trim().min(1).max(128),
        content: z.string().trim().min(1).max(4000),
      })
      .optional(),
  })
  .refine((data) => Boolean(data.ticket_id || data.discord_channel_id), {
    message: 'Either ticket_id or discord_channel_id is required.',
  });

function timingSafeBearerMatch(authHeader: string | undefined, expectedToken: string): boolean {
  // Accept RFC 6750 case-insensitive scheme ("Bearer " / "bearer ") while outbound client
  // always sends exact "Bearer " for compatibility with AuthServer discord-bot/bot.mjs:856.
  if (!authHeader || !authHeader.toLowerCase().startsWith('bearer ')) {
    return false;
  }
  const provided = authHeader.slice(7).trim();
  if (!provided) return false;

  const expectedBuf = Buffer.from(expectedToken, 'utf8');
  const providedBuf = Buffer.from(provided, 'utf8');
  if (expectedBuf.length !== providedBuf.length) {
    return false;
  }
  return crypto.timingSafeEqual(expectedBuf, providedBuf);
}

export function createInternalDiscordTicketsRouter(
  deps: InternalDiscordTicketsRouterDeps,
): Router {
  const router = Router();

  router.post('/discord-tickets/events', (req, res) => {
    const expectedToken = deps.env.DISCORD_BRIDGE_TOKEN.trim();
    if (!expectedToken) {
      sendError(
        res,
        503,
        'DISCORD_BRIDGE_UNCONFIGURED',
        'Discord ticket bridge token is not configured.',
      );
      return;
    }

    if (!timingSafeBearerMatch(req.header('authorization'), expectedToken)) {
      sendError(res, 401, 'UNAUTHORIZED', 'Invalid Discord bridge bearer token.');
      return;
    }

    const parsed = DiscordTicketEventSchema.safeParse(req.body);
    if (!parsed.success) {
      sendError(
        res,
        400,
        'VALIDATION_ERROR',
        parsed.error.issues[0]?.message ?? 'Invalid Discord ticket event payload.',
      );
      return;
    }

    const payload = parsed.data;
    const ticket = (
      payload.ticket_id
        ? deps.platformDb
            .prepare('SELECT id, status FROM support_tickets WHERE id = ?')
            .get(payload.ticket_id)
        : deps.platformDb
            .prepare('SELECT id, status FROM support_tickets WHERE discord_channel_id = ?')
            .get(payload.discord_channel_id!)
    ) as { id: string; status: string } | undefined;

    if (!ticket) {
      sendError(res, 404, 'TICKET_NOT_FOUND', 'Matching support ticket not found.');
      return;
    }

    const now = new Date().toISOString();

    if (payload.event === 'ticket_closed') {
      const nextStatus =
        payload.resolution && payload.resolution.length > 0 ? 'RESOLVED' : 'CLOSED';

      deps.platformDb
        .prepare('UPDATE support_tickets SET status = ?, updated_at = ? WHERE id = ?')
        .run(nextStatus, now, ticket.id);

      if (payload.resolution && payload.resolution.length > 0) {
        const resolutionMsgId = `discord-close-${ticket.id}`;
        deps.platformDb
          .prepare(
            `INSERT OR IGNORE INTO support_messages
               (id, ticket_id, sender_account_id, sender_username, sender_role, body, created_at, discord_message_id, source)
             VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
          )
          .run(
            crypto.randomUUID(),
            ticket.id,
            'discord_staff',
            payload.closed_by ?? 'Discord Staff',
            'customer_support',
            payload.resolution,
            now,
            resolutionMsgId,
            'discord_staff',
          );
      }

      sendSuccess(res, {
        ok: true,
        ticketId: ticket.id,
        status: nextStatus,
        transcriptMessages: payload.transcript_messages ?? null,
      });
      return;
    }

    if (payload.event === 'message_created') {
      if (payload.message) {
        const discordMsgId = payload.message.id ?? `discord-msg-${crypto.randomUUID()}`;
        deps.platformDb
          .prepare(
            `INSERT OR IGNORE INTO support_messages
               (id, ticket_id, sender_account_id, sender_username, sender_role, body, created_at, discord_message_id, source)
             VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
          )
          .run(
            crypto.randomUUID(),
            ticket.id,
            'discord_staff',
            payload.message.author,
            'customer_support',
            payload.message.content,
            now,
            discordMsgId,
            'discord_staff',
          );

        deps.platformDb
          .prepare('UPDATE support_tickets SET updated_at = ? WHERE id = ?')
          .run(now, ticket.id);
      }

      sendSuccess(res, {
        ok: true,
        ticketId: ticket.id,
        status: ticket.status,
      });
    }
  });

  return router;
}
