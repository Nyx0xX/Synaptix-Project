import React, { useCallback, useEffect, useState } from 'react';
import type { PopulationHistoryPoint } from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useAuth } from '../../contexts/AuthContext.js';
import {
  ANIMUS_KEYS,
  ANIMUS_REGISTRY,
  type AnimusKey,
  type CameraMode,
  type StageMode,
  type StageThemeId,
} from '../../engine-3d/index.js';
import { PopulationHistoryChart } from './PopulationHistoryChart.js';

interface CharacterEdfStats {
  level: number;
  attack: number;
  forceAttack: number;
  defense: number;
  elements: string;
  maxHp: number;
  source: string;
  scale: string;
}

const CHARACTER_EDF_81: Record<AnimusKey, CharacterEdfStats> = {
  isis: {
    level: 81,
    attack: 49411,
    forceAttack: 16,
    defense: 3779,
    elements: '50 / 50 / 50 / 50',
    maxHp: 59710,
    source: 'Holy Alliance Cora · Grade Ani Codex',
    scale: '1.00× native',
  },
  paimon: {
    level: 81,
    attack: 3553,
    forceAttack: 16,
    defense: 66000,
    elements: '0 / 0 / 0 / 0',
    maxHp: 60000,
    source: 'Holy Alliance Cora · Grade Ani Codex',
    scale: '1.00× native',
  },
  hecate: {
    level: 81,
    attack: 1559,
    forceAttack: 16,
    defense: 5813,
    elements: '10 / 10 / 10 / 10',
    maxHp: 59710,
    source: 'Holy Alliance Cora · Grade Ani Codex',
    scale: '1.00× native',
  },
  inanna: {
    level: 81,
    attack: 3339,
    forceAttack: 16,
    defense: 5813,
    elements: '0 / 0 / 0 / 0',
    maxHp: 60000,
    source: 'Holy Alliance Cora · Grade Ani Codex',
    scale: '1.95 m calibrated',
  },
};

export interface HomePageProps {
  entered?: boolean;
  activeAnimus?: AnimusKey;
  cameraMode?: CameraMode;
  stageMode?: StageMode;
  themeId?: StageThemeId;
  dossierOpen?: boolean;
  dossierSwapKey?: number;
  announceVisible?: boolean;
  onSelectAnimus?: (key: AnimusKey) => void;
  onCameraMode?: (mode: CameraMode) => void;
  onEnterExplore?: () => void;
}

const noop = (): void => undefined;

