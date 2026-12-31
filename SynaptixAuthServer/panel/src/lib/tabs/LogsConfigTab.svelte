<script lang="ts">
  import type { LogEntry } from '../types';

  interface Props {
    logs: LogEntry[];
    apiUrl: string;
    apiToken: string;
    hostedWeb?: boolean;
    onUpdateConnection: (url: string, token: string) => void;
  }

  let { logs, apiUrl, apiToken, hostedWeb = false, onUpdateConnection }: Props = $props();

  let levelFilter = $state('ALL');
  let urlInput = $state('');
  let tokenInput = $state('');

  $effect(() => {
    urlInput = apiUrl;
    tokenInput = apiToken;
  });

  let filtered = $derived(
    logs.filter((l) => levelFilter === 'ALL' || l.level === levelFilter)
  );
</script>

<div class="stack">
  <div class="card stack">
    <h2 class="card-title">Daemon Connection</h2>
    {#if hostedWeb}
      <div class="section-bar">
        <div class="text-caption text-secondary">
          Hosted Web Mode (<span class="mono">{apiUrl}</span>) — authenticated via <span class="mono">reforgedfaith.id</span> owner session (bearer token injected server-side).
        </div>
        <button class="btn btn-accent" type="button" onclick={() => onUpdateConnection(apiUrl, '')}>Reconnect</button>
      </div>
    {:else}
      <form class="connection-fields" onsubmit={(e) => { e.preventDefault(); onUpdateConnection(urlInput, tokenInput); }}>
        <label class="field">API URL
          <input class="input mono" bind:value={urlInput} placeholder="http://127.0.0.1:28080" spellcheck={false} />
        </label>
        <label class="field">API bearer token
          <input class="input mono" type="password" bind:value={tokenInput} placeholder="Bearer token" autocomplete="off" />
        </label>
        <button class="btn btn-accent" type="submit">Reconnect</button>
      </form>
    {/if}
  </div>

  <div class="card stack">
    <div class="section-bar">
      <h2 class="card-title">Live Event Stream</h2>
      <label class="field">Log level
        <select class="select" bind:value={levelFilter}>
          <option value="ALL">All levels</option>
          <option value="INFO">Info</option>
          <option value="AUDIT">Audit</option>
          <option value="WARN">Warning</option>
          <option value="ERROR">Error</option>
        </select>
      </label>
    </div>
    <div class="table-scroll">
      <table>
        <thead><tr><th>Timestamp</th><th>Level</th><th>Category</th><th>Message</th></tr></thead>
        <tbody>
          {#each filtered as entry}
            <tr>
              <td class="mono nowrap">{entry.timestamp}</td>
              <td><span class="badge {entry.level === 'ERROR' ? 'badge-danger' : entry.level === 'AUDIT' ? 'badge-info' : entry.level === 'WARN' ? 'badge-warn' : 'badge-muted'}">{entry.level}</span></td>
              <td class="mono">{entry.category}</td>
              <td class="mono break-text">{entry.message}</td>
            </tr>
          {:else}
            <tr><td colspan="4" class="empty-state">{logs.length ? 'No events match this level.' : 'No events received yet.'}</td></tr>
          {/each}
        </tbody>
      </table>
    </div>
  </div>
</div>
