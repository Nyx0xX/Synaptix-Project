// The only code that touches theme CSS, fonts or manifest data (design §3 dependency rule).
import { invoke, themeBaseUrl } from '../ipc/invoke';
import type { LoadedTheme, ThemeSummary } from '../types/theme';

const LINK_ATTR = 'data-theme-css';

function loadStylesheet(href: string): Promise<HTMLLinkElement> {
  return new Promise((resolve, reject) => {
    const link = document.createElement('link');
    link.rel = 'stylesheet';
    link.href = href;
    link.setAttribute(LINK_ATTR, '');
    link.onload = () => resolve(link);
    link.onerror = () => reject(new Error(`stylesheet failed: ${href}`));
    document.head.append(link);
  });
}

export type LangCode = 'en' | 'id';

class ThemeStore {
  current = $state<LoadedTheme | null>(null);
  available = $state<ThemeSummary[]>([]);
  error = $state<string | null>(null);
  lang = $state<LangCode>((typeof localStorage !== 'undefined' && localStorage.getItem('synaptix.lang') === 'id') ? 'id' : 'en');
  #fonts: FontFace[] = [];

  async init(): Promise<void> {
    this.available = await invoke<ThemeSummary[]>('list_themes');
    await this.#apply(await invoke<LoadedTheme>('get_theme', { lang: this.lang }));
  }

  /** Validates in Rust, then swaps CSS variables, fonts and strings without a restart. */
  async select(id: string): Promise<void> {
    if (id === this.current?.manifest.id) return;
    try {
      this.error = null;
      await this.#apply(await invoke<LoadedTheme>('set_theme', { id, lang: this.lang }));
    } catch (e) {
      this.error = (e as { code?: string }).code ?? 'error.generic';
    }
  }

  async setLang(next: LangCode): Promise<void> {
    if (next === this.lang) return;
    this.lang = next;
    if (typeof localStorage !== 'undefined') localStorage.setItem('synaptix.lang', next);
    const id = this.current?.manifest.id;
    await this.#apply(await invoke<LoadedTheme>('get_theme', { id, lang: next }));
  }

  /** Absolute URL of a named pack asset (`assets.crest`, `assets.panorama`) or null. */
  asset(name: string): string | null {
    const t = this.current;
    const rel = t?.manifest.assets[name];
    return t && rel && !t.bundled ? themeBaseUrl(t.manifest.id) + rel : null;
  }

  /** Localised string with `{name}` style substitution; falls back to the key itself. */
  t = (key: string, vars: Record<string, string | number> = {}): string => {
    const raw = this.current?.copy[key] ?? key;
    return raw.replace(/\{(\w+)\}/g, (_, k: string) => String(vars[k] ?? `{${k}}`));
  };

  async #apply(next: LoadedTheme): Promise<void> {
    const { manifest } = next;
    const base = themeBaseUrl(manifest.id);
    const previous = [...document.querySelectorAll(`link[${LINK_ATTR}], style[${LINK_ATTR}]`)];

    const links = await Promise.all(manifest.stylesheets.map((s) => loadStylesheet(base + s)));
    if (next.inlineCss) {
      const style = document.createElement('style');
      style.setAttribute(LINK_ATTR, '');
      style.textContent = next.inlineCss;
      document.head.append(style);
    }
    await this.#swapFonts(next, base);
    previous.forEach((el) => el.remove());
    void links;

    const root = document.documentElement;
    root.dataset.theme = manifest.id;
    root.dataset.shimmer = manifest.features.shimmer ? '1' : '0';
    this.current = next;
  }

  async #swapFonts(next: LoadedTheme, base: string): Promise<void> {
    const faces = next.manifest.fonts.map(
      (f) => new FontFace(f.family, `url(${base}${f.file})`, { weight: f.weight, style: f.style ?? 'normal' }),
    );
    const loaded = await Promise.allSettled(faces.map((f) => f.load()));
    faces.forEach((f, i) => loaded[i].status === 'fulfilled' && document.fonts.add(f));
    this.#fonts.forEach((f) => document.fonts.delete(f));
    this.#fonts = faces;
  }
}

export const theme = new ThemeStore();
export const t = theme.t;
