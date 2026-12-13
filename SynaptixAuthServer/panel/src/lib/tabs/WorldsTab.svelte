<script lang="ts">
  import type { WorldSnapshot } from '../types';
  import { errorText, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';

  interface Props {
    worlds: WorldSnapshot[];
    api: AuthApiClient;
    connected: boolean;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let { worlds, api, connected, onNotify }: Props = $props();
  let msgByWorld = $state<Record<number, string>>({});
  let noticeWorldCode = $state<string>('all');
  let noticeMessage = $state('');
  let noticeBusy = $state(false);
  let adding = $state(false);
  let savingWorld = $state(false);
  let addError = $state('');
  let worldName = $state('');
  let gateIp = $state('');
  let gatePort = $state<number | undefined>(27780);
  let dbName = $state('');
  let dbIp = $state('');

  const duplicate = $derived(
    worlds.some((w) => w.name.toLowerCase() === worldName.trim().toLowerCase())
      ? 'A world with this name already exists.'
      : worlds.some((w) => w.gate_ip === gateIp.trim() && w.gate_port === gatePort)
        ? 'A world with this game gate already exists.'
        : ''
  );

  async function addWorld(e: SubmitEvent) {
    e.preventDefault();
    if (!connected || savingWorld || duplicate || !gatePort) return;
    savingWorld = true;
    addError = '';
    try {
      const result = await api.request<{ code: number; name: string }>('/api/v1/worlds', {
        method: 'POST',
        body: JSON.stringify({
          name: worldName.trim(),
          gate: `${gateIp.trim()}:${gatePort}`,
          db_name: dbName.trim(),
          db_ip: dbIp.trim(),
        }),
      });
      onNotify(`World #${result.code} (${result.name}) saved. Waiting for ZoneServer registration.`);
      adding = false;
      worldName = gateIp = dbName = dbIp = '';
      gatePort = 27780;
    } catch (e) {
      addError = errorText(e);
    } finally {
      savingWorld = false;
    }
  }

  async function toggleService(code: number, next: boolean) {
    try {
      await api.request(`/api/v1/worlds/${code}/service`, {
        method: 'POST',
        body: JSON.stringify({ service: next }),
      });
      onNotify(`World ${code} service -> ${next ? 'OPEN' : 'PAUSED'}`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function kickAll(w: WorldSnapshot) {
    const code = w.code;
    const ok = await confirmAction({
      title: `Kick everyone from ${w.name}?`,
      message: `Disconnects all ${w.online_users} player(s) currently in world #${w.code} (${w.name}).`,
      confirmLabel: 'Kick all players',
      danger: true,
      typeToConfirm: 'KICK',
    });
    if (!ok) return;
    try {
      await api.request(`/api/v1/worlds/${code}/kick-all`, { method: 'POST' });
      onNotify(`Kick-all sent to world ${code}`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function sendWorldMsg(code: number) {
    const msg = (msgByWorld[code] ?? '').trim();
    if (!msg) return;
    try {
      await api.request('/api/v1/worlds/broadcast', {
        method: 'POST',
        body: JSON.stringify({ world_code: code, message: msg }),
      });
      msgByWorld[code] = '';
      onNotify(`Broadcast sent to World ${code}`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function sendGmNotice() {
    const message = noticeMessage.trim();
    if (!message) return;
    noticeBusy = true;
    try {
      const world_code = noticeWorldCode === 'all' ? null : Number(noticeWorldCode);
      const res = await api.request<{ sent_to: number }>('/api/v1/worlds/broadcast', {
        method: 'POST',
        body: JSON.stringify({ world_code, message }),
      });
      noticeMessage = '';
      onNotify(`GM Notice sent to ${res.sent_to} world(s)`);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      noticeBusy = false;
    }
  }
</script>

<div class="stack">
  <section class="card stack" aria-labelledby="world-registry-title">
    <div class="section-bar">
      <div>
        <h2 class="card-title" id="world-registry-title">World Registry</h2>
        <p class="text-small text-muted">{worlds.length} configured · ZoneServers register by name</p>
      </div>
      <button class="btn btn-accent" aria-expanded={adding} aria-controls="add-world-form"
        disabled={!connected || savingWorld} onclick={() => { adding = !adding; addError = ''; }}>
        {adding ? 'Close form' : 'Add World'}
      </button>
    </div>
    <form id="add-world-form" class="stack" hidden={!adding} onsubmit={addWorld}>
      <p class="text-small text-secondary">Use the exact ZoneServer <span class="mono">WorldName</span>. The game gate is the IPv4 address and port players connect to, not the private AuthServer port.</p>
      <div class="split-three">
        <label class="field">World name
          <input class="input" placeholder="RF ETHER" maxlength="32" required bind:value={worldName} />
        </label>
        <label class="field">Game gate IPv4
          <input class="input mono" maxlength="15" required bind:value={gateIp} spellcheck={false} />
        </label>
        <label class="field">Game gate port
          <input class="input mono" type="number" min="1" max="65535" required bind:value={gatePort} />
        </label>
      </div>
      <div class="split-even">
        <label class="field">World database name
          <input class="input mono" placeholder="RF_World_Ether" maxlength="31" required bind:value={dbName} spellcheck={false} />
        </label>
        <label class="field">World database host
          <input class="input mono" placeholder="127.0.0.1" maxlength="16" required bind:value={dbIp} spellcheck={false} />
        </label>
      </div>
      <div class="section-bar">
        <p class="text-caption text-muted">The ZoneServer uses these database settings; AuthServer does not connect to the world database.</p>
        <button class="btn btn-accent" type="submit" disabled={savingWorld || !connected || !!duplicate}>
          {savingWorld ? 'Saving...' : 'Save World'}
        </button>
      </div>
      {#if duplicate || addError}
        <p class="text-danger selectable" role="alert">{duplicate || addError}</p>
      {/if}
    </form>
  </section>
  <!-- In-Game GM Notice Broadcast Form -->
  <div class="card stack">
    <div class="emphasis">In-Game GM Notice Broadcast</div>
    <div class="actions">
      <select class="select" aria-label="Target world" bind:value={noticeWorldCode}>
        <option value="all">All Open Worlds</option>
        {#each worlds as w (w.code)}
          <option value={String(w.code)}>#{w.code} {w.name} ({w.open ? 'OPEN' : 'OFFLINE'})</option>
        {/each}
      </select>
      <input
        class="input grow control-flex"
        placeholder="Enter in-game GM notice message..."
        aria-label="GM notice message"
        bind:value={noticeMessage}
        onkeydown={(e) => e.key === 'Enter' && sendGmNotice()}
      />
      <button
        class="btn btn-accent"
        disabled={noticeBusy || !noticeMessage.trim() || worlds.length === 0}
        onclick={sendGmNotice}
      >
        {noticeBusy ? 'Sending...' : 'Send GM Notice'}
      </button>
    </div>
  </div>

  {#if worlds.length === 0}
    <div class="card text-muted">No worlds configured or daemon offline.</div>
  {:else}
    {#each worlds as w (w.code)}
      <div class="card stack">
        <div class="section-bar">
          <div class="actions">
            <span class="mono emphasis text-accent">#{w.code}</span>
            <span class="card-title">{w.name}</span>
            <span class={`badge ${w.open ? 'badge-ok' : 'badge-muted'}`}>{w.open ? 'CONNECTED' : 'OFFLINE'}</span>
            {#if w.open}
              <span class={`badge ${w.service ? 'badge-info' : 'badge-warn'}`}>{w.service ? 'SERVICE ON' : 'SERVICE PAUSED'}</span>
            {/if}
          </div>
          <div class="actions">
            <button class="btn" disabled={!w.open} onclick={() => toggleService(w.code, !w.service)}>
              {w.service ? 'Pause Service' : 'Resume Service'}
            </button>
            <button class="btn btn-danger" disabled={!w.open} onclick={() => kickAll(w)}>
              Kick All Players
            </button>
          </div>
        </div>

        <div class="world-metrics">
          <div>Gate: <span class="mono text-primary">{w.gate_port ? `${w.gate_ip}:${w.gate_port}` : 'Awaiting registration'}</span></div>
          <div>World DB: <span class="mono text-primary">{w.db_name} @ {w.db_ip}</span></div>
          <div>Online: <b class="text-primary">{w.online_users}</b> / {w.max_users}</div>
          <div>Last Ping: <span class="mono">{w.last_ping_ms_ago !== null ? `${w.last_ping_ms_ago} ms` : 'N/A'}</span></div>
        </div>

        <div class="actions">
          <input
            class="input grow"
            placeholder={`Send announcement to ${w.name}...`}
            aria-label={`Announcement for ${w.name}`}
            bind:value={msgByWorld[w.code]}
            disabled={!w.open}
          />
          <button class="btn btn-accent" disabled={!w.open} onclick={() => sendWorldMsg(w.code)}>Send</button>
        </div>
      </div>
    {/each}
  {/if}
</div>
