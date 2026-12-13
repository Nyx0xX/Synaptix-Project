export type ThemeId = 'ether-of-heaven' | 'cauldron-of-ash';

export interface ThemeColors {
  backgroundAbyss: string;
  backgroundSurface: string;
  backgroundElevated: string;
  textPrimary: string;
  textSecondary: string;
  textMuted: string;
  accentGold: string;
  accentSecondary: string;
  accentFaction: string;
  borderHairline: string;
  borderStrong: string;
  statusSuccess: string;
  statusWarning: string;
  statusDanger: string;
}

export interface ThemeTypography {
  displayFont: string;
  serifFont: string;
  sansFont: string;
}

export interface ThemeDefinition {
  id: ThemeId;
  name: string;
  episodeLabel: string;
  description: string;
  colors: ThemeColors;
  typography: ThemeTypography;
}
