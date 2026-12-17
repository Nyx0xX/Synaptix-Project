import assert from 'node:assert/strict';
import http from 'node:http';
import type { AddressInfo } from 'node:net';
import test from 'node:test';
import type { SupportTicket } from '@reforged-faith/shared-contracts';
import { createPlatformApp } from '../app.js';

const TEST_JWT_SECRET = 'test-only-jwt-secret-0123456789-abcdefghijklmnop';
const TEST_STAFF_PASSWORD = 'StaffEther#2026';
const TEST_PLAYER_PASSWORD = 'EtherFaith#2026';

interface JsonEnvelope<T> {
  success: boolean;
  data: T;
  error?: { code: string; message: string };
}

async function startMockDiscordBridge(expectedToken: string) {
  const calls: Array<{ method: string; url: string; auth: string; body: unknown }> = [];
  let channelOpen = true;
  let msgSeq = 100;
  const discordMessages: Array<{
    id: string;
    author_id: string;
    author_name: string;
    is_bot: boolean;
    content: string;
    embeds?: Array<{ title?: string; description?: string }>;
    timestamp: string;
  }> = [];

  const server = http.createServer(async (req, res) => {
    const auth = req.headers.authorization ?? '';
    if (auth !== `Bearer ${expectedToken}`) {
      res.writeHead(401, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: false, error: 'Unauthorized' }));
      return;
    }

    let bodyText = '';
    for await (const chunk of req) {
      bodyText += chunk.toString('utf8');
    }
    const body = bodyText ? JSON.parse(bodyText) : undefined;
    const url = req.url ?? '';
    calls.push({ method: req.method ?? 'GET', url, auth, body });

    if (req.method === 'POST' && url === '/internal/tickets') {
      const ticketId = String((body as { ticket_id?: string })?.ticket_id ?? 'TKT-1001');
      const subject = String((body as { subject?: string })?.subject ?? '');
      // Simulate bot posting an opening embed card that should NOT duplicate the player's description
      discordMessages.push({
        id: `dmsg_open_${++msgSeq}`,
        author_id: 'bot_001',
        author_name: 'Synaptix Bot',
        is_bot: true,
        content: '',
        embeds: [{ title: `Ticket ${ticketId}`, description: subject }],
        timestamp: new Date().toISOString(),
      });
      res.writeHead(201, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          ok: true,
          discord_channel_id: '157600000000000001',
          channel_name: `web-ticket-${ticketId.toLowerCase()}`,
          linked_discord_user_id: '9988776655',
        }),
      );
      return;
    }

    const replyMatch = /^\/internal\/tickets\/([^/]+)\/reply$/.exec(url);
    if (req.method === 'POST' && replyMatch) {
      const discordMsgId = `dmsg_web_${++msgSeq}`;
      const replyBody = body as { author?: string; message?: string };
      // Simulate bot echoing the web reply into Discord with the returned discord_message_id
      discordMessages.push({
        id: discordMsgId,
        author_id: 'bot_001',
        author_name: 'Synaptix Bot',
        is_bot: true,
        content: `**${replyBody?.author ?? 'web'}**: ${replyBody?.message ?? ''}`,
        timestamp: new Date().toISOString(),
      });
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: true, discord_message_id: discordMsgId }));
      return;
    }

    const msgsMatch = /^\/internal\/tickets\/([^/]+)\/messages$/.exec(url);
    if (req.method === 'GET' && msgsMatch) {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(
        JSON.stringify({
          ok: true,
          open: channelOpen,
          messages: discordMessages,
        }),
      );
      return;
    }

    const closeMatch = /^\/internal\/tickets\/([^/]+)\/close$/.exec(url);
    if (req.method === 'POST' && closeMatch) {
      channelOpen = false;
      res.writeHead(200, { 'Content-Type': 'application/json' });
      res.end(JSON.stringify({ ok: true, transcript_messages: discordMessages.length }));
      return;
    }

    res.writeHead(404, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ ok: false, error: 'Not Found' }));
  });

  await new Promise<void>((resolve) => server.listen(0, '127.0.0.1', resolve));
  const { port } = server.address() as AddressInfo;

  return {
    baseUrl: `http://127.0.0.1:${port}`,
    calls,
    pushStaffDiscordMessage(authorName: string, content: string) {
      discordMessages.push({
        id: `dmsg_gm_${++msgSeq}`,
        author_id: 'gm_42',
        author_name: authorName,
        is_bot: false,
        content,
        timestamp: new Date().toISOString(),
      });
    },
    setOpen(open: boolean) {
      channelOpen = open;
    },
    close: () => new Promise<void>((resolve) => server.close(() => resolve())),
  };
}

