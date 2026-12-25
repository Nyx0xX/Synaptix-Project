import React from 'react';
import type {
  PhotoModeSettings,
  PhotoPresetId,
  StageThemeId,
} from '../engine-3d/index.js';

export interface PhotoModePanelProps {
  themeId: StageThemeId;
  activePreset: PhotoPresetId;
  settings: PhotoModeSettings;
  uiHidden: boolean;
  capturing: boolean;
  onSelectPreset: (preset: PhotoPresetId) => void;
  onUpdateSettings: (patch: Partial<PhotoModeSettings>) => void;
  onToggleTheme: () => void;
  onToggleUiHidden: () => void;
  onCapture4k: () => void;
  onExit: () => void;
}

const PHOTO_PRESETS: ReadonlyArray<{ id: PhotoPresetId; label: string }> = [
  { id: 'hero', label: 'Hero' },
  { id: 'mirror', label: 'Mirror' },
  { id: 'archipelago', label: 'Archipelago' },
  { id: 'novus', label: 'Novus' },
];

function PhotoModePanelComponent({
  themeId,
  activePreset,
  settings,
  uiHidden,
  capturing,
  onSelectPreset,
  onUpdateSettings,
  onToggleTheme,
  onToggleUiHidden,
  onCapture4k,
  onExit,
}: PhotoModePanelProps): React.ReactElement {
  const isCauldron = themeId === 'cauldron-of-ash';

  if (uiHidden) {
    return (
      <div className="photo-hidden-hint pointer" aria-label="Photo mode controls hidden">
        <button type="button" className="photo-mini-btn" onClick={onToggleUiHidden}>
          Show UI <kbd>H</kbd>
        </button>
        <button type="button" className="photo-mini-btn" onClick={onExit}>
          Exit <kbd>ESC</kbd>
        </button>
      </div>
    );
  }

  return (
    <aside className="photo-studio-panel pointer" aria-label="Sanctuary Photo Studio">
      {/* Row 1: Camera Presets + Realm Theme + Freeze */}
      <div className="photo-studio-top">
        <div className="photo-presets" role="tablist" aria-label="Camera angle presets">
          {PHOTO_PRESETS.map((preset) => {
            const selected = activePreset === preset.id;
            return (
              <button
                key={preset.id}
                type="button"
                role="tab"
                aria-selected={selected}
                className={`photo-preset-btn${selected ? ' is-active' : ''}`}
                onClick={() => onSelectPreset(preset.id)}
              >
                {preset.label}
              </button>
            );
          })}
        </div>

        <div className="photo-toggles">
          <button
            type="button"
            className={`photo-toggle-btn${isCauldron ? ' is-active' : ''}`}
            aria-pressed={isCauldron}
            onClick={() => {
              if (!isCauldron) onToggleTheme();
            }}
          >
            V0 · Cauldron
          </button>
          <button
            type="button"
            className={`photo-toggle-btn${!isCauldron ? ' is-active' : ''}`}
            aria-pressed={!isCauldron}
            onClick={() => {
              if (isCauldron) onToggleTheme();
            }}
          >
            V1 · Ether
          </button>

          <span className="photo-sep" aria-hidden="true" />

          <button
            type="button"
            className={`photo-toggle-btn${settings.frozen ? ' is-active' : ''}`}
            aria-pressed={settings.frozen}
            onClick={() => onUpdateSettings({ frozen: !settings.frozen })}
          >
            <svg
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="1.6"
              aria-hidden="true"
            >
              {settings.frozen ? (
                <path d="M8 5l11 7-11 7V5Z" fill="currentColor" stroke="none" />
              ) : (
                <>
                  <path d="M9 5v14M15 5v14" strokeLinecap="round" />
                </>
              )}
            </svg>
            <span>{settings.frozen ? 'Frozen' : 'Freeze'}</span>
          </button>
        </div>
      </div>

      {/* Row 2: Compact Sliders */}
      <div className="photo-sliders">
        <label className="photo-slider">
          <span className="photo-slider-head">
            <span>FOV</span>
            <strong>{Math.round(settings.fov)}°</strong>
          </span>
          <input
            type="range"
            min={22}
            max={75}
            step={1}
            value={Math.round(settings.fov)}
            onChange={(event) => onUpdateSettings({ fov: Number(event.target.value) })}
          />
        </label>

        <label className="photo-slider">
          <span className="photo-slider-head">
            <span>Aurora</span>
            <strong>{Math.round(settings.auroraIntensity * 100)}%</strong>
          </span>
          <input
            type="range"
            min={0}
            max={180}
            step={2}
            value={Math.round(settings.auroraIntensity * 100)}
            onChange={(event) =>
              onUpdateSettings({ auroraIntensity: Number(event.target.value) / 100 })
            }
          />
        </label>

        <label className="photo-slider">
          <span className="photo-slider-head">
            <span>Bloom</span>
            <strong>{Math.round(settings.bloomIntensity * 100)}%</strong>
          </span>
          <input
            type="range"
            min={0}
            max={140}
            step={2}
            value={Math.round(settings.bloomIntensity * 100)}
            onChange={(event) =>
              onUpdateSettings({ bloomIntensity: Number(event.target.value) / 100 })
            }
          />
        </label>
      </div>

      {/* Row 3: Actions */}
      <div className="photo-studio-foot">
        <span className="photo-orbit-hint">Drag to orbit · Right-drag to pan · Scroll to zoom</span>

        <div className="photo-actions">
          <button type="button" className="photo-mini-btn" onClick={onToggleUiHidden}>
            Hide UI <kbd>H</kbd>
          </button>

          <button type="button" className="photo-mini-btn" onClick={onExit}>
            Exit <kbd>ESC</kbd>
          </button>

          <button
            type="button"
            className="photo-capture-btn"
            disabled={capturing}
            aria-busy={capturing}
            onClick={onCapture4k}
          >
            <svg
              className={capturing ? 'photo-capture-spin' : undefined}
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="1.7"
              aria-hidden="true"
            >
              {capturing ? (
                <path d="M12 3a9 9 0 1 0 9 9" strokeLinecap="round" />
              ) : (
                <>
                  <path d="M4 8h4l2-3h4l2 3h4v11H4Z" strokeLinejoin="round" />
                  <circle cx="12" cy="13.5" r="3.2" />
                </>
              )}
            </svg>
            <span>{capturing ? 'Rendering 4K…' : 'Save 4K PNG'}</span>
          </button>
        </div>
      </div>
    </aside>
  );
}

export const PhotoModePanel = React.memo(PhotoModePanelComponent);
