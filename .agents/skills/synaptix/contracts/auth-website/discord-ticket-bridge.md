---
owner: synaptix-master
status: verified
last_verified_commit: c0f94d2
last_verified_date: 2027-01-02
source_paths:
  - SynaptixAuthServer/discord-bot/bot.mjs
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/game-integration/discordTicketBridgeClient.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/internal/internalDiscordTicketsRoutes.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/tickets/ticketSyncService.ts
---

# AuthServer ↔ Website: Discord Ticket Bridge

## Transport & Auth (Verified Across Tracks 2 & 3)

- **Bot HTTP bridge:** `bot.mjs` listens on `127.0.0.1:${DISCORD_BRIDGE_PORT:-28085}` and **disables the HTTP bridge completely** when `DISCORD_BRIDGE_TOKEN` is unset (no fallback to `SYNAPTIX_AUTH_API_TOKEN`).
- **Website env vars:** `DISCORD_BRIDGE_URL`, `DISCORD_BRIDGE_TOKEN`.
- **Mutual auth header:** `Authorization: Bearer <DISCORD_BRIDGE_TOKEN>` (timing-safe comparison both ways).

## Outbound (Website → Bot)

- `GET /healthz`, `POST /internal/tickets`, `POST /internal/tickets/:channelId/reply`, `GET /internal/tickets/:channelId/messages` (lazy polling; archive fallback on Discord 404), `POST /internal/tickets/:channelId/close`.

## Inbound Webhook (Bot → Website, Opt-In)

- `POST /api/v1/internal/discord-tickets/events` (enabled when `WEB_TICKET_CALLBACK_URL` is set in `bot.mjs`).
- Payload: `{ event: "ticket_closed" | "message_created", ticket_id?, discord_channel_id?, closed_by?, resolution?, transcript_messages?, message?: { id?, author, content } }`.
- **Push vs. poll:** `bot.mjs` pushes ONLY `ticket_closed` (3s fire-and-forget); messages/replies and open state are lazily polled via `GET /internal/tickets/:channelId/messages`.

## Parity Status (`CTR-006` — `RESOLVED` in `c0f94d2`)

- `discordTicketBridgeClient.ts` now types `archived?: boolean` (`DiscordGetMessagesResponse`) and `already_closing?: boolean` (`DiscordCloseTicketResponse`) matching `bot.mjs:1048,1057,1061,1071`; outbound uses exact `'Bearer '` while inbound accepts RFC 6750 case-insensitive `Bearer `.
