<script lang="ts">
  import type {
    BanHistoryRecord,
    MailOutboxEntry,
    PopulationLogRecord,
    PushCloseLogRecord,
    SessionLogRecord,
  } from '../types';
  import { errorText, type AuthApiClient } from '../api';

  interface Props {
    api: AuthApiClient;
    onNotify: (msg: string, isError?: boolean) => void;
  }

  type HistorySubTab = 'sessions' | 'bans' | 'push_closes' | 'population' | 'mail_outbox';

  let { api, onNotify }: Props = $props();

  let subTab = $state<HistorySubTab>('sessions');
  let query = $state('');
  let loading = $state(false);

  let sessionLogs = $state<SessionLogRecord[]>([]);
  let banHistory = $state<BanHistoryRecord[]>([]);
  let pushCloses = $state<PushCloseLogRecord[]>([]);
  let populationLogs = $state<PopulationLogRecord[]>([]);
  let mailOutbox = $state<MailOutboxEntry[]>([]);

  async function refresh() {
    loading = true;
    try {
      if (subTab === 'sessions') {
        sessionLogs = await api.request<SessionLogRecord[]>(
          `/api/v1/history/sessions?q=${encodeURIComponent(query)}&limit=100`
        );
      } else if (subTab === 'bans') {
        banHistory = await api.request<BanHistoryRecord[]>(
          `/api/v1/history/bans?q=${encodeURIComponent(query)}&limit=100`
        );
      } else if (subTab === 'push_closes') {
        pushCloses = await api.request<PushCloseLogRecord[]>(
          '/api/v1/history/push-closes?limit=100'
        );
      } else if (subTab === 'population') {
        populationLogs = await api.request<PopulationLogRecord[]>(
          '/api/v1/history/population?limit=100'
        );
      } else if (subTab === 'mail_outbox') {
        mailOutbox = await api.request<MailOutboxEntry[]>(
          '/api/v1/mail/outbox?limit=50'
        );
      }
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      loading = false;
    }
  }

  $effect(() => {
    subTab;
    refresh();
  });
</script>

