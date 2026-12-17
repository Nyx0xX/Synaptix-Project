import React, { useCallback, useRef, useState } from 'react';
import {
  ANIMUS_KEYS,
  ANIMUS_REGISTRY,
  type AnimusKey,
  type ExploreHudSnapshot,
  type ShardCollectedEvent,
} from '../engine-3d/index.js';

export interface ExploreHudProps {
  snapshot: ExploreHudSnapshot | null;
  activeAnimus: AnimusKey;
  audioEnabled: boolean;
  shardToast: ShardCollectedEvent | null;
  portalPromptRef: React.RefObject<HTMLDivElement>;
  portalLabelRef: React.RefObject<HTMLSpanElement>;
  portalSubtitleRef: React.RefObject<HTMLSpanElement>;
  onRequestPointerLock: () => void;
  onEnterPhotoMode: () => void;
  onToggleAudio: () => void;
  onExitExplore: () => void;
  onSelectAnimus: (key: AnimusKey) => void;
  onVirtualMove: (dx: number, dz: number) => void;
  onVirtualJump: (held: boolean) => void;
  onVirtualDash: () => void;
  onVirtualNova: () => void;
  onVirtualInteract: () => void;
}

const DEFAULT_SHARD_TOTAL = 5;
const STICK_MAX_RADIUS = 34;

function clamp01(value: number): number {
  return Math.max(0, Math.min(1, value));
}

