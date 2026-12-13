import fs from 'node:fs';
import http from 'node:http';
import crypto from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(__dirname, '..');
const logsDir = path.join(rootDir, 'logs');
const pidFile = path.join(logsDir, 'discord_bot.pid');
fs.mkdirSync(logsDir, { recursive: true });
fs.writeFileSync(pidFile, String(process.pid), 'utf8');

function cleanupPidFile() {
  try {
    if (fs.existsSync(pidFile) && fs.readFileSync(pidFile, 'utf8').trim() === String(process.pid)) {
      fs.unlinkSync(pidFile);
    }
  } catch {
    // ignore cleanup errors on exit
  }
}
process.on('exit', cleanupPidFile);
process.on('SIGINT', () => {
  cleanupPidFile();
  process.exit(0);
});
process.on('SIGTERM', () => {
  cleanupPidFile();
  process.exit(0);
});

const state = JSON.parse(fs.readFileSync(path.join(__dirname, 'guild_state.json'), 'utf8'));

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

const env = loadEnv(path.join(rootDir, 'discord_rfo_bot.env'));
const toml = fs.readFileSync(path.join(rootDir, 'authserver.toml'), 'utf8');
const API_TOKEN = toml.match(/api_bearer_token\s*=\s*"([^"]+)"/)?.[1] ?? '';
const TOKEN = env.DISCORD_BOT_TOKEN;
const APP_ID = env.DISCORD_APP_ID;
const GUILD_ID = env.DISCORD_GUILD_ID;
const BRIDGE_HOST = '127.0.0.1';
const BRIDGE_PORT = Number(env.DISCORD_BRIDGE_PORT || 28085);
const BRIDGE_TOKEN = (env.DISCORD_BRIDGE_TOKEN || '').trim();
const BOT_API_TOKEN = (env.BOT_API_TOKEN || '').trim() || API_TOKEN;
const WEB_CALLBACK_URL = (env.WEB_TICKET_CALLBACK_URL || '').trim();
const closingChannels = new Set();

if (!BRIDGE_TOKEN) {
  console.warn(
    '[RFO-Bot] DISCORD_BRIDGE_TOKEN is not set: the Ticket HTTP Bridge will be disabled. ' +
      'Set DISCORD_BRIDGE_TOKEN in discord_rfo_bot.env and in the website .env to enable it.',
  );
}

// Bot state is application data, not log output: it lives in discord-bot/data/.
// Files left in logs/ by an older version are copied over once (originals stay).
const dataDir = path.join(__dirname, 'data');
fs.mkdirSync(dataDir, { recursive: true });
for (const name of ['discord_links.json', 'discord_tickets.json', 'chipwar_announce_state.json', 'discord_agreements.jsonl', 'tickets']) {
  const from = path.join(logsDir, name);
  const to = path.join(dataDir, name);
  try {
    if (fs.existsSync(from) && !fs.existsSync(to)) fs.cpSync(from, to, { recursive: true });
  } catch (e) {
    console.warn(`[RFO-Bot] Could not migrate ${name} from logs/: ${e.message}`);
  }
}

const linksFile = path.join(dataDir, 'discord_links.json');
const ticketsFile = path.join(dataDir, 'discord_tickets.json');
const ticketsTranscriptDir = path.join(dataDir, 'tickets');
const chipwarStateFile = path.join(dataDir, 'chipwar_announce_state.json');

function readJson(file, fallback) {
  try {
    if (!fs.existsSync(file)) return fallback;
    return JSON.parse(fs.readFileSync(file, 'utf8'));
  } catch {
    return fallback;
  }
}

const writeQueues = new Map();

function writeJson(file, data) {
  const prev = writeQueues.get(file) ?? Promise.resolve();
  const next = prev
    .catch(() => {})
    .then(async () => {
      await fs.promises.mkdir(path.dirname(file), { recursive: true });
      // Write-then-rename so a crash mid-write cannot truncate the store.
      const tmp = `${file}.${process.pid}.${Date.now()}.${Math.random().toString(16).slice(2)}.tmp`;
      await fs.promises.writeFile(tmp, JSON.stringify(data, null, 2) + '\n', 'utf8');
      await fs.promises.rename(tmp, file);
    });
  writeQueues.set(file, next);
  return next;
}

async function discordApi(method, endpoint, body) {
  const res = await fetch(`https://discord.com/api/v10${endpoint}`, {
    method,
    headers: {
      Authorization: `Bot ${TOKEN}`,
      'User-Agent': 'DiscordBot (https://reforgedfaith.online, 1.0)',
      ...(body !== undefined ? { 'Content-Type': 'application/json' } : {}),
    },
    body: body !== undefined ? JSON.stringify(body) : undefined,
  });
  const text = await res.text();
  if (!res.ok) {
    const err = new Error(`${method} ${endpoint} -> HTTP ${res.status}: ${text}`);
    err.status = res.status;
    throw err;
  }
  return text ? JSON.parse(text) : null;
}

async function replyInteraction(interaction, data) {
  await discordApi('POST', `/interactions/${interaction.id}/${interaction.token}/callback`, {
    type: 4,
    data,
  });
}

async function deferEphemeral(interaction) {
  await discordApi('POST', `/interactions/${interaction.id}/${interaction.token}/callback`, {
    type: 5,
    data: { flags: 64 },
  });
}

async function editOriginalReply(interaction, data) {
  await discordApi('PATCH', `/webhooks/${APP_ID}/${interaction.token}/messages/@original`, data);
}

async function logToVerifyLogs(embed) {
  if (!state.channels?.verifyLogs) return;
  await discordApi('POST', `/channels/${state.channels.verifyLogs}/messages`, {
    embeds: [embed],
  }).catch(() => {});
}

const RACE_CHOICES = [
  { name: 'Bellato', value: 'Bellato' },
  { name: 'Cora', value: 'Cora' },
  { name: 'Accretia', value: 'Accretia' },
];

function getRaceRoleMap() {
  return {
    Bellato: state.roles?.bellato,
    Cora: state.roles?.cora,
    Accretia: state.roles?.accretia,
  };
}

function getOption(interaction, name) {
  return interaction.data?.options?.find((o) => o.name === name)?.value;
}

function isStaffMember(interaction) {
  try {
    const perms = BigInt(interaction.member?.permissions ?? '0');
    if ((perms & 8n) !== 0n) return true;
  } catch {}
  const memberRoles = interaction.member?.roles ?? [];
  const devRole = state.roles?.developer ?? state.roles?.moderator;
  const staffIds = [state.roles?.founder, state.roles?.gameMaster, devRole].filter(Boolean);
  return staffIds.some((id) => memberRoles.includes(id));
}

