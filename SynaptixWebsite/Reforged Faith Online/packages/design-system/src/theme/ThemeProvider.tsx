import React, { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react';
import { THEME_REGISTRY } from './themes.js';
import type { ThemeDefinition, ThemeId } from './types.js';

export interface ThemeContextValue {
  themeId: ThemeId;
  theme: ThemeDefinition;
  setThemeId: (nextThemeId: ThemeId) => void;
  availableThemes: ThemeDefinition[];
}

const ThemeContext = createContext<ThemeContextValue | null>(null);

export interface ThemeProviderProps {
  initialThemeId?: ThemeId;
  storageKey?: string;
  children: React.ReactNode;
}

function applyThemeCssVariables(theme: ThemeDefinition): void {
  if (typeof document === 'undefined') return;
  const root = document.documentElement;
  const { colors, typography } = theme;

  root.dataset.rfoTheme = theme.id;
  root.style.setProperty('--rfo-bg-abyss', colors.backgroundAbyss);
  root.style.setProperty('--rfo-bg-surface', colors.backgroundSurface);
  root.style.setProperty('--rfo-bg-elevated', colors.backgroundElevated);
  root.style.setProperty('--rfo-text-primary', colors.textPrimary);
  root.style.setProperty('--rfo-text-secondary', colors.textSecondary);
  root.style.setProperty('--rfo-text-muted', colors.textMuted);
  root.style.setProperty('--rfo-accent-gold', colors.accentGold);
  root.style.setProperty('--rfo-accent-secondary', colors.accentSecondary);
  root.style.setProperty('--rfo-accent-faction', colors.accentFaction);
  root.style.setProperty('--rfo-border-hairline', colors.borderHairline);
  root.style.setProperty('--rfo-border-strong', colors.borderStrong);
  root.style.setProperty('--rfo-status-success', colors.statusSuccess);
  root.style.setProperty('--rfo-status-warning', colors.statusWarning);
  root.style.setProperty('--rfo-status-danger', colors.statusDanger);
  root.style.setProperty('--rfo-font-display', typography.displayFont);
  root.style.setProperty('--rfo-font-serif', typography.serifFont);
  root.style.setProperty('--rfo-font-sans', typography.sansFont);
}

export function ThemeProvider({
  initialThemeId = 'ether-of-heaven',
  storageKey = 'rfo-theme-id',
  children,
}: ThemeProviderProps): React.ReactElement {
  const [themeId, setThemeIdState] = useState<ThemeId>(() => {
    if (typeof window === 'undefined') return initialThemeId;
    try {
      const stored = window.localStorage.getItem(storageKey);
      if (stored && stored in THEME_REGISTRY) {
        return stored as ThemeId;
      }
    } catch {
      // Ignore storage access errors in restricted environments.
    }
    return initialThemeId;
  });

  const theme = THEME_REGISTRY[themeId];

  useEffect(() => {
    applyThemeCssVariables(theme);
  }, [theme]);

  const setThemeId = useCallback(
    (nextThemeId: ThemeId): void => {
      setThemeIdState(nextThemeId);
      if (typeof window !== 'undefined') {
        try {
          window.localStorage.setItem(storageKey, nextThemeId);
        } catch {
          // Ignore storage write errors.
        }
      }
    },
    [storageKey]
  );

  const value = useMemo<ThemeContextValue>(
    () => ({
      themeId,
      theme,
      setThemeId,
      availableThemes: Object.values(THEME_REGISTRY),
    }),
    [themeId, theme, setThemeId]
  );

  return (
    <ThemeContext.Provider value={value}>
      <div
        data-rfo-theme-root={theme.id}
        style={{
          backgroundColor: 'var(--rfo-bg-abyss, #04070d)',
          color: 'var(--rfo-text-primary, #eef5fd)',
          fontFamily: 'var(--rfo-font-sans)',
        }}
      >
        {children}
      </div>
    </ThemeContext.Provider>
  );
}

export function useTheme(): ThemeContextValue {
  const context = useContext(ThemeContext);
  if (!context) {
    throw new Error('useTheme must be used within a ThemeProvider.');
  }
  return context;
}
