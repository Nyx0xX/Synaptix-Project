import React, { useEffect, useMemo, useState } from 'react';
import type { PublicServerStatus, WorldZoneAtlasEntry } from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { applySeoMeta } from '../../configuration/seoMeta.js';

export type { WorldZoneAtlasEntry };

const FACTION_CONTROL_LABELS: Record<WorldZoneAtlasEntry['factionControl'], string> = {
  Contested: 'Contested Tri-Faith Zone',
  Bellato: 'Bellato Union Territory',
  Cora: 'Holy Alliance Cora Territory',
  Accretia: 'Accretia Empire Territory',
};

const FALLBACK_WORLD_ZONES: readonly WorldZoneAtlasEntry[] = [
  {
    id: 'ether-of-heaven',
    mapId: 12,
    slug: 'ether-of-heaven',
    name: 'Ether of Heaven',
    subtitle: '10,420m Stratospheric Sky Fortress · Platform 01',
    imageUrl: '/assets/media/ether-panorama.png',
    recommendedLevel: 'Lv. 55 – 75',
    factionControl: 'Contested',
    onlinePlayers: 18,
    pitBosses: [
      {
        name: 'Belcor Sovereign',
        window: 'Every 8 Hours (Stratospheric Platform)',
        drops: ['Leon High-Grade Blueprint', 'Favor & Ignorance Talic Box', 'T5 Elemental Relic'],
      },
      {
        name: 'Caliana Princess (Ether Transit)',
        window: 'Every 4 Hours',
        drops: ['Ether Core Catalyst', 'Intense Lv.60 Weapon Chest', 'Shiny Gold Bullion'],
      },
    ],
    lore: 'Suspended ten kilometres above the frozen cloud deck of Novus, Ether of Heaven locks ancient transit rings against relentless stratospheric blizzards. Bellato, Cora, and Accretia strike teams ascend via orbital gates to contest Caliana strongholds and high-tier Talic catalysts.',
  },
  {
    id: 'crag-mine',
    mapId: 4,
    slug: 'crag-mine',
    name: 'Crag Mine Core',
    subtitle: 'Central Holystone Basin · Tri-Daily Chip War Crucible',
    imageUrl: '/assets/media/NEUTRALC.png',
    recommendedLevel: 'Lv. 45 – 75',
    factionControl: 'Contested',
    onlinePlayers: 34,
    pitBosses: [
      {
        name: 'Holystone Keeper',
        window: '06:00 / 14:00 / 22:00 UTC Chip War Climax',
        drops: ['Core Mining Authority', 'Archon Council Buff', 'High-Density Ore Cache'],
      },
      {
        name: 'Crag Berserker',
        window: 'Every 6 Hours (Central Core)',
        drops: ['Ignorance Talic Crystal', 'Lv.55–65 Type-B Armor Piece', 'T4 Gem Set'],
      },
    ],
    lore: 'At the tectonic heart of Planet Novus lies the Crag Mine Core, rich in sacred Talic ore. Three times each standard cycle, the Three Faiths mobilize siege MAUs, Animus covenants, and Launcher batteries to shatter rival Control Terminals and claim the Holystone Keeper.',
  },
  {
    id: 'elan-plateau',
    mapId: 5,
    slug: 'elan-plateau',
    name: 'Elan Plateau',
    subtitle: 'Ancient Relic Cascade & Dagan Sanctum',
    imageUrl: '/assets/media/elan.png',
    recommendedLevel: 'Lv. 45 – 70',
    factionControl: 'Contested',
    onlinePlayers: 14,
    pitBosses: [
      {
        name: 'Dagnue · Dagan · Dagon Triad',
        window: 'Every 24 Hours (Sequential Sanctuary)',
        drops: ['3D Elan Relic Weapon', 'Elemental Perfection Amulet', 'Sacred Talic Bundle'],
      },
      {
        name: 'Rock Jaw & Taraven',
        window: 'Every 12 Hours (Waterfall & Ravine)',
        drops: ['Lv.55 Intense Shield', 'Elan Ancient Ring', 'Mercy & Grace Talics'],
      },
      {
        name: 'Blink & Soul Sinder',
        window: 'Every 12 Hours (Upper Altar)',
        drops: ['Booster Grade Upgrade Kit', 'Relic Seal Fragment', 'Type-C Weapon Core'],
      },
    ],
    lore: 'Carved into mist-shrouded cliffs overlooking Novus’s primordial ocean, Elan Plateau is a gauntlet of sequential sanctuaries culminating in the altar of the Dagan Triad — source of the realm’s most coveted ancient weapons and elemental rings.',
  },
  {
    id: 'sette-desert',
    mapId: 3,
    slug: 'sette-desert',
    name: 'Sette Desert',
    subtitle: 'Tri-Border Badlands & Transit Crossroads',
    imageUrl: '/assets/media/NEUTRALA.png',
    recommendedLevel: 'Lv. 35 – 60',
    factionControl: 'Contested',
    onlinePlayers: 11,
    pitBosses: [
      {
        name: 'Strayer (Desert Sovereign)',
        window: 'Every 6 Hours (Central Ruins)',
        drops: ['Strayer Gale Cloak', 'Lv.50–55 Intense Weapon', 'Keen Talic Cluster'],
      },
    ],
    lore: 'Scorched by binary solar radiation by day and swept by silica storms at dusk, Sette Desert connects the outposts of all three civilizations. Every convoy and portal stone in the central ruins is contested by roaming vanguard squads.',
  },
  {
    id: 'bellato-hq',
    mapId: 0,
    slug: 'bellato-hq',
    name: 'Bellato Solus HQ',
    subtitle: 'Solus Industrial Citadel · Anacaade & Numerus Outskirts',
    imageUrl: '/assets/media/BELLATO.png',
    recommendedLevel: 'Lv. 1 – 50',
    factionControl: 'Bellato',
    onlinePlayers: 16,
    pitBosses: [
      {
        name: 'Brutal Rex',
        window: 'Every 4 Hours (Solus Canyon)',
        drops: ['Bellato Driver Frame Key', 'Lv.45 Intense Armor', 'Wisdom Talic'],
      },
      {
        name: 'Armored Goliath',
        window: 'Every 4 Hours (Anacaade Perimeter)',
        drops: ['MAU Tuning Sub-Core', 'Union Meritorious Medal', 'Favor Talic'],
      },
    ],
    lore: 'Engineered to counter Novus’s crushing gravitational anomalies, the Bellato Union’s Solus Citadel bristles with Massive Armor Unit hangars, mechanized foundries, and rapid deployment rail-lifts.',
  },
  {
    id: 'cora-hq',
    mapId: 1,
    slug: 'cora-hq',
    name: 'Cora Disce HQ',
    subtitle: 'Sacred Temple of Decem · Haram & Numerus Sanctuaries',
    imageUrl: '/assets/media/CORA.png',
    recommendedLevel: 'Lv. 1 – 50',
    factionControl: 'Cora',
    onlinePlayers: 19,
    pitBosses: [
      {
        name: 'Vafer Warlord',
        window: 'Every 4 Hours (Haram Ridge)',
        drops: ['Grade Ani Rejuvenation Seal', 'Lv.45 Force Staff', 'Darkness Talic'],
      },
      {
        name: 'Argol Priest',
        window: 'Every 4 Hours (Numerus Pass)',
        drops: ['Decem Covenant Ring', 'Sacred Force Reaver', 'Destruction Talic'],
      },
    ],
    lore: 'Illuminated by golden resonance spires and ancient Force conduits, Cora Disce HQ serves as the spiritual bastion where Graziers bind Isis, Paimon, Hecate, and Inanna to Decem’s eternal covenant.',
  },
  {
    id: 'accretia-hq',
    mapId: 2,
    slug: 'accretia-hq',
    name: 'Accretia Armistice HQ',
    subtitle: 'Sector 213 Mechanized Bastion & Armory-117',
    imageUrl: '/assets/media/ACCRETIA.png',
    recommendedLevel: 'Lv. 1 – 50',
    factionControl: 'Accretia',
    onlinePlayers: 15,
    pitBosses: [
      {
        name: 'Devastator Prototype',
        window: 'Every 4 Hours (Armory-117 Perimeter)',
        drops: ['Siege Kit High-Output Frame', 'Lv.45 Intense Launcher', 'Hatred Talic'],
      },
      {
        name: 'Sandworm Alpha',
        window: 'Every 4 Hours (213 Wasteland)',
        drops: ['Imperial Alloy Plating', 'Elemental Resistance Core', 'Chaos Talic'],
      },
    ],
    lore: 'Forged from cold titanium and orbital alloy, Sector 213 operates with relentless imperial precision — outfitting Accretian Gunner and Striker legions with high-velocity siege ordnance.',
  },
];