async function registerCommands() {
  await discordApi('PUT', `/applications/${APP_ID}/guilds/${GUILD_ID}/commands`, [
    { name: 'status', description: 'Check live Reforged Faith Online server & world status', type: 1 },
    { name: 'chipwar', description: 'Show live Chip War status & sessions (Morning / Afternoon / Night)', type: 1 },
    {
      name: 'link',
      description: 'Link your Reforged Faith Online game account and select your race role',
      type: 1,
      options: [
        {
          name: 'account_id',
          description: 'Your in-game Account ID',
          type: 3,
          required: true,
        },
        {
          name: 'race',
          description: 'Your primary race',
          type: 3,
          required: true,
          choices: RACE_CHOICES,
        },
        {
          name: 'code',
          description: 'The 6-digit code emailed to your account (run /link without it first)',
          type: 3,
          required: false,
        },
      ],
    },
    { name: 'unlink', description: 'Unlink your Reforged Faith Online game account from Discord', type: 1 },
    {
      name: 'race',
      description: 'Switch your Discord race role (Bellato / Cora / Accretia)',
      type: 1,
      options: [
        {
          name: 'race',
          description: 'Target race role',
          type: 3,
          required: true,
          choices: RACE_CHOICES,
        },
      ],
    },
  ]);
  console.log('[RFO-Bot] Slash commands registered (/status, /chipwar, /link, /unlink, /race)');
}

function getChipWarSessionLabel(hour) {
  if (hour === 6) return { en: 'Morning', id: 'Pagi' };
  if (hour === 14) return { en: 'Afternoon', id: 'Siang' };
  return { en: 'Night', id: 'Malam' };
}

function getChipWarInfo() {
  const utc7 = new Date(Date.now() + 7 * 3600_000);
  const secOfDay = utc7.getUTCHours() * 3600 + utc7.getUTCMinutes() * 60 + utc7.getUTCSeconds();
  const hours = [6, 14, 22];
  const fmt = (s) => `${String(Math.floor(s / 3600)).padStart(2, '0')}:${String(Math.floor((s % 3600) / 60)).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}`;
  for (const h of hours) {
    const start = h * 3600;
    if (secOfDay >= start && secOfDay < start + 3600) {
      return { active: true, remaining: fmt(start + 3600 - secOfDay), session: getChipWarSessionLabel(h) };
    }
  }
  const nextHour = hours.find((h) => h * 3600 > secOfDay) ?? hours[0];
  const nextSec = nextHour * 3600 > secOfDay ? nextHour * 3600 : (nextHour + 24) * 3600;
  return { active: false, remaining: fmt(nextSec - secOfDay), session: getChipWarSessionLabel(nextHour) };
}

let chipwarTickBusy = false;
async function checkChipWarAnnouncements() {
  if (chipwarTickBusy || !state.channels?.announcement) return;
  chipwarTickBusy = true;
  try {
    const utc7 = new Date(Date.now() + 7 * 3600_000);
    const yyyy = utc7.getUTCFullYear();
    const mm = String(utc7.getUTCMonth() + 1).padStart(2, '0');
    const dd = String(utc7.getUTCDate()).padStart(2, '0');
    const hh = utc7.getUTCHours();
    const min = utc7.getUTCMinutes();
    const dateStr = `${yyyy}-${mm}-${dd}`;

    const cwState = readJson(chipwarStateFile, { keys: [] });
    const announced = new Set(Array.isArray(cwState.keys) ? cwState.keys : []);

    for (const targetHour of [6, 14, 22]) {
      const targetStr = String(targetHour).padStart(2, '0');
      const warnHour = (targetHour + 23) % 24;
      const session = getChipWarSessionLabel(targetHour);

      if (hh === warnHour && min === 45) {
        const key = `${dateStr}-${targetStr}-warn`;
        if (!announced.has(key)) {
          await discordApi('POST', `/channels/${state.channels.announcement}/messages`, {
            embeds: [{
              title: `⏳ ${session.en} Chip War Starts Soon!`,
              description:
                `Prepare your race forces! The **${session.en} Chip War** begins in **15 minutes**.\n` +
                `*Persiapkan pasukan bangsa Anda! **Chip War ${session.id}** akan segera dimulai dalam **15 menit**.*`,
              color: 0xf59e0b,
              timestamp: new Date().toISOString(),
            }],
          });
          announced.add(key);
          await writeJson(chipwarStateFile, { keys: [...announced].slice(-30) });
        }
      }

      if (hh === targetHour && min === 0) {
        const key = `${dateStr}-${targetStr}-start`;
        if (!announced.has(key)) {
          await discordApi('POST', `/channels/${state.channels.announcement}/messages`, {
            embeds: [{
              title: `🔥 ${session.en.toUpperCase()} CHIP WAR IS NOW LIVE!`,
              description:
                `The **${session.en} Chip War** has begun! Rally to Crag Mine and fight for your race!\n` +
                `***Chip War ${session.id}** telah dimulai! Menuju Crag Mine dan berjuanglah untuk bangsa Anda!*`,
              color: 0xef4444,
              timestamp: new Date().toISOString(),
            }],
          });
          announced.add(key);
          await writeJson(chipwarStateFile, { keys: [...announced].slice(-30) });
        }
      }
    }
  } catch (err) {
    console.error('[RFO-Bot] Chip War announcement error:', err);
  } finally {
    chipwarTickBusy = false;
  }
}

async function handleAgree(interaction) {
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  await discordApi('PUT', `/guilds/${GUILD_ID}/members/${uid}/roles/${state.roles.citizen}`);
  const record = {
    user_id: uid,
    username: user.username,
    global_name: user.global_name ?? null,
    agreed_at: new Date().toISOString(),
    agreement_version: 'v1.0',
    age_18_plus: true,
  };
  fs.appendFileSync(path.join(dataDir, 'discord_agreements.jsonl'), JSON.stringify(record) + '\n', 'utf8');
  await logToVerifyLogs({
    title: '✅ Smart Agreement Accepted (T&C v1.0 + 18+)',
    description: `<@${uid}> (\`${user.username}\`, ID: \`${uid}\`) accepted T&C & 18+ confirmation. Granted <@&${state.roles.citizen}>.\n*<@${uid}> menyetujui T&C & konfirmasi 18+. Role <@&${state.roles.citizen}> diberikan.*`,
    color: 0x34d399,
    timestamp: record.agreed_at,
  });
  await replyInteraction(interaction, {
    flags: 64,
    content: '✅ **Verification complete!** Your T&C v1.0 & 18+ agreement has been recorded. Welcome to **Reforged Faith Online**!\n*Verifikasi berhasil! Persetujuan T&C v1.0 & konfirmasi 18+ Anda telah dicatat. Selamat datang di Reforged Faith Online!*',
  });
}

