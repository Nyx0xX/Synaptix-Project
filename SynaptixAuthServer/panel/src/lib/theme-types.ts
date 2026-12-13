export interface ThemeManifest {
  schema: 1;
  id: string;
  version: string;
  episode: number;
  name: string;
  description: string;
  colorScheme: 'dark' | 'light';
  stylesheets: string[];
  fonts: { family: string; file: string; weight: string; style?: 'normal' | 'italic' }[];
  assets: Record<string, string | undefined>;
  features: Record<string, boolean | undefined>;
}