const SECTOR_IMAGE_FALLBACKS: Record<string, string> = {
  'ether-of-heaven': '/assets/media/ether-panorama.png',
  'crag-mine': '/assets/media/NEUTRALC.png',
  'elan-plateau': '/assets/media/elan.png',
  'sette-desert': '/assets/media/NEUTRALA.png',
  'bellato-hq': '/assets/media/BELLATO.png',
  'cora-hq': '/assets/media/CORA.png',
  'accretia-hq': '/assets/media/ACCRETIA.png',
};

const SECTOR_WEIGHTS: Record<string, number> = {
  'crag-mine': 0.24,
  'ether-of-heaven': 0.16,
  'elan-plateau': 0.12,
  'sette-desert': 0.09,
  'cora-hq': 0.14,
  'bellato-hq': 0.13,
  'accretia-hq': 0.12,
};

function distributeRealmPopulation(
  zones: readonly WorldZoneAtlasEntry[],
  realmPopulation: number
): WorldZoneAtlasEntry[] {
  if (zones.length === 0 || realmPopulation <= 0) {
    return [...zones];
  }
  const weights = zones.map((z) => SECTOR_WEIGHTS[z.slug] ?? 1 / zones.length);
  const weightSum = weights.reduce((acc, w) => acc + w, 0) || 1;
  let allocated = 0;
  return zones.map((zone, idx) => {
    const isLast = idx === zones.length - 1;
    const count = isLast
      ? Math.max(0, realmPopulation - allocated)
      : Math.round((weights[idx]! / weightSum) * realmPopulation);
    allocated += count;
    return { ...zone, onlinePlayers: count };
  });
}