async function handleStatus(interaction) {
  let embed;
  try {
    const [ovRes, raceRes] = await Promise.all([
      fetch('http://127.0.0.1:28080/api/v1/overview', {
        headers: { Authorization: `Bearer ${BOT_API_TOKEN}` },
        signal: AbortSignal.timeout(3000),
      }),
      fetch('http://127.0.0.1:28080/launcher/race-online.json', { signal: AbortSignal.timeout(3000) }),
    ]);
    const ov = ovRes.ok ? await ovRes.json() : null;
    const race = raceRes.ok ? await raceRes.json() : { bellato: 0, cora: 0, accretia: 0 };
    embed = {
      title: '⚔️ Reforged Faith Online — Server Status',
      color: ov ? 0x34d399 : 0xef4444,
      fields: [
        { name: 'AuthServer', value: ov ? '🟢 Online' : '🔴 Offline', inline: true },
        { name: 'Worlds Connected', value: ov ? `${ov.connected_worlds} / ${ov.total_worlds}` : '0', inline: true },
        { name: 'Online Sessions', value: ov ? `${ov.total_sessions}` : '0', inline: true },
        { name: 'Bellato', value: `${race.bellato ?? 0}`, inline: true },
        { name: 'Cora', value: `${race.cora ?? 0}`, inline: true },
        { name: 'Accretia', value: `${race.accretia ?? 0}`, inline: true },
      ],
      timestamp: new Date().toISOString(),
    };
  } catch {
    embed = {
      title: '🔴 Server Status Unavailable',
      description: 'AuthServer is currently unreachable.\n*AuthServer sedang tidak dapat dihubungi.*',
      color: 0xef4444,
    };
  }
  await replyInteraction(interaction, { embeds: [embed] });
}

async function handleChipWar(interaction) {
  const cw = getChipWarInfo();
  await replyInteraction(interaction, {
    embeds: [{
      title: cw.active ? `🔥 ${cw.session.en.toUpperCase()} CHIP WAR IN PROGRESS!` : `⏳ Next: ${cw.session.en} Chip War`,
      description: cw.active
        ? `**${cw.session.en} Chip War** is live! Time remaining: **${cw.remaining}**\nSessions: **Morning** · **Afternoon** · **Night**\n*Chip War **${cw.session.id}** sedang berlangsung! Sisa waktu: ${cw.remaining} (Pagi · Siang · Malam)*`
        : `Next (**${cw.session.en} Chip War**) starts in: **${cw.remaining}**\nSessions: **Morning** · **Afternoon** · **Night**\n*Menuju **Chip War ${cw.session.id}** berikutnya: ${cw.remaining} (Pagi · Siang · Malam)*`,
      color: cw.active ? 0xef4444 : 0xd4af37,
    }],
  });
}

async function swapRaceRole(uid, targetRace, currentMemberRoles = []) {
  const roleMap = getRaceRoleMap();
  const targetRoleId = roleMap[targetRace];
  if (!targetRoleId) {
    throw new Error(`Missing role ID for race '${targetRace}' in guild_state.json`);
  }
  for (const [raceName, roleId] of Object.entries(roleMap)) {
    if (!roleId || raceName === targetRace) continue;
    if (currentMemberRoles.length === 0 || currentMemberRoles.includes(roleId)) {
      await discordApi('DELETE', `/guilds/${GUILD_ID}/members/${uid}/roles/${roleId}`).catch(() => {});
    }
  }
  await discordApi('PUT', `/guilds/${GUILD_ID}/members/${uid}/roles/${targetRoleId}`);
  return targetRoleId;
}

