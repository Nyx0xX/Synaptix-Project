import React from 'react';
import type { AdminActiveSession, PublicServerStatus } from '@reforged-faith/shared-contracts';
import type { AdminOverviewResponse } from '../types.js';

export interface StaffOverviewSectionProps {
  overview: AdminOverviewResponse;
  serverStatus: PublicServerStatus | null;
  sessions: AdminActiveSession[];
  canModerateAccounts?: boolean;
  onRefreshSessions?: () => Promise<void>;
  onJumpToModeration?: (accountUsername: string, accountSerial: number) => void;
}

function formatConnectedDuration(seconds: number): string {
  const safe = Math.max(0, Math.trunc(seconds));
  const hours = Math.floor(safe / 3600);
  const mins = Math.floor((safe % 3600) / 60);
  const secs = safe % 60;
  if (hours > 0) {
    return `${hours}h ${String(mins).padStart(2, '0')}m`;
  }
  if (mins > 0) {
    return `${mins}m ${String(secs).padStart(2, '0')}s`;
  }
  return `${secs}s`;
}

export function StaffOverviewSection({
  overview,
  serverStatus,
  sessions,
  canModerateAccounts = false,
  onRefreshSessions,
  onJumpToModeration,
}: StaffOverviewSectionProps): React.ReactElement {
  const authEngine = overview.engines?.authServer;
  const worldEngine = overview.engines?.rfWorld;
  const races = overview.raceCounts ?? overview.telemetry.raceCounts;

  const authHealthy = authEngine?.healthy ?? overview.driver !== 'sandbox';
  const worldHealthy = worldEngine?.healthy ?? overview.telemetry.online;

  return (
    <div style={{ display: 'grid', gap: '24px' }}>
      <div className="store-layout">
        <section className="cp-showcase" aria-label="Dual-Engine Health and Safety Gates">
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Novus Realm Telemetry · {serverStatus?.realmName ?? 'Ether of Heaven'}
          </span>
          <h3 style={{ marginTop: '6px' }}>Dual-Engine Health &amp; Safety Gates</h3>

          <div className="cp-metrics" style={{ marginTop: '18px' }}>
            <div className="cp-metric">
              <span className="cp-metric-label">Synaptix-AuthServer</span>
              <span className={`cp-metric-value${authHealthy ? ' is-gold' : ''}`}>
                {authEngine?.status ?? (authHealthy ? 'PG17 ONLINE' : 'SANDBOX')}
              </span>
              <span className="cp-metric-sub">
                PostgreSQL 17 · {authEngine?.detail ?? 'Argon2id SSO & Billing'}
              </span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">RF_WORLD Engine</span>
              <span className={`cp-metric-value${worldHealthy ? ' is-gold' : ''}`}>
                {worldEngine?.status ?? (worldHealthy ? 'MSSQL ONLINE' : 'OFFLINE')}
              </span>
              <span className="cp-metric-sub">
                MS SQL · Pop {overview.telemetry.populationCount} /{' '}
                {overview.telemetry.maxPopulation}
              </span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">Operations</span>
              <span className="cp-metric-value">{overview.counts.accounts} Accounts</span>
              <span className="cp-metric-sub">
                {overview.counts.openTickets} Open Tickets · {overview.counts.orders} Orders
              </span>
            </div>
          </div>

          <div className="cp-metrics" style={{ marginTop: '16px' }}>
            <div className="cp-metric">
              <span className="cp-metric-label">Bellato Union</span>
              <span className="cp-metric-value">{(races?.bellato ?? 0).toLocaleString()}</span>
              <span className="cp-metric-sub">Online in Novus</span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">Holy Alliance Cora</span>
              <span className="cp-metric-value is-gold">
                {(races?.cora ?? 0).toLocaleString()}
              </span>
              <span className="cp-metric-sub">Online in Novus</span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">Accretia Empire</span>
              <span className="cp-metric-value">{(races?.accretia ?? 0).toLocaleString()}</span>
              <span className="cp-metric-sub">Online in Novus</span>
            </div>
          </div>
        </section>

        <aside className="order-panel" aria-label="Realm Governance">
          <span className="eyebrow">Governance</span>
          <h3>Realm Governance</h3>
          <dl className="order-facts">
            <div>
              <dt>Driver</dt>
              <dd>{overview.driver.toUpperCase()}</dd>
            </div>
            <div>
              <dt>Live Write Lock</dt>
              <dd>{overview.liveWritesAllowed ? 'ENABLED' : 'SAFE READ-ONLY'}</dd>
            </div>
            <div>
              <dt>Realm</dt>
              <dd>{serverStatus?.realmName ?? 'Ether of Heaven'}</dd>
            </div>
            <div>
              <dt>Chip War</dt>
              <dd>{serverStatus?.chipWarPhase ?? 'PEACE'}</dd>
            </div>
            <div>
              <dt>Holder</dt>
              <dd>{serverStatus?.chipHolderFaction ?? 'None'}</dd>
            </div>
          </dl>
        </aside>
      </div>

      <section aria-label="Live In-World Sessions" style={{ display: 'grid', gap: '14px' }}>
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            flexWrap: 'wrap',
            gap: '12px',
          }}
        >
          <div>
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Synaptix-AuthServer · Active Presence
            </span>
            <h3 style={{ margin: '6px 0 0', font: '500 22px var(--display)' }}>
              Live In-World Sessions
            </h3>
          </div>
          <div style={{ display: 'flex', alignItems: 'center', gap: '10px' }}>
            <span className="cp-badge is-gold">{sessions.length} Active Sessions</span>
            {onRefreshSessions ? (
              <button
                type="button"
                className="cta"
                style={{ padding: '7px 14px', fontSize: '9px' }}
                onClick={() => void onRefreshSessions()}
              >
                Refresh Sessions
              </button>
            ) : null}
          </div>
        </div>

        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Account</th>
                <th>Character</th>
                <th>Lv</th>
                <th>Phase</th>
                <th>IP</th>
                <th>Connected</th>
                <th>Chat Lock</th>
                {canModerateAccounts && onJumpToModeration ? <th>Moderation</th> : null}
              </tr>
            </thead>
            <tbody>
              {sessions.length === 0 ? (
                <tr>
                  <td
                    colSpan={canModerateAccounts && onJumpToModeration ? 8 : 7}
                    style={{ textAlign: 'center', color: 'var(--frost-400)' }}
                  >
                    No active in-world sessions connected right now.
                  </td>
                </tr>
              ) : (
                sessions.map((session, idx) => {
                  const phaseUpper = session.phase.toUpperCase();
                  const isInWorld =
                    phaseUpper.includes('WORLD') ||
                    phaseUpper.includes('GAME') ||
                    phaseUpper === 'ONLINE';
                  return (
                    <tr key={`${session.accountSerial}-${session.accountId}-${idx}`}>
                      <td>
                        <strong style={{ color: 'var(--frost-100)' }}>{session.accountId}</strong>{' '}
                        <span style={{ fontSize: '10px', color: 'var(--frost-400)' }}>
                          #{session.accountSerial}
                        </span>
                      </td>
                      <td>{session.characterName || '— (Lobby)'}</td>
                      <td>{session.level > 0 ? `Lv.${session.level}` : '—'}</td>
                      <td>
                        <span className={`cp-badge${isInWorld ? ' is-gold' : ''}`}>
                          {session.phase}
                        </span>
                      </td>
                      <td style={{ color: 'var(--frost-400)' }}>{session.clientIp || '127.0.0.1'}</td>
                      <td>{formatConnectedDuration(session.connectedSeconds)}</td>
                      <td>
                        <span
                          className={`cp-badge${session.chatLock ? '' : ' is-gold'}`}
                          style={
                            session.chatLock
                              ? {
                                  borderColor: 'rgba(201, 90, 90, 0.65)',
                                  color: '#e59a9a',
                                  background: 'rgba(201, 90, 90, 0.08)',
                                }
                              : undefined
                          }
                        >
                          {session.chatLock ? 'Chat Locked' : 'Clear'}
                        </span>
                      </td>
                      {canModerateAccounts && onJumpToModeration ? (
                        <td>
                          <button
                            type="button"
                            className="cta"
                            style={{ padding: '6px 12px', fontSize: '9px' }}
                            onClick={() =>
                              onJumpToModeration(session.accountId, session.accountSerial)
                            }
                          >
                            Moderate ↗
                          </button>
                        </td>
                      ) : null}
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
}