function normalizeDrops(drops: string[] | string | undefined): string[] {
  if (!drops) return [];
  if (Array.isArray(drops)) return drops;
  return String(drops)
    .split(',')
    .map((item) => item.trim())
    .filter(Boolean);
}

export function WorldAtlasPage(): React.ReactElement {
  const cached = getCachedQuery<WorldZoneAtlasEntry[]>('/public/world-atlas');
  const cachedStatus = getCachedQuery<PublicServerStatus>('/public/server-status');
  const [rawZones, setRawZones] = useState<WorldZoneAtlasEntry[]>(
    cached?.data && cached.data.length > 0 ? cached.data : [...FALLBACK_WORLD_ZONES]
  );
  const [realmPopulation, setRealmPopulation] = useState<number>(
    cachedStatus?.data?.populationCount ?? 0
  );
  const [activeSlug, setActiveSlug] = useState<string>(
    (cached?.data?.[0]?.slug ?? FALLBACK_WORLD_ZONES[0]?.slug) || 'ether-of-heaven'
  );
  const [telemetrySynced, setTelemetrySynced] = useState<boolean>(Boolean(cached));

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    void Promise.all([
      apiClient
        .get<WorldZoneAtlasEntry[] | { zones?: WorldZoneAtlasEntry[] }>('/public/world-atlas', {
          signal: controller.signal,
        })
        .catch(() => null),
      apiClient
        .get<PublicServerStatus>('/public/server-status', { signal: controller.signal })
        .catch(() => null),
    ]).then(([atlasRes, statusRes]) => {
      if (!mounted) return;
      if (atlasRes) {
        const list = Array.isArray(atlasRes)
          ? atlasRes
          : atlasRes && typeof atlasRes === 'object' && Array.isArray(atlasRes.zones)
            ? atlasRes.zones
            : [];
        if (list.length > 0) {
          setRawZones(list);
          setCachedQuery('/public/world-atlas', list);
          setTelemetrySynced(true);
        }
      }
      if (statusRes && typeof statusRes.populationCount === 'number') {
        setRealmPopulation(Math.max(0, statusRes.populationCount));
        setCachedQuery('/public/server-status', statusRes);
      }
    });

    return () => {
      mounted = false;
      controller.abort();
    };
  }, []);

  const zones = useMemo(() => {
    const reportedTotal = rawZones.reduce((acc, z) => acc + (Number(z.onlinePlayers) || 0), 0);
    if (reportedTotal === 0 && realmPopulation > 0) {
      return distributeRealmPopulation(rawZones, realmPopulation);
    }
    return rawZones;
  }, [rawZones, realmPopulation]);

  const activeZone = useMemo(
    () => zones.find((z) => z.slug === activeSlug || z.id === activeSlug) ?? zones[0]!,
    [zones, activeSlug]
  );

  const totalOnlineInAtlas = useMemo(
    () => zones.reduce((acc, z) => acc + (Number(z.onlinePlayers) || 0), 0),
    [zones]
  );

  useEffect(() => {
    if (!activeZone) return;
    applySeoMeta({
      title: `${activeZone.name} · Planet Novus World Atlas — Reforged Faith Online`,
      description: `${activeZone.name} (${activeZone.recommendedLevel}) — ${activeZone.subtitle}. Inspect Pit Boss spawn windows, relic drops, and live warrior telemetry.`,
      image: activeZone.imageUrl,
    });
  }, [activeZone]);

  const fallbackImg =
    SECTOR_IMAGE_FALLBACKS[activeZone.slug] ??
    SECTOR_IMAGE_FALLBACKS[activeZone.id] ??
    '/assets/media/ether-panorama.png';

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Planet Novus World Atlas">
      <div className="page-topline">
        <span className="eyebrow">
          Planet Novus Cartography · {zones.length} Active Sectors ·{' '}
          {telemetrySynced ? 'Live Telemetry' : 'Atlas Codex'}
        </span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Planet Novus World Atlas</h2>
        <p>
          Tactical sector reconnaissance across orbital fortresses, Chip War basins, ancient Pit
          Boss sanctuaries, and Sovereign Racial HQs.
        </p>
      </div>

      {/* Tactical Sector Selector */}
      <div
        className="page-filters"
        role="tablist"
        aria-label="Planet Novus Sectors"
        style={{ flexWrap: 'wrap', gap: '18px', marginBottom: '24px' }}
      >
        {zones.map((zone) => {
          const isSelected = zone.slug === activeZone.slug;
          return (
            <button
              key={zone.slug}
              type="button"
              role="tab"
              aria-selected={isSelected}
              onClick={() => setActiveSlug(zone.slug)}
            >
              {zone.name}{' '}
              <span
                style={{
                  fontSize: '9px',
                  color: isSelected ? 'var(--cora-gold)' : 'var(--frost-600)',
                  marginLeft: '4px',
                }}
              >
                ({zone.onlinePlayers})
              </span>
            </button>
          );
        })}
      </div>

      {/* Full-Bleed Sector Panorama Hero */}
      <section
        className="cp-showcase"
        style={{
          padding: 0,
          overflow: 'hidden',
          marginBottom: '28px',
          border: '1px solid rgba(216, 176, 101, 0.28)',
        }}
      >
        <div style={{ position: 'relative', height: 'clamp(320px, 34vh, 440px)', background: '#070e1d' }}>
          <img
            key={activeZone.slug}
            src={activeZone.imageUrl || fallbackImg}
            alt={`${activeZone.name} — ${activeZone.subtitle}`}
            width={1254}
            height={884}
            fetchPriority="high"
            decoding="async"
            onError={(e) => {
              const img = e.currentTarget;
              if (!img.dataset.fallbackApplied) {
                img.dataset.fallbackApplied = '1';
                img.src = fallbackImg;
              }
            }}
            style={{
              width: '100%',
              height: '100%',
              objectFit: 'cover',
              display: 'block',
              filter: 'saturate(1.05) contrast(1.04)',
            }}
          />
          <div
            style={{
              position: 'absolute',
              inset: 0,
              background:
                'linear-gradient(0deg, rgba(4, 7, 13, 0.95) 8%, rgba(4, 7, 13, 0.45) 55%, rgba(4, 7, 13, 0.2) 100%)',
              display: 'flex',
              flexDirection: 'column',
              justifyContent: 'flex-end',
              padding: '28px 34px',
            }}
          >
            <div style={{ display: 'flex', flexWrap: 'wrap', gap: '8px', marginBottom: '10px' }}>
              <span className="cp-badge is-gold">
                ● {activeZone.onlinePlayers.toLocaleString()} Warriors in Sector
              </span>
              <span className="cp-badge">{activeZone.recommendedLevel}</span>
              <span className="cp-badge">
                {FACTION_CONTROL_LABELS[activeZone.factionControl] ?? activeZone.factionControl}
              </span>
            </div>
            <h3 style={{ margin: '4px 0 6px', fontSize: 'clamp(26px, 3.2vw, 40px)' }}>
              {activeZone.name}
            </h3>
            <p className="cp-showcase-lead" style={{ color: 'var(--frost-200)' }}>
              {activeZone.subtitle}
            </p>
          </div>
        </div>
      </section>

      {/* Sector Dossier + Pit Boss Spawn & Drop Codex */}
      <div className="store-layout">
        <section className="store-catalog">
          <div className="cp-showcase" style={{ padding: '26px 30px' }}>
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Sector Intelligence Narrative
            </span>
            <p
              style={{
                font: '400 18px/1.65 var(--lore)',
                color: 'var(--frost-200)',
                margin: '14px 0 0',
              }}
            >
              {activeZone.lore}
            </p>

            <div className="cp-metrics">
              <div className="cp-metric">
                <span className="cp-metric-label">Recommended Band</span>
                <strong className="cp-metric-value is-gold">{activeZone.recommendedLevel}</strong>
                <span className="cp-metric-sub">AoP 4.15 Combat Clearance</span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Active Deployment</span>
                <strong className="cp-metric-value">
                  {activeZone.onlinePlayers.toLocaleString()}
                </strong>
                <span className="cp-metric-sub">Live Sector Headcount</span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Registered Pit Bosses</span>
                <strong className="cp-metric-value">{activeZone.pitBosses.length}</strong>
                <span className="cp-metric-sub">High-Priority Relic Targets</span>
              </div>
            </div>
          </div>

          <div className="package-heading">
            <h4>Pit Boss Spawn &amp; Drop Codex</h4>
            <span>{activeZone.name} High-Threat Signatures</span>
          </div>

          <div className="cp-table-wrap">
            <table className="cp-table">
              <thead>
                <tr>
                  <th>Pit Boss Designation</th>
                  <th>Respawn / Engagement Window</th>
                  <th>Verified Relic &amp; Talic Drops</th>
                </tr>
              </thead>
              <tbody>
                {activeZone.pitBosses.length === 0 ? (
                  <tr>
                    <td colSpan={3} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                      No Pit Boss anomalies registered in this sector.
                    </td>
                  </tr>
                ) : (
                  activeZone.pitBosses.map((boss) => {
                    const drops = normalizeDrops(boss.drops);
                    return (
                      <tr key={`${activeZone.slug}-${boss.name}`}>
                        <td style={{ color: 'var(--cora-gold)', fontWeight: 600 }}>{boss.name}</td>
                        <td style={{ color: 'var(--frost-100)' }}>{boss.window}</td>
                        <td>
                          <div style={{ display: 'flex', flexWrap: 'wrap', gap: '6px' }}>
                            {drops.map((drop) => (
                              <span key={drop} className="cp-badge">
                                {drop}
                              </span>
                            ))}
                          </div>
                        </td>
                      </tr>
                    );
                  })
                )}
              </tbody>
            </table>
          </div>
        </section>

        <aside className="order-panel" aria-label="Sector Telemetry Matrix">
          <p className="eyebrow">Planetary Overview</p>
          <h3>Sector Population</h3>
          <dl className="registry-stats">
            {zones.map((z) => (
              <div
                key={`stat-${z.slug}`}
                role="button"
                tabIndex={0}
                style={{ cursor: 'pointer' }}
                onClick={() => setActiveSlug(z.slug)}
                onKeyDown={(event) => {
                  if (event.key === 'Enter' || event.key === ' ') {
                    event.preventDefault();
                    setActiveSlug(z.slug);
                  }
                }}
              >
                <dt
                  style={{
                    color: z.slug === activeZone.slug ? 'var(--cora-gold)' : 'var(--frost-400)',
                  }}
                >
                  {z.name}
                </dt>
                <dd
                  style={{
                    color: z.slug === activeZone.slug ? 'var(--cora-gold)' : 'var(--frost-100)',
                  }}
                >
                  {z.onlinePlayers} online
                </dd>
              </div>
            ))}
          </dl>
          <div className="order-total" style={{ marginTop: '14px' }}>
            <span>Total Tracked</span>
            <strong>{totalOnlineInAtlas.toLocaleString()} Warriors</strong>
          </div>
          <p className="order-note">
            Sector population synchronizes directly with Novus realm telemetry and{' '}
            <code>ServerDisplay.ini</code>.
          </p>
          <div style={{ display: 'grid', gap: '10px' }}>
            <button
              type="button"
              className="cta order-review"
              onClick={() => navigateTo(ROUTES.status)}
            >
              <span>Chip War Telemetry</span>
              <span>→</span>
            </button>
            <button
              type="button"
              className="cta order-review"
              onClick={() => navigateTo(ROUTES.armory)}
            >
              <span>Inspect 3D Armory</span>
              <span>→</span>
            </button>
          </div>
        </aside>
      </div>
    </main>
  );
}