async function handleLink(interaction) {
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  const accountInput = String(getOption(interaction, 'account_id') ?? '').trim();
  const race = String(getOption(interaction, 'race') ?? '').trim();

  if (!accountInput || !getRaceRoleMap()[race]) {
    await editOriginalReply(interaction, {
      content: '❌ Invalid `account_id` or `race`.\n*`account_id` atau `race` tidak valid.*',
    });
    return;
  }

  // Ownership proof: the AuthServer emails a one-time code to the address on the
  // game account, and only the person who can read that mailbox can finish linking.
  const code = String(getOption(interaction, 'code') ?? '').trim();
  const linkApi = async (step, payload) =>
    fetch(`http://127.0.0.1:28080/api/v1/accounts/link-code/${step}`, {
      method: 'POST',
      headers: { Authorization: `Bearer ${BOT_API_TOKEN}`, 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
      signal: AbortSignal.timeout(8000),
    });

  let acc = null;
  try {
    if (!code) {
      await linkApi('request', { account_id: accountInput });
      // Same reply whether or not the account exists, so /link is not an account oracle.
      await editOriginalReply(interaction, {
        content:
          '📧 If that game account exists and has an email on file, a 6-digit code was sent to it. ' +
          'Run `/link` again with the same `account_id` and `race`, plus the `code` option, within 15 minutes.\n' +
          '*Jika akun game tersebut ada dan memiliki email, kode 6 digit telah dikirim. ' +
          'Jalankan `/link` lagi dengan `account_id` dan `race` yang sama, ditambah opsi `code`, dalam 15 menit.*',
      });
      return;
    }
    const res = await linkApi('confirm', { account_id: accountInput, code });
    if (res.ok) {
      acc = await res.json();
    }
  } catch {
    await editOriginalReply(interaction, {
      content: '🔴 AuthServer is currently unreachable. Please try again later.\n*AuthServer sedang tidak dapat dihubungi. Silakan coba lagi nanti.*',
    });
    return;
  }

  if (!acc || !acc.account_id) {
    await editOriginalReply(interaction, {
      content:
        '❌ That code is invalid or has expired. Run `/link` without `code` to get a new one.\n' +
        '*Kode tidak valid atau sudah kedaluwarsa. Jalankan `/link` tanpa `code` untuk mendapatkan kode baru.*',
    });
    return;
  }

  const links = readJson(linksFile, {});
  const existingUserLink = links[uid];
  if (existingUserLink && existingUserLink.account_id.toLowerCase() !== acc.account_id.toLowerCase()) {
    await editOriginalReply(interaction, {
      content: `⚠️ Your Discord is already linked to \`${existingUserLink.account_id}\`. Run \`/unlink\` first to switch accounts.\n*Akun Discord Anda sudah terhubung ke \`${existingUserLink.account_id}\`. Jalankan \`/unlink\` terlebih dahulu untuk mengganti akun.*`,
    });
    return;
  }

  const conflictingEntry = Object.values(links).find(
    (entry) => entry.user_id !== uid && entry.account_id.toLowerCase() === acc.account_id.toLowerCase(),
  );
  if (conflictingEntry) {
    await editOriginalReply(interaction, {
      content: `❌ Game account \`${acc.account_id}\` is already linked to another Discord user.\n*Akun game \`${acc.account_id}\` sudah terhubung ke pengguna Discord lain.*`,
    });
    return;
  }

  const roleId = await swapRaceRole(uid, race, interaction.member?.roles ?? []);
  const now = new Date().toISOString();
  links[uid] = {
    user_id: uid,
    username: user.username,
    account_id: acc.account_id,
    serial: acc.serial ?? null,
    race,
    linked_at: now,
  };
  writeJson(linksFile, links);

  await logToVerifyLogs({
    title: '🔗 Account Linked',
    description: `<@${uid}> (\`${user.username}\`) linked to account \`${acc.account_id}\` (Serial: \`${acc.serial ?? 'N/A'}\`) with race <@&${roleId}>.\n*<@${uid}> menautkan akun \`${acc.account_id}\` dengan bangsa <@&${roleId}>.*`,
    color: 0x38bdf8,
    timestamp: now,
  });

  await editOriginalReply(interaction, {
    content: `✅ Linked to game account \`${acc.account_id}\` and assigned <@&${roleId}>!\n*Berhasil menautkan akun game \`${acc.account_id}\` dan memberikan role <@&${roleId}>!*`,
  });
}

async function handleRace(interaction) {
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  const race = String(getOption(interaction, 'race') ?? '').trim();

  if (!getRaceRoleMap()[race]) {
    await editOriginalReply(interaction, {
      content: '❌ Invalid race selection.\n*Pilihan bangsa tidak valid.*',
    });
    return;
  }

  const roleId = await swapRaceRole(uid, race, interaction.member?.roles ?? []);
  const links = readJson(linksFile, {});
  if (links[uid]) {
    links[uid].race = race;
    links[uid].updated_at = new Date().toISOString();
    writeJson(linksFile, links);
  }

  await editOriginalReply(interaction, {
    content: `✅ Your race role has been updated to <@&${roleId}>!\n*Role bangsa Anda telah diperbarui menjadi <@&${roleId}>!*`,
  });
}

async function handleUnlink(interaction) {
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  const links = readJson(linksFile, {});
  const existing = links[uid];

  if (!existing) {
    await replyInteraction(interaction, {
      flags: 64,
      content: 'ℹ️ Your Discord account is not currently linked to any game account.\n*Akun Discord Anda saat ini tidak terhubung ke akun game mana pun.*',
    });
    return;
  }

  delete links[uid];
  writeJson(linksFile, links);

  await logToVerifyLogs({
    title: '🔓 Account Unlinked',
    description: `<@${uid}> (\`${user.username}\`) unlinked game account \`${existing.account_id}\`.\n*<@${uid}> melepas tautan akun game \`${existing.account_id}\`.*`,
    color: 0x94a3b8,
    timestamp: new Date().toISOString(),
  });

  await replyInteraction(interaction, {
    flags: 64,
    content: `✅ Unlinked game account \`${existing.account_id}\` from your Discord.\n*Tautan akun game \`${existing.account_id}\` telah dilepas dari Discord Anda.*`,
  });
}

function buildTicketComponents(claimedByLabel = null) {
  return [{
    type: 1,
    components: [
      {
        type: 2,
        style: 1,
        custom_id: 'rfo_claim_ticket',
        label: claimedByLabel ? `✋ Claimed (${claimedByLabel.slice(0, 16)})` : '✋ Claim',
        disabled: Boolean(claimedByLabel),
      },
      {
        type: 2,
        style: 3,
        custom_id: 'rfo_reply_modal',
        label: '💬 Reply',
      },
      {
        type: 2,
        style: 1,
        custom_id: 'rfo_resolve_modal',
        label: '✅ Resolve',
      },
      {
        type: 2,
        style: 2,
        custom_id: 'rfo_transcript_ticket',
        label: '📄 Transcript',
      },
      {
        type: 2,
        style: 4,
        custom_id: 'rfo_close_ticket',
        label: '🔒 Close',
      },
    ],
  }];
}

function formatBridgeMessage(m) {
  const rawContent = (m.content || '').trim();
  const embeds = (m.embeds || []).map((e) => ({ title: e.title ?? null, description: e.description ?? null }));
  const isBot = Boolean(m.author?.bot);
  let authorName = m.author?.global_name || m.author?.username || 'Unknown';
  let outIsBot = isBot;
  let outContent = rawContent;

  if (isBot && embeds.length > 0 && !rawContent) {
    const title = (embeds[0].title || '').trim();
    const desc = (embeds[0].description || '').trim();

    if (title.startsWith('🛡️ Official Staff Reply — ')) {
      outIsBot = false;
      authorName = title.slice('🛡️ Official Staff Reply — '.length).trim() || 'Discord Staff';
      outContent = desc;
    } else if (title.startsWith('✅ Ticket Resolved — ')) {
      outIsBot = false;
      authorName = title.slice('✅ Ticket Resolved — '.length).trim() || 'Discord Staff';
      const cleaned = desc.split('\n\n*Tiket telah diselesaikan oleh')[0].trim();
      outContent = `✅ [Resolved] ${cleaned}`;
    } else if (title === '✋ Ticket Claimed') {
      outIsBot = false;
      authorName = 'Reforged Faith Staff';
      outContent = desc.split('\n')[0].trim();
    }
  }

  return {
    id: m.id,
    author_id: m.author?.id ?? null,
    author_name: authorName,
    is_bot: outIsBot,
    content: outContent,
    embeds,
    timestamp: m.timestamp,
  };
}

function formatTicketOwnerForLog(ticket) {
  if (!ticket) return 'unknown';
  if (ticket.user_id) return `<@${ticket.user_id}>`;
  if (ticket.account_id) return `\`${ticket.account_id}\``;
  return `\`${ticket.username || 'unknown'}\``;
}

async function archiveTicketMessages(channelId) {
  let rawMessages = [];
  let fetchFailed = false;
  try {
    const msgs = await discordApi('GET', `/channels/${channelId}/messages?limit=100`);
    if (Array.isArray(msgs)) {
      rawMessages = msgs.slice().reverse();
    }
  } catch {
    fetchFailed = true;
  }

  const transcriptLines = fetchFailed
    ? ['[Failed to fetch channel messages]']
    : rawMessages.map((m) => {
        const author = m.author?.username ?? 'unknown';
        const parts = [];
        if ((m.content || '').trim()) parts.push(m.content.trim());
        for (const e of m.embeds || []) {
          const t = (e.title || '').trim();
          const d = (e.description || '').trim();
          if (t && d) parts.push(`[Embed: ${t}] ${d}`);
          else if (t) parts.push(`[Embed: ${t}]`);
          else if (d) parts.push(`[Embed] ${d}`);
        }
        const body = parts.join(' | ') || '[Attachment/Component]';
        return `[${m.timestamp}] ${author} (${m.author?.id ?? ''}): ${body}`;
      });

  fs.mkdirSync(ticketsTranscriptDir, { recursive: true });
  fs.writeFileSync(
    path.join(ticketsTranscriptDir, `ticket-${channelId}.txt`),
    transcriptLines.join('\n') + '\n',
    'utf8',
  );

  const formattedMessages = rawMessages.map(formatBridgeMessage);
  if (!fetchFailed) {
    fs.writeFileSync(
      path.join(ticketsTranscriptDir, `ticket-${channelId}.json`),
      JSON.stringify(formattedMessages, null, 2),
      'utf8',
    );
  }

  return {
    messageCount: transcriptLines.length,
    formattedMessages,
  };
}

async function handleCreateTicket(interaction) {
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  const tickets = readJson(ticketsFile, {});

  const existing = Object.values(tickets).find((t) => t.user_id === uid);
  if (existing) {
    let channelExists = true;
    try {
      await discordApi('GET', `/channels/${existing.channel_id}`);
    } catch (err) {
      if (err.status === 404) channelExists = false;
    }

    if (channelExists) {
      await editOriginalReply(interaction, {
        content: `⚠️ You already have an open support ticket: <#${existing.channel_id}>\n*Anda sudah memiliki tiket bantuan yang terbuka: <#${existing.channel_id}>*`,
      });
      return;
    }

    delete tickets[existing.channel_id];
    writeJson(ticketsFile, tickets);
  }

  const sanitized = user.username.toLowerCase().replace(/[^a-z0-9-_]/g, '').slice(0, 20) || uid;
  const allowUser = String(1024 | 2048 | 65536);
  const overwrites = [
    { id: GUILD_ID, type: 0, allow: '0', deny: '1024' },
    { id: uid, type: 1, allow: allowUser, deny: '0' },
    { id: APP_ID, type: 1, allow: allowUser, deny: '0' },
    ...[state.roles?.founder, state.roles?.gameMaster, state.roles?.developer ?? state.roles?.moderator]
      .filter(Boolean)
      .map((roleId) => ({ id: roleId, type: 0, allow: allowUser, deny: '0' })),
  ];

  const created = await discordApi('POST', `/guilds/${GUILD_ID}/channels`, {
    name: `ticket-${sanitized}`,
    type: 0,
    parent_id: state.supportCategoryId,
    permission_overwrites: overwrites,
  });

  const now = new Date().toISOString();
  tickets[created.id] = {
    channel_id: created.id,
    user_id: uid,
    username: user.username,
    created_at: now,
  };
  writeJson(ticketsFile, tickets);

  const staffMentions = [state.roles?.gameMaster, state.roles?.developer ?? state.roles?.moderator]
    .filter(Boolean)
    .map((id) => `<@&${id}>`)
    .join(' ');

  await discordApi('POST', `/channels/${created.id}/messages`, {
    content: staffMentions ? `<@${uid}> ${staffMentions}` : `<@${uid}>`,
    embeds: [{
      title: '🎫 Support Ticket Opened',
      description:
        `Welcome <@${uid}>! Please describe your issue clearly (account ID, character name, screenshots, and details). A staff member will assist you shortly.\n\n` +
        `*Selamat datang <@${uid}>! Silakan jelaskan kendala Anda secara rinci (ID akun, nama karakter, tangkapan layar, dan detail). Staf kami akan segera membantu Anda.*`,
      color: 0x38bdf8,
      timestamp: now,
    }],
    components: buildTicketComponents(),
  });

  await logToVerifyLogs({
    title: '🎫 Ticket Created',
    description: `<@${uid}> (\`${user.username}\`) opened <#${created.id}>.\n*<@${uid}> membuka tiket <#${created.id}>.*`,
    color: 0x38bdf8,
    timestamp: now,
  });

  await editOriginalReply(interaction, {
    content: `✅ Your private support ticket has been created: <#${created.id}>\n*Tiket bantuan privat Anda telah dibuat: <#${created.id}>*`,
  });
}

async function handleCloseTicket(interaction) {
  const user = interaction.member?.user ?? interaction.user;
  const uid = user.id;
  const channelId = interaction.channel_id;
  const tickets = readJson(ticketsFile, {});
  const ticket = tickets[channelId];

  const canClose = (ticket && ticket.user_id === uid) || isStaffMember(interaction);
  if (!canClose) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only the ticket owner or staff can close this ticket.\n*Hanya pemilik tiket atau staf yang dapat menutup tiket ini.*',
    });
    return;
  }

  if (closingChannels.has(channelId)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '⏳ This ticket is already being closed.\n*Tiket ini sedang dalam proses penutupan.*',
    });
    return;
  }
  closingChannels.add(channelId);

  await deferEphemeral(interaction);

  const { messageCount } = await archiveTicketMessages(channelId);

  delete tickets[channelId];
  writeJson(ticketsFile, tickets);

  await logToVerifyLogs({
    title: '🔒 Ticket Closed',
    description: `Ticket \`#${channelId}\` (owner: ${formatTicketOwnerForLog(ticket)}) closed by <@${uid}>. Transcript saved (${messageCount} messages).\n*Tiket \`#${channelId}\` ditutup oleh <@${uid}>. Transkrip disimpan (${messageCount} pesan).*`,
    color: 0xef4444,
    timestamp: new Date().toISOString(),
  });

  await editOriginalReply(interaction, {
    content: '🔒 Ticket transcript saved. This channel will be deleted in 3 seconds...\n*Transkrip tiket disimpan. Channel ini akan dihapus dalam 3 detik...*',
  });

  if (ticket?.web_ticket_id && BRIDGE_TOKEN && WEB_CALLBACK_URL) {
    fetch(WEB_CALLBACK_URL, {
      method: 'POST',
      headers: {
        Authorization: `Bearer ${BRIDGE_TOKEN}`,
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({
        event: 'ticket_closed',
        ticket_id: ticket.web_ticket_id,
        discord_channel_id: channelId,
        closed_by: user.username,
        transcript_messages: messageCount,
      }),
      signal: AbortSignal.timeout(3000),
    }).catch(() => {});
  }

  setTimeout(() => {
    discordApi('DELETE', `/channels/${channelId}`).catch(() => {}).finally(() => {
      closingChannels.delete(channelId);
    });
  }, 3000);
}

