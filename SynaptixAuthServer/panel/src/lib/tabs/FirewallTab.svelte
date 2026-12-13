<script lang="ts">
  import type { DbIpBlockEntry, FirewallSnapshot } from '../types';
  import { errorText, type AuthApiClient } from '../api';

  interface Props {
    firewall: FirewallSnapshot | null;
    api: AuthApiClient;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  let { firewall, api, onNotify }: Props = $props();

  let newBanIp = $state('');
  let newWhitelist = $state('');
  let newDevCidr = $state('');

  // Persistent DB IP Blocklist
  let dbBlocks = $state<DbIpBlockEntry[]>([]);
  let dbLoading = $state(false);
  let dbIpCidr = $state('');
  let dbReason = $state('');
  let dbExpiresHours = $state('0');

  async function callFw(path: string, method: 'POST' | 'DELETE', body: Record<string, string>, okMsg: string) {
    try {
      await api.request(path, { method, body: JSON.stringify(body) });
      onNotify(okMsg);
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function loadDbBlocks() {
    dbLoading = true;
    try {
      const res = await api.request<DbIpBlockEntry[] | { blocks: DbIpBlockEntry[] }>('/api/v1/firewall/db-blocks');
      dbBlocks = Array.isArray(res) ? res : (res.blocks ?? []);
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      dbLoading = false;
    }
  }

  $effect(() => {
    loadDbBlocks();
  });

  async function addDbBlock() {
    const ip_cidr = dbIpCidr.trim();
    if (!ip_cidr) return;
    const hours = Number(dbExpiresHours);
    const expires_hours = Number.isFinite(hours) && hours > 0 ? hours : null;
    try {
      await api.request('/api/v1/firewall/db-blocks', {
        method: 'POST',
        body: JSON.stringify({
          ip_cidr,
          reason: dbReason.trim() || 'Panel block',
          expires_hours,
        }),
      });
      dbIpCidr = '';
      dbReason = '';
      onNotify(`Added DB block for ${ip_cidr}`);
      await loadDbBlocks();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }

  async function removeDbBlock(ip_cidr: string) {
    try {
      await api.request('/api/v1/firewall/db-blocks', {
        method: 'DELETE',
        body: JSON.stringify({ ip_cidr }),
      });
      onNotify(`Removed DB block for ${ip_cidr}`);
      await loadDbBlocks();
    } catch (e) {
      onNotify(errorText(e), true);
    }
  }
</script>

<div class="stack">
  <div class="split-three">
    <div class="card stack">
      <div class="emphasis">Runtime Blocked IPs ({firewall?.blocked_ips.length ?? 0})</div>
      <div class="actions">
        <input class="input grow" aria-label="IP address to block" placeholder="e.g. 203.0.113.5" bind:value={newBanIp} />
        <button class="btn btn-danger" onclick={() => { callFw('/api/v1/firewall/ban-ip', 'POST', { ip: newBanIp }, `Blocked ${newBanIp}`); newBanIp = ''; }}>Ban IP</button>
      </div>
      <div class="stack-tight rule-list">
        {#each firewall?.blocked_ips ?? [] as ip}
          <div class="section-bar rule-row">
            <span class="mono">{ip}</span>
            <button class="btn" onclick={() => callFw('/api/v1/firewall/ban-ip', 'DELETE', { ip }, `Unblocked ${ip}`)}>Remove</button>
          </div>
        {/each}
      </div>
      {#if (firewall?.temp_bans.length ?? 0) > 0}
        <div class="emphasis hint-spacing">Active Auto-Temp-Bans</div>
        {#each firewall?.temp_bans ?? [] as tb}
          <div class="section-bar rule-row">
            <span class="mono">{tb.ip} ({tb.remaining_secs}s)</span>
            <button class="btn" onclick={() => callFw('/api/v1/firewall/ban-ip', 'DELETE', { ip: tb.ip }, `Cleared ${tb.ip}`)}>Clear</button>
          </div>
        {/each}
      {/if}
    </div>

    <div class="card stack">
      <div class="emphasis">TrafficGuard Bypass Whitelist</div>
      <div class="actions">
        <input class="input grow" aria-label="Whitelist IP or CIDR" placeholder="IP or CIDR (e.g. 127.0.0.1/32)" bind:value={newWhitelist} />
        <button class="btn btn-accent" onclick={() => { callFw('/api/v1/firewall/whitelist', 'POST', { cidr: newWhitelist }, `Whitelisted ${newWhitelist}`); newWhitelist = ''; }}>Add</button>
      </div>
      <div class="stack-tight rule-list">
        {#each firewall?.whitelist_cidrs ?? [] as cidr}
          <div class="section-bar rule-row">
            <span class="mono">{cidr}</span>
            <button class="btn" onclick={() => callFw('/api/v1/firewall/whitelist', 'DELETE', { cidr }, `Removed ${cidr}`)}>Remove</button>
          </div>
        {/each}
      </div>
    </div>

    <div class="card stack">
      <div class="emphasis">Dev-Account (`!`) Allowed CIDRs</div>
      <div class="text-caption text-muted">
        Blocks `!` GM/Staff logins from any IP outside this list.
      </div>
      <div class="actions">
        <input class="input grow" aria-label="Dev-Guard IP or CIDR" placeholder="e.g. 127.0.0.1/32" bind:value={newDevCidr} />
        <button class="btn btn-accent" onclick={() => { callFw('/api/v1/firewall/dev-cidr', 'POST', { cidr: newDevCidr }, `Added Dev CIDR ${newDevCidr}`); newDevCidr = ''; }}>Add</button>
      </div>
      <div class="stack-tight rule-list">
        {#each firewall?.dev_allowed_cidrs ?? [] as cidr}
          <div class="section-bar rule-row">
            <span class="mono">{cidr}</span>
            <button class="btn" onclick={() => callFw('/api/v1/firewall/dev-cidr', 'DELETE', { cidr }, `Removed Dev CIDR ${cidr}`)}>Remove</button>
          </div>
        {/each}
      </div>
    </div>
  </div>

  <!-- Persistent DB IP Blocklist -->
  <div class="card stack">
    <div class="section-bar">
      <div class="emphasis">Persistent DB IP Blocklist ({dbBlocks.length})</div>
      <button class="btn" disabled={dbLoading} onclick={loadDbBlocks}>
        {dbLoading ? 'Loading...' : 'Refresh'}
      </button>
    </div>

    <div class="actions">
      <input class="input mono control-medium" aria-label="Database block IP or CIDR" placeholder="IP or CIDR (e.g. 198.51.100.0/24)" bind:value={dbIpCidr} />
      <input class="input grow control-flex" aria-label="Block reason" placeholder="Reason" bind:value={dbReason} />
      <input class="input mono control-short" type="number" min="0" aria-label="Expiry in hours, 0 for permanent" placeholder="Hours (0 = perm)" bind:value={dbExpiresHours} />
      <button class="btn btn-danger" disabled={!dbIpCidr.trim()} onclick={addDbBlock}>Add DB Block</button>
    </div>

    <div class="table-scroll">
      <table>
        <thead>
          <tr>
            <th>IP / CIDR</th>
            <th>Reason</th>
            <th>Expires</th>
            <th>Created</th>
            <th class="text-right">Action</th>
          </tr>
        </thead>
        <tbody>
          {#if dbBlocks.length === 0}
            <tr><td colspan="5" class="text-center text-muted">No persistent DB IP blocks</td></tr>
          {:else}
            {#each dbBlocks as row (row.ip_cidr)}
              <tr>
                <td class="mono">{row.ip_cidr}</td>
                <td>{row.reason}</td>
                <td class="mono">{row.expires_at ?? (row.expires_hours ? `${row.expires_hours}h` : 'Permanent')}</td>
                <td class="mono text-caption">{row.created_at ?? '—'}</td>
                <td class="text-right">
                  <button class="btn btn-danger" onclick={() => removeDbBlock(row.ip_cidr)}>Remove</button>
                </td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    </div>
  </div>
</div>
