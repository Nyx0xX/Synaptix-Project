import { memo, useEffect, useRef, useState } from 'react';
import { isWebGLAvailable } from '../shared/modelConditioning';
import {
  type ArchetypeCode,
  CharacterStudioEngine,
  type CharacterStudioCanvasProps,
} from './CharacterStudioEngine';

const ARCHETYPE_FALLBACK_MEDIA: Record<ArchetypeCode, string> = {
  BELMALE: '/assets/media/BELLATO.png',
  BELFEMALE: '/assets/media/BELLATO.png',
  CORMALE: '/assets/media/CORA.png',
  CORFEMALE: '/assets/media/CORA.png',
  ACCRETIA: '/assets/media/ACCRETIA.png',
};

/**
 * Interactive 3D Character Viewer for RF Online archetypes with automatic
 * bounding-box framing, faction studio lighting, and Talic Resonance Aura.
 */
export const CharacterStudioCanvas = memo(function CharacterStudioCanvas({
  archetype,
  baseAppearance,
  weaponUpgradeTier = 0,
  armorUpgradeTier = 0,
  cameraPreset = 'stance',
  autoRotate = true,
  animatePose = true,
  className = '',
  onReady,
  onError,
}: CharacterStudioCanvasProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const engineRef = useRef<CharacterStudioEngine | null>(null);
  const [fallbackActive, setFallbackActive] = useState<boolean>(() => !isWebGLAvailable());

  const callbacksRef = useRef({ onReady, onError });
  callbacksRef.current = { onReady, onError };

  useEffect(() => {
    const container = containerRef.current;
    if (!container || fallbackActive) return;

    const engine = new CharacterStudioEngine(container, {
      onReady: () => callbacksRef.current.onReady?.(),
      onError: (err) => {
        setFallbackActive(true);
        callbacksRef.current.onError?.(err);
      },
    });

    engineRef.current = engine;

    return () => {
      engine.dispose();
      engineRef.current = null;
    };
  }, [fallbackActive]);

  useEffect(() => {
    void engineRef.current?.setArchetype(archetype);
  }, [archetype, fallbackActive]);

  useEffect(() => {
    engineRef.current?.setBaseAppearance(baseAppearance);
  }, [
    baseAppearance?.faceIndex,
    baseAppearance?.hairIndex,
    baseAppearance?.upperIndex,
    baseAppearance?.lowerIndex,
    baseAppearance?.glovesIndex,
    baseAppearance?.shoesIndex,
    fallbackActive,
  ]);

  useEffect(() => {
    engineRef.current?.setUpgradeTiers(weaponUpgradeTier, armorUpgradeTier);
  }, [weaponUpgradeTier, armorUpgradeTier, fallbackActive]);

  useEffect(() => {
    engineRef.current?.setCameraPreset(cameraPreset);
  }, [cameraPreset, fallbackActive]);

  useEffect(() => {
    engineRef.current?.setAutoRotate(autoRotate);
  }, [autoRotate, fallbackActive]);

  useEffect(() => {
    engineRef.current?.setAnimationEnabled(animatePose);
  }, [animatePose, fallbackActive]);

  if (fallbackActive) {
    return (
      <div
        className={`relative w-full h-full overflow-hidden bg-[#070e1d] flex items-center justify-center ${className}`}
        role="img"
        aria-label={`${archetype} character preview`}
      >
        <img
          src={ARCHETYPE_FALLBACK_MEDIA[archetype]}
          alt={`${archetype} archetype`}
          className="w-full h-full object-cover opacity-85"
        />
      </div>
    );
  }

  return (
    <div
      ref={containerRef}
      className={`relative w-full h-full overflow-hidden bg-transparent cursor-grab active:cursor-grabbing ${className}`}
      aria-label={`Interactive 3D viewer for ${archetype}`}
    />
  );
});