function isAuthorizedBridge(req) {
  if (!BRIDGE_TOKEN) return false;
  const auth = req.headers.authorization || '';
  if (!auth.startsWith('Bearer ')) return false;
  const provided = auth.slice(7).trim();
  const a = Buffer.from(provided, 'utf8');
  const b = Buffer.from(BRIDGE_TOKEN, 'utf8');
  return a.length === b.length && crypto.timingSafeEqual(a, b);
}

function sendJson(res, status, data) {
  res.writeHead(status, { 'Content-Type': 'application/json' });
  res.end(JSON.stringify(data));
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    let raw = '';
    let settled = false;
    const fail = (err) => {
      if (settled) return;
      settled = true;
      reject(err);
    };
    req.on('data', (chunk) => {
      if (settled) return;
      raw += chunk;
      if (raw.length > 64 * 1024) {
        req.destroy();
        fail(new Error('Payload too large'));
      }
    });
    req.on('end', () => {
      if (settled) return;
      if (!raw.trim()) {
        settled = true;
        return resolve({});
      }
      try {
        const parsed = JSON.parse(raw);
        settled = true;
        resolve(parsed);
      } catch {
        fail(new Error('Invalid JSON'));
      }
    });
    req.on('error', fail);
  });
}

function startTicketBridge() {
  if (!BRIDGE_TOKEN) {
    console.warn('[RFO-Bot] Ticket HTTP bridge not started because DISCORD_BRIDGE_TOKEN is unset.');
    return;
  }
  const server = http.createServer(async (req, res) => {
    const url = new URL(req.url || '/', `http://${BRIDGE_HOST}:${BRIDGE_PORT}`);
    const pathname = url.pathname;

    if (req.method === 'GET' && pathname === '/healthz') {
      return sendJson(res, 200, {
        ok: true,
        service: 'rfo-discord-ticket-bridge',
        guild_id: GUILD_ID,
        support_category_id: state.supportCategoryId ?? null,
      });
    }

    if (!isAuthorizedBridge(req)) {
      return sendJson(res, 401, { ok: false, error: 'Unauthorized' });
    }

    try {
      if (req.method === 'POST' && pathname === '/internal/tickets') {
        const body = await readJsonBody(req);
        const ticketId = String(body.ticket_id ?? '').trim();
        const accountId = String(body.account_id ?? '').trim();
        const subject = String(body.subject ?? '').trim();
        const message = String(body.message ?? '').trim();
        const characterName = String(body.character_name ?? '').trim();
        const category = String(body.category ?? 'General').trim();
        if (!ticketId || !accountId || !subject || !message) {
          return sendJson(res, 400, { ok: false, error: 'ticket_id, account_id, subject, and message are required' });
        }

        let linkedDiscordUserId = body.discord_user_id ? String(body.discord_user_id).trim() : null;
        if (!linkedDiscordUserId) {
          const links = readJson(linksFile, {});
          const matched = Object.values(links).find(
            (e) => e.account_id && e.account_id.toLowerCase() === accountId.toLowerCase(),
          );
          if (matched?.user_id) linkedDiscordUserId = matched.user_id;
        }

        const allowPerms = String(1024 | 2048 | 65536);
        const overwrites = [
          { id: GUILD_ID, type: 0, allow: '0', deny: '1024' },
          { id: APP_ID, type: 1, allow: allowPerms, deny: '0' },
          ...[state.roles?.founder, state.roles?.gameMaster, state.roles?.developer ?? state.roles?.moderator]
            .filter(Boolean)
            .map((roleId) => ({ id: roleId, type: 0, allow: allowPerms, deny: '0' })),
        ];
        if (linkedDiscordUserId) {
          overwrites.push({ id: linkedDiscordUserId, type: 1, allow: allowPerms, deny: '0' });
        }

        const safeSlug = ticketId.toLowerCase().replace(/[^a-z0-9-_]/g, '').slice(0, 20) || String(Date.now());
        const created = await discordApi('POST', `/guilds/${GUILD_ID}/channels`, {
          name: `web-ticket-${safeSlug}`,
          type: 0,
          parent_id: state.supportCategoryId,
          permission_overwrites: overwrites,
        });

        const now = new Date().toISOString();
        const tickets = readJson(ticketsFile, {});
        tickets[created.id] = {
          channel_id: created.id,
          source: 'web',
          web_ticket_id: ticketId,
          account_id: accountId,
          user_id: linkedDiscordUserId,
          username: accountId,
          created_at: now,
        };
        writeJson(ticketsFile, tickets);

        const staffMentions = [state.roles?.gameMaster, state.roles?.developer ?? state.roles?.moderator]
          .filter(Boolean)
          .map((id) => `<@&${id}>`)
          .join(' ');
        const mentionLine = [linkedDiscordUserId ? `<@${linkedDiscordUserId}>` : null, staffMentions || null]
          .filter(Boolean)
          .join(' ');

        await discordApi('POST', `/channels/${created.id}/messages`, {
          content: mentionLine || undefined,
          embeds: [{
            title: `🌐 Web Support Ticket #${ticketId}`,
            description: `**Subject:** ${subject}\n\n${message.slice(0, 3500)}`,
            fields: [
              { name: 'Account ID', value: `\`${accountId}\``, inline: true },
              { name: 'Category', value: category, inline: true },
              { name: 'Character', value: characterName || 'N/A', inline: true },
              { name: 'Linked Discord', value: linkedDiscordUserId ? `<@${linkedDiscordUserId}>` : 'Not linked', inline: true },
            ],
            color: 0x38bdf8,
            timestamp: now,
            footer: { text: 'Staff: reply directly in this channel or use buttons below (auto-synced to Web)' },
          }],
          components: buildTicketComponents(),
        });

        await logToVerifyLogs({
          title: '🌐 Web Ticket Created',
          description: `Web ticket \`#${ticketId}\` by \`${accountId}\` opened <#${created.id}>.`,
          color: 0x38bdf8,
          timestamp: now,
        });

        return sendJson(res, 201, {
          ok: true,
          discord_channel_id: created.id,
          channel_name: created.name,
          linked_discord_user_id: linkedDiscordUserId,
        });
      }

      const replyMatch = pathname.match(/^\/internal\/tickets\/(\d+)\/reply$/);
      if (req.method === 'POST' && replyMatch) {
        const channelId = replyMatch[1];
        if (closingChannels.has(channelId)) {
          return sendJson(res, 409, { ok: false, error: 'Ticket is currently closing' });
        }
        const body = await readJsonBody(req);
        const author = String(body.author ?? 'Player').trim();
        const message = String(body.message ?? '').trim();
        if (!message) return sendJson(res, 400, { ok: false, error: 'message is required' });
        const posted = await discordApi('POST', `/channels/${channelId}/messages`, {
          embeds: [{
            title: `💬 Web Reply — ${author}`,
            description: message.slice(0, 3800),
            color: 0xd4af37,
            timestamp: new Date().toISOString(),
          }],
        });
        return sendJson(res, 200, { ok: true, discord_message_id: posted.id });
      }

      const msgsMatch = pathname.match(/^\/internal\/tickets\/(\d+)\/messages$/);
      if (req.method === 'GET' && msgsMatch) {
        const channelId = msgsMatch[1];
        try {
          const msgs = await discordApi('GET', `/channels/${channelId}/messages?limit=100`);
          const formatted = (Array.isArray(msgs) ? msgs : []).slice().reverse().map(formatBridgeMessage);
          return sendJson(res, 200, { ok: true, open: !closingChannels.has(channelId), archived: false, messages: formatted });
        } catch (err) {
          if (err.status === 404) {
            const archiveJsonPath = path.join(ticketsTranscriptDir, `ticket-${channelId}.json`);
            if (fs.existsSync(archiveJsonPath)) {
              const archived = readJson(archiveJsonPath, []);
              return sendJson(res, 200, {
                ok: true,
                open: false,
                archived: true,
                messages: Array.isArray(archived) ? archived : [],
              });
            }
            return sendJson(res, 200, { ok: true, open: false, archived: false, messages: [] });
          }
          throw err;
        }
      }

      const closeMatch = pathname.match(/^\/internal\/tickets\/(\d+)\/close$/);
      if (req.method === 'POST' && closeMatch) {
        const channelId = closeMatch[1];
        if (closingChannels.has(channelId)) {
          return sendJson(res, 200, { ok: true, already_closing: true, transcript_messages: 0 });
        }
        closingChannels.add(channelId);
        const body = await readJsonBody(req).catch(() => ({}));
        const closedBy = String(body.closed_by ?? 'Website').trim();

        const { messageCount } = await archiveTicketMessages(channelId);

        const tickets = readJson(ticketsFile, {});
        const ticket = tickets[channelId];
        delete tickets[channelId];
        writeJson(ticketsFile, tickets);

        await logToVerifyLogs({
          title: '🔒 Web Ticket Closed',
          description: `Ticket \`#${channelId}\` (web: \`#${ticket?.web_ticket_id ?? 'N/A'}\`) closed via ${closedBy}. Transcript saved (${messageCount} messages).`,
          color: 0xef4444,
          timestamp: new Date().toISOString(),
        });

        setTimeout(() => {
          discordApi('DELETE', `/channels/${channelId}`).catch(() => {}).finally(() => {
            closingChannels.delete(channelId);
          });
        }, 3000);

        return sendJson(res, 200, { ok: true, transcript_messages: messageCount });
      }

      return sendJson(res, 404, { ok: false, error: 'Not found' });
    } catch (err) {
      return sendJson(res, err.status && err.status >= 400 ? err.status : 500, {
        ok: false,
        error: err.message || 'Bridge error',
      });
    }
  });

  server.listen(BRIDGE_PORT, BRIDGE_HOST, () => {
    console.log(`[RFO-Bot] Ticket HTTP bridge listening on http://${BRIDGE_HOST}:${BRIDGE_PORT}`);
  });
}

