import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  RACE_TO_FACTION,
  type FactionName,
  type LeaderboardEntry,
} from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useLiveStream } from '../../configuration/useLiveStream.js';

type LeaderboardCategory = 'level' | 'pvp' | 'cpt' | 'guild' | 'patriarch';

const LEADERBOARD_STREAM_EVENTS = ['archons', 'leaderboards'] as const;

const CATEGORIES: { id: LeaderboardCategory; label: string }[] = [
  { id: 'level', label: 'Level' },
  { id: 'pvp', label: 'PvP Points' },
  { id: 'cpt', label: 'Contribution (CPT)' },
  { id: 'guild', label: 'Guild' },
  { id: 'patriarch', label: 'Hall of Archons' },
];

function parseSseEntries(raw: string): LeaderboardEntry[] | null {
  try {
    const parsed = JSON.parse(raw) as
      | LeaderboardEntry[]
      | { data?: LeaderboardEntry[]; archons?: LeaderboardEntry[]; entries?: LeaderboardEntry[] };
    if (Array.isArray(parsed)) return parsed;
    if (parsed && typeof parsed === 'object') {
      if (Array.isArray(parsed.archons)) return parsed.archons;
      if (Array.isArray(parsed.entries)) return parsed.entries;
      if (Array.isArray(parsed.data)) return parsed.data;
    }
    return null;
  } catch {
    return null;
  }
}

