<script lang="ts">
  import { untrack } from 'svelte';
  import type { AccountRecordSummary, BanRecordSummary } from '../types';
  import { errorText, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';
  import AccountDetailModal from './AccountDetailModal.svelte';

  interface Props {
    api: AuthApiClient;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let { api, onNotify }: Props = $props();

  const PERMANENT = 999;
  const MIN_PASSWORD = 6;

  let query = $state('');
  let accounts = $state<AccountRecordSummary[]>([]);
  let bans = $state<BanRecordSummary[]>([]);
  let selectedAccount = $state<AccountRecordSummary | null>(null);

  let newPlayerId = $state('');
  let newPlayerPw = $state('');
  let newStaffId = $state('!gm');
  let newStaffPw = $state('');
  let newStaffGrade = $state(4);

  let banTarget = $state<AccountRecordSummary | null>(null);
  let banPreset = $state('24');
  let banCustomHours = $state(48);
  let banReason = $state('');

  async function refresh() {
    try {
      const [a, b] = await Promise.all([
        api.request<AccountRecordSummary[]>(`/api/v1/accounts?q=${encodeURIComponent(query)}`),
        api.request<BanRecordSummary[]>('/api/v1/bans'),
      ]);
      accounts = a;
      bans = b;
      if (selectedAccount) {
        const updated = a.find((x) => x.serial === selectedAccount?.serial);
        if (updated) selectedAccount = updated;
      }
      if (banTarget) {
        banTarget = a.find((x) => x.serial === banTarget?.serial) ?? banTarget;
      }
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  // Load once per API connection; typing in the search box does not trigger a request.
  $effect(() => {
    api;
    untrack(refresh);
  });

  function passwordProblem(pw: string): string | null {
    if (pw.length < MIN_PASSWORD || pw.length > 64) return `Password must be ${MIN_PASSWORD}-64 characters`;
    return null;
  }

  async function createPlayer() {
    const problem = !newPlayerId.trim() ? 'Account ID is required' : passwordProblem(newPlayerPw);
    if (problem) {
      onNotify(problem, true);
      return;
    }
    try {
      const res = await api.request<{ serial: number }>('/api/v1/accounts/player', {
        method: 'POST',
        body: JSON.stringify({ account_id: newPlayerId.trim(), password: newPlayerPw, is_adult: true }),
      });
      onNotify(`Created player '${newPlayerId.trim()}' (serial=${res.serial})`);
      newPlayerId = '';
      newPlayerPw = '';
      await refresh();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function createStaff() {
    const problem = !newStaffId.trim() ? 'Staff ID is required' : passwordProblem(newStaffPw);
    if (problem) {
      onNotify(problem, true);
      return;
    }
    const ok = await confirmAction({
      title: `Create staff account ${newStaffId.trim()}?`,
      message: `Creates a GM account with grade ${Number(newStaffGrade)}. Staff accounts can only sign in from the Dev-Guard IP whitelist.`,
      confirmLabel: 'Create staff account',
    });
    if (!ok) return;
    try {
      const res = await api.request<{ serial: number }>('/api/v1/accounts/staff', {
        method: 'POST',
        body: JSON.stringify({
          account_id: newStaffId.trim(),
          password: newStaffPw,
          grade: Number(newStaffGrade),
        }),
      });
      onNotify(`Created staff '${newStaffId.trim()}' (serial=${res.serial})`);
      newStaffPw = '';
      await refresh();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  function banHours(): number {
    return banPreset === 'custom' ? Math.trunc(Number(banCustomHours)) : Number(banPreset);
  }

  function describeHours(h: number): string {
    if (h === PERMANENT) return 'permanently';
    if (h % 24 === 0) return `for ${h / 24} day(s)`;
    return `for ${h} hour(s)`;
  }

  async function addBan() {
    if (!banTarget) {
      onNotify('Choose an account from the directory first (Ban button)', true);
      return;
    }
    const hours = banHours();
    if (!Number.isFinite(hours) || hours <= 0) {
      onNotify('Ban duration must be at least 1 hour', true);
      return;
    }
    if (!banReason.trim()) {
      onNotify('A ban reason is required', true);
      return;
    }
    const target = banTarget;
    const ok = await confirmAction({
      title: `Ban ${target.account_id}?`,
      message: `Bans account '${target.account_id}' (serial ${target.serial}) ${describeHours(hours)} and disconnects it if online.\nReason: ${banReason.trim()}`,
      confirmLabel: 'Ban & kick',
      danger: true,
    });
    if (!ok) return;
    try {
      await api.request('/api/v1/bans', {
        method: 'POST',
        body: JSON.stringify({
          account_serial: target.serial,
          period_hours: hours,
          kind: 0,
          reason: banReason.trim(),
          writer: 'AuthPanel',
          kick_if_online: true,
        }),
      });
      onNotify(`Banned ${target.account_id} ${describeHours(hours)}`);
      banTarget = null;
      banReason = '';
      await refresh();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function unban(b: BanRecordSummary) {
    const name = b.account_id ?? `serial ${b.account_serial}`;
    const ok = await confirmAction({
      title: `Unban ${name}?`,
      message: `Lifts the ban on ${name}. Original reason: ${b.reason || '(none)'}`,
      confirmLabel: 'Unban',
    });
    if (!ok) return;
    try {
      await api.request(`/api/v1/bans/${b.account_serial}`, { method: 'DELETE' });
      onNotify(`Unbanned ${name}`);
      await refresh();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }
</script>

<div class="stack">
  <div class="split-auto">
    <div class="card stack">
      <div class="emphasis">Create Player Account</div>
      <label class="field">
        Account ID (1-12 letters or digits)
        <input class="input" bind:value={newPlayerId} maxlength="12" autocomplete="off" />
      </label>
      <label class="field">
        Password ({MIN_PASSWORD}-64 characters)
        <input class="input" type="password" bind:value={newPlayerPw} maxlength="64" autocomplete="new-password" />
      </label>
      <button class="btn btn-accent" onclick={createPlayer}>Create Player</button>
    </div>

    <div class="card stack">
      <div class="emphasis">Create GM / Staff Account</div>
      <label class="field">
        Staff ID (starts with "!", e.g. !admin)
        <input class="input" bind:value={newStaffId} maxlength="12" autocomplete="off" />
      </label>
      <div class="actions">
        <label class="field grow">
          Password ({MIN_PASSWORD}-64 characters)
          <input class="input" type="password" bind:value={newStaffPw} maxlength="64" autocomplete="new-password" />
        </label>
        <label class="field control-short">
          GM grade
          <select class="select" bind:value={newStaffGrade}>
            <option value={1}>1 (lowest)</option>
            <option value={2}>2</option>
            <option value={3}>3</option>
            <option value={4}>4 (highest)</option>
          </select>
        </label>
      </div>
      <button class="btn btn-accent" onclick={createStaff}>Create Staff</button>
    </div>

    <div class="card stack">
      <div class="emphasis">Ban Account</div>
      <div class="field">
        Account
        <div class="mono selectable text-small text-primary text-line">
          {#if banTarget}
            {banTarget.account_id} (serial {banTarget.serial})
          {:else}
            <span class="text-muted">Press "Ban" on a row in the directory below</span>
          {/if}
        </div>
      </div>
      <div class="actions">
        <label class="field grow">
          Duration
          <select class="select" bind:value={banPreset}>
            <option value="1">1 hour</option>
            <option value="24">1 day</option>
            <option value="72">3 days</option>
            <option value="168">7 days</option>
            <option value="720">30 days</option>
            <option value={String(PERMANENT)}>Permanent</option>
            <option value="custom">Custom...</option>
          </select>
        </label>
        {#if banPreset === 'custom'}
          <label class="field control-short">
            Hours
            <input class="input" type="number" min="1" bind:value={banCustomHours} />
          </label>
        {/if}
      </div>
      <label class="field">
        Reason (shown to the player)
        <input class="input" bind:value={banReason} maxlength="120" />
      </label>
      <button class="btn btn-danger" disabled={!banTarget} onclick={addBan}>Ban & Kick</button>
    </div>
  </div>

  <div class="split-wide">
    <div class="card stack">
      <div class="section-bar">
        <span class="emphasis">Account Directory</span>
        <div class="actions">
          <input
            class="input"
            aria-label="Search accounts by ID or serial"
            placeholder="Search ID or serial..."
            bind:value={query}
            onkeydown={(e) => e.key === 'Enter' && refresh()}
          />
          <button class="btn" onclick={refresh}>Search</button>
        </div>
      </div>
      <div class="table-scroll">
        <table>
          <thead><tr><th>Serial</th><th>ID</th><th>Role</th><th>Status</th><th>Action</th></tr></thead>
          <tbody>
            {#if accounts.length === 0}
              <tr><td colspan="5" class="empty-state">No accounts match (showing at most 100)</td></tr>
            {/if}
            {#each accounts as a (a.serial)}
              <tr>
                <td class="mono">{a.serial}</td>
                <td class="mono">{a.account_id}</td>
                <td>{a.is_staff ? `Staff (G${a.grade})` : 'Player'}</td>
                <td><span class={`badge ${a.is_banned ? 'badge-danger' : 'badge-ok'}`}>{a.is_banned ? 'BANNED' : 'ACTIVE'}</span></td>
                <td class="actions">
                  <button class="btn btn-accent" onclick={() => (selectedAccount = a)}>Manage / Wallet</button>
                  <button class="btn btn-danger" onclick={() => (banTarget = a)}>Ban</button>
                </td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    </div>

    <div class="card stack">
      <div class="emphasis">Active Bans ({bans.length})</div>
      <div class="table-scroll">
        <table>
          <thead><tr><th>Account</th><th>Reason</th><th>Period</th><th>Since (UTC)</th><th>Action</th></tr></thead>
          <tbody>
            {#if bans.length === 0}
              <tr><td colspan="5" class="empty-state">No active bans</td></tr>
            {/if}
            {#each bans as b (b.account_serial)}
              <tr>
                <td class="mono">{b.account_id ?? '?'} <span class="text-muted">#{b.account_serial}</span></td>
                <td>{b.kind === 1 ? '[chat mute] ' : ''}{b.reason}</td>
                <td class="mono">{b.period_hours === PERMANENT ? 'Permanent' : `${b.period_hours}h`}</td>
                <td class="mono">{b.start_date}</td>
                <td><button class="btn btn-ok" onclick={() => unban(b)}>Unban</button></td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    </div>
  </div>
</div>

{#if selectedAccount}
  <AccountDetailModal
    account={selectedAccount}
    {api}
    onClose={() => (selectedAccount = null)}
    {onNotify}
    onUpdated={refresh}
  />
{/if}
