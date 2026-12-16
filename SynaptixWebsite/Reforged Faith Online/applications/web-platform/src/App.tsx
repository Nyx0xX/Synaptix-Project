import React, { Suspense, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { ThemeProvider } from '@reforged-faith/design-system';
import { navigateTo, ROUTES } from './configuration/navigation.js';
import { applyRouteSeoMeta } from './configuration/seoMeta.js';
import { AuthProvider, useAuth } from './contexts/AuthContext.js';
import {
  EtherAudioEngine,
  EtherStageCanvas,
  type AnimusKey,
  type CameraMode,
} from './engine-3d/index.js';
import { AppErrorBoundary } from './shared-interface/AppErrorBoundary.js';
import { PortalLoadingFallback } from './shared-interface/PortalLoadingFallback.js';
import { AuthModal } from './shared-interface/AuthModal.js';
import { EntranceCurtain } from './shared-interface/EntranceCurtain.js';
import { Masthead } from './shared-interface/Masthead.js';
import { UtilityRow } from './shared-interface/UtilityRow.js';
import {
  AboutAndGuidesPage,
  ArmoryProfilePage,
  DownloadPage,
  HomePage,
  LeaderboardsPage,
  MediaGalleryPage,
  NewsArticlePage,
  NewsPage,
  ServerStatusPage,
  WebStorePage,
  WorldAtlasPage,
} from './portals/public-website/PublicWebsiteRoutes.js';

const MemoEtherStageCanvas = React.memo(EtherStageCanvas);

function safeDecodeUriSegment(segment: string): string {
  try {
    return decodeURIComponent(segment);
  } catch {
    return segment;
  }
}

const importGameControlPanelPage = () =>
  import('./portals/game-control-panel/GameControlPanelPage.js');

const importStaffPortalPage = () =>
  import('./portals/staff-portal/StaffPortalPage.js');

let gameControlPanelPrefetch: ReturnType<typeof importGameControlPanelPage> | null = null;
let staffPortalPrefetch: ReturnType<typeof importStaffPortalPage> | null = null;

function prefetchGameControlPanelPage(): void {
  if (!gameControlPanelPrefetch) {
    gameControlPanelPrefetch = importGameControlPanelPage().catch((err) => {
      gameControlPanelPrefetch = null;
      throw err;
    });
  }
  void gameControlPanelPrefetch.catch(() => undefined);
}

function prefetchStaffPortalPage(): void {
  if (!staffPortalPrefetch) {
    staffPortalPrefetch = importStaffPortalPage().catch((err) => {
      staffPortalPrefetch = null;
      throw err;
    });
  }
  void staffPortalPrefetch.catch(() => undefined);
}

const GameControlPanelPage = React.lazy(() =>
  (gameControlPanelPrefetch ?? importGameControlPanelPage()).then((module) => ({
    default: module.GameControlPanelPage,
  }))
);

const StaffPortalPage = React.lazy(() =>
  (staffPortalPrefetch ?? importStaffPortalPage()).then((module) => ({
    default: module.StaffPortalPage,
  }))
);

const LORE_LINES = [
  'The blizzard never stops at this altitude.',
  'Platform01 transit rings lock against the stratospheric gale.',
  'Decem’s covenant binds four Grade Ani to the Cora Grazier.',
  'The Belcor Relic resonates at 10,420 metres above Novus.',
];

function resolveCurrentPath(): string {
  if (typeof window === 'undefined') return ROUTES.home;
  const hash = window.location.hash;
  if (hash && hash.startsWith('#/')) {
    return hash.slice(1);
  }
  return window.location.pathname || ROUTES.home;
}

function AppRouter(): React.ReactElement {
  const { isAuthenticated, isStaff } = useAuth();
  const [currentPath, setCurrentPath] = useState<string>(() => resolveCurrentPath());

  const [entered, setEntered] = useState<boolean>(() => {
    if (typeof window === 'undefined') return false;
    const initialPath = resolveCurrentPath();
    const normalizedInitial = initialPath === '/' ? '/' : initialPath.replace(/\/+$/, '');
    if (normalizedInitial !== ROUTES.home) {
      window.sessionStorage.setItem('rfo-ether-entered', '1');
      return true;
    }
    return window.sessionStorage.getItem('rfo-ether-entered') === '1';
  });

  const [stageReady, setStageReady] = useState(false);
  const [progress, setProgress] = useState(0);
  const [stageLabel, setStageLabel] = useState('Preparing Ether of Heaven');
  const [failedMessage, setFailedMessage] = useState<string | null>(null);

  const [activeAnimus, setActiveAnimus] = useState<AnimusKey>('isis');
  const [cameraMode, setCameraMode] = useState<CameraMode>('hero');
  const [audioEnabled, setAudioEnabled] = useState(false);
  const [dossierOpen, setDossierOpen] = useState(true);
  const [dossierSwapKey, setDossierSwapKey] = useState(0);
  const [announceVisible, setAnnounceVisible] = useState(false);
  const [photoMode, setPhotoMode] = useState(false);
  const [photoControlsHidden, setPhotoControlsHidden] = useState(false);

  const audioRef = useRef<EtherAudioEngine | null>(null);
  const [audioEngine, setAudioEngineState] = useState<EtherAudioEngine | null>(null);
  const announceTimerRef = useRef<number | null>(null);
  const announceRafRef = useRef<number | null>(null);
  const stageStateRef = useRef({ entered: false, hasPage: false });

  useEffect(() => {
    const syncPath = (): void => {
      const nextPath = resolveCurrentPath();
      React.startTransition(() => {
        setCurrentPath(nextPath);
      });
    };
    window.addEventListener('popstate', syncPath);
    window.addEventListener('hashchange', syncPath);
    return () => {
      window.removeEventListener('popstate', syncPath);
      window.removeEventListener('hashchange', syncPath);
    };
  }, []);

  useEffect(() => {
    if (!stageReady || typeof window === 'undefined') return;
    const idleWin = window as Window & {
      requestIdleCallback?: (cb: () => void, opts?: { timeout: number }) => number;
      cancelIdleCallback?: (id: number) => void;
    };
    if (!isAuthenticated) return;
    const prefetchPortals = (): void => {
      prefetchGameControlPanelPage();
      if (isStaff) {
        prefetchStaffPortalPage();
      }
    };
    if (typeof idleWin.requestIdleCallback === 'function') {
      const idleId = idleWin.requestIdleCallback(prefetchPortals, { timeout: 2500 });
      return () => idleWin.cancelIdleCallback?.(idleId);
    }
    const timerId = window.setTimeout(prefetchPortals, 900);
    return () => window.clearTimeout(timerId);
  }, [stageReady, isAuthenticated, isStaff]);

  const normalizedPath = currentPath === '/' ? '/' : currentPath.replace(/\/+$/, '');
  const hasPage = normalizedPath !== ROUTES.home;
  stageStateRef.current.entered = entered;
  stageStateRef.current.hasPage = hasPage;

  useEffect(() => {
    applyRouteSeoMeta(normalizedPath);
  }, [normalizedPath]);

  useEffect(() => {
    const engine = new EtherAudioEngine();
    audioRef.current = engine;
    setAudioEngineState(engine);
    const onVisibilityChange = (): void => {
      if (document.hidden) {
        engine.suspend();
      } else {
        engine.resume();
      }
    };
    document.addEventListener('visibilitychange', onVisibilityChange);
    return () => {
      document.removeEventListener('visibilitychange', onVisibilityChange);
      setAudioEngineState(null);
      if (announceTimerRef.current !== null) {
        window.clearTimeout(announceTimerRef.current);
        announceTimerRef.current = null;
      }
      if (announceRafRef.current !== null) {
        window.cancelAnimationFrame(announceRafRef.current);
        announceRafRef.current = null;
      }
      engine.dispose();
      audioRef.current = null;
    };
  }, []);

  useEffect(() => {
    if (hasPage && photoMode) {
      setPhotoMode(false);
    }
  }, [hasPage, photoMode]);

  useEffect(() => {
    document.body.classList.toggle('entered', entered);
    document.body.classList.toggle('has-page', hasPage);
    document.body.classList.toggle('photo-mode', photoMode && !hasPage);
    if (!photoMode) {
      setPhotoControlsHidden(false);
    }
  }, [entered, hasPage, photoMode]);

  useEffect(() => {
    return () => {
      document.body.classList.remove('entered', 'has-page', 'photo-mode');
    };
  }, []);

  const triggerAnnouncement = useCallback(() => {
    if (announceTimerRef.current !== null) {
      window.clearTimeout(announceTimerRef.current);
      announceTimerRef.current = null;
    }
    if (announceRafRef.current !== null) {
      window.cancelAnimationFrame(announceRafRef.current);
      announceRafRef.current = null;
    }
    setAnnounceVisible(false);
    announceRafRef.current = window.requestAnimationFrame(() => {
      announceRafRef.current = null;
      setAnnounceVisible(true);
    });
    announceTimerRef.current = window.setTimeout(() => {
      announceTimerRef.current = null;
      setAnnounceVisible(false);
    }, 3100);
  }, []);

  const handleSelectAnimus = useCallback(
    (key: AnimusKey) => {
      setActiveAnimus(key);
      setDossierSwapKey((prev) => prev + 1);
      if (stageStateRef.current.entered && !stageStateRef.current.hasPage) {
        triggerAnnouncement();
      }
    },
    [triggerAnnouncement]
  );

  const handleStageProgress = useCallback((pct: number, label?: string) => {
    setProgress(pct);
    if (label) setStageLabel(label);
  }, []);

  const handleStageReady = useCallback(() => {
    setProgress(100);
    setStageReady(true);
  }, []);

  const handleStageError = useCallback((err: Error) => {
    setFailedMessage(err.message);
  }, []);

  const handleExitPhotoMode = useCallback(() => setPhotoMode(false), []);
  const handleHidePhotoControls = useCallback(() => setPhotoControlsHidden(true), []);
  const handleEnterPhotoMode = useCallback(() => setPhotoMode(true), []);
  const handleToggleDossier = useCallback(() => {
    if (stageStateRef.current.hasPage) {
      navigateTo(ROUTES.home);
      setDossierOpen(true);
    } else {
      setDossierOpen((prev) => !prev);
    }
  }, []);
  const handleRetryStage = useCallback(() => window.location.reload(), []);

  const handleCameraMode = useCallback((next: CameraMode) => {
    setCameraMode(next);
    audioRef.current?.playTick();
  }, []);

  const handleToggleAudio = useCallback(() => {
    const engine = audioRef.current;
    if (!engine) return;
    const next = engine.toggle();
    setAudioEnabled(next);
    if (next) {
      engine.setMode(cameraMode, true);
      engine.playPress();
    }
  }, [cameraMode]);

  const handleToggleFullscreen = useCallback(() => {
    if (typeof document === 'undefined') return;
    if (!document.fullscreenElement) {
      void document.documentElement.requestFullscreen?.().catch(() => undefined);
    } else {
      void document.exitFullscreen?.().catch(() => undefined);
    }
  }, []);

  const handleEnter = useCallback(() => {
    setEntered(true);
    if (typeof window !== 'undefined') {
      window.sessionStorage.setItem('rfo-ether-entered', '1');
    }
    audioRef.current?.playPress();
    triggerAnnouncement();
  }, [triggerAnnouncement]);

  useEffect(() => {
    const onKeyDown = (event: KeyboardEvent): void => {
      const target = event.target as HTMLElement | null;
      const editable =
        Boolean(target && /INPUT|TEXTAREA|SELECT/.test(target.tagName)) ||
        Boolean(target?.isContentEditable);

      if (photoMode && event.key === 'Escape') {
        event.preventDefault();
        setPhotoMode(false);
        return;
      }

      if (editable || !entered || hasPage) return;

      const lower = event.key.toLowerCase();
      if (lower === 'p') {
        const anyDialogOpen = Boolean(document.querySelector('dialog[open]'));
        if (!anyDialogOpen) {
          event.preventDefault();
          setPhotoMode((prev) => !prev);
        }
      } else if (event.key === '1') {
        handleSelectAnimus('isis');
      } else if (event.key === '2') {
        handleSelectAnimus('paimon');
      } else if (event.key === '3') {
        handleSelectAnimus('hecate');
      } else if (event.key === '4') {
        handleSelectAnimus('inanna');
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [entered, hasPage, photoMode, handleSelectAnimus]);

  const loreLine = useMemo(() => {
    const idx = Math.min(LORE_LINES.length - 1, Math.floor((progress / 100) * LORE_LINES.length));
    return LORE_LINES[idx] ?? LORE_LINES[0]!;
  }, [progress]);

  const renderRoute = (): React.ReactElement => {
    if (normalizedPath === ROUTES.home) {
      return (
        <HomePage
          entered={entered}
          activeAnimus={activeAnimus}
          cameraMode={cameraMode}
          dossierOpen={dossierOpen}
          dossierSwapKey={dossierSwapKey}
          announceVisible={announceVisible}
          photoMode={photoMode}
          photoControlsHidden={photoControlsHidden}
          onSelectAnimus={handleSelectAnimus}
          onCameraMode={handleCameraMode}
          onExitPhotoMode={handleExitPhotoMode}
          onHidePhotoControls={handleHidePhotoControls}
        />
      );
    }
    if (normalizedPath === ROUTES.news) {
      return <NewsPage />;
    }
    if (normalizedPath.startsWith(`${ROUTES.news}/`)) {
      const slug = safeDecodeUriSegment(normalizedPath.slice(ROUTES.news.length + 1));
      return <NewsArticlePage slug={slug} />;
    }
    if (normalizedPath === ROUTES.guides) {
      return <AboutAndGuidesPage />;
    }
    if (normalizedPath === ROUTES.world || normalizedPath === '/atlas') {
      return <WorldAtlasPage />;
    }
    if (normalizedPath === ROUTES.armory) {
      return <ArmoryProfilePage />;
    }
    if (normalizedPath.startsWith(`${ROUTES.armory}/`)) {
      const characterName = safeDecodeUriSegment(normalizedPath.slice(ROUTES.armory.length + 1));
      return <ArmoryProfilePage characterName={characterName} />;
    }
    if (normalizedPath === ROUTES.media) {
      return <MediaGalleryPage />;
    }
    if (normalizedPath === ROUTES.status) {
      return <ServerStatusPage />;
    }
    if (normalizedPath === ROUTES.leaderboards) {
      return <LeaderboardsPage />;
    }
    if (normalizedPath === ROUTES.store) {
      return <WebStorePage />;
    }
    if (normalizedPath === ROUTES.download) {
      return <DownloadPage />;
    }
    if (normalizedPath === ROUTES.account || normalizedPath.startsWith(`${ROUTES.account}/`)) {
      const subPath = normalizedPath.slice(ROUTES.account.length).replace(/^\/+/, '');
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <GameControlPanelPage initialSection={subPath || undefined} />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.admin || normalizedPath.startsWith(`${ROUTES.admin}/`)) {
      const subPath = normalizedPath.slice(ROUTES.admin.length).replace(/^\/+/, '');
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <StaffPortalPage initialSection={subPath || undefined} />
        </Suspense>
      );
    }

    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">404 · Uncharted Sector</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <div className="page-intro">
          <h2>Coordinates Not Found</h2>
          <p>The requested route ({normalizedPath}) does not exist on the Novus network.</p>
        </div>
        <button type="button" className="cta" onClick={() => navigateTo(ROUTES.home)}>
          Return to Ether Stage
        </button>
      </main>
    );
  };

  return (
    <>
      {/* Persistent WebGL Stage + Atmospheric Overlays */}
      <div id="stage">
        <MemoEtherStageCanvas
          activeAnimus={activeAnimus}
          cameraMode={cameraMode}
          quality="auto"
          entered={entered}
          backgroundMode={hasPage}
          audioEngine={audioEngine}
          onSelectAnimus={handleSelectAnimus}
          onProgress={handleStageProgress}
          onReady={handleStageReady}
          onError={handleStageError}
        />
      </div>
      <div id="atmos" />
      <div id="frost" />
      <div id="grain" />

      <Masthead
        currentPath={normalizedPath}
        onPrefetchGameCp={isAuthenticated ? prefetchGameControlPanelPage : undefined}
        onPrefetchStaffPortal={isStaff ? prefetchStaffPortalPage : undefined}
      />
      <AppErrorBoundary resetKey={normalizedPath}>{renderRoute()}</AppErrorBoundary>

      {entered || hasPage ? (
        <UtilityRow
          showPhotoButton={!hasPage}
          hasPage={hasPage}
          currentPath={normalizedPath}
          audioEnabled={audioEnabled}
          dossierOpen={!hasPage && dossierOpen}
          onEnterPhotoMode={handleEnterPhotoMode}
          onToggleAudio={handleToggleAudio}
          onToggleFullscreen={handleToggleFullscreen}
          onToggleDossier={handleToggleDossier}
        />
      ) : null}

      {!hasPage ? (
        <EntranceCurtain
          progress={progress}
          stageLabel={stageLabel}
          loreLine={loreLine}
          ready={stageReady}
          entered={entered}
          failedMessage={failedMessage}
          audioEnabled={audioEnabled}
          onEnter={handleEnter}
          onToggleAudio={handleToggleAudio}
          onRetry={handleRetryStage}
        />
      ) : null}

      <AuthModal />
    </>
  );
}

export function App(): React.ReactElement {
  return (
    <ThemeProvider>
      <AuthProvider>
        <AppRouter />
      </AuthProvider>
    </ThemeProvider>
  );
}
