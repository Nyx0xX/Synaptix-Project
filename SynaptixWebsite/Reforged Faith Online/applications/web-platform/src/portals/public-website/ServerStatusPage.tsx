import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  RACE_TO_FACTION,
  type LeaderboardEntry,
  type PopulationHistoryPoint,
  type PublicServerStatus,
} from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useLiveStream } from '../../configuration/useLiveStream.js';
import { PopulationHistoryChart } from './PopulationHistoryChart.js';

interface ExtendedServerStatus extends PublicServerStatus {
  raceDistribution?: {
    bellatoPercent: number;
    coraPercent: number;
    accretiaPercent: number;
    bellatoCount?: number;
    coraCount?: number;
    accretiaCount?: number;
  };
  maps?: Array<{ name: string; status: string }>;
  archons?: LeaderboardEntry[];
}

const DEFAULT_MAPS = [
  { name: 'Bellato HQ', status: 'ONLINE' },
  { name: 'Cora HQ', status: 'ONLINE' },
  { name: 'Accretia HQ', status: 'ONLINE' },
  { name: 'Sette Desert', status: 'CONTESTED' },
  { name: 'Crag Mine', status: 'CHIP WAR ZONE' },
  { name: 'Ether of Heaven', status: 'ONLINE' },
  { name: 'Elan Plateau', status: 'ONLINE' },
  { name: 'Outcast’s Land', status: 'ONLINE' },
];

const CHIP_WAR_HOURS_UTC = [6, 14, 22] as const;
const STATUS_STREAM_EVENTS = ['status', 'server-status', 'archons'] as const;

function computeChipWarCountdown(now: Date = new Date()): {
  nextLabel: string;
  countdown: string;
  nextHourUtc: number;
} {
  const currentHour = now.getUTCHours();
  let targetHour: number = CHIP_WAR_HOURS_UTC[0];
  let addDay = false;

  const found = CHIP_WAR_HOURS_UTC.find((h) => currentHour < h);
  if (found !== undefined) {
    targetHour = found;
  } else {
    targetHour = CHIP_WAR_HOURS_UTC[0];
    addDay = true;
  }

  const target = new Date(now);
  if (addDay) {
    target.setUTCDate(target.getUTCDate() + 1);
  }
  target.setUTCHours(targetHour, 0, 0, 0);

  const diffSec = Math.max(0, Math.floor((target.getTime() - now.getTime()) / 1000));
  const hrs = String(Math.floor(diffSec / 3600)).padStart(2, '0');
  const mins = String(Math.floor((diffSec % 3600) / 60)).padStart(2, '0');
  const secs = String(diffSec % 60).padStart(2, '0');

  return {
    nextLabel: `${String(targetHour).padStart(2, '0')}:00 UTC`,
    countdown: `${hrs}:${mins}:${secs}`,
    nextHourUtc: targetHour,
  };
}

function unwrapStreamPayload<T>(raw: string): T | null {
  try {
    const parsed = JSON.parse(raw) as T | { data?: T };
    if (parsed && typeof parsed === 'object' && 'data' in parsed && parsed.data) {
      return parsed.data;
    }
    return parsed as T;
  } catch {
    return null;
  }
}