export function LeaderboardsPage(): React.ReactElement {
  const [category, setCategory] = useState<LeaderboardCategory>('level');
  const [factionFilter, setFactionFilter] = useState<'ALL' | FactionName>('ALL');
  const [search, setSearch] = useState('');
  const cacheKey = `/public/leaderboards/${category}`;
  const cached = getCachedQuery<LeaderboardEntry[]>(cacheKey);

  const [entries, setEntries] = useState<LeaderboardEntry[]>(cached?.data ?? []);
  const [archons, setArchons] = useState<LeaderboardEntry[]>(
    () => getCachedQuery<LeaderboardEntry[]>('/public/leaderboards/patriarch')?.data ?? []
  );
  const [loading, setLoading] = useState(!cached);
  const [error, setError] = useState<string | null>(null);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    const hit = getCachedQuery<LeaderboardEntry[]>(cacheKey);
    if (hit) {
      setEntries(hit.data);
      setLoading(false);
    } else {
      setLoading(true);
    }

    apiClient
      .get<LeaderboardEntry[]>(cacheKey, { signal: controller.signal })
      .then((data) => {
        if (mounted) {
          const list = Array.isArray(data) ? data : [];
          setEntries(list);
          setCachedQuery(cacheKey, list);
          if (category === 'patriarch') {
            setArchons(list);
          }
          setError(null);
        }
      })
      .catch((err: unknown) => {
        if (!mounted || controller.signal.aborted) return;
        if (err instanceof DOMException && err.name === 'AbortError') return;
        setError(err instanceof Error ? err.message : 'Unable to load rankings.');
      })
      .finally(() => {
        if (mounted) setLoading(false);
      });

    return () => {
      mounted = false;
      controller.abort();
    };
  }, [cacheKey, category]);

  useEffect(() => {
    if (getCachedQuery<LeaderboardEntry[]>('/public/leaderboards/patriarch')?.isFresh) {
      return;
    }
    const controller = new AbortController();
    let mounted = true;
    void apiClient
      .get<LeaderboardEntry[]>('/public/leaderboards/patriarch', { signal: controller.signal })
      .then((data) => {
        if (mounted && Array.isArray(data)) {
          setArchons(data);
          setCachedQuery('/public/leaderboards/patriarch', data);
        }
      })
      .catch(() => {});
    return () => {
      mounted = false;
      controller.abort();
    };
  }, []);

  const streamMode = useLiveStream({
    url: '/api/v1/public/stream',
    eventNames: LEADERBOARD_STREAM_EVENTS,
    onEvent: (eventName, event) => {
      if (!mountedRef.current) return;
      if (eventName === 'archons') {
        const list = parseSseEntries(event.data);
        if (list) {
          setArchons(list);
          setCachedQuery('/public/leaderboards/patriarch', list);
          if (category === 'patriarch') {
            setEntries(list);
          }
        }
      } else if (eventName === 'leaderboards') {
        const list = parseSseEntries(event.data);
        if (list) {
          setEntries(list);
          setCachedQuery(cacheKey, list);
        }
      }
    },
    onPoll: async () => {
      try {
        const data = await apiClient.get<LeaderboardEntry[]>(cacheKey);
        if (!mountedRef.current) return;
        const list = Array.isArray(data) ? data : [];
        setEntries(list);
        setCachedQuery(cacheKey, list);
        if (category === 'patriarch') {
          setArchons(list);
        }
        setError(null);
      } catch {
        // Keep the last known rankings while the stream is down.
      }
    },
  });
  const filtered = useMemo(() => {
    const q = search.trim().toLowerCase();
    return entries.filter((entry) => {
      const faction = RACE_TO_FACTION[entry.race];
      if (factionFilter !== 'ALL' && faction !== factionFilter) return false;
      if (q) {
        return (
          entry.characterName.toLowerCase().includes(q) ||
          (entry.guildName ?? '').toLowerCase().includes(q)
        );
      }
      return true;
    });
  }, [entries, factionFilter, search]);

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Leaderboards">
      <div className="page-topline">
        <span className="eyebrow">
          Hall of Archons &amp; Champions · {streamMode === 'live' ? 'SSE Live' : 'REST'}
        </span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Novus Leaderboards</h2>
        <p>
          Verified rankings across Level, PvP Points, Contribution Points, Guilds, and the Hall of
          Archons.
        </p>
      </div>

      {archons.length > 0 ? (
        <div className="cp-metrics" style={{ marginTop: 0, marginBottom: '26px', paddingTop: 0, borderTop: 0 }}>
          {archons.slice(0, 3).map((archon) => (
            <div key={`archon-${archon.characterSerial}`} className="cp-metric">
              <span className="cp-metric-label">
                Archon #{archon.rank} · {RACE_TO_FACTION[archon.race]}
              </span>
              <button
                type="button"
                onClick={() =>
                  navigateTo(`${ROUTES.armory}/${encodeURIComponent(archon.characterName)}`)
                }
                title={`Inspect ${archon.characterName} in 3D Armory`}
                className="cp-metric-value is-gold"
                style={{
                  fontSize: '20px',
                  background: 'none',
                  border: 0,
                  padding: 0,
                  cursor: 'pointer',
                  textAlign: 'left',
                }}
              >
                {archon.online ? '● ' : '○ '}
                {archon.characterName} ↗
              </button>
              <span className="cp-metric-sub">
                Lv.{archon.level} · {archon.contributionPoints.toLocaleString()} CPT
              </span>
            </div>
          ))}
        </div>
      ) : null}

      <div className="news-toolbar">
        <div className="page-filters" aria-label="Leaderboard categories">
          {CATEGORIES.map((cat) => (
            <button
              key={cat.id}
              type="button"
              aria-pressed={category === cat.id}
              onClick={() => setCategory(cat.id)}
            >
              {cat.label}
            </button>
          ))}
        </div>

        <label className="news-search">
          <input
            type="search"
            aria-label="Search warrior or guild"
            placeholder="Search warrior or guild"
            value={search}
            onChange={(e) => setSearch(e.target.value)}
          />
        </label>
      </div>

      <div className="news-result-line">
        <span>
          {loading ? 'Synchronizing rankings...' : `${filtered.length} ranked entries`}
        </span>
        <label>
          Faith{' '}
          <select
            aria-label="Filter by Faith"
            value={factionFilter}
            onChange={(e) => setFactionFilter(e.target.value as 'ALL' | FactionName)}
          >
            <option value="ALL">All Three Faiths</option>
            <option value="Bellato">Bellato Union</option>
            <option value="Cora">Holy Alliance Cora</option>
            <option value="Accretia">Accretia Empire</option>
          </select>
        </label>
      </div>

      {error ? (
        <div className="empty-editorial">
          <h3>Unable to load rankings</h3>
          <p>{error}</p>
        </div>
      ) : (
        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Rank</th>
                <th>Warrior</th>
                <th>Faith</th>
                <th>Archetype</th>
                <th>Level</th>
                <th>Guild</th>
                <th>PvP</th>
                <th>CPT</th>
              </tr>
            </thead>
            <tbody>
              {filtered.length === 0 ? (
                <tr>
                  <td colSpan={8} style={{ color: 'var(--frost-400)', textAlign: 'center' }}>
                    No warriors match the current leaderboard filter.
                  </td>
                </tr>
              ) : (
                filtered.map((row) => (
                  <tr key={`${row.rank}-${row.characterSerial}`}>
                    <td style={{ color: row.rank <= 3 ? 'var(--cora-gold)' : 'var(--frost-100)' }}>
                      #{row.rank}
                    </td>
                    <td style={{ color: 'var(--frost-100)' }}>
                      <button
                        type="button"
                        onClick={() =>
                          navigateTo(`${ROUTES.armory}/${encodeURIComponent(row.characterName)}`)
                        }
                        title={`Inspect ${row.characterName} in 3D Armory`}
                        style={{
                          background: 'none',
                          border: 0,
                          padding: 0,
                          color: 'var(--frost-100)',
                          font: '500 12px var(--tech)',
                          cursor: 'pointer',
                          textAlign: 'left',
                        }}
                      >
                        {row.online ? '● ' : '○ '}
                        <span style={{ borderBottom: '1px dotted rgba(216, 176, 101, 0.55)' }}>
                          {row.characterName}
                        </span>{' '}
                        <span style={{ color: 'var(--cora-gold)', fontSize: '10px' }}>↗</span>
                      </button>
                    </td>
                    <td>{RACE_TO_FACTION[row.race]}</td>
                    <td style={{ textTransform: 'capitalize' }}>{row.archetype}</td>
                    <td>{row.level}</td>
                    <td>{row.guildName || '—'}</td>
                    <td>{row.pvpPoints.toLocaleString()}</td>
                    <td>{row.contributionPoints.toLocaleString()}</td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        </div>
      )}
    </main>
  );
}