async function handleClaimTicket(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff (**Founder**, **Game Master**, **Developer**) can claim tickets.\n*Hanya staf yang dapat mengklaim tiket.*',
    });
    return;
  }
  const channelId = interaction.channel_id;
  if (closingChannels.has(channelId)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '⏳ This ticket is already being closed.\n*Tiket ini sedang dalam proses penutupan.*',
    });
    return;
  }
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const staffName = user.global_name || user.username;
  const tickets = readJson(ticketsFile, {});
  if (tickets[channelId]) {
    tickets[channelId].claimed_by = staffName;
    tickets[channelId].claimed_by_id = user.id;
    writeJson(ticketsFile, tickets);
  }
  await discordApi('PATCH', `/channels/${channelId}`, {
    topic: `Claimed by ${staffName}`,
  }).catch(() => {});
  if (interaction.message?.id) {
    await discordApi('PATCH', `/channels/${channelId}/messages/${interaction.message.id}`, {
      components: buildTicketComponents(staffName),
    }).catch(() => {});
  }
  await discordApi('POST', `/channels/${channelId}/messages`, {
    embeds: [{
      title: '✋ Ticket Claimed',
      description: `This ticket is now being handled by **${staffName}** (<@${user.id}>).\n*Tiket ini sedang ditangani oleh **${staffName}** (<@${user.id}>).*`,
      color: 0x34d399,
      timestamp: new Date().toISOString(),
    }],
  });
  await logToVerifyLogs({
    title: '✋ Ticket Claimed',
    description: `<@${user.id}> claimed <#${channelId}>.`,
    color: 0x34d399,
    timestamp: new Date().toISOString(),
  });
  await editOriginalReply(interaction, {
    content: `✅ You claimed <#${channelId}>.\n*Anda telah mengklaim <#${channelId}>.*`,
  });
}

