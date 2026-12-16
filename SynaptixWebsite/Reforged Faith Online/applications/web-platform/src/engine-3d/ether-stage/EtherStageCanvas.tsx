import { memo, useEffect, useRef, useState } from 'react';
import { isWebGLAvailable } from '../shared/modelConditioning';
import { EtherStageEngine } from './EtherStageEngine';
import type { EtherStageCanvasProps } from './etherTypes';

/**
 * Interactive 3D *Ether of Heaven* WebGL canvas with automatic WebGL-unavailable
 * fallback to `/assets/media/ether-panorama.png` and strict unmount disposal.
 */
export const EtherStageCanvas = memo(function EtherStageCanvas({
  activeAnimus = 'isis',
  cameraMode = 'hero',
  quality = 'auto',
  entered = false,
  backgroundMode = false,
  audioEngine = null,
  onSelectAnimus,
  onReady,
  onError,
  onProgress,
  className = '',
}: EtherStageCanvasProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const engineRef = useRef<EtherStageEngine | null>(null);
  const [fallbackActive, setFallbackActive] = useState<boolean>(() => !isWebGLAvailable());
  const [isReady, setIsReady] = useState(false);

  const callbacksRef = useRef({ onReady, onError, onProgress, onSelectAnimus });
  callbacksRef.current = { onReady, onError, onProgress, onSelectAnimus };

  const propsRef = useRef({ activeAnimus, cameraMode, quality, entered, backgroundMode });
  propsRef.current = { activeAnimus, cameraMode, quality, entered, backgroundMode };

  const hasTriggeredEntranceRef = useRef(false);

  useEffect(() => {
    const container = containerRef.current;
    if (!container || fallbackActive) return;

    const engine = new EtherStageEngine(
      container,
      {
        onProgress: (pct, stage) => callbacksRef.current.onProgress?.(pct, stage),
        onReady: () => {
          setIsReady(true);
          engine.setBackgroundMode(propsRef.current.backgroundMode);
          if (propsRef.current.cameraMode) {
            engine.setCameraMode(propsRef.current.cameraMode, true);
          }
          callbacksRef.current.onReady?.();
        },
        onError: (err) => {
          setFallbackActive(true);
          callbacksRef.current.onError?.(err);
        },
        onSelectAnimus: (key) => callbacksRef.current.onSelectAnimus?.(key),
      },
      propsRef.current.quality,
    );

    engineRef.current = engine;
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
    const targetAnimus = propsRef.current.activeAnimus || 'isis';
    const timer = window.setTimeout(() => {
      engineRef.current?.summon(targetAnimus);
    }, reducedMotion ? 0 : 600);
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
    engineRef.current?.setQuality(quality);
  }, [quality]);

  useEffect(() => {
    engineRef.current?.setBackgroundMode(backgroundMode);
  }, [backgroundMode]);

  useEffect(() => {
    engineRef.current?.setAudioEngine(audioEngine ?? null);
  }, [audioEngine, isReady]);

  if (fallbackActive) {
    return (
      <div
        className={`relative w-full h-full overflow-hidden bg-[#070e1d] ${
          backgroundMode ? 'pointer-events-none' : ''
        } ${className}`}
        role="img"
        aria-label="Ether of Heaven frozen fortress panorama"
      >
        <img
          src="/assets/media/ether-panorama.png"
          alt="Ether of Heaven — Reforged Faith Online"
          className="w-full h-full object-cover opacity-85"
        />
        <div className="pointer-events-none absolute inset-0 bg-gradient-to-t from-[#070e1d] via-transparent to-[#070e1d]/60" />
      </div>
    );
  }

  return (
    <div
      ref={containerRef}
      className={`relative w-full h-full overflow-hidden bg-[#070e1d] ${
        backgroundMode ? 'pointer-events-none' : 'cursor-grab active:cursor-grabbing'
      } ${className}`}
      aria-label="Interactive 3D Ether of Heaven stage"
    />
  );
});
