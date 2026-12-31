import React, { useEffect, useRef } from 'react';
import { useTheme } from '@reforged-faith/design-system';

export interface EntranceCurtainProps {
  progress: number;
  stageLabel: string;
  loreLine: string;
  ready: boolean;
  entered: boolean;
  failedMessage: string | null;
  audioEnabled: boolean;
  onEnter: () => void;
  onToggleAudio: () => void;
  onRetry: () => void;
}

function EntranceCurtainComponent({
  progress,
  stageLabel,
  loreLine,
  ready,
  entered,
  failedMessage,
  audioEnabled,
  onEnter,
  onToggleAudio,
  onRetry,
}: EntranceCurtainProps): React.ReactElement {
  const { theme, themeId } = useTheme();
  const clampedTarget = Math.max(0, Math.min(100, ready ? 100 : progress));
  const fillRef = useRef<HTMLElement | null>(null);
  const pctRef = useRef<HTMLElement | null>(null);
  const barRef = useRef<HTMLDivElement | null>(null);
  const targetRef = useRef(clampedTarget);
  const displayRef = useRef(clampedTarget);
  const readyRef = useRef(ready);

  targetRef.current = clampedTarget;
  readyRef.current = ready;

  useEffect(() => {
    if (entered) return;

    const prefersReducedMotion =
      typeof window !== 'undefined' &&
      window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;

    const applyDom = (val: number): void => {
      const clamped = Math.max(0, Math.min(100, val));
      const rounded = Math.round(clamped);
      if (fillRef.current) {
        fillRef.current.style.transform = `scaleX(${clamped / 100})`;
      }
      if (pctRef.current) {
        pctRef.current.textContent = `${rounded}%`;
      }
      if (barRef.current) {
        barRef.current.setAttribute('aria-valuenow', String(rounded));
      }
    };

    if (prefersReducedMotion || failedMessage) {
      displayRef.current = targetRef.current;
      applyDom(displayRef.current);
      return;
    }

    let rafId = 0;
    let lastTs = 0;

    const tick = (ts: number): void => {
      if (lastTs === 0) lastTs = ts;
      const dt = Math.min(0.05, Math.max(0.001, (ts - lastTs) / 1000));
      lastTs = ts;

      const target = targetRef.current;
      const current = displayRef.current;

      // Reset cleanly if retry restarted loading back near 0
      if (target < current - 20) {
        displayRef.current = target;
        applyDom(target);
      } else {
        const lambda = readyRef.current ? 16 : 9;
        const next = target + (current - target) * Math.exp(-lambda * dt);
        displayRef.current = Math.abs(target - next) < 0.08 ? target : next;
        applyDom(displayRef.current);
      }

      rafId = window.requestAnimationFrame(tick);
    };

    rafId = window.requestAnimationFrame(tick);
    return () => {
      if (rafId) window.cancelAnimationFrame(rafId);
    };
  }, [entered, failedMessage]);

  const initialPct = Math.round(clampedTarget);
  const fillScale = clampedTarget / 100;
  const sanctuarySubtitle =
    themeId === 'cauldron-of-ash'
      ? 'Volcanic Obsidian Sanctuary · 10,420 metres above Planet Novus'
      : 'Floating Glacial Sanctuary · 10,420 metres above Planet Novus';

  return (
    <div
      id="curtain"
      className={entered ? 'done' : ''}
      aria-busy={!ready && !failedMessage}
      aria-label={`Enter ${theme.name}`}
    >
      <div className="curtain-inner">
        <svg
          className="curtain-sigil"
          viewBox="0 0 100 100"
          fill="none"
          stroke="currentColor"
          aria-hidden="true"
        >
          <g className="orbit">
            <circle cx="50" cy="50" r="44" strokeWidth=".7" opacity=".3" strokeDasharray="3 7" />
          </g>
          <g className="orbit-r">
            <circle
              cx="50"
              cy="50"
              r="35"
              strokeWidth=".7"
              opacity=".45"
              strokeDasharray="26 10"
            />
          </g>
          <path
            d="M50 12l8.6 23.4L82 50l-23.4 8.6L50 88l-8.6-29.4L18 50l23.4-14.6z"
            strokeWidth="1.1"
            strokeLinejoin="round"
          />
          <circle cx="50" cy="50" r="6" fill="currentColor" stroke="none" opacity=".9" />
        </svg>

        <p className="curtain-brand">Reforged Faith Online</p>
        <h2 className="curtain-title">{theme.name.toUpperCase()}</h2>
        <p className="curtain-sub">{sanctuarySubtitle}</p>

        <div
          ref={barRef}
          className={`loadbar${ready || failedMessage ? ' complete' : ''}`}
          id="loadProgress"
          role="progressbar"
          aria-label="Scene preparation"
          aria-valuemin={0}
          aria-valuemax={100}
          aria-valuenow={initialPct}
        >
          <i ref={fillRef} id="loadFill" style={{ transform: `scaleX(${fillScale})` }} />
        </div>

        <div className="load-meta">
          <span id="loadStage" role="status" aria-live="polite">
            {failedMessage ? 'Unable to enter Sanctuary' : stageLabel}
          </span>
          <b ref={pctRef} id="loadPct">{initialPct}%</b>
        </div>

        <p id="loadLore">{failedMessage || loreLine}</p>

        <div className="enter-wrap">
          <button
            type="button"
            className={`cta${ready && !failedMessage ? ' show' : ''}`}
            id="enterBtn"
            disabled={!ready || Boolean(failedMessage)}
            aria-disabled={!ready || Boolean(failedMessage)}
            onClick={onEnter}
          >
            <svg
              viewBox="0 0 24 24"
              width="13"
              height="13"
              fill="none"
              stroke="currentColor"
              strokeWidth="1.6"
            >
              <path
                d="M5 12h14M13 6l6 6-6 6"
                strokeLinecap="round"
                strokeLinejoin="round"
              />
            </svg>
            <span>Enter</span>
          </button>
        </div>

        <button
          type="button"
          className="gateway-audio"
          id="gatewayAudio"
          aria-pressed={audioEnabled}
          onClick={onToggleAudio}
        >
          Ambient sound · {audioEnabled ? 'On' : 'Off'}
        </button>

        <button
          type="button"
          className="cta"
          id="retryBtn"
          hidden={!failedMessage}
          onClick={onRetry}
        >
          Retry loading
        </button>
      </div>
    </div>
  );
}

export const EntranceCurtain = React.memo(EntranceCurtainComponent);