async function handleOpenReplyModal(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff can use Staff Reply.\n*Hanya staf yang dapat menggunakan Staff Reply.*',
    });
    return;
  }
  if (closingChannels.has(interaction.channel_id)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '⏳ This ticket is already being closed.\n*Tiket ini sedang dalam proses penutupan.*',
    });
    return;
  }
  await discordApi('POST', `/interactions/${interaction.id}/${interaction.token}/callback`, {
    type: 9,
    data: {
      custom_id: 'rfo_reply_modal_submit',
      title: 'Staff Ticket Reply',
      components: [{
        type: 1,
        components: [{
          type: 4,
          custom_id: 'reply_text',
          label: 'Reply Message (auto-synced to Website)',
          style: 2,
          min_length: 1,
          max_length: 2000,
          required: true,
          placeholder: 'Type your official response to the player...',
        }],
      }],
    },
  });
}

async function handleReplyModalSubmit(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff can submit a Staff Reply.',
    });
    return;
  }
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const staffName = user.global_name || user.username;
  const channelId = interaction.channel_id;
  if (closingChannels.has(channelId)) {
    await editOriginalReply(interaction, { content: '⏳ This ticket is already being closed.' });
    return;
  }
  const rows = interaction.data?.components ?? [];
  let replyText = '';
  for (const row of rows) {
    const field = row.components?.find((c) => c.custom_id === 'reply_text');
    if (field?.value) {
      replyText = String(field.value).trim();
      break;
    }
  }
  if (!replyText) {
    await editOriginalReply(interaction, { content: '❌ Reply message cannot be empty.' });
    return;
  }
  await discordApi('POST', `/channels/${channelId}/messages`, {
    embeds: [{
      title: `🛡️ Official Staff Reply — ${staffName}`,
      description: replyText,
      color: 0xd4af37,
      timestamp: new Date().toISOString(),
    }],
  });
  await editOriginalReply(interaction, {
    content: '✅ Reply posted and synced to the ticket thread.\n*Balasan terkirim dan tersinkron ke tiket.*',
  });
}

async function handleTranscriptTicket(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff can save a ticket transcript.\n*Hanya staf yang dapat menyimpan transkrip tiket.*',
    });
    return;
  }
  await deferEphemeral(interaction);
  const user = interaction.member?.user ?? interaction.user;
  const channelId = interaction.channel_id;
  const { messageCount } = await archiveTicketMessages(channelId);
  await logToVerifyLogs({
    title: '📄 Ticket Transcript Saved',
    description: `<@${user.id}> saved transcript for <#${channelId}> (${messageCount} messages).`,
    color: 0x94a3b8,
    timestamp: new Date().toISOString(),
  });
  await editOriginalReply(interaction, {
    content: `📄 Transcript saved (${messageCount} messages) to \`discord-bot/data/tickets/ticket-${channelId}.txt\`.\n*Transkrip disimpan (${messageCount} pesan).*`,
  });
}

