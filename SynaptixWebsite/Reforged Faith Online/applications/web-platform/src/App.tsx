import React, { Suspense, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { ThemeProvider, useTheme } from '@reforged-faith/design-system';
import { navigateTo, ROUTES } from './configuration/navigation.js';
import { applyRouteSeoMeta } from './configuration/seoMeta.js';
import { AuthProvider, useAuth } from './contexts/AuthContext.js';
import {
  EtherAudioEngine,
  EtherStageCanvas,
  type AnimusKey,
  type CameraMode,
  type EtherStageHandle,
  type ExploreHudSnapshot,
  type ExplorePortalPrompt,
  type PhotoModeSettings,
  type PhotoPresetId,
  type PortalNavigateEvent,
  type QualityMode,
  type ShardCollectedEvent,
  type StageMode,
} from './engine-3d/index.js';
import { AppErrorBoundary } from './shared-interface/AppErrorBoundary.js';
import { PortalLoadingFallback } from './shared-interface/PortalLoadingFallback.js';
import { AuthModal } from './shared-interface/AuthModal.js';
import { EntranceCurtain } from './shared-interface/EntranceCurtain.js';
import { ExploreHud } from './shared-interface/ExploreHud.js';
import { Masthead } from './shared-interface/Masthead.js';
import { PhotoModePanel } from './shared-interface/PhotoModePanel.js';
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

const QUALITY_STORAGE_KEY = 'rfo-quality';
const VALID_QUALITIES: ReadonlyArray<QualityMode> = ['auto', 'performance', 'high', 'ultra'];

const DEFAULT_PHOTO_SETTINGS: PhotoModeSettings = {
  fov: 36,
  auroraIntensity: 1.0,
  bloomIntensity: 0.52,
  frozen: false,
};

function readStoredQuality(): QualityMode {
  if (typeof window === 'undefined') return 'auto';
  try {
    const raw = window.localStorage.getItem(QUALITY_STORAGE_KEY);
    if (raw && (VALID_QUALITIES as readonly string[]).includes(raw)) {
      return raw as QualityMode;
    }
  } catch {
    // Ignore storage access errors in restricted environments.
  }
  return 'auto';
}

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

const ETHER_LORE_LINES = [
  'Glacial monoliths drift in silence above Planet Novus.',
  'Mirror ice holds the aurora across the floating sanctuary dais.',
  'Decem’s covenant binds four Grade Ani to the Cora Grazier.',
  'Runestone portals bridge the archipelago to every Novus archive.',
];

const CAULDRON_LORE_LINES = [
  'Obsidian spires glow above the volcanic caldera of Novus.',
  'Molten fissures mirror ember storms across the high sanctuary.',
  'Decem’s covenant holds fast beneath ash and golden cinders.',
  'Runestone portals bridge the sanctuary to every Novus archive.',
];

const RESET_PASSWORD_ROUTE = '/reset-password';

function resolveCurrentPath(): string {
  if (typeof window === 'undefined') return ROUTES.home;
  const hash = window.location.hash;
  if (hash && hash.startsWith('#/')) {
    const hashPath = hash.slice(1).split('?')[0];
    return hashPath || ROUTES.home;
  }
  return window.location.pathname || ROUTES.home;
}

function readResetPasswordQueryParams(): { accountId: string; recoveryCode: string } {
  if (typeof window === 'undefined') {
    return { accountId: '', recoveryCode: '' };
  }
  const hash = window.location.hash;
  let search = window.location.search;
  if (hash && hash.startsWith('#/')) {
    const queryIdx = hash.indexOf('?');
    if (queryIdx >= 0) {
      search = hash.slice(queryIdx);
    }
  }
  const params = new URLSearchParams(search);
  const accountId = (params.get('account') ?? params.get('accountId') ?? '').trim();
  const recoveryCode = (params.get('code') ?? params.get('token') ?? '').trim();
  return { accountId, recoveryCode };
}

function AppRouter(): React.ReactElement {
  const { themeId, setThemeId } = useTheme();
  const { isAuthenticated, isStaff, openAuthModal } = useAuth();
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
  const [stageLabel, setStageLabel] = useState('Preparing Floating Sanctuary');
  const [failedMessage, setFailedMessage] = useState<string | null>(null);

  const [activeAnimus, setActiveAnimus] = useState<AnimusKey>('isis');
  const [cameraMode, setCameraMode] = useState<CameraMode>('hero');
  const [stageMode, setStageMode] = useState<StageMode>('showcase');
  const [quality, setQualityState] = useState<QualityMode>(() => readStoredQuality());
  const [photoPreset, setPhotoPreset] = useState<PhotoPresetId>('hero');
  const [photoSettings, setPhotoSettings] = useState<PhotoModeSettings>(DEFAULT_PHOTO_SETTINGS);
  const [photoUiHidden, setPhotoUiHidden] = useState(false);
  const [capturingPhoto, setCapturingPhoto] = useState(false);

  const [audioEnabled, setAudioEnabled] = useState(false);
  const [dossierOpen, setDossierOpen] = useState(true);
  const [dossierSwapKey, setDossierSwapKey] = useState(0);
  const [announceVisible, setAnnounceVisible] = useState(false);

  const [exploreSnapshot, setExploreSnapshot] = useState<ExploreHudSnapshot | null>(null);
  const [shardToast, setShardToast] = useState<ShardCollectedEvent | null>(null);
  const [portalFlash, setPortalFlash] = useState(false);

  const stageRef = useRef<EtherStageHandle | null>(null);
  const portalPromptRef = useRef<HTMLDivElement | null>(null);
  const portalLabelRef = useRef<HTMLSpanElement | null>(null);
  const portalSubtitleRef = useRef<HTMLSpanElement | null>(null);
  const photoReturnModeRef = useRef<'showcase' | 'explore'>('showcase');

  const audioRef = useRef<EtherAudioEngine | null>(null);
  const [audioEngine, setAudioEngineState] = useState<EtherAudioEngine | null>(null);
  const announceTimerRef = useRef<number | null>(null);
  const announceRafRef = useRef<number | null>(null);
  const shardToastTimerRef = useRef<number | null>(null);
  const portalFlashNavTimerRef = useRef<number | null>(null);
  const portalFlashClearTimerRef = useRef<number | null>(null);
  const stageStateRef = useRef({ entered: false, hasPage: false, stageMode: 'showcase' as StageMode });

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
  stageStateRef.current.stageMode = stageMode;

  useEffect(() => {
    applyRouteSeoMeta(normalizedPath);
  }, [normalizedPath]);

  useEffect(() => {
    if (normalizedPath !== RESET_PASSWORD_ROUTE) return;
    const { accountId, recoveryCode } = readResetPasswordQueryParams();
    openAuthModal('recovery', {
      step: 'confirm',
      accountId,
      recoveryCode,
    });
    if (
      typeof window !== 'undefined' &&
      (window.location.search || window.location.hash.includes('?'))
    ) {
      window.history.replaceState({}, '', RESET_PASSWORD_ROUTE);
    }
  }, [normalizedPath, openAuthModal]);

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
      if (shardToastTimerRef.current !== null) {
        window.clearTimeout(shardToastTimerRef.current);
        shardToastTimerRef.current = null;
      }
      if (portalFlashNavTimerRef.current !== null) {
        window.clearTimeout(portalFlashNavTimerRef.current);
        portalFlashNavTimerRef.current = null;
      }
      if (portalFlashClearTimerRef.current !== null) {
        window.clearTimeout(portalFlashClearTimerRef.current);
        portalFlashClearTimerRef.current = null;
      }
      engine.dispose();
      audioRef.current = null;
    };
  }, []);

  useEffect(() => {
    if (hasPage && stageMode !== 'showcase') {
      setStageMode('showcase');
    }
  }, [hasPage, stageMode]);

  useEffect(() => {
    const isExplore = !hasPage && stageMode === 'explore';
    const isPhoto = !hasPage && stageMode === 'photo';
    document.body.classList.toggle('entered', entered);
    document.body.classList.toggle('has-page', hasPage);
    document.body.classList.toggle('explore-mode', isExplore);
    document.body.classList.toggle('photo-mode', isPhoto);
    if (!isPhoto) {
      setPhotoUiHidden(false);
    }
    if (!isExplore && portalPromptRef.current) {
      portalPromptRef.current.style.opacity = '0';
      portalPromptRef.current.style.transform = 'translate3d(-9999px, -9999px, 0)';
    }
  }, [entered, hasPage, stageMode]);

  useEffect(() => {
    return () => {
      document.body.classList.remove('entered', 'has-page', 'explore-mode', 'photo-mode');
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
      if (
        stageStateRef.current.entered &&
        !stageStateRef.current.hasPage &&
        stageStateRef.current.stageMode === 'showcase'
      ) {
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

  const handleToggleTheme = useCallback(() => {
    setThemeId(themeId === 'cauldron-of-ash' ? 'ether-of-heaven' : 'cauldron-of-ash');
    audioRef.current?.playTick();
  }, [themeId, setThemeId]);

  const handleSelectQuality = useCallback((next: QualityMode) => {
    setQualityState(next);
    if (typeof window !== 'undefined') {
      try {
        window.localStorage.setItem(QUALITY_STORAGE_KEY, next);
      } catch {
        // Ignore storage write errors.
      }
    }
    audioRef.current?.playTick();
  }, []);

  const handleEnterExplore = useCallback(() => {
    photoReturnModeRef.current = 'explore';
    setStageMode('explore');
    audioRef.current?.playPress();
  }, []);

  const handleExitExplore = useCallback(() => {
    if (typeof document !== 'undefined' && document.pointerLockElement) {
      document.exitPointerLock?.();
    }
    photoReturnModeRef.current = 'showcase';
    setStageMode('showcase');
    stageRef.current?.resetToShowcase();
    audioRef.current?.playTick();
  }, []);

  const handleEnterPhotoMode = useCallback(() => {
    const current = stageStateRef.current.stageMode;
    if (current !== 'photo') {
      photoReturnModeRef.current = current === 'explore' ? 'explore' : 'showcase';
    }
    if (typeof document !== 'undefined' && document.pointerLockElement) {
      document.exitPointerLock?.();
    }
    setPhotoUiHidden(false);
    setStageMode('photo');
    audioRef.current?.playTick();
  }, []);

  const handleExitPhotoMode = useCallback(() => {
    const returnTo = photoReturnModeRef.current;
    setPhotoUiHidden(false);
    setStageMode(returnTo);
    if (returnTo === 'showcase') {
      stageRef.current?.resetToShowcase();
    }
    audioRef.current?.playTick();
  }, []);

  const handleTogglePhotoMode = useCallback(() => {
    if (stageStateRef.current.stageMode === 'photo') {
      handleExitPhotoMode();
    } else {
      handleEnterPhotoMode();
    }
  }, [handleEnterPhotoMode, handleExitPhotoMode]);

  const handleSelectPhotoPreset = useCallback((preset: PhotoPresetId) => {
    setPhotoPreset(preset);
    stageRef.current?.setPhotoPreset(preset);
    audioRef.current?.playTick();
  }, []);

  const handleUpdatePhotoSettings = useCallback((patch: Partial<PhotoModeSettings>) => {
    setPhotoSettings((prev) => ({ ...prev, ...patch }));
  }, []);

  const handleTogglePhotoUiHidden = useCallback(() => {
    setPhotoUiHidden((prev) => !prev);
  }, []);

  const handleCapture4k = useCallback(async () => {
    if (capturingPhoto) return;
    const handle = stageRef.current;
    if (!handle) return;
    setCapturingPhoto(true);
    audioRef.current?.playPress();
    try {
      const blob = await handle.captureSnapshot(3840, 2160);
      if (!blob) return;
      const url = URL.createObjectURL(blob);
      const link = document.createElement('a');
      link.href = url;
      link.download = `reforged-faith-${themeId}-${Date.now()}.png`;
      document.body.appendChild(link);
      link.click();
      link.remove();
      window.setTimeout(() => {
        URL.revokeObjectURL(url);
      }, 1500);
    } finally {
      setCapturingPhoto(false);
    }
  }, [capturingPhoto, themeId]);

  const handleExploreSnapshot = useCallback((snapshot: ExploreHudSnapshot) => {
    setExploreSnapshot(snapshot);
  }, []);

  const handlePortalPromptUpdate = useCallback((prompt: ExplorePortalPrompt | null) => {
    const el = portalPromptRef.current;
    if (!el) return;
    if (!prompt || !prompt.visible) {
      el.style.opacity = '0';
      el.style.transform = 'translate3d(-9999px, -9999px, 0)';
      return;
    }
    const x = Math.round(prompt.screenX);
    const y = Math.round(prompt.screenY);
    el.style.transform = `translate3d(${x}px, ${y}px, 0) translate3d(-50%, -100%, 0)`;
    el.style.opacity = '1';
    if (portalLabelRef.current && portalLabelRef.current.textContent !== prompt.label) {
      portalLabelRef.current.textContent = prompt.label;
    }
    if (portalSubtitleRef.current && portalSubtitleRef.current.textContent !== prompt.subtitle) {
      portalSubtitleRef.current.textContent = prompt.subtitle;
    }
  }, []);

  const handleShardCollected = useCallback((event: ShardCollectedEvent) => {
    setShardToast(event);
    if (shardToastTimerRef.current !== null) {
      window.clearTimeout(shardToastTimerRef.current);
    }
    shardToastTimerRef.current = window.setTimeout(() => {
      shardToastTimerRef.current = null;
      setShardToast(null);
    }, 4800);
  }, []);

  const handlePortalNavigate = useCallback((event: PortalNavigateEvent) => {
    if (typeof document !== 'undefined' && document.pointerLockElement) {
      document.exitPointerLock?.();
    }
    audioRef.current?.playPress();
    setPortalFlash(true);

    if (portalFlashNavTimerRef.current !== null) {
      window.clearTimeout(portalFlashNavTimerRef.current);
    }
    if (portalFlashClearTimerRef.current !== null) {
      window.clearTimeout(portalFlashClearTimerRef.current);
    }

    portalFlashNavTimerRef.current = window.setTimeout(() => {
      portalFlashNavTimerRef.current = null;
      setStageMode('showcase');
      navigateTo(event.route);
    }, 180);

    portalFlashClearTimerRef.current = window.setTimeout(() => {
      portalFlashClearTimerRef.current = null;
      setPortalFlash(false);
    }, 420);
  }, []);

  const handleRequestPointerLock = useCallback(() => {
    stageRef.current?.requestPointerLock();
  }, []);

  const handleVirtualMove = useCallback((dx: number, dz: number) => {
    stageRef.current?.setVirtualMove(dx, dz);
  }, []);

  const handleVirtualJump = useCallback((held: boolean) => {
    stageRef.current?.triggerVirtualJump(held);
  }, []);

  const handleVirtualDash = useCallback(() => {
    stageRef.current?.triggerVirtualDash();
  }, []);

  const handleVirtualNova = useCallback(() => {
    stageRef.current?.triggerVirtualNova();
  }, []);

  const handleVirtualInteract = useCallback(() => {
    stageRef.current?.triggerVirtualInteract();
  }, []);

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
      const anyDialogOpen = Boolean(document.querySelector('dialog[open]'));

      if (event.key === 'Escape' && !anyDialogOpen && !hasPage) {
        if (stageMode === 'photo') {
          event.preventDefault();
          handleExitPhotoMode();
          return;
        }
        if (stageMode === 'explore' && !document.pointerLockElement) {
          event.preventDefault();
          handleExitExplore();
          return;
        }
      }

      if (editable || !entered || hasPage || anyDialogOpen) return;

      const lower = event.key.toLowerCase();
      if (lower === 'p') {
        event.preventDefault();
        handleTogglePhotoMode();
      } else if (lower === 'h' && stageMode === 'photo') {
        event.preventDefault();
        setPhotoUiHidden((prev) => !prev);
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
  }, [
    entered,
    hasPage,
    stageMode,
    handleSelectAnimus,
    handleExitExplore,
    handleExitPhotoMode,
    handleTogglePhotoMode,
  ]);

  const loreLine = useMemo(() => {
    const lines = themeId === 'cauldron-of-ash' ? CAULDRON_LORE_LINES : ETHER_LORE_LINES;
    const idx = Math.min(lines.length - 1, Math.floor((progress / 100) * lines.length));
    return lines[idx] ?? lines[0]!;
  }, [progress, themeId]);

  const renderRoute = (): React.ReactElement => {
    if (normalizedPath === ROUTES.home) {
      return (
        <HomePage
          entered={entered}
          activeAnimus={activeAnimus}
          cameraMode={cameraMode}
          stageMode={stageMode}
          themeId={themeId}
          dossierOpen={dossierOpen}
          dossierSwapKey={dossierSwapKey}
          announceVisible={announceVisible}
          onSelectAnimus={handleSelectAnimus}
          onCameraMode={handleCameraMode}
          onEnterExplore={handleEnterExplore}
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
    if (normalizedPath === RESET_PASSWORD_ROUTE) {
      return (
        <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
          <div className="page-topline">
            <span className="eyebrow">Account Recovery</span>
            <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
              ← Return to Sanctuary
            </button>
          </div>
          <div className="page-intro">
            <h2>Password Recovery</h2>
            <p>
              Confirm your recovery code and choose a new password to restore access to your
              Reforged Faith Online account.
            </p>
          </div>
          <button
            type="button"
            className="cta"
            onClick={() => openAuthModal('recovery', { step: 'confirm' })}
          >
            Open Password Reset Form
          </button>
        </main>
      );
    }

    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">404 · Uncharted Sector</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Sanctuary
          </button>
        </div>
        <div className="page-intro">
          <h2>Coordinates Not Found</h2>
          <p>The requested route ({normalizedPath}) does not exist on the Novus network.</p>
        </div>
        <button type="button" className="cta" onClick={() => navigateTo(ROUTES.home)}>
          Return to Sanctuary Stage
        </button>
      </main>
    );
  };

  return (
    <>
      {/* Persistent WebGL Stage + Atmospheric Overlays */}
      <div id="stage">
        <EtherStageCanvas
          ref={stageRef}
          activeAnimus={activeAnimus}
          cameraMode={cameraMode}
          stageMode={hasPage ? 'showcase' : stageMode}
          themeId={themeId}
          quality={quality}
          photoSettings={photoSettings}
          entered={entered}
          backgroundMode={hasPage}
          audioEngine={audioEngine}
          onSelectAnimus={handleSelectAnimus}
          onRequestExitExplore={handleExitExplore}
          onRequestTogglePhoto={handleTogglePhotoMode}
          onExploreSnapshot={handleExploreSnapshot}
          onPortalPromptUpdate={handlePortalPromptUpdate}
          onPortalNavigate={handlePortalNavigate}
          onShardCollected={handleShardCollected}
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

      {entered && !hasPage && stageMode === 'explore' ? (
        <ExploreHud
          snapshot={exploreSnapshot}
          activeAnimus={activeAnimus}
          audioEnabled={audioEnabled}
          shardToast={shardToast}
          portalPromptRef={portalPromptRef}
          portalLabelRef={portalLabelRef}
          portalSubtitleRef={portalSubtitleRef}
          onRequestPointerLock={handleRequestPointerLock}
          onEnterPhotoMode={handleEnterPhotoMode}
          onToggleAudio={handleToggleAudio}
          onExitExplore={handleExitExplore}
          onSelectAnimus={handleSelectAnimus}
          onVirtualMove={handleVirtualMove}
          onVirtualJump={handleVirtualJump}
          onVirtualDash={handleVirtualDash}
          onVirtualNova={handleVirtualNova}
          onVirtualInteract={handleVirtualInteract}
        />
      ) : null}

      {entered && !hasPage && stageMode === 'photo' ? (
        <PhotoModePanel
          themeId={themeId}
          activePreset={photoPreset}
          settings={photoSettings}
          uiHidden={photoUiHidden}
          capturing={capturingPhoto}
          onSelectPreset={handleSelectPhotoPreset}
          onUpdateSettings={handleUpdatePhotoSettings}
          onToggleTheme={handleToggleTheme}
          onToggleUiHidden={handleTogglePhotoUiHidden}
          onCapture4k={handleCapture4k}
          onExit={handleExitPhotoMode}
        />
      ) : null}

      {portalFlash ? <div className="portal-flash-overlay" aria-hidden="true" /> : null}

      {entered || hasPage ? (
        <UtilityRow
          showPhotoButton={!hasPage}
          hasPage={hasPage}
          currentPath={normalizedPath}
          themeId={themeId}
          quality={quality}
          audioEnabled={audioEnabled}
          dossierOpen={!hasPage && dossierOpen}
          onToggleTheme={handleToggleTheme}
          onSelectQuality={handleSelectQuality}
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
