import React, { Suspense, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  RACE_TO_FACTION,
  RaceCode,
  TALIC_METADATA,
  type EquippedSlot,
  type LeaderboardEntry,
  type PublicArmoryProfile,
} from '@reforged-faith/shared-contracts';
import { ItemSlot, ItemTooltip } from '@reforged-faith/design-system';
import { apiClient, ApiClientError } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { applySeoMeta } from '../../configuration/seoMeta.js';
import { useAuth } from '../../contexts/AuthContext.js';

const LazyCharacterStudioCanvas = React.lazy(() =>
  import('../../engine-3d/character-viewer/CharacterStudioCanvas.js').then((module) => ({
    default: module.CharacterStudioCanvas,
  }))
);

export type { PublicArmoryProfile };

type ArchetypeModelId = 'BELFEMALE' | 'BELMALE' | 'CORMALE' | 'CORFEMALE' | 'ACCRETIA';
type CameraPreset = 'stance' | 'armor' | 'weapon';

const RACE_TO_ARCHETYPE_MODEL: Record<RaceCode, ArchetypeModelId> = {
  [RaceCode.BELMALE]: 'BELMALE',
  [RaceCode.BELFEMALE]: 'BELFEMALE',
  [RaceCode.CORMALE]: 'CORMALE',
  [RaceCode.CORFEMALE]: 'CORFEMALE',
  [RaceCode.ACCRETIA]: 'ACCRETIA',
};

const PAPERDOLL_LEFT_SLOTS = [
  { label: 'Helmet', slotIndex: 4 },
  { label: 'Upper', slotIndex: 0 },
  { label: 'Lower', slotIndex: 1 },
  { label: 'Gloves', slotIndex: 2 },
  { label: 'Shoes', slotIndex: 3 },
] as const;

const PAPERDOLL_RIGHT_SLOTS = [
  { label: 'Amulet L', slotIndex: 10 },
  { label: 'Amulet R', slotIndex: 11 },
  { label: 'Ring L', slotIndex: 8 },
  { label: 'Ring R', slotIndex: 9 },
  { label: 'Ammo 1', slotIndex: 12 },
  { label: 'Ammo 2', slotIndex: 13 },
] as const;

const PAPERDOLL_BOTTOM_SLOTS = [
  { label: 'Weapon', slotIndices: [6] },
  { label: 'Shield', slotIndices: [5] },
  { label: 'Cloak / Booster', slotIndices: [7, 14] },
] as const;

const MemoCharacterStudioCanvas = React.memo(LazyCharacterStudioCanvas);

export interface ArmoryProfilePageProps {
  characterName?: string;
}