test('Web <-> Discord Ticket Bridge end-to-end: create, reply, live sync dedup, and close', async () => {
  const token = 'bridge-test-secret-token';
  const bridge = await startMockDiscordBridge(token);
  const ctx = createPlatformApp({
    NODE_ENV: 'test',
    RF_GAME_DRIVER: 'sandbox',
    PLATFORM_SQLITE_PATH: ':memory:',
    SANDBOX_SQLITE_PATH: ':memory:',
    DISCORD_BRIDGE_URL: bridge.baseUrl,
    DISCORD_BRIDGE_TOKEN: token,
    SYNAPTIX_AUTH_API_TOKEN: 'different-auth-token-not-used-for-bridge',
    RF_ALLOW_LIVE_WRITES: 'false',
    SYNAPTIX_AUTH_API_URL: 'http://127.0.0.1:9',
    SEED_DEV_DATA: 'true',
    SEED_DEV_STAFF_PASSWORD: TEST_STAFF_PASSWORD,
    SEED_DEV_PLAYER_PASSWORD: TEST_PLAYER_PASSWORD,
    JWT_SECRET: TEST_JWT_SECRET,
  });

  const apiServer = ctx.app.listen(0, '127.0.0.1');
  await new Promise<void>((resolve) => apiServer.once('listening', resolve));
  const apiBase = `http://127.0.0.1:${(apiServer.address() as AddressInfo).port}/api/v1`;

  try {
    // 1. Login as sandbox player
    const testOrigin = 'http://localhost:5173';
    const loginRes = await fetch(`${apiBase}/auth/login`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', Origin: testOrigin },
      body: JSON.stringify({ username: 'vanguard01', password: 'EtherFaith#2026' }),
    });
    assert.equal(loginRes.status, 200);
    const loginJson = (await loginRes.json()) as JsonEnvelope<{ csrfToken: string; token?: unknown }>;
    assert.equal('token' in loginJson.data, false);
    const playerCookie = (loginRes.headers.get('set-cookie') ?? '').split(';')[0] ?? '';
    const playerCsrf = loginJson.data.csrfToken;
    assert.ok(playerCookie.includes('rfo_session='));
    assert.ok(playerCsrf.length >= 16);

    // 2. Create ticket -> should invoke POST /internal/tickets on Discord bridge
    const createRes = await fetch(`${apiBase}/account/tickets`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: playerCookie,
        Origin: testOrigin,
        'X-CSRF-Token': playerCsrf,
      },
      body: JSON.stringify({
        category: 'BUG_REPORT',
        priority: 'HIGH',
        characterName: 'Synaptix[C]',
        subject: 'Mount visual stuck in Ether',
        description: 'My Manta mount stopped hovering after teleporting to Ether of Heaven.',
      }),
    });
    assert.equal(createRes.status, 201);
    const createJson = (await createRes.json()) as JsonEnvelope<SupportTicket>;
    const ticket = createJson.data;
    assert.match(ticket.id, /^TKT-\d+$/);
    assert.equal(ticket.discordChannelId, '157600000000000001');
    assert.equal(ticket.discordChannelName, `web-ticket-${ticket.id.toLowerCase()}`);
    assert.equal(ticket.linkedDiscordUserId, '9988776655');
    assert.equal(ticket.characterName, 'Synaptix[C]');

    const createCall = bridge.calls.find(
      (c) => c.method === 'POST' && c.url === '/internal/tickets',
    );
    assert.ok(createCall, 'Expected bridge POST /internal/tickets');
    assert.equal((createCall.body as { category: string }).category, 'Bug Report');
    assert.equal((createCall.body as { character_name: string }).character_name, 'Synaptix[C]');

    // 3. Player sends a web reply -> relayed to Discord and stored with discord_message_id
    const replyRes = await fetch(`${apiBase}/account/tickets/${ticket.id}/messages`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: playerCookie,
        Origin: testOrigin,
        'X-CSRF-Token': playerCsrf,
      },
      body: JSON.stringify({ body: 'Attaching coordinates: Ether Platform North.' }),
    });
    assert.equal(replyRes.status, 201);

    // 4. GM replies directly on Discord
    bridge.pushStaffDiscordMessage('GM_Aether', 'Fixed your mount flag! Please relog.');

    // 5. Fetch ticket thread twice -> GM reply imported ONCE (idempotent), bot echoes skipped, status -> IN_PROGRESS
    const get1 = await fetch(`${apiBase}/account/tickets/${ticket.id}`, {
      headers: { Cookie: playerCookie },
    });
    assert.equal(get1.status, 200);
    const thread1 = (await get1.json()) as JsonEnvelope<{
      ticket: SupportTicket;
      messages: Array<{ sender_username: string; sender_role: string | null; body: string; source: string }>;
      discordSynced: boolean;
      discordOpen: boolean;
    }>;
    assert.equal(thread1.data.discordSynced, true);
    assert.equal(thread1.data.discordOpen, true);
    assert.equal(thread1.data.ticket.status, 'IN_PROGRESS');
    assert.equal(thread1.data.ticket.assignedStaffName, 'GM_Aether');
    assert.equal(thread1.data.messages.length, 3);
    assert.equal(thread1.data.messages[2]?.sender_username, 'GM_Aether');
    assert.equal(thread1.data.messages[2]?.sender_role, 'discord_staff');
    assert.equal(thread1.data.messages[2]?.source, 'discord');

    // Second fetch must not duplicate any message
    const get2 = await fetch(`${apiBase}/account/tickets/${ticket.id}`, {
      headers: { Cookie: playerCookie },
    });
    const thread2 = (await get2.json()) as JsonEnvelope<{ messages: unknown[] }>;
    assert.equal(thread2.data.messages.length, 3);

    // 6. Close ticket from Web -> calls POST /internal/tickets/:channelId/close
    const closeRes = await fetch(`${apiBase}/account/tickets/${ticket.id}/close`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: playerCookie,
        Origin: testOrigin,
        'X-CSRF-Token': playerCsrf,
      },
      body: JSON.stringify({}),
    });
    assert.equal(closeRes.status, 200);
    const closeJson = (await closeRes.json()) as JsonEnvelope<{
      id: string;
      status: string;
      transcriptMessages: number;
    }>;
    assert.equal(closeJson.data.status, 'CLOSED');
    assert.equal(closeJson.data.transcriptMessages, 3);

    // Replying after close must return 400 TICKET_CLOSED
    const closedReply = await fetch(`${apiBase}/account/tickets/${ticket.id}/messages`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        Cookie: playerCookie,
        Origin: testOrigin,
        'X-CSRF-Token': playerCsrf,
      },
      body: JSON.stringify({ body: 'Trying to reply after close' }),
    });
    assert.equal(closedReply.status, 400);
  } finally {
    await new Promise<void>((resolve) => apiServer.close(() => resolve()));
    await ctx.close();
    await bridge.close();
  }
});
