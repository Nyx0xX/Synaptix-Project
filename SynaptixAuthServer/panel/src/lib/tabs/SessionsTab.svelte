<script lang="ts">
  import type { SessionSnapshot } from '../types';
  import { errorText, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';

  interface Props {
    sessions: SessionSnapshot[];
    api: AuthApiClient;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let { sessions, api, onNotify }: Props = $props();
  let search = $state('');
  let muteHours = $state(24);

  let filtered = $derived(
    sessions.filter((s) => {
      const q = search.trim().toLowerCase();
      if (!q) return true;
      return (
        s.account_id.toLowerCase().includes(q) ||
        String(s.account_serial).includes(q) ||
        s.client_ip.includes(q) ||
        (s.masked_hwid ?? '').toLowerCase().includes(q) ||
        (s.char_name ?? '').toLowerCase().includes(q)
      );
    })
  );

  async function kick(s: SessionSnapshot) {
    const ok = await confirmAction({
      title: `Kick ${s.account_id}?`,
      message: `Disconnects account '${s.account_id}' (serial ${s.account_serial}) now. The player can sign in again straight away.`,
      confirmLabel: 'Kick',
      danger: true,
    });
    if (!ok) return;
    try {
      await api.request(`/api/v1/sessions/${s.account_serial}/kick`, { method: 'POST' });
      onNotify(`Kicked ${s.account_id}`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function mute(s: SessionSnapshot) {
    const hours = Math.trunc(Number(muteHours));
    if (!Number.isFinite(hours) || hours <= 0) {
      onNotify('Mute duration must be at least 1 hour', true);
      return;
    }
    try {
      await api.request(`/api/v1/sessions/${s.account_serial}/mute`, {
        method: 'POST',
        body: JSON.stringify({ hours }),
      });
      onNotify(`Chat-muted ${s.account_id} for ${hours}h`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function banAndKick(s: SessionSnapshot) {
    const ok = await confirmAction({
      title: `Permanently ban ${s.account_id}?`,
      message: `Bans account '${s.account_id}' (serial ${s.account_serial}) with no expiry and disconnects it now.\nFor a timed ban or a custom reason, use Accounts & Bans instead.`,
      confirmLabel: 'Ban permanently',
      danger: true,
    });
    if (!ok) return;
    try {
      await api.request('/api/v1/bans', {
        method: 'POST',
        body: JSON.stringify({
          account_serial: s.account_serial,
          period_hours: 999,
          kind: 0,
          reason: 'Banned by Operator',
          writer: 'AuthPanel',
          kick_if_online: true,
        }),
      });
      onNotify(`Banned & kicked ${s.account_id}`);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }
</script>

<div class="card stack">
  <div class="section-bar">
    <input class="input control-wide" aria-label="Filter sessions" placeholder="Filter by account, serial, character, IP..." bind:value={search} />
    <label class="actions text-small text-secondary">
      Mute duration
      <select class="select" bind:value={muteHours}>
        <option value={1}>1 hour</option>
        <option value={6}>6 hours</option>
        <option value={24}>24 hours</option>
        <option value={72}>3 days</option>
        <option value={168}>7 days</option>
      </select>
    </label>
    <span class="text-small text-secondary">Showing {filtered.length} of {sessions.length} active session(s)</span>
  </div>

  <div class="table-scroll">
    <table>
      <thead>
        <tr>
          <th>Serial</th>
          <th>Account</th>
          <th>Phase</th>
          <th>World</th>
          <th>Character</th>
          <th>IP Address</th>
          <th>HWID</th>
          <th>Grade</th>
          <th>Actions</th>
        </tr>
      </thead>
      <tbody>
        {#if filtered.length === 0}
          <tr><td colspan="9" class="empty-state">No matching active sessions</td></tr>
        {:else}
          {#each filtered as s (s.account_serial)}
            <tr>
              <td class="mono">{s.account_serial}</td>
              <td class="mono emphasis">{s.account_id}</td>
              <td>
                <span class={`badge ${s.phase === 'InWorld' ? 'badge-ok' : s.phase === 'Handover' ? 'badge-warn' : 'badge-info'}`}>
                  {s.phase}
                </span>
              </td>
              <td class="mono">{s.world_code !== null ? `W${s.world_code}` : '-'}</td>
              <td>{s.char_name ? `${s.char_name} (Lv.${s.level})` : '-'}</td>
              <td class="mono">{s.client_ip}</td>
              <td class="mono text-caption">{s.masked_hwid ?? '—'}</td>
              <td>{s.user_dgr > 0 ? `GM-${s.user_dgr}` : 'Player'}</td>
              <td class="actions">
                <button class="btn" onclick={() => mute(s)}>Mute</button>
                <button class="btn btn-danger" onclick={() => kick(s)}>Kick</button>
                <button class="btn btn-danger" onclick={() => banAndKick(s)}>Ban</button>
              </td>
            </tr>
          {/each}
        {/if}
      </tbody>
    </table>
  </div>
</div>
