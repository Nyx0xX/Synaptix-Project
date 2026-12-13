import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(__dirname, '..');
const envPath = path.join(rootDir, 'discord_rfo_bot.env');
const tomlPath = path.join(rootDir, 'authserver.toml');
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
if (!TOKEN || !GUILD_ID) throw new Error('Missing DISCORD_BOT_TOKEN or DISCORD_GUILD_ID');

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

const VIEW = 1n << 10n;
const SEND = 1n << 11n;
const HIST = 1n << 16n;
const REACT = 1n << 6n;
const ATTACH = 1n << 15n;
const EMBED = 1n << 14n;
const CONNECT = 1n << 20n;
const SPEAK = 1n << 21n;
const CMD = 1n << 31n;
const KICK = 1n << 1n;
const BAN = 1n << 2n;
const MANAGE_MSG = 1n << 13n;
const MUTE = 1n << 22n;
const MOVE = 1n << 24n;
const TIMEOUT = 1n << 40n;

function owRole(id, allow, deny) {
  return { id, type: 0, allow: String(allow), deny: String(deny) };
}

async function ensureRole(existing, spec) {
  const found = existing.find((r) => r.name === spec.name);
  if (found) return api('PATCH', `/guilds/${GUILD_ID}/roles/${found.id}`, spec);
  return api('POST', `/guilds/${GUILD_ID}/roles`, spec);
}

async function ensureChannel(existing, spec, parentId = null) {
  const found = existing.find((c) => c.type === spec.type && c.name === spec.name && (parentId ? c.parent_id === parentId : true));
  const payload = { ...spec, ...(parentId ? { parent_id: parentId } : {}) };
  if (found) return api('PATCH', `/channels/${found.id}`, payload);
  return api('POST', `/guilds/${GUILD_ID}/channels`, payload);
}

async function upsertBotMessage(channelId, payload) {
  const msgs = await api('GET', `/channels/${channelId}/messages?limit=5`);
  const existing = Array.isArray(msgs) ? msgs.find((m) => m.author?.id === env.DISCORD_APP_ID) : null;
  if (existing) {
    await api('PATCH', `/channels/${channelId}/messages/${existing.id}`, payload);
    return;
  }
  await api('POST', `/channels/${channelId}/messages`, payload);
}