export function ServerStatusPage(): React.ReactElement {
  const cachedStatus = getCachedQuery<ExtendedServerStatus>('/public/server-status');
  const cachedArchons = getCachedQuery<LeaderboardEntry[]>('/public/leaderboards/patriarch');
  const cachedPopHistory = getCachedQuery<PopulationHistoryPoint[]>('/public/population-history');

  const [status, setStatus] = useState<ExtendedServerStatus | null>(cachedStatus?.data ?? null);
  const [archons, setArchons] = useState<LeaderboardEntry[]>(cachedArchons?.data ?? []);
  const [populationHistory, setPopulationHistory] = useState<PopulationHistoryPoint[]>(
    cachedPopHistory?.data ?? []
  );
  const [loading, setLoading] = useState(!cachedStatus);
  const [error, setError] = useState<string | null>(null);
  const [chipCountdown, setChipCountdown] = useState(() => computeChipWarCountdown());
  const mountedRef = useRef(true);
  const restAbortRef = useRef<AbortController | null>(null);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      restAbortRef.current?.abort();
    };
  }, []);

  const loadStatusRest = useCallback(async (): Promise<void> => {
    restAbortRef.current?.abort();
    const controller = new AbortController();
    restAbortRef.current = controller;
    try {
      const [statusData, archonData, popData] = await Promise.all([
        apiClient.get<ExtendedServerStatus>('/public/server-status', { signal: controller.signal }),
        apiClient
          .get<LeaderboardEntry[]>('/public/leaderboards/patriarch', { signal: controller.signal })
          .catch(() => []),
        apiClient
          .get<PopulationHistoryPoint[]>('/public/population-history', {
            query: { limit: 48 },
            signal: controller.signal,
          })
          .catch(() => [] as PopulationHistoryPoint[]),
      ]);
      if (!mountedRef.current || controller.signal.aborted) return;
      setStatus(statusData);
      setCachedQuery('/public/server-status', statusData);
      if (Array.isArray(archonData)) {
        setArchons(archonData);
        setCachedQuery('/public/leaderboards/patriarch', archonData);
      }
      if (Array.isArray(popData)) {
        setPopulationHistory(popData);
        setCachedQuery('/public/population-history', popData);
      }
      setError(null);
    } catch (err) {
      if (!mountedRef.current || controller.signal.aborted) return;
      if (err instanceof DOMException && err.name === 'AbortError') return;
      setError(err instanceof Error ? err.message : 'Unable to reach realm telemetry.');
    } finally {
      if (mountedRef.current && restAbortRef.current === controller) {
        setLoading(false);
      }
    }
  }, []);

  useEffect(() => {
    void loadStatusRest();
  }, [loadStatusRest]);

  useEffect(() => {
    const timer = window.setInterval(() => {
      setChipCountdown(computeChipWarCountdown());
    }, 1000);
    return () => window.clearInterval(timer);
  }, []);

  const streamMode = useLiveStream({
    url: '/api/v1/public/stream',
    eventNames: STATUS_STREAM_EVENTS,
    onEvent: (eventName, event) => {
      if (!mountedRef.current) return;
      if (eventName === 'archons') {
        const payload = unwrapStreamPayload<LeaderboardEntry[]>(event.data);
        if (Array.isArray(payload)) {
          setArchons(payload);
          setCachedQuery('/public/leaderboards/patriarch', payload);
        }
        return;
      }
      const payload = unwrapStreamPayload<
        ExtendedServerStatus & { serverStatus?: ExtendedServerStatus }
      >(event.data);
      if (!payload) return;
      const nextStatus = payload.serverStatus ?? payload;
      if (nextStatus && typeof nextStatus.populationCount === 'number') {
        setStatus((prev) => ({ ...(prev ?? {}), ...nextStatus }));
        setCachedQuery('/public/server-status', nextStatus);
        setError(null);
        setLoading(false);
      }
      if (Array.isArray(payload.archons)) {
        setArchons(payload.archons);
        setCachedQuery('/public/leaderboards/patriarch', payload.archons);
      }
    },
    onPoll: loadStatusRest,
  });
  const dist = status?.raceDistribution ?? {
    bellatoPercent: 34,
    coraPercent: 35,
    accretiaPercent: 31,
  };
  const totalPop = status?.populationCount ?? 0;
  const bellatoCount =
    dist.bellatoCount ?? Math.round((totalPop * dist.bellatoPercent) / 100);
  const coraCount = dist.coraCount ?? Math.round((totalPop * dist.coraPercent) / 100);
  const accretiaCount =
    dist.accretiaCount ?? Math.max(0, totalPop - bellatoCount - coraCount);

  const maps = status?.maps && status.maps.length > 0 ? status.maps : DEFAULT_MAPS;

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Server Status">
      <div className="page-topline">
        <span className="eyebrow">
          Live Realm Telemetry · {streamMode === 'live' ? 'SSE Stream Active' : 'REST Telemetry'}
        </span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Server Status &amp; Chip War</h2>
        <p>
          Real-time Bellato, Cora, and Accretia counts, 06:00 / 14:00 / 22:00 Crag Mine Chip War
          countdown, and Hall of Archons from the Novus relay.
        </p>
      </div>

      <div className="store-account">
        <span>
          <i />
          {status?.online !== false ? 'Realm Online' : 'Maintenance'}{' '}
          <span className="account-separator">/</span> {status?.realmName ?? 'Novus-01'} ·{' '}
          {status?.episode ?? 'Episode I: Ether of Heaven'}
        </span>
        <button type="button" onClick={() => void loadStatusRest()} disabled={loading}>
          {loading ? 'Synchronizing...' : 'Refresh Telemetry'} <span>↻</span>
        </button>
      </div>

      {error ? (
        <div className="empty-editorial">
          <h3>Telemetry unavailable</h3>
          <p>{error}</p>
        </div>
      ) : (
        <div className="store-layout">
          <section className="store-catalog">
            <div className="product-showcase">
              <div className="product-art">
                <div style={{ textAlign: 'center' }}>
                  <p className="eyebrow">Active Warriors</p>
                  <div
                    style={{
                      fontFamily: 'var(--display)',
                      fontSize: '42px',
                      color: 'var(--cora-gold)',
                      marginTop: '8px',
                    }}
                  >
                    {status ? status.populationCount.toLocaleString() : '—'}
                  </div>
                  <span className="product-art-caption">
                    Max Capacity {status ? status.maxPopulation.toLocaleString() : '—'}
                  </span>
                </div>
              </div>
              <div className="product-copy">
                <p className="eyebrow">Crag Mine Chip War Countdown</p>
                <h3 style={{ fontVariantNumeric: 'tabular-nums' }}>{chipCountdown.countdown}</h3>
                <p>
                  Next Battle: <strong style={{ color: 'var(--cora-gold)' }}>{chipCountdown.nextLabel}</strong>{' '}
                  · Phase:{' '}
                  <strong style={{ color: 'var(--frost-100)' }}>
                    {status?.chipWarPhase ?? 'PEACE'}
                  </strong>{' '}
                  · Chip Holder:{' '}
                  <strong style={{ color: 'var(--cora-gold)' }}>
                    {status?.chipHolderFaction ?? 'Cora'}
                  </strong>
                </p>
                <div style={{ display: 'flex', gap: '8px', marginTop: '12px', flexWrap: 'wrap' }}>
                  {CHIP_WAR_HOURS_UTC.map((hr) => (
                    <span
                      key={hr}
                      className={`cp-badge${chipCountdown.nextHourUtc === hr ? ' is-gold' : ''}`}
                    >
                      {String(hr).padStart(2, '0')}:00 UTC
                    </span>
                  ))}
                </div>
              </div>
            </div>

            <div className="package-heading">
              <h4>Live Race Population Counts</h4>
              <span>Bellato · Cora · Accretia</span>
            </div>
            <div className="cp-metrics" style={{ marginTop: 0, paddingTop: 0, borderTop: 0 }}>
              <div className="cp-metric">
                <span className="cp-metric-label">Bellato Union</span>
                <span className="cp-metric-value">{bellatoCount.toLocaleString()}</span>
                <span className="cp-metric-sub">{dist.bellatoPercent}% of Novus</span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Holy Alliance Cora</span>
                <span className="cp-metric-value is-gold">{coraCount.toLocaleString()}</span>
                <span className="cp-metric-sub">{dist.coraPercent}% of Novus</span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Accretia Empire</span>
                <span className="cp-metric-value">{accretiaCount.toLocaleString()}</span>
                <span className="cp-metric-sub">{dist.accretiaPercent}% of Novus</span>
              </div>
            </div>

            <PopulationHistoryChart points={populationHistory} loading={loading} />

            <div className="package-heading">
              <h4>Hall of Archons</h4>
              <span>Patriarch &amp; Race Council</span>
            </div>
            <div className="cp-table-wrap">
              <table className="cp-table">
                <thead>
                  <tr>
                    <th>Rank</th>
                    <th>Archon / Patriarch</th>
                    <th>Faith</th>
                    <th>Level</th>
                    <th>CPT</th>
                  </tr>
                </thead>
                <tbody>
                  {archons.length === 0 ? (
                    <tr>
                      <td colSpan={5} style={{ color: 'var(--frost-400)', textAlign: 'center' }}>
                        Awaiting Patriarch Council telemetry.
                      </td>
                    </tr>
                  ) : (
                    archons.slice(0, 6).map((archon) => (
                      <tr key={`${archon.rank}-${archon.characterSerial}`}>
                        <td style={{ color: 'var(--cora-gold)' }}>#{archon.rank}</td>
                        <td style={{ color: 'var(--frost-100)' }}>
                          {archon.online ? '● ' : '○ '}
                          {archon.characterName}
                        </td>
                        <td>{RACE_TO_FACTION[archon.race]}</td>
                        <td>Lv.{archon.level}</td>
                        <td>{archon.contributionPoints.toLocaleString()}</td>
                      </tr>
                    ))
                  )}
                </tbody>
              </table>
            </div>

            <div className="package-heading">
              <h4>Novus Map Sectors</h4>
              <span>ZoneServer map status · Bellato, Cora &amp; Accretia HQs, Crag Mine &amp; Neutral Maps</span>
            </div>
            <div className="cp-table-wrap">
              <table className="cp-table">
                <thead>
                  <tr>
                    <th>Sector</th>
                    <th>Status</th>
                  </tr>
                </thead>
                <tbody>
                  {maps.map((m) => (
                    <tr key={m.name}>
                      <td>{m.name}</td>
                      <td style={{ color: 'var(--cora-gold)' }}>{m.status}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </section>

          <aside className="order-panel" aria-label="Realm Rates">
            <p className="eyebrow">Configuration</p>
            <h3>Realm Rates Matrix</h3>
            <dl className="registry-stats">
              <div>
                <dt>Experience</dt>
                <dd>{status?.rates.experience ?? '5x'}</dd>
              </div>
              <div>
                <dt>Drop Rate</dt>
                <dd>{status?.rates.drop ?? '3x'}</dd>
              </div>
              <div>
                <dt>Animus EXP</dt>
                <dd>{status?.rates.animus ?? '8x'}</dd>
              </div>
              <div>
                <dt>Mining Speed</dt>
                <dd>{status?.rates.mining ?? '4x'}</dd>
              </div>
            </dl>
            <p className="order-note">
              Telemetry synchronized via {streamMode === 'live' ? 'EventSource SSE' : 'REST'} from
              ServerDisplay.ini and platform-api.
            </p>
          </aside>
        </div>
      )}
    </main>
  );
}