async function handleOpenResolveModal(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff can resolve tickets.\n*Hanya staf yang dapat menyelesaikan tiket.*',
    });
    return;
  }
  if (closingChannels.has(interaction.channel_id)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '⏳ This ticket is already being closed.\n*Tiket ini sedang dalam proses penutupan.*',
    });
    return;
  }
  await discordApi('POST', `/interactions/${interaction.id}/${interaction.token}/callback`, {
    type: 9,
    data: {
      custom_id: 'rfo_resolve_modal_submit',
      title: 'Resolve & Close Ticket',
      components: [{
        type: 1,
        components: [{
          type: 4,
          custom_id: 'resolution_text',
          label: 'Resolution Message (sent to player & Web)',
          style: 2,
          min_length: 1,
          max_length: 2000,
          required: true,
          placeholder: 'e.g. Please update your game using the launcher.',
        }],
      }],
    },
  });
}

async function handleResolveModalSubmit(interaction) {
  if (!isStaffMember(interaction)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '❌ Only staff can resolve tickets.',
    });
    return;
  }
  const channelId = interaction.channel_id;
  if (closingChannels.has(channelId)) {
    await replyInteraction(interaction, {
      flags: 64,
      content: '⏳ This ticket is already being closed.',
    });
    return;
  }
  closingChannels.add(channelId);
  await deferEphemeral(interaction);

  const user = interaction.member?.user ?? interaction.user;
  const staffName = user.global_name || user.username;
  const rows = interaction.data?.components ?? [];
  let resolutionText = '';
  for (const row of rows) {
    const field = row.components?.find((c) => c.custom_id === 'resolution_text');
    if (field?.value) {
      resolutionText = String(field.value).trim();
      break;
    }
  }
  if (!resolutionText) {
    closingChannels.delete(channelId);
    await editOriginalReply(interaction, { content: '❌ Resolution message cannot be empty.' });
    return;
  }

  await discordApi('POST', `/channels/${channelId}/messages`, {
    embeds: [{
      title: `✅ Ticket Resolved — ${staffName}`,
      description: `${resolutionText}\n\n*Tiket telah diselesaikan oleh **${staffName}**. Channel ini akan ditutup otomatis dalam 5 detik.*`,
      color: 0x34d399,
      timestamp: new Date().toISOString(),
    }],
  });

  const { messageCount } = await archiveTicketMessages(channelId);

  const tickets = readJson(ticketsFile, {});
  const ticket = tickets[channelId];
  delete tickets[channelId];
  writeJson(ticketsFile, tickets);

  await logToVerifyLogs({
    title: '✅ Ticket Resolved & Closed',
    description: `Ticket \`#${channelId}\` (owner: ${formatTicketOwnerForLog(ticket)}) resolved by <@${user.id}>.\nResolution: ${resolutionText}`,
    color: 0x34d399,
    timestamp: new Date().toISOString(),
  });

  if (ticket?.web_ticket_id && BRIDGE_TOKEN && WEB_CALLBACK_URL) {
    fetch(WEB_CALLBACK_URL, {
      method: 'POST',
      headers: {
        Authorization: `Bearer ${BRIDGE_TOKEN}`,
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({
        event: 'ticket_closed',
        ticket_id: ticket.web_ticket_id,
        discord_channel_id: channelId,
        closed_by: staffName,
        resolution: resolutionText,
        transcript_messages: messageCount,
      }),
      signal: AbortSignal.timeout(3000),
    }).catch(() => {});
  }

  await editOriginalReply(interaction, {
    content: '✅ Resolution posted, transcript saved, and ticket closing in 5 seconds...\n*Resolusi dikirim, transkrip disimpan, tiket ditutup dalam 5 detik...*',
  });

  setTimeout(() => {
    discordApi('DELETE', `/channels/${channelId}`).catch(() => {}).finally(() => {
      closingChannels.delete(channelId);
    });
  }, 5000);
}

function connectGateway() {
  const ws = new WebSocket('wss://gateway.discord.gg/?v=10&encoding=json');
  let hb = null;
  let seq = null;

  ws.addEventListener('message', async (ev) => {
    const pkt = JSON.parse(ev.data.toString());
    if (pkt.s !== null && pkt.s !== undefined) seq = pkt.s;
    if (pkt.op === 10) {
      hb = setInterval(() => ws.send(JSON.stringify({ op: 1, d: seq })), pkt.d.heartbeat_interval);
      ws.send(JSON.stringify({
        op: 2,
        d: {
          token: TOKEN,
          intents: 1,
          properties: { os: 'windows', browser: 'synaptix-rfo-bot', device: 'synaptix-rfo-bot' },
          presence: { activities: [{ name: 'Reforged Faith Online', type: 3 }], status: 'online', afk: false },
        },
      }));
    } else if (pkt.t === 'READY') {
      console.log(`[RFO-Bot] READY as ${pkt.d.user.username}`);
    } else if (pkt.t === 'INTERACTION_CREATE') {
      const i = pkt.d;
      try {
        if (i.type === 3 && i.data?.custom_id === 'rfo_agree_18plus') await handleAgree(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_create_ticket') await handleCreateTicket(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_claim_ticket') await handleClaimTicket(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_reply_modal') await handleOpenReplyModal(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_resolve_modal') await handleOpenResolveModal(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_transcript_ticket') await handleTranscriptTicket(i);
        else if (i.type === 3 && i.data?.custom_id === 'rfo_close_ticket') await handleCloseTicket(i);
        else if (i.type === 5 && i.data?.custom_id === 'rfo_reply_modal_submit') await handleReplyModalSubmit(i);
        else if (i.type === 5 && i.data?.custom_id === 'rfo_resolve_modal_submit') await handleResolveModalSubmit(i);
        else if (i.type === 2 && i.data?.name === 'status') await handleStatus(i);
        else if (i.type === 2 && i.data?.name === 'chipwar') await handleChipWar(i);
        else if (i.type === 2 && i.data?.name === 'link') await handleLink(i);
        else if (i.type === 2 && i.data?.name === 'unlink') await handleUnlink(i);
        else if (i.type === 2 && i.data?.name === 'race') await handleRace(i);
      } catch (err) {
        console.error('[RFO-Bot] Interaction error:', err);
      }
    }
  });
  ws.addEventListener('close', () => {
    if (hb) clearInterval(hb);
    setTimeout(connectGateway, 4000);
  });
  ws.addEventListener('error', () => ws.close());
}

await registerCommands();
startTicketBridge();
setInterval(checkChipWarAnnouncements, 30_000);
checkChipWarAnnouncements();
connectGateway();
