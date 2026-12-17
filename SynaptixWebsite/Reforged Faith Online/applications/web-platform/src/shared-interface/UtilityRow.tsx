import React, { useEffect, useRef, useState } from 'react';
import { ROUTES } from '../configuration/navigation.js';
import type { QualityMode, StageThemeId } from '../engine-3d/index.js';

const DISCORD_INVITE_URL = 'https://discord.com/invite/gQM3JyNbcU';
const YOUTUBE_CHANNEL_URL = 'https://www.youtube.com/@SynaptixLab.0xX';

const QUALITY_OPTIONS: ReadonlyArray<{
  value: QualityMode;
  shortLabel: string;
  title: string;
  detail: string;
}> = [
  { value: 'auto', shortLabel: 'Auto', title: 'Auto · Adaptive', detail: 'Dynamic DPR & balanced AO' },
  { value: 'performance', shortLabel: 'Perf', title: 'Performance', detail: '60+ FPS priority · low load' },
  { value: 'high', shortLabel: 'High', title: 'High Sanctuary', detail: '2K shadows & crisp mirror' },
  { value: 'ultra', shortLabel: '4K', title: 'Ultra 4K', detail: 'Native DPR & full post-FX' },
];

export interface UtilityRowProps {
  showPhotoButton?: boolean;
  hasPage?: boolean;
  currentPath?: string;
  themeId: StageThemeId;
  quality: QualityMode;
  audioEnabled: boolean;
  dossierOpen: boolean;
  onToggleTheme: () => void;
  onSelectQuality: (quality: QualityMode) => void;
  onEnterPhotoMode: () => void;
  onToggleAudio: () => void;
  onToggleFullscreen: () => void;
  onToggleDossier: () => void;
}

