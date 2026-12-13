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
if (!TOKEN || !GUILD_ID || !APP_ID) throw new Error('Missing Discord env vars');

const state = JSON.parse(fs.readFileSync(statePath, 'utf8'));
const emblemBuf = fs.readFileSync(path.join(__dirname, 'assets', 'rfo_emblem.jpg'));
const bannerBuf = fs.readFileSync(path.join(__dirname, 'assets', 'rfo_banner.jpg'));
const emblemUri = `data:image/jpeg;base64,${emblemBuf.toString('base64')}`;
const bannerUri = `data:image/jpeg;base64,${bannerBuf.toString('base64')}`;

async function api(method, endpoint, body) {
  const isForm = body instanceof FormData;
  const res = await fetch(`https://discord.com/api/v10${endpoint}`, {
    method,
    headers: {
      Authorization: `Bot ${TOKEN}`,
      'User-Agent': 'DiscordBot (https://reforgedfaith.online, 1.0)',
      ...(!isForm && body !== undefined ? { 'Content-Type': 'application/json' } : {}),
    },
    body: body === undefined ? undefined : isForm ? body : JSON.stringify(body),
  });
  const text = await res.text();
  return { ok: res.ok, status: res.status, data: text ? JSON.parse(text) : null, text };
}

async function main() {
  let guildBannerStatus = 'accepted';
  let gRes = await api('PATCH', `/guilds/${GUILD_ID}`, { icon: emblemUri, banner: bannerUri });
  if (!gRes.ok) {
    guildBannerStatus = `rejected_needs_boost_lv2 (${gRes.status})`;
    gRes = await api('PATCH', `/guilds/${GUILD_ID}`, { icon: emblemUri });
    if (!gRes.ok) throw new Error(`PATCH guild icon failed: ${gRes.status} ${gRes.text}`);
  }

  const bRes = await api('PATCH', '/users/@me', { avatar: emblemUri, banner: bannerUri });
  if (!bRes.ok) throw new Error(`PATCH @me failed: ${bRes.status} ${bRes.text}`);

  const hooksRes = await api('GET', `/channels/${state.channels.authAlerts}/webhooks`);
  const hook = Array.isArray(hooksRes.data)
    ? hooksRes.data.find((h) => h.name === 'Synaptix AuthServer Alerts')
    : null;
  let hookAvatar = 'not_found';
  if (hook) {
    const hRes = await api('PATCH', `/webhooks/${hook.id}`, { avatar: emblemUri });
    if (!hRes.ok) throw new Error(`PATCH webhook failed: ${hRes.status} ${hRes.text}`);
    hookAvatar = hRes.data?.avatar ?? 'updated';
  }

  const chWelcome = state.channels.welcome;
  const msgsRes = await api('GET', `/channels/${chWelcome}/messages?limit=5`);
  const welcomeMsg = Array.isArray(msgsRes.data)
    ? msgsRes.data.find((m) => m.author?.id === APP_ID)
    : null;
  if (!welcomeMsg) throw new Error('Welcome message not found');

  const form = new FormData();
  form.append(
    'payload_json',
    JSON.stringify({
      attachments: [],
      embeds: [
        {
          title: '⚔️ Welcome to Reforged Faith Online — Episode I: Ether of Heaven',
          description: [
            'Welcome to the official **Reforged Faith Online** community!\n*Selamat datang di komunitas resmi Reforged Faith Online!*',
            `To unlock all channels (**Important, Lounge, Support, & Voice**), please read and accept our **Terms & Conditions + 18+ Age Confirmation** in <#${state.channels.verify}>.\n*Untuk membuka seluruh channel (Important, Lounge, Support, & Voice), silakan baca dan setujui Syarat & Ketentuan + Konfirmasi Usia 18+ di <#${state.channels.verify}>.*`,
          ].join('\n\n'),
          color: 0xd8b065,
          thumbnail: { url: 'attachment://rfo_emblem.jpg' },
          image: { url: 'attachment://rfo_banner.jpg' },
          footer: { text: 'Synaptix RF Online 4.15 • Ether of Heaven' },
        },
      ],
    }),
  );
  form.append('files[0]', new Blob([bannerBuf], { type: 'image/jpeg' }), 'rfo_banner.jpg');
  form.append('files[1]', new Blob([emblemBuf], { type: 'image/jpeg' }), 'rfo_emblem.jpg');

  const wRes = await api('PATCH', `/channels/${chWelcome}/messages/${welcomeMsg.id}`, form);
  if (!wRes.ok) throw new Error(`PATCH welcome failed: ${wRes.status} ${wRes.text}`);

  const liveGuild = (await api('GET', `/guilds/${GUILD_ID}`)).data;
  const liveBot = (await api('GET', '/users/@me')).data;
  console.log(
    JSON.stringify({
      guildIcon: liveGuild?.icon ?? null,
      guildBanner: liveGuild?.banner ?? null,
      guildBannerStatus,
      botAvatar: liveBot?.avatar ?? null,
      botBanner: liveBot?.banner ?? null,
      webhookAvatar: hookAvatar,
      welcomeMsgId: wRes.data?.id ?? welcomeMsg.id,
    }),
  );
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
