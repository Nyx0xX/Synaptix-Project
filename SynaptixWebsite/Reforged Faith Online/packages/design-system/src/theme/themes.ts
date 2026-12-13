import type { ThemeDefinition, ThemeId } from './types.js';

export const ETHER_OF_HEAVEN_THEME: ThemeDefinition = {
  id: 'ether-of-heaven',
  name: 'Ether of Heaven',
  episodeLabel: 'Episode I',
  description: 'Cold steel foundations, frost-white typography, restrained gold, ice, and Decem violet.',
  colors: {
    backgroundAbyss: '#04070d',
    backgroundSurface: '#070c15',
    backgroundElevated: '#0b1220',
    textPrimary: '#eef5fd',
    textSecondary: '#cfdeef',
    textMuted: '#7f93ab',
    accentGold: '#d8b065',
    accentSecondary: '#8fc9ea',
    accentFaction: '#a98fd4',
    borderHairline: 'rgba(207, 222, 239, 0.12)',
    borderStrong: 'rgba(216, 176, 101, 0.36)',
    statusSuccess: '#4ea885',
    statusWarning: '#d8b065',
    statusDanger: '#c95a5a',
  },
  typography: {
    displayFont: "'Cinzel', Georgia, serif",
    serifFont: "'Cormorant Garamond', Georgia, serif",
    sansFont: "'Space Grotesk', system-ui, -apple-system, sans-serif",
  },
};

export const CAULDRON_OF_ASH_THEME: ThemeDefinition = {
  id: 'cauldron-of-ash',
  name: 'Cauldron of Ash',
  episodeLabel: 'Episode II Preview',
  description: 'Volcanic obsidian surfaces, ember ivory text, molten gold, and cinder accents.',
  colors: {
    backgroundAbyss: '#0a0605',
    backgroundSurface: '#130b09',
    backgroundElevated: '#1c110e',
    textPrimary: '#fdf2ec',
    textSecondary: '#e3cbc0',
    textMuted: '#9e8177',
    accentGold: '#e09f4c',
    accentSecondary: '#e86a48',
    accentFaction: '#b84a4a',
    borderHairline: 'rgba(227, 203, 192, 0.13)',
    borderStrong: 'rgba(224, 159, 76, 0.40)',
    statusSuccess: '#5ea878',
    statusWarning: '#e09f4c',
    statusDanger: '#d9534f',
  },
  typography: {
    displayFont: "'Cinzel', Georgia, serif",
    serifFont: "'Cormorant Garamond', Georgia, serif",
    sansFont: "'Space Grotesk', system-ui, -apple-system, sans-serif",
  },
};

export const THEME_REGISTRY: Record<ThemeId, ThemeDefinition> = {
  'ether-of-heaven': ETHER_OF_HEAVEN_THEME,
  'cauldron-of-ash': CAULDRON_OF_ASH_THEME,
};
