export interface NavigationItem {
  label: string;
  path: string;
  shortLabel?: string;
}

export const ROUTES = {
  home: '/',
  news: '/news',
  newsArticle: '/news/:slug',
  guides: '/guides',
  world: '/world',
  armory: '/armory',
  armoryProfile: '/armory/:name',
  media: '/media',
  status: '/status',
  leaderboards: '/leaderboards',
  store: '/store',
  download: '/download',
  account: '/account',
  admin: '/admin',
} as const;

export const PUBLIC_NAV_ITEMS: readonly NavigationItem[] = [
  { label: 'Home', path: ROUTES.home },
  { label: 'News', path: ROUTES.news },
  { label: 'World Atlas', path: ROUTES.world, shortLabel: 'Atlas' },
  { label: 'Armory', path: ROUTES.armory },
  { label: 'Guides & Races', path: ROUTES.guides, shortLabel: 'Guides' },
  { label: 'Media', path: ROUTES.media },
  { label: 'Server Status', path: ROUTES.status, shortLabel: 'Status' },
  { label: 'Leaderboards', path: ROUTES.leaderboards, shortLabel: 'Ranks' },
  { label: 'Web Store', path: ROUTES.store, shortLabel: 'Store' },
  { label: 'Download', path: ROUTES.download },
];

export const OFFICIAL_COMMUNITY_LINKS = {
  discord: 'https://discord.gg/reforgedfaith',
  youtube: 'https://youtube.com/@reforgedfaithonline',
  patchNotes: ROUTES.news,
} as const;

export function navigateTo(path: string): void {
  if (typeof window === 'undefined') return;
  if (window.location.pathname === path) {
    window.scrollTo({ top: 0, behavior: 'smooth' });
    return;
  }
  window.history.pushState({}, '', path);
  window.dispatchEvent(new PopStateEvent('popstate'));
  window.scrollTo({ top: 0, behavior: 'instant' as ScrollBehavior });
}

export function isPathActive(currentPath: string, itemPath: string): boolean {
  if (itemPath === '/') {
    return currentPath === '/';
  }
  return currentPath === itemPath || currentPath.startsWith(`${itemPath}/`);
}
