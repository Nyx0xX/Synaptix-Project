import { forwardRef, memo, useEffect, useImperativeHandle, useRef, useState } from 'react';

import { isWebGLAvailable } from '../shared/modelConditioning';
import { EtherStageEngine } from './EtherStageEngine';
import type {
  EtherStageCanvasProps,
  EtherStageHandle,
  PhotoPresetId,
} from './etherTypes';

/**
 * Interactive 3D Floating Glacial Iceberg Sanctuary (*Ether of Heaven* / *Cauldron of Ash*)
 * WebGL canvas with imperative `EtherStageHandle` ref, automatic WebGL-unavailable themed
 * fallback art, ref-stabilized callbacks, and strict unmount disposal.
 */
export const EtherStageCanvas = memo(
  forwardRef<EtherStageHandle, EtherStageCanvasProps>(function EtherStageCanvas(
    {
      activeAnimus = 'isis',
      cameraMode = 'hero',
      stageMode = 'showcase',
      themeId = 'ether-of-heaven',
      quality = 'auto',
      photoSettings,
      entered = false,
      backgroundMode = false,
      audioEngine = null,
      onProgress,
      onReady,
      onError,
      onSelectAnimus,
      onRequestExitExplore,
      onRequestTogglePhoto,
      onExploreSnapshot,
      onPortalPromptUpdate,
      onPortalNavigate,
      onShardCollected,
      className = '',
    },
    ref,
  ) {
    const containerRef = useRef<HTMLDivElement | null>(null);
    const engineRef = useRef<EtherStageEngine | null>(null);
    const [fallbackActive, setFallbackActive] = useState<boolean>(() => !isWebGLAvailable());
    const [isReady, setIsReady] = useState(false);

    // Ref-stabilized callbacks so parent re-renders never tear down the WebGL context
    const callbacksRef = useRef({
      onProgress,
      onReady,
      onError,
      onSelectAnimus,
      onRequestExitExplore,
      onRequestTogglePhoto,
      onExploreSnapshot,
      onPortalPromptUpdate,
      onPortalNavigate,
      onShardCollected,
    });
    callbacksRef.current = {
      onProgress,
      onReady,
      onError,
      onSelectAnimus,
      onRequestExitExplore,
      onRequestTogglePhoto,
      onExploreSnapshot,
      onPortalPromptUpdate,
      onPortalNavigate,
      onShardCollected,
    };

    const propsRef = useRef({
      activeAnimus,
      cameraMode,
      stageMode,
      themeId,
      quality,
      photoSettings,
      entered,
      backgroundMode,
      audioEngine,
    });
    propsRef.current = {
      activeAnimus,
      cameraMode,
      stageMode,
      themeId,
      quality,
      photoSettings,
      entered,
      backgroundMode,
      audioEngine,
    };

    const hasTriggeredEntranceRef = useRef(false);

    useImperativeHandle(
      ref,
      () => ({
        captureSnapshot: (width?: number, height?: number) =>
          engineRef.current?.captureSnapshot(width, height) ?? Promise.resolve(null),
        setPhotoPreset: (preset: PhotoPresetId) => {
          engineRef.current?.setPhotoPreset(preset);
        },
        resetToShowcase: () => {
          engineRef.current?.resetToShowcase();
        },
        requestPointerLock: () => {
          engineRef.current?.requestPointerLock();
        },
        setVirtualMove: (dx: number, dz: number) => {
          engineRef.current?.setVirtualMove(dx, dz);
        },
        triggerVirtualJump: (held: boolean) => {
          engineRef.current?.triggerVirtualJump(held);
        },
        triggerVirtualDash: () => {
          engineRef.current?.triggerVirtualDash();
        },
        triggerVirtualNova: () => {
          engineRef.current?.triggerVirtualNova();
        },
        triggerVirtualInteract: () => {
          engineRef.current?.triggerVirtualInteract();
        },
      }),
      [],
    );

    useEffect(() => {
      const container = containerRef.current;
      if (!container || fallbackActive) return;

      const engine = new EtherStageEngine(
        container,
        {
          onProgress: (pct, stage) => callbacksRef.current.onProgress?.(pct, stage),
          onReady: () => {
            setIsReady(true);
            const current = propsRef.current;
            engine.setAudioEngine(current.audioEngine ?? null);
            engine.setTheme(current.themeId, true);
            engine.setQuality(current.quality);
            if (current.photoSettings) {
              engine.setPhotoSettings(current.photoSettings);
            }
            if (current.cameraMode) {
              engine.setCameraMode(current.cameraMode, true);
            }
            if (current.stageMode && current.stageMode !== 'showcase') {
              engine.setStageMode(current.stageMode, true);
            }
            engine.setBackgroundMode(current.backgroundMode);
            callbacksRef.current.onReady?.();
          },
          onError: (err) => {
            setFallbackActive(true);
            callbacksRef.current.onError?.(err);
          },
          onSelectAnimus: (key) => callbacksRef.current.onSelectAnimus?.(key),
          onRequestExitExplore: () => callbacksRef.current.onRequestExitExplore?.(),
          onRequestTogglePhoto: () => callbacksRef.current.onRequestTogglePhoto?.(),
          onExploreSnapshot: (snapshot) => callbacksRef.current.onExploreSnapshot?.(snapshot),
          onPortalPromptUpdate: (prompt) => callbacksRef.current.onPortalPromptUpdate?.(prompt),
          onPortalNavigate: (event) => callbacksRef.current.onPortalNavigate?.(event),
          onShardCollected: (event) => callbacksRef.current.onShardCollected?.(event),
        },
        propsRef.current.quality,
        propsRef.current.themeId,
      );

      engineRef.current = engine;
      engine.setBackgroundMode(propsRef.current.backgroundMode);
      void engine.init();

      return () => {
        hasTriggeredEntranceRef.current = false;
        setIsReady(false);
        engine.dispose();
        engineRef.current = null;
      };
    }, [fallbackActive]);

    // Trigger initial summoning beam & chord when entered transitions to true
    useEffect(() => {
      if (!isReady || !entered || hasTriggeredEntranceRef.current) return;
      hasTriggeredEntranceRef.current = true;
      const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
      const targetAnimus = propsRef.current.activeAnimus ?? 'isis';
      const timer = window.setTimeout(
        () => {
          engineRef.current?.summon(targetAnimus);
        },
        reducedMotion ? 0 : 600,
      );
      return () => {
        window.clearTimeout(timer);
      };
    }, [entered, isReady]);

    useEffect(() => {
      if (!isReady || !entered || !hasTriggeredEntranceRef.current) return;
      if (activeAnimus !== undefined) {
        engineRef.current?.summon(activeAnimus);
      }
    }, [activeAnimus, entered, isReady]);

    useEffect(() => {
      engineRef.current?.setCameraMode(cameraMode);
    }, [cameraMode]);

    useEffect(() => {
      engineRef.current?.setStageMode(stageMode);
    }, [stageMode]);

    useEffect(() => {
      engineRef.current?.setTheme(themeId);
    }, [themeId]);

    useEffect(() => {
      engineRef.current?.setQuality(quality);
    }, [quality]);

    useEffect(() => {
      if (photoSettings) {
        engineRef.current?.setPhotoSettings(photoSettings);
      }
    }, [photoSettings]);

    useEffect(() => {
      engineRef.current?.setBackgroundMode(backgroundMode);
    }, [backgroundMode]);

    useEffect(() => {
      engineRef.current?.setAudioEngine(audioEngine ?? null);
    }, [audioEngine, isReady]);

    const isCauldron = themeId === 'cauldron-of-ash';
    const bgClass = isCauldron ? 'bg-[#0a0605]' : 'bg-[#04070d]';

    if (fallbackActive) {
      const fallbackSrc = isCauldron
        ? '/assets/media/sanctuary-fallback-v2.webp'
        : '/assets/media/sanctuary-fallback-v1.webp';
      const fallbackAlt = isCauldron
        ? 'Cauldron of Ash — Reforged Faith Online'
        : 'Ether of Heaven — Reforged Faith Online';

      return (
        <div
          className={`relative w-full h-full overflow-hidden ${bgClass} ${
            backgroundMode ? 'pointer-events-none' : ''
          } ${className}`}
          role="img"
          aria-label={fallbackAlt}
        >
          <img
            src={fallbackSrc}
            alt={fallbackAlt}
            className="w-full h-full object-cover opacity-90"
          />
          <div
            className={`pointer-events-none absolute inset-0 bg-gradient-to-t ${
              isCauldron
                ? 'from-[#0a0605] via-transparent to-[#0a0605]/60'
                : 'from-[#04070d] via-transparent to-[#04070d]/60'
            }`}
          />
        </div>
      );
    }

    const cursorClass = backgroundMode
      ? 'pointer-events-none'
      : stageMode === 'explore'
        ? 'cursor-crosshair'
        : 'cursor-grab active:cursor-grabbing';

    return (
      <div
        ref={containerRef}
        className={`relative w-full h-full overflow-hidden ${bgClass} ${cursorClass} ${className}`}
        aria-label={
          isCauldron
            ? 'Interactive 3D Cauldron of Ash sanctuary stage'
            : 'Interactive 3D Ether of Heaven sanctuary stage'
        }
      />
    );
  }),
);

export default EtherStageCanvas;
