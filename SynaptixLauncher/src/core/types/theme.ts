// Mirrors crates/synaptix-core/src/theme/manifest.rs (camelCase over IPC).
export interface WindowSpec {
  width: number;
  height: number;
  minWidth?: number;
  minHeight?: number;
  resizable: boolean;
}

export interface FontSpec {
  family: string;
  file: string;
  weight: string;
  style?: string;
}

export interface Features {
  particles: boolean;
  shimmer: boolean;
  video: boolean;
}

export interface ThemeManifest {
  schema: number;
  id: string;
  episode: number;
  name: string;
  shell: string;
  window: WindowSpec;
  stylesheets: string[];
  fonts: FontSpec[];
  assets: Record<string, string>;
  copy: string;
  features: Features;
}

export interface LoadedTheme {
  manifest: ThemeManifest;
  copy: Record<string, string>;
  bundled: boolean;
  inlineCss: string | null;
}

export interface ThemeSummary {
  id: string;
  name: string;
  episode: number;
  valid: boolean;
  error: string | null;
}
