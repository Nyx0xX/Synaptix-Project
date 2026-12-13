import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(__dirname, '..');
const envPath = path.join(rootDir, 'discord_rfo_bot.env');
const statePath = path.join(__dirname, 'guild_state.json');

function loadEnv(file) {
  const out = {};
  for (const line of fs.readFileSync(file, 'utf8').split(/\r?\n/)) {
    const t = line.trim();
    if (!t || t.startsWith('#')) continue;
    const eq = t.indexOf('=');
    if (eq > 0) out[t.slice(0, eq).trim()] = t.slice(eq + 1).trim();
  }
  return out;
}

const env = loadEnv(envPath);
const TOKEN = env.DISCORD_BOT_TOKEN;
const GUILD_ID = env.DISCORD_GUILD_ID;
const APP_ID = env.DISCORD_APP_ID;
if (!TOKEN || !GUILD_ID || !APP_ID) {
  throw new Error('Missing DISCORD_BOT_TOKEN, DISCORD_GUILD_ID, or DISCORD_APP_ID');
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function api(method, endpoint, body) {
  for (let attempt = 0; attempt < 5; attempt++) {
    const res = await fetch(`https://discord.com/api/v10${endpoint}`, {
      method,
      headers: {
        Authorization: `Bot ${TOKEN}`,
        'User-Agent': 'DiscordBot (https://reforgedfaith.online, 1.0)',
        ...(body !== undefined ? { 'Content-Type': 'application/json' } : {}),
      },
      body: body !== undefined ? JSON.stringify(body) : undefined,
    });
    if (res.status === 429) {
      const data = await res.json().catch(() => ({}));
      const waitMs = Math.ceil((data.retry_after ?? 1.5) * 1000) + 200;
      await sleep(waitMs);
      continue;
    }
    const text = await res.text();
    if (!res.ok) throw new Error(`${method} ${endpoint} -> HTTP ${res.status}: ${text}`);
    await sleep(220);
    return text ? JSON.parse(text) : null;
  }
  throw new Error(`${method} ${endpoint} -> rate limited`);
}

async function ensureRole(existing, spec) {
  const found = existing.find((r) => r.name === spec.name);
  if (found) return api('PATCH', `/guilds/${GUILD_ID}/roles/${found.id}`, spec);
  return api('POST', `/guilds/${GUILD_ID}/roles`, spec);
}

async function upsertSupportPanel(channelId, payload) {
  const msgs = await api('GET', `/channels/${channelId}/messages?limit=15`);
  const existing = Array.isArray(msgs)
    ? msgs.find(
        (m) =>
          m.author?.id === APP_ID &&
          m.components?.some((row) => row.components?.some((c) => c.custom_id === 'rfo_create_ticket')),
      ) ?? msgs.find((m) => m.author?.id === APP_ID)
    : null;
  if (existing) {
    return api('PATCH', `/channels/${channelId}/messages/${existing.id}`, payload);
  }
  return api('POST', `/channels/${channelId}/messages`, payload);
}

async function main() {
  const state = JSON.parse(fs.readFileSync(statePath, 'utf8'));
  const rolesBefore = await api('GET', `/guilds/${GUILD_ID}/roles`);

  const accretia = await ensureRole(rolesBefore, {
    name: '🤖 Accretia',
    color: 0xef4444,
    hoist: false,
    mentionable: true,
    permissions: '0',
  });
  const bellato = await ensureRole(rolesBefore, {
    name: '🛡️ Bellato',
    color: 0x3b82f6,
    hoist: false,
    mentionable: true,
    permissions: '0',
  });
  const cora = await ensureRole(rolesBefore, {
    name: '🔮 Cora',
    color: 0xa855f7,
    hoist: false,
    mentionable: true,
    permissions: '0',
  });

  const devRoleId = state.roles?.developer ?? state.roles?.moderator;
  let developer = null;
  if (devRoleId) {
    developer = await api('PATCH', `/guilds/${GUILD_ID}/roles/${devRoleId}`, {
      name: '💻 Developer',
      color: 0x34d399,
      hoist: true,
      mentionable: true,
    });
  } else {
    developer = await ensureRole(rolesBefore, {
      name: '💻 Developer',
      color: 0x34d399,
      hoist: true,
      mentionable: true,
    });
  }

  const supportChannelId = state.channels?.support;
  if (!supportChannelId) throw new Error('Missing state.channels.support in guild_state.json');
  const supportChannel = await api('GET', `/channels/${supportChannelId}`);
  const supportCategoryId = supportChannel.parent_id;
  if (!supportCategoryId) throw new Error('Support channel has no parent_id category');

  const nextRoles = { ...(state.roles ?? {}) };
  delete nextRoles.moderator;
  nextRoles.developer = developer.id;
  nextRoles.accretia = accretia.id;
  nextRoles.bellato = bellato.id;
  nextRoles.cora = cora.id;

  const updatedState = {
    ...state,
    roles: nextRoles,
    supportCategoryId,
  };
  fs.writeFileSync(statePath, JSON.stringify(updatedState, null, 2) + '\n', 'utf8');

  const panelMsg = await upsertSupportPanel(supportChannelId, {
    embeds: [
      {
        title: '🎫 Reforged Faith Online — Support Ticket Panel',
        description:
          'Need help from our **Game Masters** or **Developers**? Click the button below to open a private support ticket for:\n' +
          '• Account & login issues\n' +
          '• Bug reports, stuck characters, or item/billing inquiries\n' +
          '• Player reports & appeals\n\n' +
          '*Butuh bantuan dari **Game Master** atau **Developer** kami? Klik tombol di bawah ini untuk membuka tiket bantuan privat untuk:*\n' +
          '*• Masalah akun & login*\n' +
          '*• Laporan bug, karakter nyangkut, atau pertanyaan item/billing*\n' +
          '*• Laporan pemain & banding*',
        color: 0x38bdf8,
        footer: { text: 'Reforged Faith Online · Private Staff Support' },
      },
    ],
    components: [
      {
        type: 1,
        components: [
          {
            type: 2,
            style: 1,
            custom_id: 'rfo_create_ticket',
            label: '🎫 Create Support Ticket',
          },
        ],
      },
    ],
  });

  console.log('[RFO-Setup-v2] Success!');
  console.log(`  Accretia Role ID : ${accretia.id}`);
  console.log(`  Bellato Role ID  : ${bellato.id}`);
  console.log(`  Cora Role ID     : ${cora.id}`);
  console.log(`  Support Cat ID   : ${supportCategoryId}`);
  console.log(`  Ticket Panel Msg : ${panelMsg.id}`);
}

main().catch((err) => {
  console.error('[RFO-Setup-v2] Failed:', err);
  process.exit(1);
});