<div class="stack">
  <!-- Sub-tab Bar & Controls -->
  <div class="card section-bar">
    <div class="actions">
      {#each [
        ['sessions', 'Session Logs'],
        ['bans', 'Ban History'],
        ['push_closes', 'Push-Close Overlaps'],
        ['population', 'Population History'],
        ['mail_outbox', 'Mail Outbox']
      ] as [id, label]}
        <button
          class={`btn ${subTab === id ? 'btn-accent' : ''}`}
          onclick={() => (subTab = id as HistorySubTab)}
        >
          {label}
        </button>
      {/each}
    </div>

    <div class="actions">
      {#if subTab === 'sessions' || subTab === 'bans'}
        <input
          class="input"
          aria-label="Filter history" placeholder="Filter by account ID, serial, or IP..."
          bind:value={query}
          onkeydown={(e) => e.key === 'Enter' && refresh()}
        />
      {/if}
      <button class="btn" disabled={loading} onclick={refresh}>
        {loading ? 'Loading...' : 'Refresh'}
      </button>
    </div>
  </div>

  <!-- Table Content -->
  <div class="card table-scroll">
    {#if subTab === 'sessions'}
      <table>
        <thead>
          <tr>
            <th>ID</th>
            <th>Serial</th>
            <th>Account ID</th>
            <th>World</th>
            <th>Character</th>
            <th>Client IP</th>
            <th>Login At</th>
            <th>Logout At</th>
            <th>Duration</th>
          </tr>
        </thead>
        <tbody>
          {#if sessionLogs.length === 0}
            <tr><td colspan="9" class="text-center text-muted">No session logs found</td></tr>
          {:else}
            {#each sessionLogs as s (s.id)}
              <tr>
                <td class="mono">{s.id}</td>
                <td class="mono">{s.account_serial}</td>
                <td class="mono">{s.account_id}</td>
                <td class="mono">{s.world_code}</td>
                <td>{s.char_name ?? '—'}</td>
                <td class="mono">{s.client_ip}</td>
                <td class="mono text-caption">{s.login_at}</td>
                <td class="mono text-caption">{s.logout_at ?? 'Active'}</td>
                <td class="mono">{s.duration_secs !== null ? `${s.duration_secs}s` : '—'}</td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    {:else if subTab === 'bans'}
      <table>
        <thead>
          <tr>
            <th>ID</th>
            <th>Serial</th>
            <th>Account ID</th>
            <th>Period</th>
            <th>Kind</th>
            <th>Reason</th>
            <th>Writer</th>
            <th>Start Date</th>
            <th>End Date</th>
          </tr>
        </thead>
        <tbody>
          {#if banHistory.length === 0}
            <tr><td colspan="9" class="text-center text-muted">No ban history found</td></tr>
          {:else}
            {#each banHistory as b (b.id)}
              <tr>
                <td class="mono">{b.id}</td>
                <td class="mono">{b.account_serial}</td>
                <td class="mono">{b.account_id ?? '—'}</td>
                <td class="mono">{b.period_hours === 999 ? 'PERM' : `${b.period_hours}h`}</td>
                <td class="mono">{b.kind}</td>
                <td>{b.reason}</td>
                <td class="mono">{b.writer}</td>
                <td class="mono text-caption">{b.start_date}</td>
                <td class="mono text-caption">{b.end_date ?? '—'}</td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    {:else if subTab === 'push_closes'}
      <table>
        <thead>
          <tr>
            <th>ID</th>
            <th>Serial</th>
            <th>Account ID</th>
            <th>Old IP</th>
            <th>New IP</th>
            <th>Timestamp</th>
          </tr>
        </thead>
        <tbody>
          {#if pushCloses.length === 0}
            <tr><td colspan="6" class="text-center text-muted">No push-close overlap events found</td></tr>
          {:else}
            {#each pushCloses as p (p.id)}
              <tr>
                <td class="mono">{p.id}</td>
                <td class="mono">{p.account_serial}</td>
                <td class="mono">{p.account_id}</td>
                <td class="mono">{p.old_ip}</td>
                <td class="mono">{p.new_ip}</td>
                <td class="mono text-caption">{p.created_at}</td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    {:else if subTab === 'population'}
      <table>
        <thead>
          <tr>
            <th>ID</th>
            <th>World</th>
            <th class="faction-bellato">Bellato</th>
            <th class="faction-cora">Cora</th>
            <th class="faction-accretia">Accretia</th>
            <th>Total</th>
            <th>Recorded At</th>
          </tr>
        </thead>
        <tbody>
          {#if populationLogs.length === 0}
            <tr><td colspan="7" class="text-center text-muted">No population history found</td></tr>
          {:else}
            {#each populationLogs as pop (pop.id)}
              <tr>
                <td class="mono">{pop.id}</td>
                <td class="mono">{pop.world_code}</td>
                <td class="mono faction-bellato">{pop.bellato}</td>
                <td class="mono faction-cora">{pop.cora}</td>
                <td class="mono faction-accretia">{pop.accretia}</td>
                <td class="mono emphasis">{pop.total}</td>
                <td class="mono text-caption">{pop.recorded_at}</td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    {:else if subTab === 'mail_outbox'}
      <table>
        <thead>
          <tr>
            <th>Timestamp</th>
            <th>Recipient</th>
            <th>Account ID</th>
            <th>Purpose</th>
            <th>Subject</th>
            <th>OTP Code</th>
            <th>Delivered Via</th>
          </tr>
        </thead>
        <tbody>
          {#if mailOutbox.length === 0}
            <tr><td colspan="7" class="text-center text-muted">No mail outbox entries found</td></tr>
          {:else}
            {#each mailOutbox as m (m.id)}
              <tr>
                <td class="mono text-caption">{m.timestamp}</td>
                <td class="mono">{m.to_email}</td>
                <td class="mono">{m.account_id ?? '—'}</td>
                <td><span class="badge badge-muted">{m.purpose}</span></td>
                <td title={m.body}>{m.subject}</td>
                <td class="mono emphasis text-accent">{m.code ?? '—'}</td>
                <td>
                  <span class={`badge ${m.delivered_via === 'SMTP' ? 'badge-ok' : 'badge-info'}`}>
                    {m.delivered_via}
                  </span>
                </td>
              </tr>
            {/each}
          {/if}
        </tbody>
      </table>
    {/if}
  </div>
</div>