export function ArmoryProfilePage({ characterName }: ArmoryProfilePageProps): React.ReactElement {
  const { isAuthenticated, isStaff, isLoading: authLoading, openAuthModal } = useAuth();
  const normalizedTarget = characterName?.trim() ?? '';
  const [searchInput, setSearchInput] = useState<string>(normalizedTarget);
  const [cameraPreset, setCameraPreset] = useState<CameraPreset>('stance');
  const [autoRotate, setAutoRotate] = useState<boolean>(true);
  const [animatePose, setAnimatePose] = useState<boolean>(true);
  const [copiedLink, setCopiedLink] = useState<boolean>(false);
  const copiedTimerRef = useRef<number | null>(null);
  const profileAbortRef = useRef<AbortController | null>(null);
  const mountedRef = useRef(true);

  const armoryCacheKey = normalizedTarget
    ? `/public/armory/${normalizedTarget.toLowerCase()}`
    : '';
  const cachedProfile = armoryCacheKey
    ? getCachedQuery<PublicArmoryProfile>(armoryCacheKey)
    : null;
  const cachedLeaders = getCachedQuery<LeaderboardEntry[]>('/public/leaderboards/level');

  const [profile, setProfile] = useState<PublicArmoryProfile | null>(cachedProfile?.data ?? null);
  const [loadingProfile, setLoadingProfile] = useState<boolean>(
    Boolean(normalizedTarget && !cachedProfile)
  );
  const [profileError, setProfileError] = useState<string | null>(null);
  const [selectedSlot, setSelectedSlot] = useState<EquippedSlot | null>(null);
  const [syncingArmory, setSyncingArmory] = useState<boolean>(false);

  const [topWarriors, setTopWarriors] = useState<LeaderboardEntry[]>(cachedLeaders?.data ?? []);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      profileAbortRef.current?.abort();
      if (copiedTimerRef.current !== null) {
        window.clearTimeout(copiedTimerRef.current);
        copiedTimerRef.current = null;
      }
    };
  }, []);

  useEffect(() => {
    setSearchInput(normalizedTarget);
  }, [normalizedTarget]);

  useEffect(() => {
    if (!isAuthenticated) return;
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<LeaderboardEntry[]>('/public/leaderboards/level', {
        query: { limit: 12 },
        signal: controller.signal,
      })
      .then((entries) => {
        if (mounted && Array.isArray(entries)) {
          setTopWarriors(entries);
          setCachedQuery('/public/leaderboards/level', entries);
        }
      })
      .catch(() => {});
    return () => {
      mounted = false;
      controller.abort();
    };
  }, [isAuthenticated]);

  const fetchArmoryProfile = useCallback(
    async (targetName: string, showSpinner: boolean): Promise<void> => {
      profileAbortRef.current?.abort();
      const controller = new AbortController();
      profileAbortRef.current = controller;

      const cacheKey = `/public/armory/${targetName.toLowerCase()}`;
      if (showSpinner) {
        setLoadingProfile(true);
      } else {
        setSyncingArmory(true);
      }
      setProfileError(null);
      try {
        const data = await apiClient.get<PublicArmoryProfile>(
          `/public/armory/${encodeURIComponent(targetName)}`,
          { signal: controller.signal }
        );
        if (!mountedRef.current || controller.signal.aborted) return;
        setProfile(data);
        setCachedQuery(cacheKey, data);
        const preferredSlot =
          data.equipped.find((s) => s.slotIndex === 6) ?? data.equipped[0] ?? null;
        setSelectedSlot(preferredSlot);
        const faction = RACE_TO_FACTION[data.race] ?? 'Novus';
        applySeoMeta({
          title: `${data.name} · Lv.${data.level} ${data.className} (${faction}) — 3D Armory`,
          description: `Inspect ${data.name} (Lv.${data.level} ${faction} ${data.className}) in the Reforged Faith Online 3D Armory — ${data.pvpPoints.toLocaleString()} PvP, ${data.contributionPoints.toLocaleString()} CPT, and ${data.equipped.length} equipped relics.`,
        });
      } catch (err: unknown) {
        if (!mountedRef.current || controller.signal.aborted) return;
        if (err instanceof DOMException && err.name === 'AbortError') return;
        setProfile(null);
        setSelectedSlot(null);
        if (err instanceof ApiClientError && err.status === 404) {
          setProfileError(`No warrior named "${targetName}" was found on Planet Novus.`);
        } else if (err instanceof Error) {
          setProfileError(err.message);
        } else {
          setProfileError('Unable to retrieve warrior dossier from Novus Armory.');
        }
      } finally {
        if (mountedRef.current && profileAbortRef.current === controller) {
          setLoadingProfile(false);
          setSyncingArmory(false);
        }
      }
    },
    []
  );

  useEffect(() => {
    if (!isAuthenticated) {
      return;
    }
    if (!normalizedTarget) {
      setProfile(null);
      setProfileError(null);
      setLoadingProfile(false);
      setSelectedSlot(null);
      return;
    }

    const hit = getCachedQuery<PublicArmoryProfile>(armoryCacheKey);
    if (hit) {
      setProfile(hit.data);
      setLoadingProfile(false);
      setProfileError(null);
    }

    void fetchArmoryProfile(normalizedTarget, !hit);
  }, [isAuthenticated, normalizedTarget, armoryCacheKey, fetchArmoryProfile]);

  const handleSearchSubmit = (e: React.FormEvent): void => {
    e.preventDefault();
    const trimmed = searchInput.trim();
    if (!trimmed) {
      navigateTo(ROUTES.armory);
      return;
    }
    navigateTo(`${ROUTES.armory}/${encodeURIComponent(trimmed)}`);
  };

  const handleCopyArmoryLink = useCallback((): void => {
    if (typeof window === 'undefined') return;
    const targetName = profile?.name ?? normalizedTarget;
    const shareUrl = targetName
      ? `${window.location.origin}${ROUTES.armory}/${encodeURIComponent(targetName)}`
      : `${window.location.origin}${ROUTES.armory}`;
    if (navigator.clipboard?.writeText) {
      void navigator.clipboard.writeText(shareUrl).catch(() => {});
    }
    setCopiedLink(true);
    if (copiedTimerRef.current !== null) {
      window.clearTimeout(copiedTimerRef.current);
    }
    copiedTimerRef.current = window.setTimeout(() => {
      copiedTimerRef.current = null;
      if (mountedRef.current) setCopiedLink(false);
    }, 2400);
  }, [profile?.name, normalizedTarget]);

  const handleTogglePose = useCallback(() => setAnimatePose((prev) => !prev), []);
  const handleToggleAutoRotate = useCallback(() => setAutoRotate((prev) => !prev), []);

  const { weaponUpgradeTier, armorUpgradeTier, peakUpgradeTier } = useMemo(() => {
    if (!profile) {
      return { weaponUpgradeTier: 0, armorUpgradeTier: 0, peakUpgradeTier: 0 };
    }
    let maxWeapon = 0;
    let maxArmor = 0;
    let maxOverall = 0;
    for (const slot of profile.equipped) {
      const tier = slot.talics?.length ?? 0;
      maxOverall = Math.max(maxOverall, tier);
      const lower = slot.slotName.toLowerCase();
      if (lower.includes('weapon') || slot.slotIndex === 6) {
        maxWeapon = Math.max(maxWeapon, tier);
      } else if (slot.slotIndex >= 0 && slot.slotIndex <= 5) {
        maxArmor = Math.max(maxArmor, tier);
      }
    }
    return {
      weaponUpgradeTier: maxWeapon,
      armorUpgradeTier: maxArmor,
      peakUpgradeTier: maxOverall,
    };
  }, [profile]);

  const equippedByIndex = useMemo(() => {
    const map = new Map<number, EquippedSlot>();
    for (const slot of profile?.equipped ?? []) {
      map.set(slot.slotIndex, slot);
    }
    return map;
  }, [profile]);

  const kdRatio = useMemo(() => {
    if (!profile) return '0.00';
    if (profile.deathCount <= 0) {
      return profile.killCount > 0 ? `${profile.killCount}.00` : '0.00';
    }
    return (profile.killCount / profile.deathCount).toFixed(2);
  }, [profile]);

  const archetypeModel: ArchetypeModelId = profile
    ? (RACE_TO_ARCHETYPE_MODEL[profile.race] ?? 'CORFEMALE')
    : 'CORFEMALE';
  const factionName = profile ? (RACE_TO_FACTION[profile.race] ?? 'Cora') : 'Cora';

  const renderPaperdollSlot = (label: string, slot: EquippedSlot | undefined) => (
    <div key={label} className="cp-paperdoll-slot">
      <ItemSlot
        itemName={slot?.itemName}
        itemCode={slot?.itemCode}
        spriteIcon={slot?.spriteIcon}
        spriteUrl={slot?.spriteUrl}
        size="lg"
        upgradeSlots={slot?.upgradeSlots}
        talics={slot?.talics}
        itemGrade={slot?.itemGrade}
        slotLabel={label}
        selected={Boolean(
          slot &&
            selectedSlot?.slotIndex === slot.slotIndex &&
            selectedSlot?.itemCode === slot.itemCode
        )}
        onClick={slot ? () => setSelectedSlot(slot) : undefined}
      />
      <span className="cp-paperdoll-slot-caption">{label}</span>
    </div>
  );

  if (authLoading) {
    return (
      <main id="contentPage" className="pointer" tabIndex={-1} aria-label="3D Warrior Armory Loading">
        <div className="page-topline">
          <span className="eyebrow">Novus Combat Registry · Public 3D Armory</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <div className="cp-showcase" style={{ minHeight: '320px', display: 'grid', placeItems: 'center' }}>
          <p style={{ color: 'var(--frost-400)', margin: 0 }}>Verifying warrior clearance...</p>
        </div>
      </main>
    );
  }

  if (!isAuthenticated) {
    return (
      <main id="contentPage" className="pointer" tabIndex={-1} aria-label="3D Warrior Armory Locked">
        <div className="page-topline">
          <span className="eyebrow">Novus Combat Registry · Restricted Access</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>

        <div className="page-intro">
          <h2>3D Warrior Armory</h2>
          <p>
            Inspect live Age of Patron 4.15 warrior stances, Talic socket resonance, combat
            records, and equipped relics across all Three Faiths.
          </p>
        </div>

        <section className="cp-showcase" style={{ maxWidth: '720px', padding: '36px 34px' }}>
          <span
            className="eyebrow"
            style={{
              display: 'inline-flex',
              alignItems: 'center',
              gap: '8px',
              color: 'var(--cora-gold)',
            }}
          >
            <svg
              width="12"
              height="12"
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="1.8"
              aria-hidden="true"
            >
              <rect x="4" y="11" width="16" height="10" rx="2" />
              <path d="M8 11V7a4 4 0 0 1 8 0v4" />
            </svg>
            Armory Access Locked
          </span>
          <h3 style={{ marginTop: '10px' }}>Sign In to Inspect Warriors</h3>
          <p className="cp-showcase-lead" style={{ marginBottom: '22px' }}>
            Sign in with your Reforged Faith Online account to unlock live 3D warrior inspection,
            combat rankings, and equipped relic dossiers.
          </p>
          <div style={{ display: 'flex', flexWrap: 'wrap', gap: '12px' }}>
            <button type="button" className="cta" onClick={() => openAuthModal('login')}>
              Sign In to Unlock Armory
            </button>
            <button
              type="button"
              className="cta"
              style={{
                background: 'rgba(7, 12, 21, 0.65)',
                borderColor: 'var(--rule-strong)',
                color: 'var(--frost-200)',
              }}
              onClick={() => navigateTo(ROUTES.home)}
            >
              Return to Ether
            </button>
          </div>
        </section>
      </main>
    );
  }

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Public 3D Character Armory">
      <div className="page-topline">
        <span className="eyebrow">Novus Combat Registry · Public 3D Armory</span>
        <div style={{ display: 'flex', gap: '16px', alignItems: 'center' }}>
          <button
            type="button"
            className="back-home"
            onClick={() => navigateTo(ROUTES.leaderboards)}
          >
            Hall of Rankings ↗
          </button>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
      </div>

      <div className="page-intro">
        <h2>3D Warrior Armory</h2>
        <p>
          Inspect live Age of Patron 4.15 warrior stances, Talic socket resonance, combat records,
          and equipped relics across all Three Faiths.
        </p>
      </div>

      {/* Armory Search & Quick Vanguard Selector */}
      <section
        className="cp-showcase"
        style={{ padding: '20px 24px', marginBottom: '26px' }}
        aria-label="Armory Warrior Search"
      >
        <form
          onSubmit={handleSearchSubmit}
          style={{
            display: 'flex',
            flexWrap: 'wrap',
            gap: '12px',
            alignItems: 'center',
          }}
        >
          <input
            type="search"
            aria-label="Search warrior name"
            placeholder="Enter warrior character name (e.g. Synaptix[C], Aurelia)..."
            value={searchInput}
            onChange={(e) => setSearchInput(e.target.value)}
            style={{
              flex: '1 1 280px',
              minHeight: '44px',
              padding: '0 14px',
              background: 'rgba(4, 7, 13, 0.72)',
              border: '1px solid var(--rule-strong)',
              color: 'var(--frost-100)',
              font: '400 14px var(--tech)',
              outline: 'none',
            }}
          />
          <button type="submit" className="cta" style={{ minHeight: '44px' }}>
            Inspect 3D Armory
          </button>
          {normalizedTarget ? (
            <button
              type="button"
              className="cta"
              style={{
                minHeight: '44px',
                background: 'rgba(7, 12, 21, 0.65)',
                borderColor: 'var(--rule-strong)',
              }}
              onClick={() => navigateTo(ROUTES.armory)}
            >
              Vanguard Directory
            </button>
          ) : null}
        </form>

        {topWarriors.length > 0 ? (
          <div
            style={{
              display: 'flex',
              flexWrap: 'wrap',
              gap: '8px',
              alignItems: 'center',
              marginTop: '14px',
              paddingTop: '12px',
              borderTop: '1px solid var(--rule)',
            }}
          >
            <span className="eyebrow" style={{ letterSpacing: '0.16em' }}>
              Top Ranked Warriors:
            </span>
            {topWarriors.slice(0, 6).map((warrior) => {
              const isSelected =
                normalizedTarget.toLowerCase() === warrior.characterName.toLowerCase();
              return (
                <button
                  key={`quick-${warrior.characterSerial}-${warrior.characterName}`}
                  type="button"
                  className={`cp-badge${isSelected ? ' is-gold' : ''}`}
                  style={{
                    cursor: 'pointer',
                    background: isSelected ? undefined : 'rgba(4, 7, 13, 0.55)',
                    padding: '6px 12px',
                  }}
                  onClick={() =>
                    navigateTo(`${ROUTES.armory}/${encodeURIComponent(warrior.characterName)}`)
                  }
                >
                  {warrior.online ? '● ' : ''}
                  {warrior.characterName} · Lv.{warrior.level}
                </button>
              );
            })}
          </div>
        ) : null}
      </section>

      {/* Landing Directory when visiting /armory without :name */}
      {!normalizedTarget ? (
        <div className="store-layout">
          <section className="store-catalog">
            <div className="package-heading" style={{ marginTop: 0 }}>
              <h4>Featured Novus Vanguard</h4>
              <span>Select any warrior to launch 3D Armory inspection</span>
            </div>

            <div className="cp-table-wrap">
              <table className="cp-table">
                <thead>
                  <tr>
                    <th>Rank</th>
                    <th>Warrior</th>
                    <th>Faith</th>
                    <th>Archetype</th>
                    <th>Level</th>
                    <th>PvP / CPT</th>
                    <th>Action</th>
                  </tr>
                </thead>
                <tbody>
                  {topWarriors.length === 0 ? (
                    <tr>
                      <td colSpan={7} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                        Enter a character name above to inspect their 3D Armory profile.
                      </td>
                    </tr>
                  ) : (
                    topWarriors.map((entry) => (
                      <tr key={`dir-${entry.rank}-${entry.characterSerial}`}>
                        <td
                          style={{
                            color: entry.rank <= 3 ? 'var(--cora-gold)' : 'var(--frost-100)',
                          }}
                        >
                          #{entry.rank}
                        </td>
                        <td>
                          <button
                            type="button"
                            onClick={() =>
                              navigateTo(
                                `${ROUTES.armory}/${encodeURIComponent(entry.characterName)}`
                              )
                            }
                            style={{
                              background: 'none',
                              border: 0,
                              padding: 0,
                              color: 'var(--frost-100)',
                              font: '500 14px var(--tech)',
                              cursor: 'pointer',
                            }}
                          >
                            {entry.online ? '● ' : '○ '}
                            {entry.characterName}
                          </button>
                        </td>
                        <td>{RACE_TO_FACTION[entry.race]}</td>
                        <td style={{ textTransform: 'capitalize' }}>{entry.archetype}</td>
                        <td>Lv.{entry.level}</td>
                        <td>
                          {entry.pvpPoints.toLocaleString()} /{' '}
                          {entry.contributionPoints.toLocaleString()}
                        </td>
                        <td>
                          <button
                            type="button"
                            className="cp-badge is-gold"
                            style={{ cursor: 'pointer' }}
                            onClick={() =>
                              navigateTo(
                                `${ROUTES.armory}/${encodeURIComponent(entry.characterName)}`
                              )
                            }
                          >
                            Inspect 3D ↗
                          </button>
                        </td>
                      </tr>
                    ))
                  )}
                </tbody>
              </table>
            </div>
          </section>

          <aside className="order-panel" aria-label="Armory Telemetry Scope">
            <p className="eyebrow">Privacy Covenant</p>
            <h3>Public Dossier Scope</h3>
            <p className="order-note" style={{ minHeight: 0 }}>
              The Novus Armory exposes live 3D character meshes, Talic socket resonance, combat
              rankings, and equipped relics while keeping inventory bags, account trunks, and
              personal currencies strictly sealed.
            </p>
            <dl className="registry-stats">
              <div>
                <dt>3D Archetypes</dt>
                <dd>5 Rigged GLBs</dd>
              </div>
              <div>
                <dt>Equipped Slots</dt>
                <dd>15 Combat &amp; Relic</dd>
              </div>
              <div>
                <dt>Private Storage</dt>
                <dd style={{ color: 'var(--cora-gold)' }}>Zero-Leak Sealed</dd>
              </div>
            </dl>
          </aside>
        </div>
      ) : loadingProfile && !profile ? (
        <section className="cp-showcase" style={{ textAlign: 'center', padding: '56px 24px' }}>
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Novus Armory Telemetry
          </span>
          <h3 style={{ marginTop: '12px' }}>Reconstructing {normalizedTarget}</h3>
          <p className="cp-showcase-lead">
            Fetching live AoP 4.15 equipment sockets and 3D combat rig...
          </p>
        </section>
      ) : profileError || !profile ? (
        <section className="cp-showcase" style={{ padding: '36px 32px' }}>
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Armory Lookup
          </span>
          <h3>Warrior Not Found</h3>
          <p className="cp-showcase-lead" style={{ marginBottom: '20px' }}>
            {profileError ?? `No public armory record matches "${normalizedTarget}".`}
          </p>
          <button type="button" className="cta" onClick={() => navigateTo(ROUTES.armory)}>
            Browse Top Ranked Warriors
          </button>
        </section>
      ) : (
        <div style={{ display: 'grid', gap: '26px' }}>
          {/* Warrior Summary Header */}
          <section className="cp-showcase">
            <div
              style={{
                display: 'flex',
                flexWrap: 'wrap',
                gap: '14px',
                alignItems: 'center',
                justifyContent: 'space-between',
              }}
            >
              <div style={{ display: 'flex', flexWrap: 'wrap', gap: '8px', alignItems: 'center' }}>
                <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                  {factionName} · {profile.archetype}
                </span>
                <span className={`cp-badge${profile.online ? ' is-gold' : ''}`}>
                  {profile.online
                    ? `● Online in Novus · ${profile.lastMapName}`
                    : `○ Last seen at ${profile.lastMapName}`}
                </span>
                {profile.baseAppearance ? (
                  <span className="cp-badge">
                    Face #{profile.baseAppearance.faceIndex} · Hair #
                    {profile.baseAppearance.hairIndex}
                  </span>
                ) : null}
              </div>

              <div style={{ display: 'flex', gap: '10px', flexWrap: 'wrap' }}>
                <button
                  type="button"
                  className="cta"
                  disabled={syncingArmory}
                  style={{
                    padding: '8px 14px',
                    fontSize: '11px',
                    letterSpacing: '0.14em',
                    background: 'rgba(7, 12, 21, 0.72)',
                    borderColor: 'var(--rule-strong)',
                    color: 'var(--frost-100)',
                  }}
                  onClick={() => void fetchArmoryProfile(normalizedTarget, false)}
                >
                  {syncingArmory ? 'Syncing Live DB…' : '↻ Sync Live DB'}
                </button>
                <button
                  type="button"
                  className="cta"
                  style={{ padding: '8px 14px', fontSize: '11px', letterSpacing: '0.14em' }}
                  onClick={handleCopyArmoryLink}
                >
                  {copiedLink ? '✓ Armory Link Copied' : 'Copy Armory Link ↗'}
                </button>
              </div>
            </div>

            <h3 style={{ marginTop: '14px' }}>
              {profile.name}{' '}
              <span style={{ fontSize: '16px', color: 'var(--frost-400)', fontWeight: 400 }}>
                Lv.{profile.level} {profile.className}
              </span>
            </h3>

            <p className="cp-showcase-lead">
              Guild:{' '}
              <strong style={{ color: 'var(--frost-100)' }}>
                {profile.guildName ?? 'Unaffiliated'}
              </strong>{' '}
              · Sector: {profile.lastMapName} · Equipped Relics: {profile.equipped.length}/15
            </p>

            <div className="cp-metrics">
              <div className="cp-metric">
                <span className="cp-metric-label">PvP &amp; Contribution</span>
                <strong className="cp-metric-value is-gold">
                  {profile.pvpPoints.toLocaleString()}
                </strong>
                <span className="cp-metric-sub">
                  CPT: {profile.contributionPoints.toLocaleString()}
                </span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Kill / Death Ratio</span>
                <strong className="cp-metric-value">{kdRatio}</strong>
                <span className="cp-metric-sub">
                  {profile.killCount.toLocaleString()} Kills ·{' '}
                  {profile.deathCount.toLocaleString()} Deaths
                </span>
              </div>
              <div className="cp-metric">
                <span className="cp-metric-label">Peak Upgrade Tier</span>
                <strong className="cp-metric-value is-gold">+{peakUpgradeTier}</strong>
                <span className="cp-metric-sub">
                  Weapon +{weaponUpgradeTier} · Armor +{armorUpgradeTier}
                </span>
              </div>
            </div>

            <p
              style={{
                marginTop: '16px',
                marginBottom: 0,
                fontSize: '12px',
                color: 'var(--frost-400)',
                letterSpacing: '0.06em',
                textTransform: 'uppercase',
              }}
            >
              Verified Novus Public Record · Private Bags, Trunk &amp; Currency Sealed
            </p>
          </section>

          {/* RF In-Game Paperdoll + Sticky Relic Dossier Inspector */}
          <div className="store-layout">
            <section className="cp-showcase" style={{ padding: '24px 26px' }}>
              <div className="cp-paperdoll" aria-label="Public Armory Paperdoll">
                <div className="cp-paperdoll-col">
                  <span className="cp-paperdoll-col-title">Armor</span>
                  {PAPERDOLL_LEFT_SLOTS.map(({ label, slotIndex }) =>
                    renderPaperdollSlot(label, equippedByIndex.get(slotIndex))
                  )}
                </div>

                <div className="cp-paperdoll-center">
                  <div className="cp-paperdoll-stage">
                    <Suspense
                      fallback={
                        <div
                          className="h-full w-full"
                          style={{
                            display: 'grid',
                            placeItems: 'center',
                            background: 'rgba(4, 7, 13, 0.72)',
                            color: 'var(--frost-400)',
                            fontSize: '12px',
                            letterSpacing: '0.16em',
                            textTransform: 'uppercase',
                          }}
                        >
                          Initializing 3D Rig…
                        </div>
                      }
                    >
                      <MemoCharacterStudioCanvas
                        archetype={archetypeModel}
                        baseAppearance={profile.baseAppearance}
                        weaponUpgradeTier={weaponUpgradeTier}
                        armorUpgradeTier={armorUpgradeTier}
                        cameraPreset={cameraPreset}
                        autoRotate={autoRotate}
                        animatePose={animatePose}
                        className="h-full w-full"
                      />
                    </Suspense>
                    <div
                      style={{
                        position: 'absolute',
                        top: '12px',
                        left: '12px',
                        display: 'flex',
                        gap: '6px',
                        flexWrap: 'wrap',
                        pointerEvents: 'none',
                      }}
                    >
                      <span className="cp-badge is-gold">{factionName}</span>
                      <span className="cp-badge">{archetypeModel}</span>
                    </div>
                    <div
                      style={{
                        position: 'absolute',
                        bottom: '10px',
                        left: '10px',
                        right: '10px',
                        display: 'flex',
                        justifyContent: 'space-between',
                        alignItems: 'center',
                        gap: '8px',
                        flexWrap: 'wrap',
                      }}
                    >
                      <div
                        className="mode-switch"
                        style={{
                          ['--mc' as string]: 3,
                          ['--mi' as string]:
                            cameraPreset === 'stance' ? 0 : cameraPreset === 'armor' ? 1 : 2,
                        }}
                      >
                        {(['stance', 'armor', 'weapon'] as const).map((preset) => (
                          <button
                            key={preset}
                            type="button"
                            className={`mode-btn${cameraPreset === preset ? ' active' : ''}`}
                            onClick={() => setCameraPreset(preset)}
                          >
                            {preset}
                          </button>
                        ))}
                      </div>
                      <div style={{ display: 'flex', gap: '6px', flexWrap: 'wrap' }}>
                        <button
                          type="button"
                          className="cta"
                          style={{ padding: '7px 12px', fontSize: '10px', letterSpacing: '0.12em' }}
                          onClick={handleTogglePose}
                        >
                          {animatePose ? 'Pause Pose' : 'Animate'}
                        </button>
                        <button
                          type="button"
                          className="cta"
                          style={{ padding: '7px 12px', fontSize: '10px', letterSpacing: '0.12em' }}
                          onClick={handleToggleAutoRotate}
                        >
                          {autoRotate ? 'Orbit: Auto' : 'Orbit: Manual'}
                        </button>
                      </div>
                    </div>
                  </div>

                  <div className="cp-paperdoll-bottom" aria-label="Weapon, Shield and Cloak Slots">
                    {PAPERDOLL_BOTTOM_SLOTS.map(({ label, slotIndices }) => {
                      const slot = slotIndices
                        .map((idx) => equippedByIndex.get(idx))
                        .find((s): s is EquippedSlot => Boolean(s));
                      return renderPaperdollSlot(label, slot);
                    })}
                  </div>
                </div>

                <div className="cp-paperdoll-col">
                  <span className="cp-paperdoll-col-title">Relics</span>
                  {PAPERDOLL_RIGHT_SLOTS.map(({ label, slotIndex }) =>
                    renderPaperdollSlot(label, equippedByIndex.get(slotIndex))
                  )}
                </div>
              </div>
            </section>

            <aside className="order-panel" aria-label="Equipped Relic Dossier">
              <span className="eyebrow">Relic Dossier</span>
              <h3>Equipped Socket Inspector</h3>
              {selectedSlot ? (
                <div style={{ marginTop: '12px' }}>
                  <ItemTooltip
                    itemName={selectedSlot.itemName}
                    itemCode={selectedSlot.itemCode}
                    showItemCode={isStaff}
                    itemGrade={selectedSlot.itemGrade}
                    category={selectedSlot.category}
                    upgradeSlots={selectedSlot.upgradeSlots}
                    talics={selectedSlot.talics}
                    durability={selectedSlot.durability}
                    description={`Equipped in ${selectedSlot.slotName} by ${profile.name}.`}
                    className="w-full"
                  />
                  {selectedSlot.talics && selectedSlot.talics.length > 0 ? (
                    <p style={{ marginTop: '12px', fontSize: '13px', color: 'var(--frost-400)' }}>
                      Talic Resonance:{' '}
                      {selectedSlot.talics
                        .map((t) => TALIC_METADATA[t]?.name ?? String(t))
                        .join(', ')}
                    </p>
                  ) : null}
                </div>
              ) : (
                <p className="order-note" style={{ marginTop: '10px' }}>
                  Select any active slot in {profile.name}’s Paperdoll loadout to inspect RF AoP
                  4.15 item codes and Talic socket tiers.
                </p>
              )}
            </aside>
          </div>
        </div>
      )}
    </main>
  );
}
