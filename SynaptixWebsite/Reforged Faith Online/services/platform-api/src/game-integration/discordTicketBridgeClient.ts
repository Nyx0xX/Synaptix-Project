import type { SupportTicket } from '@reforged-faith/shared-contracts';
import type { PlatformEnvironment } from '../configuration/environment.js';

export type DiscordTicketCategory = 'Bug Report' | 'Account' | 'Billing' | 'General';

export interface DiscordCreateTicketRequest {
  ticket_id: string;
  account_id: string;
  character_name?: string;
  category: DiscordTicketCategory;
  subject: string;
  message: string;
}

export interface DiscordCreateTicketResponse {
  ok: boolean;
  discord_channel_id: string;
  channel_name: string;
  linked_discord_user_id: string | null;
}

export interface DiscordReplyTicketRequest {
  author: string;
  message: string;
}

export interface DiscordReplyTicketResponse {
  ok: boolean;
  discord_message_id?: string;
}

export interface DiscordBridgeEmbed {
  title?: string | null;
  description?: string | null;
}

export interface DiscordBridgeMessage {
  id: string;
  author_id: string;
  author_name: string;
  is_bot: boolean;
  content: string;
  embeds?: DiscordBridgeEmbed[];
  timestamp: string;
}

export interface DiscordGetMessagesResponse {
  ok: boolean;
  open: boolean;
  messages: DiscordBridgeMessage[];
}

export interface DiscordCloseTicketRequest {
  closed_by: string;
}

export interface DiscordCloseTicketResponse {
  ok: boolean;
  transcript_messages?: number;
}

export class DiscordBridgeError extends Error {
  public readonly statusCode: number;

  public constructor(statusCode: number, message: string) {
    super(message);
    this.name = 'DiscordBridgeError';
    this.statusCode = statusCode;
  }
}

export function sanitizeDiscordText(text: string): string {
  return text
    .replace(/@(everyone|here)/gi, '@\u200b$1')
    .replace(/<(@[!&]?|#)(\d+)>/g, '<$1\u200b$2>');
}

export function mapTicketCategoryToDiscord(
  category: SupportTicket['category'],
): DiscordTicketCategory {
  switch (category) {
    case 'BUG_REPORT':
      return 'Bug Report';
    case 'BILLING':
      return 'Billing';
    case 'APPEAL':
      return 'Account';
    case 'TECHNICAL':
    case 'PLAYER_REPORT':
    default:
      return 'General';
  }
}

export class DiscordTicketBridgeClient {
  private readonly baseUrl: string;
  private readonly token: string;
  private readonly fetchImpl: typeof fetch;
  private readonly timeoutMs: number;

  public constructor(
    env: Pick<
      PlatformEnvironment,
      'DISCORD_BRIDGE_URL' | 'DISCORD_BRIDGE_TOKEN' | 'SYNAPTIX_AUTH_API_TOKEN'
    >,
    options?: { fetchImpl?: typeof fetch; timeoutMs?: number },
  ) {
    this.baseUrl = env.DISCORD_BRIDGE_URL.trim().replace(/\/+$/, '');
    this.token = (env.DISCORD_BRIDGE_TOKEN || env.SYNAPTIX_AUTH_API_TOKEN || '').trim();
    this.fetchImpl = options?.fetchImpl ?? fetch;
    this.timeoutMs = options?.timeoutMs ?? 8000;
  }

  public get isConfigured(): boolean {
    return Boolean(this.baseUrl && this.token);
  }

  private async requestJson<T>(
    method: 'GET' | 'POST',
    endpoint: string,
    body?: unknown,
  ): Promise<T> {
    if (!this.isConfigured) {
      throw new DiscordBridgeError(503, 'Discord Ticket Bridge is not configured.');
    }

    const url = `${this.baseUrl}${endpoint}`;
    const headers: Record<string, string> = {
      Authorization: `Bearer ${this.token}`,
      Accept: 'application/json',
    };
    if (body !== undefined) {
      headers['Content-Type'] = 'application/json';
    }

    const response = await this.fetchImpl(url, {
      method,
      headers,
      body: body !== undefined ? JSON.stringify(body) : undefined,
      signal: AbortSignal.timeout(this.timeoutMs),
    });

    const text = await response.text();
    let parsed: unknown = null;
    if (text) {
      try {
        parsed = JSON.parse(text);
      } catch {
        parsed = { raw: text };
      }
    }

    if (!response.ok) {
      const detail =
        parsed && typeof parsed === 'object' && 'error' in parsed && typeof parsed.error === 'string'
          ? parsed.error
          : parsed &&
              typeof parsed === 'object' &&
              'message' in parsed &&
              typeof parsed.message === 'string'
            ? parsed.message
            : `Discord Bridge returned HTTP ${response.status}`;
      throw new DiscordBridgeError(response.status, detail);
    }

    return parsed as T;
  }

  public createTicketChannel(
    payload: DiscordCreateTicketRequest,
  ): Promise<DiscordCreateTicketResponse> {
    return this.requestJson<DiscordCreateTicketResponse>('POST', '/internal/tickets', {
      ...payload,
      subject: sanitizeDiscordText(payload.subject),
      message: sanitizeDiscordText(payload.message),
      ...(payload.character_name !== undefined
        ? { character_name: sanitizeDiscordText(payload.character_name) }
        : {}),
    });
  }

  public sendReply(
    channelId: string,
    payload: DiscordReplyTicketRequest,
  ): Promise<DiscordReplyTicketResponse> {
    return this.requestJson<DiscordReplyTicketResponse>(
      'POST',
      `/internal/tickets/${encodeURIComponent(channelId)}/reply`,
      {
        author: sanitizeDiscordText(payload.author),
        message: sanitizeDiscordText(payload.message),
      },
    );
  }

  public getMessages(channelId: string): Promise<DiscordGetMessagesResponse> {
    return this.requestJson<DiscordGetMessagesResponse>(
      'GET',
      `/internal/tickets/${encodeURIComponent(channelId)}/messages`,
    );
  }

  public closeTicketChannel(
    channelId: string,
    payload: DiscordCloseTicketRequest,
  ): Promise<DiscordCloseTicketResponse> {
    return this.requestJson<DiscordCloseTicketResponse>(
      'POST',
      `/internal/tickets/${encodeURIComponent(channelId)}/close`,
      { closed_by: sanitizeDiscordText(payload.closed_by) },
    );
  }
}
