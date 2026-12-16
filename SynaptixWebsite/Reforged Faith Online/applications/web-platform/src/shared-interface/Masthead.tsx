import React, { useCallback, useEffect, useRef, useState } from 'react';
import { useTheme } from '@reforged-faith/design-system';
import '../ether-shell.css';
import { apiClient } from '../configuration/apiClient.js';
import { isPathActive, navigateTo, ROUTES } from '../configuration/navigation.js';
import { prefetchArchetypeGlbs, prefetchQuery } from '../configuration/queryCache.js';
import { useAuth } from '../contexts/AuthContext.js';
import { AboutParchmentModal } from './AboutParchmentModal.js';

export interface MastheadProps {
  currentPath: string;
  onPrefetchGameCp?: () => void;
  onPrefetchStaffPortal?: () => void;
}

function MastheadComponent({
  currentPath,
  onPrefetchGameCp,
  onPrefetchStaffPortal,
}: MastheadProps): React.ReactElement {
  const { theme } = useTheme();
  const { isAuthenticated, isStaff, openAuthModal, logout } = useAuth();
  const [menuOpen, setMenuOpen] = useState(false);
  const [exploreOpen, setExploreOpen] = useState(false);
  const [aboutOpen, setAboutOpen] = useState(false);
  const headerRef = useRef<HTMLElement | null>(null);
  const exploreToggleRef = useRef<HTMLButtonElement | null>(null);

  useEffect(() => {
    const onDocClick = (event: MouseEvent): void => {
      if (headerRef.current && !headerRef.current.contains(event.target as Node)) {
        setMenuOpen(false);
        setExploreOpen(false);
      }
    };
    const onKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape' && (exploreOpen || menuOpen)) {
        const wasExploreOpen = exploreOpen;
        setExploreOpen(false);
        setMenuOpen(false);
        if (wasExploreOpen) {
          exploreToggleRef.current?.focus();
        }
      }
    };
    document.addEventListener('click', onDocClick);
    document.addEventListener('keydown', onKeyDown);
    return () => {
      document.removeEventListener('click', onDocClick);
      document.removeEventListener('keydown', onKeyDown);
    };
  }, [exploreOpen, menuOpen]);

  const handleNav = useCallback((path: string): void => {
    setMenuOpen(false);
    setExploreOpen(false);
    navigateTo(path);
  }, []);

  const prefetchRoute = useCallback(
    (path: string): void => {
      switch (path) {
        case ROUTES.news:
          void prefetchQuery('/public/news', () => apiClient.get('/public/news'));
          break;
        case ROUTES.guides:
          prefetchArchetypeGlbs();
          break;
        case ROUTES.world:
          void prefetchQuery('/public/world-atlas', () => apiClient.get('/public/world-atlas'));
          break;
        case ROUTES.armory:
          prefetchArchetypeGlbs();
          void prefetchQuery('/public/leaderboards/level', () =>
            apiClient.get('/public/leaderboards/level')
          );
          break;
        case ROUTES.status:
          void prefetchQuery('/public/server-status', () =>
            apiClient.get('/public/server-status')
          );
          break;
        case ROUTES.leaderboards:
          void prefetchQuery('/public/leaderboards/level', () =>
            apiClient.get('/public/leaderboards/level')
          );
          break;
        case ROUTES.store:
          void prefetchQuery('/public/store/catalog', () =>
            apiClient.get('/public/store/catalog')
          );
          break;
        case ROUTES.account:
          onPrefetchGameCp?.();
          void prefetchQuery('/account/overview', () => apiClient.get('/account/overview'));
          break;
        case ROUTES.admin:
          onPrefetchStaffPortal?.();
          break;
        default:
          break;
      }
    },
    [onPrefetchGameCp, onPrefetchStaffPortal]
  );

  const exploreActive =
    isPathActive(currentPath, ROUTES.world) ||
    isPathActive(currentPath, ROUTES.armory) ||
    isPathActive(currentPath, ROUTES.guides) ||
    isPathActive(currentPath, ROUTES.media) ||
    isPathActive(currentPath, ROUTES.status) ||
    isPathActive(currentPath, ROUTES.leaderboards);

  return (
    <>
      <header ref={headerRef} className="site-header pointer">
        <a
          href={ROUTES.home}
          className="lockup"
          onClick={(e) => {
            e.preventDefault();
            handleNav(ROUTES.home);
          }}
        >
          <svg
            className="sigil"
            viewBox="0 0 64 64"
            fill="none"
            stroke="currentColor"
            aria-hidden="true"
          >
            <g className="ring-a">
              <circle cx="32" cy="32" r="27" strokeWidth="1" opacity=".45" />
              <path d="M32 5v6M32 53v6M5 32h6M53 32h6" strokeWidth="1.2" opacity=".7" />
            </g>
            <path
              d="M32 9l5.6 15.1L52 32l-14.4 7.9L32 55l-5.6-15.1L12 32l14.4-7.9z"
              strokeWidth="1.3"
              strokeLinejoin="round"
            />
            <circle cx="32" cy="32" r="4.4" fill="currentColor" stroke="none" opacity=".92" />
            <circle cx="32" cy="32" r="9" strokeWidth=".8" opacity=".5" />
          </svg>
          <div>
            <h1 className="wordmark">
              REFORGED FAITH <em>ONLINE</em>
            </h1>
            <div className="subline">
              <span className="eyebrow">{theme.episodeLabel}</span>
              <span className="dot" />
              <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                {theme.name}
              </span>
            </div>
          </div>
        </a>

        <button
          type="button"
          className="menu-toggle"
          aria-expanded={menuOpen}
          aria-controls="primaryNav"
          aria-label={menuOpen ? 'Close navigation' : 'Open navigation'}
          onClick={() => setMenuOpen((prev) => !prev)}
        >
          <span />
          <span />
        </button>

        <nav id="primaryNav" className={menuOpen ? 'is-open' : ''} aria-label="Main navigation">
          <button
            type="button"
            className={`nav-link${currentPath === ROUTES.home ? ' is-current' : ''}`}
            aria-current={currentPath === ROUTES.home ? 'page' : undefined}
            onClick={() => handleNav(ROUTES.home)}
          >
            Home
          </button>

          <button
            type="button"
            className={`nav-link${isPathActive(currentPath, ROUTES.news) ? ' is-current' : ''}`}
            aria-current={isPathActive(currentPath, ROUTES.news) ? 'page' : undefined}
            onMouseEnter={() => prefetchRoute(ROUTES.news)}
            onFocus={() => prefetchRoute(ROUTES.news)}
            onClick={() => handleNav(ROUTES.news)}
          >
            News
          </button>

          <div className="explore-wrap">
            <button
              ref={exploreToggleRef}
              type="button"
              id="exploreToggle"
              className={`nav-link${exploreActive ? ' is-current' : ''}`}
              aria-expanded={exploreOpen}
              aria-controls="exploreMenu"
              aria-haspopup="true"
              onClick={() => setExploreOpen((prev) => !prev)}
            >
              Explore{' '}
              <svg width="10" height="7" viewBox="0 0 10 7" fill="none" aria-hidden="true">
                <path d="m1 1 4 4 4-4" stroke="currentColor" />
              </svg>
            </button>
            <div id="exploreMenu" hidden={!exploreOpen}>
              <button
                type="button"
                onClick={() => {
                  setExploreOpen(false);
                  setMenuOpen(false);
                  setAboutOpen(true);
                }}
              >
                About the Game<span>The covenant above Novus</span>
              </button>
              <button
                type="button"
                onMouseEnter={() => prefetchRoute(ROUTES.world)}
                onFocus={() => prefetchRoute(ROUTES.world)}
                onClick={() => handleNav(ROUTES.world)}
              >
                World Atlas<span>Planet Novus sectors &amp; Pit Bosses</span>
              </button>
              <button
                type="button"
                onMouseEnter={() => prefetchRoute(ROUTES.guides)}
                onFocus={() => prefetchRoute(ROUTES.guides)}
                onClick={() => handleNav(ROUTES.guides)}
              >
                Game Guide<span>Races, classes, crafting &amp; rules</span>
              </button>
              <button type="button" onClick={() => handleNav(ROUTES.media)}>
                Media<span>Community captures, events &amp; videos</span>
              </button>
              <button
                type="button"
                onMouseEnter={() => prefetchRoute(ROUTES.status)}
                onFocus={() => prefetchRoute(ROUTES.status)}
                onClick={() => handleNav(ROUTES.status)}
              >
                Server Status<span>Realm telemetry &amp; Chip War</span>
              </button>
              <button
                type="button"
                onMouseEnter={() => prefetchRoute(ROUTES.leaderboards)}
                onFocus={() => prefetchRoute(ROUTES.leaderboards)}
                onClick={() => handleNav(ROUTES.leaderboards)}
              >
                Leaderboards<span>Hall of Rankings</span>
              </button>
              <button
                type="button"
                onMouseEnter={() => {
                  if (isAuthenticated) prefetchRoute(ROUTES.armory);
                }}
                onFocus={() => {
                  if (isAuthenticated) prefetchRoute(ROUTES.armory);
                }}
                onClick={() => handleNav(ROUTES.armory)}
              >
                <span
                  style={{
                    display: 'inline-flex',
                    alignItems: 'center',
                    gap: '6px',
                    margin: 0,
                    fontSize: 'inherit',
                    fontWeight: 'inherit',
                    color: 'inherit',
                  }}
                >
                  {!isAuthenticated ? (
                    <svg
                      width="11"
                      height="11"
                      viewBox="0 0 24 24"
                      fill="none"
                      stroke="var(--cora-gold)"
                      strokeWidth="1.8"
                      aria-hidden="true"
                    >
                      <rect x="4" y="11" width="16" height="10" rx="2" />
                      <path d="M8 11V7a4 4 0 0 1 8 0v4" />
                    </svg>
                  ) : null}
                  3D Armory
                </span>
                <span>
                  {isAuthenticated
                    ? 'Inspect 3D warrior profiles'
                    : 'Sign in to unlock warrior inspection'}
                </span>
              </button>
            </div>
          </div>

          <button
            type="button"
            className={`nav-link${isPathActive(currentPath, ROUTES.store) ? ' is-current' : ''}`}
            aria-current={isPathActive(currentPath, ROUTES.store) ? 'page' : undefined}
            onMouseEnter={() => prefetchRoute(ROUTES.store)}
            onFocus={() => prefetchRoute(ROUTES.store)}
            onClick={() => handleNav(ROUTES.store)}
          >
            Web Store
          </button>
        </nav>

        {isAuthenticated ? (
          <div style={{ display: 'flex', alignItems: 'center', gap: '14px' }}>
            <button
              type="button"
              className="login-link"
              onMouseEnter={() => prefetchRoute(ROUTES.account)}
              onFocus={() => prefetchRoute(ROUTES.account)}
              onClick={() => handleNav(ROUTES.account)}
            >
              <span aria-hidden="true">
                <svg
                  width="17"
                  height="19"
                  viewBox="0 0 20 22"
                  fill="none"
                  stroke="currentColor"
                  strokeWidth="1.3"
                >
                  <circle cx="10" cy="6" r="3.5" />
                  <path d="M3 20v-2a7 7 0 0 1 14 0v2" />
                </svg>
              </span>
              Game CP
            </button>
            {isStaff ? (
              <button
                type="button"
                className="login-link"
                onMouseEnter={() => prefetchRoute(ROUTES.admin)}
                onFocus={() => prefetchRoute(ROUTES.admin)}
                onClick={() => handleNav(ROUTES.admin)}
              >
                Staff Admin
              </button>
            ) : null}
            <button
              type="button"
              className="nav-link"
              style={{ minHeight: '44px', opacity: 0.72 }}
              onClick={() => void logout()}
            >
              Sign Out
            </button>
          </div>
        ) : (
          <button
            type="button"
            className="login-link"
            onClick={() => openAuthModal('login')}
          >
            <span aria-hidden="true">
              <svg
                width="17"
                height="19"
                viewBox="0 0 20 22"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.3"
              >
                <circle cx="10" cy="6" r="3.5" />
                <path d="M3 20v-2a7 7 0 0 1 14 0v2" />
              </svg>
            </span>
            Log In
          </button>
        )}

        <button
          type="button"
          className="download-link"
          onClick={() => handleNav(ROUTES.download)}
        >
          <svg
            width="16"
            height="18"
            viewBox="0 0 20 22"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.3"
            aria-hidden="true"
          >
            <path d="M10 2v12m-4-4 4 4 4-4M3 16v4h14v-4" />
          </svg>
          <span>Download</span>
        </button>
      </header>

      <AboutParchmentModal open={aboutOpen} onClose={() => setAboutOpen(false)} />
    </>
  );
}

export const Masthead = React.memo(MastheadComponent);