async function main() {
  const rolesBefore = await api('GET', `/guilds/${GUILD_ID}/roles`);
  await api('PATCH', `/guilds/${GUILD_ID}/roles/${GUILD_ID}`, { permissions: String(VIEW | HIST | CMD) });

  const founder = await ensureRole(rolesBefore, { name: '👑 Founder', color: 0xd4af37, hoist: true, mentionable: false, permissions: '8' });
  const gm = await ensureRole(rolesBefore, { name: '⚔️ Game Master', color: 0x38bdf8, hoist: true, mentionable: true, permissions: String(KICK | BAN | MANAGE_MSG | MUTE | MOVE | TIMEOUT | VIEW | SEND | EMBED | ATTACH | HIST | CONNECT | SPEAK | CMD) });
  const mod = await ensureRole(rolesBefore, { name: '💻 Developer', color: 0x34d399, hoist: true, mentionable: true, permissions: String(KICK | MANAGE_MSG | TIMEOUT | VIEW | SEND | EMBED | ATTACH | HIST | CONNECT | SPEAK | CMD) });
  const citizen = await ensureRole(rolesBefore, { name: '✨ Citizen', color: 0x94a3b8, hoist: false, mentionable: false, permissions: String(REACT | VIEW | SEND | EMBED | ATTACH | HIST | CONNECT | SPEAK | CMD) });

  const staffAllows = [founder, gm, mod].map((r) => owRole(r.id, VIEW | SEND | HIST | CONNECT | SPEAK | CMD, 0n));
  const gateOw = [owRole(GUILD_ID, VIEW | HIST, SEND | REACT), ...staffAllows];
  const readOnlyCitizenOw = [owRole(GUILD_ID, 0n, VIEW | SEND), owRole(citizen.id, VIEW | HIST, SEND), ...staffAllows];
  const chatCitizenOw = [owRole(GUILD_ID, 0n, VIEW), owRole(citizen.id, VIEW | SEND | HIST | REACT | EMBED | ATTACH | CMD, 0n), ...staffAllows];
  const voiceCitizenOw = [owRole(GUILD_ID, 0n, VIEW | CONNECT), owRole(citizen.id, VIEW | CONNECT | SPEAK, 0n), ...staffAllows];
  const staffOnlyOw = [owRole(GUILD_ID, 0n, VIEW), owRole(citizen.id, 0n, VIEW), ...staffAllows];

  const chBefore = await api('GET', `/guilds/${GUILD_ID}/channels`);
  const catGate = await ensureChannel(chBefore, { name: '⛩️ ARRIVAL GATE', type: 4, position: 0, permission_overwrites: gateOw });
  const chWelcome = await ensureChannel(chBefore, { name: '👋│welcome', type: 0, permission_overwrites: gateOw }, catGate.id);
  const chVerify = await ensureChannel(chBefore, { name: '🔐│verify', type: 0, permission_overwrites: gateOw }, catGate.id);

  const catImp = await ensureChannel(chBefore, { name: '📌 IMPORTANT', type: 4, position: 1, permission_overwrites: readOnlyCitizenOw });
  const chAnn = await ensureChannel(chBefore, { name: '📢│announcement', type: 0, permission_overwrites: readOnlyCitizenOw }, catImp.id);
  const chLink = await ensureChannel(chBefore, { name: '🔗│official-link', type: 0, permission_overwrites: readOnlyCitizenOw }, catImp.id);
  const chEvent = await ensureChannel(chBefore, { name: '🎁│event', type: 0, permission_overwrites: readOnlyCitizenOw }, catImp.id);
  const chFaq = await ensureChannel(chBefore, { name: '📖│gamer-faq', type: 0, permission_overwrites: readOnlyCitizenOw }, catImp.id);
  const chPatch = await ensureChannel(chBefore, { name: '🛠️│patcher-guide', type: 0, permission_overwrites: readOnlyCitizenOw }, catImp.id);

  const catLounge = await ensureChannel(chBefore, { name: '💬 LOUNGE', type: 4, position: 2, permission_overwrites: chatCitizenOw });
  const chId = await ensureChannel(chBefore, { name: '💬│lounge-bahasa', type: 0, permission_overwrites: chatCitizenOw }, catLounge.id);
  const chEn = await ensureChannel(chBefore, { name: '💬│lounge-english', type: 0, permission_overwrites: chatCitizenOw }, catLounge.id);
  const chStream = await ensureChannel(chBefore, { name: '🎬│share-live-streaming', type: 0, permission_overwrites: chatCitizenOw }, catLounge.id);

  const catSup = await ensureChannel(chBefore, { name: '🛟 SUPPORT', type: 4, position: 3, permission_overwrites: chatCitizenOw });
  const chSup = await ensureChannel(chBefore, { name: '🎫│support', type: 0, permission_overwrites: readOnlyCitizenOw }, catSup.id);
  const chSug = await ensureChannel(chBefore, { name: '💡│suggestions', type: 0, permission_overwrites: chatCitizenOw }, catSup.id);
  const chBug = await ensureChannel(chBefore, { name: '🐛│bug-report', type: 0, permission_overwrites: chatCitizenOw }, catSup.id);

  const catVoice = await ensureChannel(chBefore, { name: '🔊 VOICE CHANNELS', type: 4, position: 4, permission_overwrites: voiceCitizenOw });
  const chLobby1 = await ensureChannel(chBefore, { name: '🔊 Lobby 1', type: 2, permission_overwrites: voiceCitizenOw }, catVoice.id);
  const chLobby2 = await ensureChannel(chBefore, { name: '🔊 Lobby 2', type: 2, permission_overwrites: voiceCitizenOw }, catVoice.id);

  const catStaff = await ensureChannel(chBefore, { name: '🔐 INTERNAL STAFF', type: 4, position: 5, permission_overwrites: staffOnlyOw });
  const chStaffChat = await ensureChannel(chBefore, { name: '🔒│staff-chat', type: 0, permission_overwrites: staffOnlyOw }, catStaff.id);
  const chAlerts = await ensureChannel(chBefore, { name: '🚨│auth-alerts', type: 0, permission_overwrites: staffOnlyOw }, catStaff.id);
  const chVerifyLogs = await ensureChannel(chBefore, { name: '📋│verify-logs', type: 0, permission_overwrites: staffOnlyOw }, catStaff.id);
  const chDevLogs = await ensureChannel(chBefore, { name: '⚙️│dev-logs', type: 0, permission_overwrites: staffOnlyOw }, catStaff.id);
  const chStaffVoice = await ensureChannel(chBefore, { name: '🔊 Staff Voice', type: 2, permission_overwrites: staffOnlyOw }, catStaff.id);

  for (const old of chBefore) {
    if (['Text Channels', 'Voice Channels', 'general', 'General'].includes(old.name)) {
      await api('DELETE', `/channels/${old.id}`).catch(() => {});
    }
  }

  const invite = await api('POST', `/channels/${chWelcome.id}/invites`, { max_age: 0, max_uses: 0, unique: false });
  const inviteUrl = `https://discord.gg/${invite.code}`;

  const hooks = await api('GET', `/channels/${chAlerts.id}/webhooks`);
  const hook = hooks.find((h) => h.name === 'Synaptix AuthServer Alerts') ?? (await api('POST', `/channels/${chAlerts.id}/webhooks`, { name: 'Synaptix AuthServer Alerts' }));
  if (hook?.url && fs.existsSync(tomlPath)) {
    const toml = fs.readFileSync(tomlPath, 'utf8');
    const updated = toml.replace(/discord_webhook_url\s*=\s*"[^"]*"/, `discord_webhook_url = "${hook.url}"`);
    fs.writeFileSync(tomlPath, updated, 'utf8');
  }

  await upsertBotMessage(chWelcome.id, {
    embeds: [{
      title: '⚔️ Welcome to Reforged Faith Online — Episode I: Ether of Heaven',
      description: [
        'Welcome to the official **Reforged Faith Online** community!\n*Selamat datang di komunitas resmi Reforged Faith Online!*',
        `To unlock all channels (**Important, Lounge, Support, & Voice**), please read and accept our **Terms & Conditions + 18+ Age Confirmation** in <#${chVerify.id}>.\n*Untuk membuka seluruh channel (Important, Lounge, Support, & Voice), silakan baca dan setujui Syarat & Ketentuan + Konfirmasi Usia 18+ di <#${chVerify.id}>.*`,
      ].join('\n\n'),
      color: 0xd4af37,
      footer: { text: 'Synaptix RF Online 4.15 • Ether of Heaven' },
    }],
  });

  await upsertBotMessage(chVerify.id, {
    embeds: [{
      title: '🔐 Smart Agreement — Terms & Conditions & 18+ Verification (v1.0)',
      description: [
        'By clicking the button below, you confirm and agree to all terms:\n*Dengan menekan tombol di bawah, Anda menyatakan setuju terhadap seluruh ketentuan berikut:*',
        '**1. 18+ Age Confirmation:** You are at least **18 years old** (or the legal adult age in your jurisdiction).\n*Konfirmasi Usia 18+: Anda berusia minimal 18 tahun atau usia dewasa yang sah secara hukum.*',
        '**2. Fair Play & Anti-Cheat:** Zero tolerance for cheats, bots, illegal macros, exploits, or dupes (monitored by SynaptixGuard & AuthServer).\n*Fair Play & Anti-Cheat: Dilarang keras memakai cheat, bot, macro ilegal, exploit, atau dupe (dipantau oleh SynaptixGuard & AuthServer).*',
        '**3. Account Security:** Enable **2FA** in the Launcher Security Hub and never share your password/PIN (Staff will never ask for your password).\n*Keamanan Akun: Aktifkan 2FA di Launcher Security Hub dan jangan bagikan password/PIN ke siapa pun (Staff tidak pernah meminta password).*',
        '**4. Community Conduct:** Respect all races (Bellato, Cora, Accretia). No hate speech, doxxing, RMT scams, or spam.\n*Etika Komunitas: Hormati seluruh ras (Bellato, Cora, Accretia). Dilarang SARA, doxxing, penipuan RMT, atau spam.*',
        '**5. Consent Record:** Clicking the button logs your Discord ID & UTC timestamp as acceptance of **T&C v1.0** and grants **@Citizen**.\n*Audit Persetujuan: Klik tombol akan mencatat Discord ID & waktu UTC Anda sebagai persetujuan T&C v1.0 dan memberikan role @Citizen.*',
      ].join('\n\n'),
      color: 0x34d399,
      footer: { text: 'Click below to accept & unlock the server • Klik di bawah untuk verifikasi' },
    }],
    components: [{
      type: 1,
      components: [{ type: 2, style: 3, custom_id: 'rfo_agree_18plus', label: '✅ I Agree to T&C & Confirm 18+' }],
    }],
  });

  await upsertBotMessage(chLink.id, {
    embeds: [{
      title: '🔗 Official Links — Reforged Faith Online',
      description: [
        `• **Permanent Discord Invite:** ${inviteUrl}\n*Undangan Discord Permanen: ${inviteUrl}*`,
        `• **Support Channel:** <#${chSup.id}>\n*Channel Bantuan: <#${chSup.id}>*`,
        '• **Official Launcher:** Use `SynaptixLauncher.exe` for auto-patch, Security Hub 2FA, & Dual-Engine launch.\n*Launcher Resmi: Gunakan SynaptixLauncher.exe untuk auto-patch, Security Hub 2FA, & peluncuran Dual-Engine.*',
      ].join('\n\n'),
      color: 0xd4af37,
    }],
  });

  await upsertBotMessage(chFaq.id, {
    embeds: [{
      title: '📖 Gamer FAQ & Schedule',
      description: [
        '• **Chip War Sessions:** **Morning · Afternoon · Night**\n*Sesi Chip War: Pagi · Siang · Malam*',
        '• **Dual-Engine Client:** Supports `RF_Online.bin` (32-bit Classic + Synaptix.dll) and `Reforged Faith Online.bin` (64-bit).\n*Client Dual-Engine: Mendukung RF_Online.bin (32-bit Classic + Synaptix.dll) dan Reforged Faith Online.bin (64-bit).*',
        '• **Bot Commands:** Use `/status` for live server status & `/chipwar` for the Chip War countdown.\n*Perintah Bot: Gunakan /status untuk status server live & /chipwar untuk hitung mundur Chip War.*',
      ].join('\n\n'),
      color: 0x38bdf8,
    }],
  });

  await upsertBotMessage(chPatch.id, {
    embeds: [{
      title: '🛠️ Patcher & Client Doctor Guide',
      description: [
        '**1.** Add your game folder to **Windows Defender / Antivirus Exclusions** so `Synaptix\\Synaptix.dll` is never quarantined.\n*Masukkan folder game ke Exclusion Windows Defender / Antivirus agar Synaptix\\Synaptix.dll tidak terkarantina.*',
        '**2.** If any file is corrupted, click **Verify / Repair** in the Launcher.\n*Jika ada berkas korup, klik Verify / Repair di Launcher.*',
        '**3.** Use **Settings -> Doctor** to inspect `RF_Online.bin` / `Synaptix.dll` and clean old logs.\n*Gunakan Settings -> Doctor untuk cek RF_Online.bin / Synaptix.dll dan membersihkan log lama.*',
        '**4.** If patching pauses while the game is open, click **Close Game & Retry** directly in the Launcher.\n*Jika patch tertahan karena game masih berjalan, klik Close Game & Retry langsung dari Launcher.*',
      ].join('\n\n'),
      color: 0xf59e0b,
    }],
  });

  const state = {
    guildId: GUILD_ID,
    inviteUrl,
    roles: { founder: founder.id, gameMaster: gm.id, developer: mod.id, citizen: citizen.id },
    channels: {
      welcome: chWelcome.id, verify: chVerify.id, announcement: chAnn.id, officialLink: chLink.id,
      event: chEvent.id, gamerFaq: chFaq.id, patcherGuide: chPatch.id, loungeBahasa: chId.id,
      loungeEnglish: chEn.id, shareStream: chStream.id, support: chSup.id, suggestions: chSug.id,
      bugReport: chBug.id, lobby1: chLobby1.id, lobby2: chLobby2.id, staffChat: chStaffChat.id,
      authAlerts: chAlerts.id, verifyLogs: chVerifyLogs.id, devLogs: chDevLogs.id, staffVoice: chStaffVoice.id,
    },
  };
  fs.writeFileSync(statePath, JSON.stringify(state, null, 2), 'utf8');
  console.log(`SETUP_OK: Invite=${inviteUrl} Channels=${Object.keys(state.channels).length} Roles=4 WebhookWired=${Boolean(hook?.url)}`);
}

main().catch((err) => { console.error(err); process.exit(1); });
