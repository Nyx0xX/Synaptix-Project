import { ROUTES } from './navigation.js';

export interface SeoMetaPayload {
  title: string;
  description: string;
  image?: string;
}

const SITE_NAME = 'Reforged Faith Online';
const SITE_ORIGIN = (
  import.meta.env.VITE_SITE_URL?.trim().replace(/\/+$/, '') || 'https://reforgedfaith.id'
);
const DEFAULT_IMAGE = '/assets/media/ether-panorama.png';

function toAbsoluteSiteUrl(value: string): string {
  const trimmed = value.trim();
  if (/^https:\/\//i.test(trimmed)) return trimmed;
  const normalizedPath = trimmed.startsWith('/') ? trimmed : `/${trimmed}`;
  return `${SITE_ORIGIN}${normalizedPath}`;
}

const STATIC_ROUTE_SEO: Record<string, SeoMetaPayload> = {
  [ROUTES.home]: {
    title: 'Reforged Faith Online — Episode I: Ether of Heaven',
    description:
      'Reforged Faith Online — Episode I: Ether of Heaven. RF Online Age of Patron 4.15 64-bit Web Platform, 3D Armory, Planet Novus Atlas, and Chip War Telemetry.',
  },
  [ROUTES.world]: {
    title: 'Planet Novus World Atlas & Pit Boss Codex — Reforged Faith Online',
    description:
      'Explore interactive Planet Novus sectors from Ether of Heaven to Crag Mine Core, Elan Plateau, Sette Desert, and Racial HQs with live warrior telemetry and Pit Boss drop tables.',
  },
  [ROUTES.armory]: {
    title: 'Public 3D Character Armory — Reforged Faith Online',
    description:
      'Inspect live RF Online Age of Patron 4.15 warrior 3D stances, Talic upgrade resonance, PvP & Contribution rankings, and equipped relics on Novus.',
  },
  [ROUTES.news]: {
    title: 'Dispatches & Patch Notes — Reforged Faith Online',
    description:
      'Official realm dispatches, Episode I: Ether of Heaven patch notes, Chip War chronicles, and developer engineering updates.',
  },
  [ROUTES.guides]: {
    title: 'Guides, Three Faiths & Sacred Talics — Reforged Faith Online',
    description:
      'Master the Bellato Union, Holy Alliance Cora, and Accretia Empire archetypes, Grade Ani covenants, and AoP 4.15 Talic socket upgrades.',
  },
  [ROUTES.media]: {
    title: 'Media & Ether Captures — Reforged Faith Online',
    description:
      'High-altitude captures from 10,420 metres above Planet Novus, Grade Ani covenants, and stratospheric fortress vistas.',
  },
  [ROUTES.status]: {
    title: 'Live Server Status & Chip War Countdown — Reforged Faith Online',
    description:
      'Real-time Novus population telemetry, Bellato/Cora/Accretia race balance, 06:00 / 14:00 / 22:00 UTC Crag Mine Chip War countdown, and Hall of Archons.',
  },
  [ROUTES.leaderboards]: {
    title: 'Novus Leaderboards & Hall of Archons — Reforged Faith Online',
    description:
      'Live rankings across Level, PvP Points, Contribution Points (CPT), Guilds, and Patriarch Council Archons on Planet Novus.',
  },
  [ROUTES.store]: {
    title: 'Web Store & Relics — Reforged Faith Online',
    description:
      'Redeem Cash Coins, Premium Service covenants, and verified Age of Patron 4.15 requisitions delivered directly to your character.',
  },
  [ROUTES.download]: {
    title: 'Download 64-bit AoP 4.15 Client & SHA-256 Verification — Reforged Faith Online',
    description:
      'Download the verified Reforged Faith Online Age of Patron 4.15 client and Official Patch Launcher with cryptographic SHA-256 checksums.',
  },
  [ROUTES.account]: {
    title: 'Game Control Panel — Reforged Faith Online',
    description:
      'Manage your Reforged Faith Online account security, active web sessions, 3D character equipment, services, and support tickets.',
  },
  [ROUTES.admin]: {
    title: 'Staff Administration Studio — Reforged Faith Online',
    description:
      'Staff governance portal for account administration, item delivery, promo coupons, and audit logs.',
  },
};

function upsertMetaTag(attribute: 'name' | 'property', key: string, content: string): void {
  if (typeof document === 'undefined') return;
  let tag = document.head.querySelector(`meta[${attribute}="${key}"]`) as HTMLMetaElement | null;
  if (!tag) {
    tag = document.createElement('meta');
    tag.setAttribute(attribute, key);
    document.head.appendChild(tag);
  }
  tag.setAttribute('content', content);
}

function upsertLinkTag(rel: string, href: string): void {
  if (typeof document === 'undefined') return;
  let link = document.head.querySelector(`link[rel="${rel}"]`) as HTMLLinkElement | null;
  if (!link) {
    link = document.createElement('link');
    link.setAttribute('rel', rel);
    document.head.appendChild(link);
  }
  link.setAttribute('href', href);
}

export function applySeoMeta(meta: SeoMetaPayload): void {
  if (typeof document === 'undefined') return;

  const absoluteImage = toAbsoluteSiteUrl(meta.image ?? DEFAULT_IMAGE);
  const canonicalUrl =
    typeof window !== 'undefined'
      ? `${SITE_ORIGIN}${window.location.pathname === '/' ? '/' : window.location.pathname.replace(/\/+$/, '')}`
      : `${SITE_ORIGIN}/`;

  document.title = meta.title;
  upsertMetaTag('name', 'description', meta.description);
  upsertMetaTag('property', 'og:site_name', SITE_NAME);
  upsertMetaTag('property', 'og:title', meta.title);
  upsertMetaTag('property', 'og:description', meta.description);
  upsertMetaTag('property', 'og:image', absoluteImage);
  upsertMetaTag('property', 'og:url', canonicalUrl);
  upsertMetaTag('name', 'twitter:title', meta.title);
  upsertMetaTag('name', 'twitter:description', meta.description);
  upsertMetaTag('name', 'twitter:image', absoluteImage);
  upsertLinkTag('canonical', canonicalUrl);
}

function safeDecodeUriSegment(segment: string): string {
  try {
    return decodeURIComponent(segment);
  } catch {
    return segment;
  }
}

export function applyRouteSeoMeta(pathname: string): void {
  const normalized = pathname === '/' ? '/' : pathname.replace(/\/+$/, '');

  if (normalized === '/atlas') {
    applySeoMeta(STATIC_ROUTE_SEO[ROUTES.world]!);
    return;
  }

  if (normalized.startsWith(`${ROUTES.armory}/`)) {
    const rawName = safeDecodeUriSegment(normalized.slice(ROUTES.armory.length + 1));
    applySeoMeta({
      title: `${rawName} · 3D Warrior Armory — Reforged Faith Online`,
      description: `Inspect ${rawName}'s 3D combat stance, equipped relics, Talic upgrade resonance, and PvP record on Planet Novus.`,
    });
    return;
  }

  if (normalized.startsWith(`${ROUTES.news}/`)) {
    const slug = safeDecodeUriSegment(normalized.slice(ROUTES.news.length + 1)).replace(/-/g, ' ');
    applySeoMeta({
      title: `${slug.replace(/\b\w/g, (c) => c.toUpperCase())} — Reforged Faith Online`,
      description: `Official dispatch from Reforged Faith Online — Episode I: Ether of Heaven.`,
    });
    return;
  }

  if (normalized.startsWith(`${ROUTES.account}/`)) {
    applySeoMeta(STATIC_ROUTE_SEO[ROUTES.account]!);
    return;
  }

  if (normalized.startsWith(`${ROUTES.admin}/`)) {
    applySeoMeta(STATIC_ROUTE_SEO[ROUTES.admin]!);
    return;
  }

  const matched = STATIC_ROUTE_SEO[normalized] ?? {
    title: 'Reforged Faith Online — Episode I: Ether of Heaven',
    description:
      'Reforged Faith Online — Episode I: Ether of Heaven. RF Online Age of Patron 4.15 64-bit Web Platform.',
  };

  applySeoMeta(matched);
}