function UtilityRowComponent({
  showPhotoButton = true,
  hasPage = false,
  currentPath: _currentPath = ROUTES.home,
  themeId,
  quality,
  audioEnabled,
  dossierOpen,
  onToggleTheme,
  onSelectQuality,
  onEnterPhotoMode,
  onToggleAudio,
  onToggleFullscreen,
  onToggleDossier,
}: UtilityRowProps): React.ReactElement {
  const [qualityMenuOpen, setQualityMenuOpen] = useState(false);
  const qualityWrapRef = useRef<HTMLDivElement | null>(null);

  useEffect(() => {
    if (!qualityMenuOpen) return;
    const onPointerDown = (event: PointerEvent): void => {
      if (qualityWrapRef.current && !qualityWrapRef.current.contains(event.target as Node)) {
        setQualityMenuOpen(false);
      }
    };
    const onKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        event.stopPropagation();
        setQualityMenuOpen(false);
      }
    };
    window.addEventListener('pointerdown', onPointerDown);
    window.addEventListener('keydown', onKeyDown, true);
    return () => {
      window.removeEventListener('pointerdown', onPointerDown);
      window.removeEventListener('keydown', onKeyDown, true);
    };
  }, [qualityMenuOpen]);

  const isCauldron = themeId === 'cauldron-of-ash';
  const currentQualityOption =
    QUALITY_OPTIONS.find((item) => item.value === quality) ?? QUALITY_OPTIONS[0]!;

  return (
    <div className={`utility-row${hasPage ? ' is-page' : ''}`}>
      <div className="studio-dock-wrap pointer">
        <nav className="studio-dock" aria-label="Community and Studio Controls">
          <a
            href={DISCORD_INVITE_URL}
            target="_blank"
            rel="noopener noreferrer"
            aria-label="Discord Community"
            data-tip="Discord"
          >
            <svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true">
              <path d="M19.7 5.1a18 18 0 0 0-4.4-1.4l-.6 1.2a16 16 0 0 0-5.4 0l-.6-1.2a18 18 0 0 0-4.4 1.4C1.5 9.2.8 13.2 1.2 17.2a18 18 0 0 0 5.4 2.7l1.1-1.8-1.7-.8.4-.3a15.6 15.6 0 0 0 11.2 0l.4.3-1.7.8 1.1 1.8a18 18 0 0 0 5.4-2.7c.5-4.7-.8-8.7-3.1-12.1ZM8.4 14.6c-1 0-1.8-.9-1.8-2s.8-2 1.8-2 1.8.9 1.8 2-.8 2-1.8 2Zm7.2 0c-1 0-1.8-.9-1.8-2s.8-2 1.8-2 1.8.9 1.8 2-.8 2-1.8 2Z" />
            </svg>
          </a>
          <a
            href={YOUTUBE_CHANNEL_URL}
            target="_blank"
            rel="noopener noreferrer"
            aria-label="YouTube Channel"
            data-tip="YouTube"
          >
            <svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true">
              <path d="M23 7s-.2-1.7-1-2.4C21.1 3.7 20 3.7 19.5 3.6 16.1 3.4 12 3.4 12 3.4s-4.1 0-7.5.2c-.5.1-1.6.1-2.5 1C1.2 5.3 1 7 1 7s-.3 2-.3 4v2c0 2 .3 4 .3 4s.2 1.7 1 2.4c.9.9 2.1.9 2.6 1 1.9.2 7.4.2 7.4.2s4.1 0 7.5-.3c.5 0 1.6 0 2.5-.9.8-.7 1-2.4 1-2.4s.3-2 .3-4v-2c0-2-.3-4-.3-4ZM9.7 15.5v-7l6.3 3.5-6.3 3.5Z" />
            </svg>
          </a>

          <span className="studio-dock-sep" aria-hidden="true" />

          <span className="studio-brand-label">Synaptix Lab</span>

          <span className="studio-dock-sep" aria-hidden="true" />

          <button
            type="button"
            className={`studio-dock-btn studio-dock-chip${isCauldron ? ' is-active' : ''}`}
            id="themeToggleBtn"
            aria-pressed={isCauldron}
            data-tip={isCauldron ? 'Realm · Cauldron of Ash (V2)' : 'Realm · Ether of Heaven (V1)'}
            aria-label={
              isCauldron
                ? 'Switch realm atmosphere to Ether of Heaven V1'
                : 'Switch realm atmosphere to Cauldron of Ash V2'
            }
            onClick={onToggleTheme}
          >
            {isCauldron ? (
              <svg
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.5"
                strokeLinejoin="round"
                aria-hidden="true"
              >
                <path d="M12 3c2.4 3.4 5.5 6.1 5.5 10.2a5.5 5.5 0 1 1-11 0C6.5 9.1 9.6 6.4 12 3Z" />
                <path d="M12 10.2c1.1 1.6 2.2 2.9 2.2 4.6a2.2 2.2 0 1 1-4.4 0c0-1.7 1.1-3 2.2-4.6Z" />
              </svg>
            ) : (
              <svg
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.5"
                strokeLinejoin="round"
                aria-hidden="true"
              >
                <path d="M12 3l2.2 6.8L21 12l-6.8 2.2L12 21l-2.2-6.8L3 12l6.8-2.2Z" />
                <circle cx="12" cy="12" r="2.2" fill="currentColor" stroke="none" />
              </svg>
            )}
            <span className="studio-chip-code">{isCauldron ? 'V2' : 'V1'}</span>
          </button>

          <div className="quality-menu-wrap" ref={qualityWrapRef}>
            <button
              type="button"
              className={`studio-dock-btn studio-dock-chip${qualityMenuOpen || quality === 'ultra' ? ' is-active' : ''}`}
              id="qualityBtn"
              aria-haspopup="menu"
              aria-expanded={qualityMenuOpen}
              aria-controls="qualityPopover"
              data-tip={qualityMenuOpen ? undefined : `Render · ${currentQualityOption.title}`}
              aria-label={`Render quality: ${currentQualityOption.title}`}
              onClick={() => setQualityMenuOpen((prev) => !prev)}
            >
              <svg
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.5"
                strokeLinejoin="round"
                aria-hidden="true"
              >
                <path d="M12 3 4 7.5v9L12 21l8-4.5v-9L12 3Z" />
                <path d="M12 12 4 7.5M12 12l8-4.5M12 12v9" opacity="0.72" />
              </svg>
              <span className="studio-chip-code">{currentQualityOption.shortLabel}</span>
            </button>

            {qualityMenuOpen ? (
              <div
                id="qualityPopover"
                className="quality-popover"
                role="menu"
                aria-label="Sanctuary render quality"
              >
                <div className="quality-popover-head">Render Preset</div>
                {QUALITY_OPTIONS.map((option) => {
                  const selected = option.value === quality;
                  return (
                    <button
                      key={option.value}
                      type="button"
                      role="menuitemradio"
                      aria-checked={selected}
                      className={`quality-option${selected ? ' is-selected' : ''}`}
                      onClick={() => {
                        onSelectQuality(option.value);
                        setQualityMenuOpen(false);
                      }}
                    >
                      <span className="quality-option-top">
                        <strong>{option.title}</strong>
                        <span className="quality-option-tag">{option.shortLabel}</span>
                      </span>
                      <span className="quality-option-detail">{option.detail}</span>
                    </button>
                  );
                })}
              </div>
            ) : null}
          </div>

          <span className="studio-dock-sep" aria-hidden="true" />

          <button
            type="button"
            className={`studio-dock-btn${audioEnabled ? ' is-active' : ''}`}
            id="audioBtn"
            aria-pressed={audioEnabled}
            data-tip={audioEnabled ? 'Mute Audio' : 'Atmospheric Audio'}
            aria-label="Toggle atmospheric audio"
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
                id="audioWave"
                d="M15.5 8.5a5 5 0 0 1 0 7M18.5 5.8a9 9 0 0 1 0 12.4"
                opacity={audioEnabled ? '1' : '.35'}
              />
            </svg>
          </button>

          <button
            type="button"
            className="studio-dock-btn"
            id="fsBtn"
            data-tip="Fullscreen"
            aria-label="Toggle fullscreen"
            onClick={onToggleFullscreen}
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
              <path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5" />
            </svg>
          </button>

          {!hasPage && showPhotoButton ? (
            <button
              type="button"
              className="studio-dock-btn"
              id="photoModeBtn"
              data-tip="Capture · P"
              aria-label="Enter photo mode"
              onClick={onEnterPhotoMode}
            >
              <svg
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="1.4"
                aria-hidden="true"
              >
                <path d="M3 7h5l2-3h4l2 3h5v13H3Z" />
                <circle cx="12" cy="13" r="4" />
              </svg>
            </button>
          ) : null}
        </nav>
      </div>

      {!hasPage ? (
        <div className="controls pointer">
          <button
            type="button"
            className="cta"
            id="enlistBtn"
            aria-expanded={dossierOpen}
            aria-controls="dossier"
            title="Toggle the Animus archive"
            onClick={onToggleDossier}
          >
            <svg viewBox="0 0 24 24" width="13" height="13" fill="none" stroke="currentColor" strokeWidth="1.6">
              <path d="M12 3l2.6 6.9L21 12l-6.4 2.1L12 21l-2.6-6.9L3 12l6.4-2.1z" strokeLinejoin="round" />
            </svg>
            <span>Archive</span>
          </button>
        </div>
      ) : null}
    </div>
  );
}

export const UtilityRow = React.memo(UtilityRowComponent);
