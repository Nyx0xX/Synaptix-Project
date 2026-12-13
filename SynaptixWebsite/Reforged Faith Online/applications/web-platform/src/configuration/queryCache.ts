export interface CacheEntry<T> {
  data: T;
  updatedAt: number;
}

const DEFAULT_TTL_MS = 30_000;
const MAX_CACHE_ENTRIES = 200;
const memoryCache = new Map<string, CacheEntry<unknown>>();
const inflightQueries = new Map<string, Promise<unknown>>();
const prefetchedGlbs = new Set<string>();

export const ARCHETYPE_GLB_URLS: readonly string[] = [
  '/models/archetypes/BELFEMALE.glb?v=4k-v6',
  '/models/archetypes/BELMALE.glb?v=4k-v6',
  '/models/archetypes/CORFEMALE.glb?v=4k-v6',
  '/models/archetypes/CORMALE.glb?v=4k-v6',
  '/models/archetypes/ACCRETIA.glb?v=4k-v6',
];

/**
 * Returns cached data if present, along with whether it is still within TTL.
 */
export function getCachedQuery<T>(
  key: string,
  ttlMs: number = DEFAULT_TTL_MS
): { data: T; isFresh: boolean; updatedAt: number } | null {
  const entry = memoryCache.get(key) as CacheEntry<T> | undefined;
  if (!entry) return null;
  const isFresh = Date.now() - entry.updatedAt < ttlMs;
  return { data: entry.data, isFresh, updatedAt: entry.updatedAt };
}

/**
 * Writes a value into the in-memory SWR cache.
 */
export function setCachedQuery<T>(key: string, data: T): void {
  memoryCache.delete(key);
  memoryCache.set(key, { data, updatedAt: Date.now() });
  while (memoryCache.size > MAX_CACHE_ENTRIES) {
    const oldest = memoryCache.keys().next().value;
    if (oldest === undefined) break;
    memoryCache.delete(oldest);
  }
}

/**
 * Drops every cached and in-flight query (used when the signed-in account changes).
 */
export function clearQueryCache(): void {
  memoryCache.clear();
  inflightQueries.clear();
}

/**
 * Invalidates one cache key or all keys matching a prefix.
 */
export function invalidateQuery(keyOrPrefix: string, prefix = false): void {
  if (!prefix) {
    memoryCache.delete(keyOrPrefix);
    return;
  }
  for (const key of memoryCache.keys()) {
    if (key.startsWith(keyOrPrefix)) {
      memoryCache.delete(key);
    }
  }
}

/**
 * Fetches and caches a query if missing or stale, deduplicating concurrent requests.
 */
export async function prefetchQuery<T>(
  key: string,
  fetcher: () => Promise<T>,
  ttlMs: number = DEFAULT_TTL_MS
): Promise<T | undefined> {
  const cached = getCachedQuery<T>(key, ttlMs);
  if (cached?.isFresh) {
    return cached.data;
  }

  const existing = inflightQueries.get(key) as Promise<T> | undefined;
  if (existing) {
    return existing;
  }

  const pending = fetcher()
    .then((data) => {
      setCachedQuery(key, data);
      return data;
    })
    .catch(() => cached?.data)
    .finally(() => {
      inflightQueries.delete(key);
    });

  inflightQueries.set(key, pending);
  return pending;
}

/**
 * Preloads a .glb asset into the browser HTTP cache once per session.
 */
export function prefetchGlb(url: string): Promise<void> {
  if (typeof window === 'undefined' || prefetchedGlbs.has(url)) {
    return Promise.resolve();
  }
  prefetchedGlbs.add(url);
  return fetch(url, { credentials: 'same-origin' })
    .then((res) => {
      if (res.ok) {
        return res.arrayBuffer().then(() => undefined);
      }
      prefetchedGlbs.delete(url);
      return undefined;
    })
    .catch(() => {
      prefetchedGlbs.delete(url);
    });
}

/**
 * Preloads all five AoP 4.15 Default Character archetype .glb models.
 */
export function prefetchArchetypeGlbs(): void {
  for (const url of ARCHETYPE_GLB_URLS) {
    void prefetchGlb(url);
  }
}
