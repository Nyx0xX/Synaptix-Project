import React, { Suspense, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { ThemeProvider, useTheme } from '@reforged-faith/design-system';
import { navigateTo, ROUTES } from './configuration/navigation.js';
import { applyRouteSeoMeta } from './configuration/seoMeta.js';
import { AuthProvider, useAuth } from './contexts/AuthContext.js';
import type { EtherAudioEngine } from './engine-3d/audio-synthesizer/EtherAudioEngine.js';
import type {
  AnimusKey,
  CameraMode,
  EtherStageHandle,
  ExploreHudSnapshot,
  ExplorePortalPrompt,
  PhotoModeSettings,
  PhotoPresetId,
  PortalNavigateEvent,
  QualityMode,
  ShardCollectedEvent,
  StageMode,
} from './engine-3d/ether-stage/etherTypes.js';
import { AppErrorBoundary } from './shared-interface/AppErrorBoundary.js';
import { PortalLoadingFallback } from './shared-interface/PortalLoadingFallback.js';
import { Masthead } from './shared-interface/Masthead.js';

const AuthModal = React.lazy(() =>
  import('./shared-interface/AuthModal.js').then((module) => ({ default: module.AuthModal }))
);
const EntranceCurtain = React.lazy(() =>
  import('./shared-interface/EntranceCurtain.js').then((module) => ({
    default: module.EntranceCurtain,
  }))
);
const UtilityRow = React.lazy(() =>
  import('./shared-interface/UtilityRow.js').then((module) => ({ default: module.UtilityRow }))
);
const EtherStageCanvas = React.lazy(() => import('./engine-3d/ether-stage/EtherStageCanvas.js'));
const ExploreHud = React.lazy(() =>
  import('./shared-interface/ExploreHud.js').then((module) => ({ default: module.ExploreHud }))
);
const PhotoModePanel = React.lazy(() =>
  import('./shared-interface/PhotoModePanel.js').then((module) => ({
    default: module.PhotoModePanel,
  }))
);

const HomePage = React.lazy(() =>
  import('./portals/public-website/HomePage.js').then((module) => ({ default: module.HomePage }))
);
const AboutAndGuidesPage = React.lazy(() =>
  import('./portals/public-website/AboutAndGuidesPage.js').then((module) => ({
    default: module.AboutAndGuidesPage,
  }))
);
const WorldAtlasPage = React.lazy(() =>
  import('./portals/public-website/WorldAtlasPage.js').then((module) => ({
    default: module.WorldAtlasPage,
  }))
);
const ServerStatusPage = React.lazy(() =>
  import('./portals/public-website/ServerStatusPage.js').then((module) => ({
    default: module.ServerStatusPage,
  }))
);
const LeaderboardsPage = React.lazy(() =>
  import('./portals/public-website/LeaderboardsPage.js').then((module) => ({
    default: module.LeaderboardsPage,
  }))
);
const WebStorePage = React.lazy(() =>
  import('./portals/public-website/WebStorePage.js').then((module) => ({
    default: module.WebStorePage,
  }))
);
const DownloadPage = React.lazy(() =>
  import('./portals/public-website/DownloadPage.js').then((module) => ({
    default: module.DownloadPage,
  }))
);
const NewsPage = React.lazy(() =>
  import('./portals/public-website/NewsPage.js').then((module) => ({ default: module.NewsPage }))
);
const NewsArticlePage = React.lazy(() =>
  import('./portals/public-website/NewsArticlePage.js').then((module) => ({
    default: module.NewsArticlePage,
  }))
);
const ArmoryProfilePage = React.lazy(() =>
  import('./portals/public-website/ArmoryProfilePage.js').then((module) => ({
    default: module.ArmoryProfilePage,
  }))
);
const MediaGalleryPage = React.lazy(() =>
  import('./portals/public-website/MediaGalleryPage.js').then((module) => ({
    default: module.MediaGalleryPage,
  }))
);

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

const ETHER_ENTERED_SESSION_KEY = 'rfo-ether-entered';

function readSessionEntered(): boolean {
  if (typeof window === 'undefined') return false;
  try {
    return window.sessionStorage.getItem(ETHER_ENTERED_SESSION_KEY) === '1';
  } catch {
    return false;
  }
}

function markSessionEntered(): void {
  if (typeof window === 'undefined') return;
  try {
    window.sessionStorage.setItem(ETHER_ENTERED_SESSION_KEY, '1');
  } catch {
    // Ignore storage write errors in restricted environments.
  }
}

function AppRouter(): React.ReactElement {
  const { themeId, setThemeId } = useTheme();
  const { isAuthenticated, isStaff, authModalOpen, openAuthModal } = useAuth();
  const [currentPath, setCurrentPath] = useState<string>(() => resolveCurrentPath());

  const [entered, setEntered] = useState<boolean>(() => {
    if (typeof window === 'undefined') return false;
    const initialPath = resolveCurrentPath();
    const normalizedInitial = initialPath === '/' ? '/' : initialPath.replace(/\/+$/, '');
    if (normalizedInitial !== ROUTES.home) {
      markSessionEntered();
      return true;
    }
    return readSessionEntered();
  });
  const [curtainMounted, setCurtainMounted] = useState<boolean>(() => !entered);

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
  const [dossierOpen, setDossierOpen] = useState(() =>
    typeof window !== 'undefined' ? window.innerWidth > 620 : true
  );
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
  const audioLoadRef = useRef<Promise<EtherAudioEngine | null> | null>(null);
  const mountedRef = useRef(true);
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

  const ensureAudioEngine = useCallback((): Promise<EtherAudioEngine | null> => {
    if (audioRef.current) {
      return Promise.resolve(audioRef.current);
    }
    if (audioLoadRef.current) {
      return audioLoadRef.current;
    }
    const pending = import('./engine-3d/audio-synthesizer/EtherAudioEngine.js')
      .then((module) => {
        if (!mountedRef.current) return null;
        const engine = new module.EtherAudioEngine();
        audioRef.current = engine;
        setAudioEngineState(engine);
        return engine;
      })
      .catch(() => {
        audioLoadRef.current = null;
        return null;
      });
    audioLoadRef.current = pending;
    return pending;
  }, []);

  useEffect(() => {
    mountedRef.current = true;
    const onVisibilityChange = (): void => {
      const engine = audioRef.current;
      if (!engine) return;
      if (document.hidden || stageStateRef.current.hasPage) {
        engine.suspend();
      } else {
        engine.resume();
      }
    };
    document.addEventListener('visibilitychange', onVisibilityChange);
    return () => {
      mountedRef.current = false;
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
      audioRef.current?.dispose();
      audioRef.current = null;
      audioLoadRef.current = null;
    };
  }, []);

  useEffect(() => {
    if (hasPage) {
      audioRef.current?.suspend();
      setStageReady(false);
      setProgress(0);
      setFailedMessage(null);
      if (!entered) {
        setEntered(true);
        setCurtainMounted(false);
        markSessionEntered();
      }
      return;
    }

    void ensureAudioEngine().then((engine) => {
      if (!engine || !mountedRef.current || stageStateRef.current.hasPage) return;
      if (!document.hidden && engine.isEnabled) {
        engine.resume();
      }
    });
  }, [hasPage, entered, ensureAudioEngine]);

  useEffect(() => {
    if (!entered || !curtainMounted) return;
    const timer = window.setTimeout(() => {
      setCurtainMounted(false);
    }, 1200);
    return () => window.clearTimeout(timer);
  }, [entered, curtainMounted]);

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
    if (stageStateRef.current.hasPage) {
      if (audioRef.current?.isEnabled) {
        const next = audioRef.current.toggle();
        setAudioEnabled(next);
      }
      return;
    }
    const applyToggle = (engine: EtherAudioEngine | null): void => {
      if (!engine || !mountedRef.current || stageStateRef.current.hasPage) return;
      const next = engine.toggle();
      setAudioEnabled(next);
      if (next) {
        engine.setMode(cameraMode, true);
        engine.playPress();
      }
    };
    if (audioRef.current) {
      applyToggle(audioRef.current);
      return;
    }
    void ensureAudioEngine().then(applyToggle);
  }, [cameraMode, ensureAudioEngine]);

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
    markSessionEntered();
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
        <Suspense fallback={null}>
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
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.news) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <NewsPage />
        </Suspense>
      );
    }
    if (normalizedPath.startsWith(`${ROUTES.news}/`)) {
      const slug = safeDecodeUriSegment(normalizedPath.slice(ROUTES.news.length + 1));
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <NewsArticlePage slug={slug} />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.guides) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <AboutAndGuidesPage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.world || normalizedPath === '/atlas') {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <WorldAtlasPage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.armory) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <ArmoryProfilePage />
        </Suspense>
      );
    }
    if (normalizedPath.startsWith(`${ROUTES.armory}/`)) {
      const characterName = safeDecodeUriSegment(normalizedPath.slice(ROUTES.armory.length + 1));
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <ArmoryProfilePage characterName={characterName} />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.media) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <MediaGalleryPage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.status) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <ServerStatusPage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.leaderboards) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <LeaderboardsPage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.store) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <WebStorePage />
        </Suspense>
      );
    }
    if (normalizedPath === ROUTES.download) {
      return (
        <Suspense fallback={<PortalLoadingFallback />}>
          <DownloadPage />
        </Suspense>
      );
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
      {/* Route-Scoped WebGL Stage (mounted exclusively on '/' so <= 1 WebGL2 context is ever active) */}
      {!hasPage ? (
        <div id="stage">
          <Suspense
            fallback={
              <div
                className={`relative w-full h-full overflow-hidden ${
                  themeId === 'cauldron-of-ash' ? 'bg-[#0a0605]' : 'bg-[#04070d]'
                }`}
                aria-hidden="true"
              />
            }
          >
            <EtherStageCanvas
              ref={stageRef}
              activeAnimus={activeAnimus}
              cameraMode={cameraMode}
              stageMode={stageMode}
              themeId={themeId}
              quality={quality}
              photoSettings={photoSettings}
              entered={entered}
              backgroundMode={false}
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
          </Suspense>
        </div>
      ) : null}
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
        <Suspense fallback={null}>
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
        </Suspense>
      ) : null}

      {entered && !hasPage && stageMode === 'photo' ? (
        <Suspense fallback={null}>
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
        </Suspense>
      ) : null}

      {portalFlash ? <div className="portal-flash-overlay" aria-hidden="true" /> : null}

      {entered || hasPage ? (
        <Suspense fallback={null}>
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
        </Suspense>
      ) : null}

      {!hasPage && curtainMounted ? (
        <Suspense fallback={null}>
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
        </Suspense>
      ) : null}

      {authModalOpen ? (
        <Suspense fallback={null}>
          <AuthModal />
        </Suspense>
      ) : null}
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