export const HomePage = React.memo(function HomePage({
  entered = true,
  activeAnimus = 'isis',
  cameraMode = 'hero',
  stageMode = 'showcase',
  themeId = 'ether-of-heaven',
  dossierOpen = true,
  dossierSwapKey = 0,
  announceVisible = false,
  onSelectAnimus = noop,
  onCameraMode = noop,
  onEnterExplore = noop,
}: HomePageProps): React.ReactElement {
  const { isAuthenticated, openAuthModal } = useAuth();
  const currentAnimus = ANIMUS_REGISTRY[activeAnimus];
  const currentStats = CHARACTER_EDF_81[activeAnimus];
  const cachedPulse = getCachedQuery<PopulationHistoryPoint[]>('/public/population-history');
  const [pulsePoints, setPulsePoints] = useState<PopulationHistoryPoint[]>(
    cachedPulse?.data ?? []
  );

  const isShowcase = stageMode === 'showcase';
  const isCauldron = themeId === 'cauldron-of-ash';

  const handleOpenStatus = useCallback(() => {
    navigateTo(ROUTES.status);
  }, []);

  const handleDownloadClick = useCallback(() => {
    navigateTo(ROUTES.download);
  }, []);

  const handleAccountAction = useCallback(() => {
    if (isAuthenticated) {
      navigateTo(ROUTES.account);
    } else {
      openAuthModal('register');
    }
  }, [isAuthenticated, openAuthModal]);

  useEffect(() => {
    const controller = new AbortController();
    let active = true;
    void apiClient
      .get<PopulationHistoryPoint[]>('/public/population-history', {
        query: { limit: 24 },
        signal: controller.signal,
      })
      .then((rows) => {
        if (!active || !Array.isArray(rows)) return;
        setPulsePoints(rows);
        setCachedQuery('/public/population-history', rows);
      })
      .catch(() => undefined);
    return () => {
      active = false;
      controller.abort();
    };
  }, []);

  return (
    <>
      {/* Summon Announcement */}
      <div
        id="announce"
        className={announceVisible ? 'show' : ''}
        aria-live="polite"
      >
        <div className="ann-k">Decem answers the call</div>
        <div className="ann-n" id="annName">
          {currentAnimus.name}
        </div>
        <div className="ann-r" id="annRole">
          {currentAnimus.role}
        </div>
      </div>

      {/* Left Sanctuary Action Rail — clear of Cora + Animus + mirror pool */}
      <div
        className={`hero-cta-cluster pointer${entered && isShowcase ? ' is-visible' : ''}`}
        aria-hidden={!entered || !isShowcase}
      >
        <button
          type="button"
          className="hero-explore-btn"
          id="exploreSanctuaryBtn"
          onClick={onEnterExplore}
        >
          <svg
            className="hero-explore-crest"
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.65"
            aria-hidden="true"
          >
            <path
              d="M12 2.2 14.8 9.2 21.8 12 14.8 14.8 12 21.8 9.2 14.8 2.2 12 9.2 9.2Z"
              fill="currentColor"
              fillOpacity="0.22"
              strokeLinejoin="round"
            />
            <circle cx="12" cy="12" r="2.1" fill="currentColor" stroke="none" />
          </svg>
          <span>Explore 3D</span>
        </button>

        <div className="hero-secondary-row">
          <button
            type="button"
            className="hero-ghost-btn"
            onClick={handleDownloadClick}
          >
            Play / Download
          </button>
          <button
            type="button"
            className="hero-ghost-btn"
            onClick={handleAccountAction}
          >
            {isAuthenticated ? 'Game CP' : 'Register'}
          </button>
        </div>
      </div>

      {/* Weather Caption */}
      <div className="weather-caption">
        {isCauldron ? (
          <>
            Cauldron of Ash · 10,420 m
            <br />
            Volcanic sanctuary · 842°C
          </>
        ) : (
          <>
            Ether of Heaven · 10,420 m
            <br />
            Glacial sanctuary · −48.6°C
          </>
        )}
      </div>

      {entered && isShowcase && pulsePoints.length > 0 ? (
        <PopulationHistoryChart
          points={pulsePoints}
          compact
          onClickCompact={handleOpenStatus}
        />
      ) : null}

      {/* UI Shell */}
      <div id="ui" className={entered ? 'ready' : ''} aria-hidden={!entered || !isShowcase}>
        <div style={{ height: '75px' }} aria-hidden="true" />

        {/* Middle Band: Right Animus Dossier */}
        <div className="band">
          <div className="slate" aria-hidden="true" />

          <aside
            key={dossierSwapKey}
            className="dossier pointer swap"
            id="dossier"
            hidden={!dossierOpen}
            style={{ ['--accent' as string]: currentAnimus.accent }}
          >
            <div className="dossier-head">
              <span className="dossier-index" id="dosIndex">
                {currentAnimus.index}
              </span>
              <span className="eyebrow" id="dosLevel">
                {currentAnimus.level}
              </span>
            </div>
            <h2 className="dossier-name" id="dosName">
              {currentAnimus.name}
            </h2>
            <p className="dossier-role" id="dosRole">
              {currentAnimus.role}
            </p>
            <p className="dossier-lore" id="dosLore">
              {currentAnimus.lore}
            </p>

            <dl className="registry-stats" aria-live="polite">
              <div>
                <dt>Attack</dt>
                <dd id="statAttack">{currentStats.attack.toLocaleString('en-US')}</dd>
              </div>
              <div>
                <dt>Force Attack</dt>
                <dd id="statForce">{currentStats.forceAttack}</dd>
              </div>
              <div>
                <dt>Defense</dt>
                <dd id="statDefense">{currentStats.defense.toLocaleString('en-US')}</dd>
              </div>
              <div>
                <dt>Elemental Defense</dt>
                <dd id="statElements">{currentStats.elements}</dd>
              </div>
              <div>
                <dt>Spirit Sync</dt>
                <dd>Not specified</dd>
              </div>
            </dl>
            <p className="registry-note" id="tierNote">
              Grade Ani · Lv. {currentStats.level} reference values
            </p>

            <details className="registry-source">
              <summary>Archive notes</summary>
              <dl className="registry-stats">
                <div>
                  <dt>Client Scale</dt>
                  <dd id="statScale">{currentStats.scale}</dd>
                </div>
                <div>
                  <dt>Health</dt>
                  <dd id="statHealth">{currentStats.maxHp.toLocaleString('en-US')}</dd>
                </div>
              </dl>
              <p>
                Base client values. Elemental defense lists Fire / Water / Earth / Wind. Spirit
                Sync and named abilities are not specified in this archive.
              </p>
              <p id="statSource">{currentStats.source}</p>
            </details>

            <div className="dossier-skill">
              <svg
                className="glyph"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.3"
              >
                <circle cx="12" cy="12" r="9" opacity=".4" />
                <path d="M12 3v18M3 12h18" opacity=".3" />
                <path d="M12 7.5l2.2 2.8L12 16.5l-2.2-6.2z" strokeLinejoin="round" />
              </svg>
              <div className="txt">
                <span>Registered Ability</span>
                <strong id="dosSkill">{currentAnimus.skill}</strong>
              </div>
            </div>
          </aside>
        </div>

        {/* Bottom Dock & Camera Switch */}
        <footer className="ether-footer">
          <div className="dock pointer dealt" id="dock">
            <div className="dock-lead">
              <span className="eyebrow">Summoning Dock</span>
            </div>
            {ANIMUS_KEYS.map((key) => {
              const def = ANIMUS_REGISTRY[key];
              const isActive = activeAnimus === key;
              return (
                <button
                  key={key}
                  type="button"
                  className={`animus${isActive ? ' active' : ''}`}
                  aria-pressed={isActive}
                  onClick={() => onSelectAnimus(key)}
                >
                  <svg
                    className="crest"
                    viewBox="0 0 64 64"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="2.2"
                    strokeLinejoin="round"
                    aria-hidden="true"
                  >
                    <path d={def.crest} />
                  </svg>
                  <span className="nm">{def.name}</span>
                  <span className="ep">{def.epithet}</span>
                </button>
              );
            })}
          </div>

          <div className="modes pointer">
            <div
              className="mode-switch"
              id="modeSwitch"
              style={{ ['--mi' as string]: cameraMode === 'hero' ? 0 : 1 }}
            >
              <button
                type="button"
                className={`mode-btn${cameraMode === 'hero' ? ' active' : ''}`}
                onClick={() => onCameraMode('hero')}
              >
                Summoner’s Watch
              </button>
              <button
                type="button"
                className={`mode-btn${cameraMode === 'aerial' ? ' active' : ''}`}
                onClick={() => onCameraMode('aerial')}
              >
                Stratosphere
              </button>
            </div>
            <span className="hint">Drag to look · scroll to breathe · P for photo mode</span>
          </div>
        </footer>
      </div>
    </>
  );
});
