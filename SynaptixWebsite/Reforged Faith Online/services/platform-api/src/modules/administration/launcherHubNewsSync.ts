import type { DatabaseSync } from 'node:sqlite';
import type { PlatformEnvironment } from '../../configuration/environment.js';
import {
  SynaptixAuthError,
  type LauncherHubNewsItem,
  type SynaptixAuthClient,
} from '../../game-integration/synaptixAuthClient.js';

const MAX_LAUNCHER_HUB_NEWS_ITEMS = 5;
const MAX_NEWS_SUMMARY_LENGTH = 280;
const FALLBACK_PUBLIC_ORIGIN = 'https://reforgedfaith.id';

interface PublishedNewsRow {
  id: string;
  slug: string;
  title: string;
  category: string;
  summary: string;
  published_at: string;
}

function resolvePublicSiteOrigin(corsOrigin: string): string {
  const candidates = corsOrigin
    .split(',')
    .map((part) => part.trim())
    .filter((part) => part.length > 0);

  const httpsCandidate = candidates.find((item) => /^https:\/\/[^\s/]+/i.test(item));
  const httpCandidate = candidates.find((item) => /^https?:\/\/[^\s/]+/i.test(item));
  const selected = httpsCandidate ?? httpCandidate ?? FALLBACK_PUBLIC_ORIGIN;
  return selected.replace(/\/+$/, '');
}

function toConcisePlainText(input: string): string {
  const stripped = input
    .replace(/!\[([^\]]*)\]\([^)]*\)/g, '$1')
    .replace(/\[([^\]]+)\]\([^)]*\)/g, '$1')
    .replace(/^\s*#{1,6}\s+/gm, '')
    .replace(/^\s*>\s?/gm, '')
    .replace(/[`*_~]+/g, '')
    .replace(/\s+/g, ' ')
    .trim();

  if (stripped.length <= MAX_NEWS_SUMMARY_LENGTH) {
    return stripped;
  }
  return `${stripped.slice(0, MAX_NEWS_SUMMARY_LENGTH - 1).trimEnd()}…`;
}

function formatDateYmd(isoOrDate: string): string {
  const trimmed = isoOrDate.trim();
  if (/^\d{4}-\d{2}-\d{2}/.test(trimmed)) {
    return trimmed.slice(0, 10);
  }
  const parsed = Date.parse(trimmed);
  if (Number.isFinite(parsed)) {
    return new Date(parsed).toISOString().slice(0, 10);
  }
  return new Date().toISOString().slice(0, 10);
}

function formatNewsCategoryTag(category: string): string {
  switch (category.trim().toUpperCase()) {
    case 'PATCH_NOTES':
      return 'Patch Notes';
    case 'EVENT':
      return 'Event';
    case 'ANNOUNCEMENT':
      return 'Announcement';
    case 'DEV_BLOG':
      return 'Dev Blog';
    default:
      return category.trim() || 'Announcement';
  }
}

export function buildLatestLauncherHubNews(
  platformDb: DatabaseSync,
  corsOrigin: string,
): LauncherHubNewsItem[] {
  const rows = platformDb
    .prepare(
      `SELECT id, slug, title, category, summary, published_at
       FROM news_dispatches
       WHERE UPPER(COALESCE(status, 'PUBLISHED')) = 'PUBLISHED'
       ORDER BY published_at DESC, created_at DESC
       LIMIT ?`,
    )
    .all(MAX_LAUNCHER_HUB_NEWS_ITEMS) as unknown as PublishedNewsRow[];

  const siteOrigin = resolvePublicSiteOrigin(corsOrigin);

  return rows.map((row) => ({
    tag: formatNewsCategoryTag(row.category),
    date: formatDateYmd(row.published_at),
    title: row.title.trim(),
    body: toConcisePlainText(row.summary),
    url: `${siteOrigin}/news/${encodeURIComponent(row.slug.trim() || row.id)}`,
  }));
}

function isPlainRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

export async function syncLatestPublishedNewsToLauncherHub(
  platformDb: DatabaseSync,
  env: Pick<
    PlatformEnvironment,
    'RF_GAME_DRIVER' | 'SYNAPTIX_AUTH_API_URL' | 'SYNAPTIX_AUTH_API_TOKEN' | 'CORS_ORIGIN' | 'NODE_ENV'
  >,
  authClient:
    | Pick<
        SynaptixAuthClient,
        'patchLauncherHubNews' | 'getLauncherHubConfig' | 'putLauncherHubConfig'
      >
    | undefined,
): Promise<{ synced: boolean; skipped: boolean; mode?: 'patch' | 'put-fallback' }> {
  if (
    !authClient ||
    env.RF_GAME_DRIVER !== 'synaptix' ||
    !env.SYNAPTIX_AUTH_API_URL.trim() ||
    !env.SYNAPTIX_AUTH_API_TOKEN.trim()
  ) {
    return { synced: false, skipped: true };
  }

  const news = buildLatestLauncherHubNews(platformDb, env.CORS_ORIGIN);

  try {
    try {
      await authClient.patchLauncherHubNews(news);
      return { synced: true, skipped: false, mode: 'patch' };
    } catch (err) {
      const shouldFallback =
        err instanceof SynaptixAuthError &&
        (err.status === 404 || err.status === 405 || err.status === 501);
      if (!shouldFallback) {
        throw err;
      }

      const existing = await authClient.getLauncherHubConfig();
      const baseConfig =
        isPlainRecord(existing) && isPlainRecord(existing['config'])
          ? (existing['config'] as Record<string, unknown>)
          : isPlainRecord(existing)
            ? existing
            : {};

      const mergedConfig: Record<string, unknown> = {
        ...baseConfig,
        news,
      };
      await authClient.putLauncherHubConfig(mergedConfig);
      return { synced: true, skipped: false, mode: 'put-fallback' };
    }
  } catch (err) {
    const reason =
      err instanceof SynaptixAuthError
        ? `status=${err.status} code=${err.code}`
        : err instanceof Error
          ? err.name
          : 'unknown_error';
    if (env.NODE_ENV !== 'test') {
      console.warn(`[platform-api] Launcher Hub news auto-sync failed (${reason}); CMS write preserved.`);
    }
    return { synced: false, skipped: false };
  }
}