function ExploreHudComponent({
  snapshot,
  activeAnimus,
  audioEnabled,
  shardToast,
  portalPromptRef,
  portalLabelRef,
  portalSubtitleRef,
  onRequestPointerLock,
  onEnterPhotoMode,
  onToggleAudio,
  onExitExplore,
  onSelectAnimus,
  onVirtualMove,
  onVirtualJump,
  onVirtualDash,
  onVirtualNova,
  onVirtualInteract,
}: ExploreHudProps): React.ReactElement {
  const currentAnimusKey = snapshot?.activeAnimus ?? activeAnimus;
  const currentAnimus = ANIMUS_REGISTRY[currentAnimusKey];
  const shardsTotal = snapshot?.shardsTotal ?? DEFAULT_SHARD_TOTAL;
  const shardsCollected = snapshot?.shardsCollected ?? 0;
  const dashReady = 1 - clamp01(snapshot?.dashCooldownRatio ?? 0);
  const novaReady = 1 - clamp01(snapshot?.novaCooldownRatio ?? 0);
  const isHovering = Boolean(snapshot?.isHovering);
  const isPointerLocked = Boolean(snapshot?.isPointerLocked);
  const hasNearbyPortal = Boolean(snapshot?.nearbyPortal);

  const stickRef = useRef<HTMLDivElement | null>(null);
  const stickPointerIdRef = useRef<number | null>(null);
  const [stickOffset, setStickOffset] = useState<{ x: number; y: number }>({ x: 0, y: 0 });

  const updateStickFromEvent = useCallback(
    (clientX: number, clientY: number) => {
      const el = stickRef.current;
      if (!el) return;
      const rect = el.getBoundingClientRect();
      const cx = rect.left + rect.width * 0.5;
      const cy = rect.top + rect.height * 0.5;
      let dx = clientX - cx;
      let dy = clientY - cy;
      const dist = Math.hypot(dx, dy);
      if (dist > STICK_MAX_RADIUS && dist > 0) {
        const scale = STICK_MAX_RADIUS / dist;
        dx *= scale;
        dy *= scale;
      }
      setStickOffset({ x: dx, y: dy });
      onVirtualMove(dx / STICK_MAX_RADIUS, dy / STICK_MAX_RADIUS);
    },
    [onVirtualMove]
  );

  const handleStickPointerDown = useCallback(
    (event: React.PointerEvent<HTMLDivElement>) => {
      event.preventDefault();
      stickPointerIdRef.current = event.pointerId;
      event.currentTarget.setPointerCapture?.(event.pointerId);
      updateStickFromEvent(event.clientX, event.clientY);
    },
    [updateStickFromEvent]
  );

  const handleStickPointerMove = useCallback(
    (event: React.PointerEvent<HTMLDivElement>) => {
      if (stickPointerIdRef.current !== event.pointerId) return;
      event.preventDefault();
      updateStickFromEvent(event.clientX, event.clientY);
    },
    [updateStickFromEvent]
  );

  const resetStick = useCallback(
    (event: React.PointerEvent<HTMLDivElement>) => {
      if (stickPointerIdRef.current !== event.pointerId) return;
      stickPointerIdRef.current = null;
      setStickOffset({ x: 0, y: 0 });
      onVirtualMove(0, 0);
    },
    [onVirtualMove]
  );

  const handleCycleAnimus = useCallback(() => {
    const idx = ANIMUS_KEYS.indexOf(currentAnimusKey);
    const nextKey = ANIMUS_KEYS[(idx + 1) % ANIMUS_KEYS.length] ?? 'isis';
    onSelectAnimus(nextKey);
  }, [currentAnimusKey, onSelectAnimus]);

  return (
    <div className="explore-hud" aria-label="Sanctuary Exploration HUD">
      {/* Top-Left: Ether Shards Tracker & Active Animus Chip */}
      <div className="explore-top-left pointer">
        <div
          className={`explore-shard-card${shardsCollected >= shardsTotal ? ' is-awakened' : ''}`}
          aria-label={`Ether Shards collected: ${shardsCollected} of ${shardsTotal}`}
        >
          <div className="explore-shard-head">
            <span className="explore-shard-count">
              {shardsCollected} / {shardsTotal}
            </span>
            <span className="explore-shard-label">
              {shardsCollected >= shardsTotal ? 'SANCTUARY AWAKENED' : 'ETHER SHARDS'}
            </span>
          </div>
          <div className="explore-shard-pips" aria-hidden="true">
            {Array.from({ length: shardsTotal }, (_, index) => {
              const collected = index < shardsCollected;
              return (
                <svg
                  key={index}
                  className={`shard-pip${collected ? ' is-collected' : ''}`}
                  viewBox="0 0 16 16"
                  fill="none"
                >
                  <path
                    d="M8 1.5L13.5 8L8 14.5L2.5 8Z"
                    fill={collected ? 'currentColor' : 'none'}
                    stroke="currentColor"
                    strokeWidth="1.35"
                    strokeLinejoin="round"
                  />
                </svg>
              );
            })}
          </div>
        </div>

        <button
          type="button"
          className="explore-animus-chip"
          style={{ ['--accent' as string]: currentAnimus.accent }}
          onClick={handleCycleAnimus}
          title="Cycle summoned Animus (1–4)"
        >
          <svg
            className="explore-animus-crest"
            viewBox="0 0 64 64"
            fill="none"
            stroke="currentColor"
            strokeWidth="2.4"
            strokeLinejoin="round"
            aria-hidden="true"
          >
            <path d={currentAnimus.crest} />
          </svg>
          <span className="explore-animus-meta">
            <strong>{currentAnimus.name}</strong>
            <span>{currentAnimus.epithet}</span>
          </span>
        </button>
      </div>

      {/* Top-Right: Free Look, Photo, Audio, Exit */}
      <div className="explore-top-right pointer">
        <button
          type="button"
          className={`explore-btn explore-free-look-btn${isPointerLocked ? ' is-active' : ''}`}
          aria-pressed={isPointerLocked}
          onClick={onRequestPointerLock}
        >
          <svg
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.5"
            aria-hidden="true"
          >
            <circle cx="12" cy="12" r="3" />
            <path d="M12 3v4M12 17v4M3 12h4M17 12h4" strokeLinecap="round" />
          </svg>
          <span>{isPointerLocked ? 'Locked' : 'Free Look'}</span>
        </button>

        <button type="button" className="explore-btn" onClick={onEnterPhotoMode}>
          <svg
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.5"
            aria-hidden="true"
          >
            <path d="M3 7h5l2-3h4l2 3h5v13H3Z" />
            <circle cx="12" cy="13" r="3.5" />
          </svg>
          <span>Photo</span>
          <kbd>P</kbd>
        </button>

        <button
          type="button"
          className={`explore-btn explore-icon-only${audioEnabled ? ' is-active' : ''}`}
          aria-pressed={audioEnabled}
          aria-label={audioEnabled ? 'Mute atmospheric audio' : 'Enable atmospheric audio'}
          onClick={onToggleAudio}
        >
          <svg
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.5"
            strokeLinecap="round"
            strokeLinejoin="round"
            aria-hidden="true"
          >
            <path d="M11 5 6 9H3v6h3l5 4z" />
            <path
              d="M15.5 8.5a5 5 0 0 1 0 7M18.5 5.8a9 9 0 0 1 0 12.4"
              opacity={audioEnabled ? '1' : '0.35'}
            />
          </svg>
        </button>

        <button type="button" className="explore-btn explore-exit-btn" onClick={onExitExplore}>
          <span>Exit</span>
          <kbd>ESC</kbd>
        </button>
      </div>

      {/* Projected 3D Runestone Portal Prompt (updated imperatively via ref, zero re-renders) */}
      <div
        ref={portalPromptRef}
        className="explore-portal-prompt"
        aria-hidden="true"
      >
        <kbd className="explore-portal-key">E</kbd>
        <span className="explore-portal-copy">
          <span ref={portalLabelRef} className="explore-portal-title" />
          <span ref={portalSubtitleRef} className="explore-portal-sub" />
        </span>
      </div>

      {/* Shard Collection Lore Whisper */}
      <div className="shard-toast-region" aria-live="polite" aria-atomic="true">
        {shardToast ? (
          <div key={shardToast.id} className="shard-toast">
            <svg
              className="shard-toast-icon"
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="1.5"
              aria-hidden="true"
            >
              <path
                d="M12 2.5L15.2 9.2L21.5 12L15.2 14.8L12 21.5L8.8 14.8L2.5 12L8.8 9.2Z"
                fill="currentColor"
                fillOpacity="0.18"
                strokeLinejoin="round"
              />
            </svg>
            <div className="shard-toast-body">
              <div className="shard-toast-head">
                <span className="shard-toast-count">
                  SHARD {shardToast.totalCollected} / {shardToast.totalShards}
                </span>
                <strong>{shardToast.title}</strong>
              </div>
              <p>{shardToast.lore}</p>
            </div>
          </div>
        ) : null}
      </div>

      {/* Bottom-Center Architectural Keycap Strip */}
      <div className="explore-keycaps" aria-label="Exploration controls">
        <div className="keycap-item">
          <kbd>WASD</kbd>
          <span>Run</span>
        </div>

        <div className={`keycap-item${isHovering ? ' is-lit' : ''}`}>
          <kbd>SPACE</kbd>
          <span>Jump / Hover</span>
        </div>

        <div className={`keycap-item has-meter${dashReady < 0.999 ? ' is-cooling' : ''}`}>
          <kbd>SHIFT</kbd>
          <span>Dash</span>
          <span className="keycap-meter" aria-hidden="true">
            <i style={{ transform: `scaleX(${dashReady})` }} />
          </span>
        </div>

        <div className={`keycap-item has-meter${novaReady < 0.999 ? ' is-cooling' : ''}`}>
          <kbd>LMB</kbd>
          <span>Nova</span>
          <span className="keycap-meter" aria-hidden="true">
            <i style={{ transform: `scaleX(${novaReady})` }} />
          </span>
        </div>

        <div className="keycap-item">
          <kbd>1–4</kbd>
          <span>Animus</span>
        </div>

        <div className={`keycap-item${hasNearbyPortal ? ' is-lit' : ''}`}>
          <kbd>E</kbd>
          <span>Portal</span>
        </div>
      </div>

      {/* Touch / Narrow-Screen Controls */}
      <div className="touch-controls">
        <div
          ref={stickRef}
          className="touch-stick pointer"
          role="application"
          aria-label="Virtual movement stick"
          onPointerDown={handleStickPointerDown}
          onPointerMove={handleStickPointerMove}
          onPointerUp={resetStick}
          onPointerCancel={resetStick}
        >
          <span className="touch-stick-cross" aria-hidden="true" />
          <span
            className="touch-stick-nub"
            style={{ transform: `translate3d(${stickOffset.x}px, ${stickOffset.y}px, 0)` }}
          />
        </div>

        <div className="touch-actions pointer">
          <button
            type="button"
            className={`touch-action-btn${isHovering ? ' is-active' : ''}`}
            onPointerDown={(event) => {
              event.preventDefault();
              onVirtualJump(true);
            }}
            onPointerUp={() => onVirtualJump(false)}
            onPointerCancel={() => onVirtualJump(false)}
            onPointerLeave={() => onVirtualJump(false)}
          >
            Hover
          </button>
          <button
            type="button"
            className={`touch-action-btn${dashReady < 0.999 ? ' is-cooling' : ''}`}
            onClick={onVirtualDash}
          >
            Dash
          </button>
          <button
            type="button"
            className={`touch-action-btn${novaReady < 0.999 ? ' is-cooling' : ''}`}
            onClick={onVirtualNova}
          >
            Nova
          </button>
          <button
            type="button"
            className={`touch-action-btn${hasNearbyPortal ? ' is-portal-ready' : ''}`}
            onClick={onVirtualInteract}
          >
            Enter
          </button>
        </div>
      </div>
    </div>
  );
}

export const ExploreHud = React.memo(ExploreHudComponent);
