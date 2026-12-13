import catalog from 'virtual:panel-themes';
import type { ThemeManifest } from './theme-types';

const defaultId = 'ether-of-heaven';
const storageKey = 'synaptix-panel-theme';

function resourceUrl(manifest: ThemeManifest, path: string) {
  return `${import.meta.env.BASE_URL}themes/${manifest.id}/${path}`;
}

class ThemeStore {
  available = catalog;
  current = $state<ThemeManifest | null>(null);
  busy = $state(false);
  error = $state('');
  #links: HTMLLinkElement[] = [];
  #fonts: FontFace[] = [];

  async init() {
    let saved: string | null = null;
    try { saved = localStorage.getItem(storageKey); } catch {}
    if (saved === 'light') saved = 'alpine-frost';
    const id = this.available.some((pack) => pack.id === saved) ? saved! : defaultId;
    if (!(await this.select(id)) && id !== defaultId) {
      const error = this.error;
      if (await this.select(defaultId)) this.error = error;
    }
  }

  get crest() {
    const pack = this.current;
    return pack?.assets.crest ? resourceUrl(pack, pack.assets.crest) : undefined;
  }

  async select(id: string) {
    const next = this.available.find((pack) => pack.id === id);
    if (!next || this.busy) return false;
    if (this.current?.id === id) {
      this.error = '';
      return true;
    }
    this.busy = true;
    this.error = '';
    const links: HTMLLinkElement[] = [];
    try {
      // Stage inactive CSS in manifest order, then commit only once CSS and fonts are ready.
      const css = next.stylesheets.map((path) => new Promise<void>((resolve, reject) => {
        const link = document.createElement('link');
        link.rel = 'stylesheet';
        link.href = resourceUrl(next, path);
        link.media = 'not all';
        link.dataset.themeCss = next.id;
        link.onload = () => resolve();
        link.onerror = () => reject(new Error(`Cannot load ${path}`));
        links.push(link);
        document.head.append(link);
      }));
      const fonts = next.fonts.map((font) => new FontFace(font.family, `url("${resourceUrl(next, font.file)}")`, {
        weight: font.weight,
        style: font.style ?? 'normal',
      }).load());
      const [, faces] = await Promise.all([Promise.all(css), Promise.all(fonts)]);
      this.#fonts.forEach((face) => document.fonts.delete(face));
      faces.forEach((face) => document.fonts.add(face));
      this.#links.forEach((link) => link.remove());
      links.forEach((link) => { link.media = 'all'; });
      this.#links = links;
      this.#fonts = faces;
      const root = document.documentElement;
      root.dataset.theme = next.id;
      root.dataset.colorScheme = next.colorScheme;
      root.dataset.shimmer = next.features.shimmer ? '1' : '0';
      root.dataset.subtleGlow = next.features.subtleGlow ? '1' : '0';
      this.current = next;
      try { localStorage.setItem(storageKey, next.id); } catch {}
      return true;
    } catch {
      links.forEach((link) => link.remove());
      this.error = `Could not load ${next.name}. ${this.current ? 'The active theme was kept.' : 'Choose a theme to retry.'}`;
      return false;
    } finally {
      this.busy = false;
    }
  }
}

export const theme = new ThemeStore();
