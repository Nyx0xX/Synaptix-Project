import React, { useEffect, useMemo, useRef, useState } from 'react';
import type { NewsArticle } from '@reforged-faith/shared-contracts';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';

type CategoryFilter = 'ALL' | NewsArticle['category'];

interface NewsPaginationMeta {
  total: number;
  page: number;
  limit: number;
  totalPages: number;
  hasMore: boolean;
  categoryCounts: Record<CategoryFilter, number>;
}

const PAGE_LIMIT = 9;

const FILTER_OPTIONS: { id: CategoryFilter; label: string }[] = [
  { id: 'ALL', label: 'All' },
  { id: 'ANNOUNCEMENT', label: 'Announcements' },
  { id: 'DEV_BLOG', label: 'Development' },
  { id: 'PATCH_NOTES', label: 'Patch Notes' },
  { id: 'EVENT', label: 'Events' },
];

const CATEGORY_LABELS: Record<NewsArticle['category'], string> = {
  ANNOUNCEMENT: 'Announcements',
  DEV_BLOG: 'Development',
  PATCH_NOTES: 'Patch Notes',
  EVENT: 'Events',
};

const EMPTY_COUNTS: Record<CategoryFilter, number> = {
  ALL: 0,
  ANNOUNCEMENT: 0,
  DEV_BLOG: 0,
  PATCH_NOTES: 0,
  EVENT: 0,
};

function formatDispatchDate(iso: string): string {
  try {
    return new Intl.DateTimeFormat('en-US', {
      month: 'short',
      day: 'numeric',
      year: 'numeric',
      timeZone: 'UTC',
    }).format(new Date(iso));
  } catch {
    return iso;
  }
}

async function fetchPublicNewsPage(params: {
  page: number;
  limit: number;
  category: CategoryFilter;
  search: string;
  sort: 'newest' | 'oldest';
  signal?: AbortSignal;
}): Promise<{ data: NewsArticle[]; meta: NewsPaginationMeta }> {
  const qs = new URLSearchParams();
  qs.set('page', String(params.page));
  qs.set('limit', String(params.limit));
  if (params.category !== 'ALL') {
    qs.set('category', params.category);
  }
  if (params.search.trim()) {
    qs.set('search', params.search.trim());
  }
  qs.set('sort', params.sort);

  const response = await fetch(`/api/v1/public/news?${qs.toString()}`, {
    method: 'GET',
    headers: {
      Accept: 'application/json',
      'X-RFO-Request': '1',
    },
    credentials: 'include',
    signal: params.signal,
  });

  let payload: {
    success?: boolean;
    data?: NewsArticle[];
    meta?: Partial<NewsPaginationMeta>;
    error?: { message?: string };
  } | null = null;
  try {
    payload = (await response.json()) as {
      success?: boolean;
      data?: NewsArticle[];
      meta?: Partial<NewsPaginationMeta>;
      error?: { message?: string };
    };
  } catch {
    payload = null;
  }

  if (!response.ok || payload?.success === false) {
    throw new Error(
      payload?.error?.message || `Unable to load dispatches (HTTP ${response.status}).`
    );
  }

  const data = Array.isArray(payload?.data) ? payload.data : [];
  const total = typeof payload?.meta?.total === 'number' ? payload.meta.total : data.length;
  const totalPages =
    typeof payload?.meta?.totalPages === 'number'
      ? Math.max(1, payload.meta.totalPages)
      : Math.max(1, Math.ceil(total / params.limit));

  return {
    data,
    meta: {
      total,
      page: typeof payload?.meta?.page === 'number' ? payload.meta.page : params.page,
      limit: typeof payload?.meta?.limit === 'number' ? payload.meta.limit : params.limit,
      totalPages,
      hasMore:
        typeof payload?.meta?.hasMore === 'boolean'
          ? payload.meta.hasMore
          : params.page < totalPages,
      categoryCounts: {
        ...EMPTY_COUNTS,
        ...(payload?.meta?.categoryCounts ?? {}),
      },
    },
  };
}

export function NewsPage(): React.ReactElement {
  const mainRef = useRef<HTMLElement | null>(null);
  const [articles, setArticles] = useState<NewsArticle[]>([]);
  const [meta, setMeta] = useState<NewsPaginationMeta>({
    total: 0,
    page: 1,
    limit: PAGE_LIMIT,
    totalPages: 1,
    hasMore: false,
    categoryCounts: EMPTY_COUNTS,
  });
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [category, setCategory] = useState<CategoryFilter>('ALL');
  const [queryInput, setQueryInput] = useState('');
  const [debouncedQuery, setDebouncedQuery] = useState('');
  const [sortOrder, setSortOrder] = useState<'newest' | 'oldest'>('newest');
  const [page, setPage] = useState(1);

  useEffect(() => {
    const timer = window.setTimeout(() => {
      setDebouncedQuery(queryInput.trim());
    }, 300);
    return () => window.clearTimeout(timer);
  }, [queryInput]);

  useEffect(() => {
    setPage(1);
  }, [category, debouncedQuery, sortOrder]);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    setLoading(true);

    fetchPublicNewsPage({
      page,
      limit: PAGE_LIMIT,
      category,
      search: debouncedQuery,
      sort: sortOrder,
      signal: controller.signal,
    })
      .then((res) => {
        if (!mounted) return;
        setArticles(res.data);
        setMeta(res.meta);
        setError(null);
      })
      .catch((err: unknown) => {
        if (!mounted) return;
        if (err instanceof DOMException && err.name === 'AbortError') return;
        setError(err instanceof Error ? err.message : 'Unable to load dispatches.');
      })
      .finally(() => {
        if (mounted) setLoading(false);
      });

    return () => {
      mounted = false;
      controller.abort();
    };
  }, [page, category, debouncedQuery, sortOrder]);

  const featured = useMemo(() => {
    if (page !== 1 || articles.length === 0) return null;
    return articles.find((m) => m.pinned) ?? articles.find((m) => m.featured) ?? articles[0] ?? null;
  }, [articles, page]);

  const gridArticles = useMemo(
    () => (featured ? articles.filter((m) => m.id !== featured.id) : articles),
    [articles, featured]
  );

  const pageNumbers = useMemo(() => {
    const pages: number[] = [];
    for (let p = 1; p <= meta.totalPages; p += 1) {
      pages.push(p);
    }
    return pages;
  }, [meta.totalPages]);

  const goToPage = (nextPage: number): void => {
    const clamped = Math.min(Math.max(1, nextPage), meta.totalPages);
    setPage(clamped);
    mainRef.current?.scrollTo({ top: 0, behavior: 'smooth' });
  };

  return (
    <main
      ref={mainRef}
      id="contentPage"
      className="news-page pointer"
      tabIndex={-1}
      aria-label="News & Stories"
    >
      <div className="page-topline">
        <span className="eyebrow">The Novus dispatch</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>News &amp; stories</h2>
        <p>From the heights of Ether. The latest from Synaptix Lab.</p>
      </div>

      <div className="news-preview-note">
        <span className="eyebrow">Weekly dispatches</span>
        <span>Development · announcements · patch notes · events from Novus</span>
      </div>

      <div className="news-toolbar">
        <div className="page-filters" aria-label="News categories">
          {FILTER_OPTIONS.map((opt) => {
            const count = meta.categoryCounts[opt.id] ?? 0;
            return (
              <button
                key={opt.id}
                type="button"
                aria-pressed={category === opt.id}
                onClick={() => setCategory(opt.id)}
              >
                {opt.label}
                {count > 0 ? (
                  <span style={{ marginLeft: '6px', opacity: 0.72 }}>({count})</span>
                ) : null}
              </button>
            );
          })}
        </div>

        <label className="news-search">
          <svg
            viewBox="0 0 20 20"
            width="16"
            height="16"
            fill="none"
            stroke="currentColor"
            aria-hidden="true"
          >
            <circle cx="8" cy="8" r="5.5" />
            <path d="m12 12 5 5" />
          </svg>
          <input
            type="search"
            aria-label="Search dispatches"
            placeholder="Search dispatches..."
            value={queryInput}
            onChange={(e) => setQueryInput(e.target.value)}
          />
        </label>
      </div>

      <div className="news-result-line">
        <span role="status" aria-live="polite">
          {loading
            ? 'Loading dispatches...'
            : `${meta.total} ${meta.total === 1 ? 'dispatch' : 'dispatches'}${
                meta.totalPages > 1 ? ` · Page ${meta.page} of ${meta.totalPages}` : ''
              }`}
        </span>
        <label>
          Sort by{' '}
          <select
            aria-label="Sort dispatches"
            value={sortOrder}
            onChange={(e) => setSortOrder(e.target.value as 'newest' | 'oldest')}
          >
            <option value="newest">Newest first</option>
            <option value="oldest">Oldest first</option>
          </select>
        </label>
      </div>

      {error ? (
        <div className="news-empty">
          <span className="eyebrow">Relay error</span>
          <h3>Unable to reach the Novus dispatch archive.</h3>
          <p>{error}</p>
        </div>
      ) : loading && articles.length === 0 ? (
        <div className="news-empty" style={{ minHeight: '360px', display: 'grid', placeContent: 'center' }}>
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Novus Dispatch Archive
          </span>
          <h3>Synchronizing dispatches...</h3>
          <p>Retrieving latest realm chronicles and patch notes.</p>
        </div>
      ) : !loading && articles.length === 0 ? (
        <div className="news-empty">
          <span className="eyebrow">Archive search</span>
          <h3>No dispatches found.</h3>
          <p>Try another topic or choose a different category.</p>
          <button
            type="button"
            className="editorial-link"
            onClick={() => {
              setCategory('ALL');
              setQueryInput('');
              setDebouncedQuery('');
              setPage(1);
            }}
          >
            Clear filters →
          </button>
        </div>
      ) : (
        <>
          {featured ? (
            <article className="news-feature">
              <button
                type="button"
                className="feature-image"
                aria-label={`Read ${featured.title}`}
                onClick={() => navigateTo(`${ROUTES.news}/${featured.slug}`)}
              >
                <img
                  src={featured.coverImageUrl || '/assets/media/ether-panorama.png'}
                  alt={featured.title}
                  width={1254}
                  height={884}
                  fetchPriority="high"
                  decoding="async"
                  onError={(e) => {
                    const img = e.currentTarget;
                    if (!img.dataset.fallbackApplied) {
                      img.dataset.fallbackApplied = '1';
                      img.src = '/assets/media/ether-panorama.png';
                    }
                  }}
                />
                <span>{featured.pinned ? 'Pinned dispatch' : 'Featured dispatch'}</span>
              </button>
              <div className="feature-copy">
                <div className="dispatch-meta">
                  <span>{CATEGORY_LABELS[featured.category] ?? featured.category}</span>
                  <span>{formatDispatchDate(featured.publishedAt)}</span>
                  {typeof featured.viewCount === 'number' && featured.viewCount > 0 ? (
                    <span>{featured.viewCount.toLocaleString()} views</span>
                  ) : null}
                </div>
                {featured.pinned ? (
                  <div style={{ marginTop: '12px' }}>
                    <span className="news-pin-badge">★ Pinned</span>
                  </div>
                ) : null}
                <h3>{featured.title}</h3>
                <p>{featured.summary}</p>
                {featured.tags && featured.tags.length > 0 ? (
                  <div style={{ display: 'flex', flexWrap: 'wrap', gap: '6px', marginBottom: '16px' }}>
                    {featured.tags.slice(0, 4).map((tag) => (
                      <span key={tag} className="news-tag-chip">
                        #{tag}
                      </span>
                    ))}
                  </div>
                ) : null}
                <button
                  type="button"
                  className="editorial-link"
                  onClick={() => navigateTo(`${ROUTES.news}/${featured.slug}`)}
                >
                  Read the story <span>↗</span>
                </button>
              </div>
            </article>
          ) : null}

          {gridArticles.length > 0 ? (
            <div className="dispatch-grid">
              {gridArticles.map((entry) => (
                <article key={entry.id} className="dispatch-card">
                  <button
                    type="button"
                    className="dispatch-image"
                    aria-label={`Read ${entry.title}`}
                    onClick={() => navigateTo(`${ROUTES.news}/${entry.slug}`)}
                  >
                    <img
                      loading="lazy"
                      decoding="async"
                      width={1254}
                      height={884}
                      src={entry.coverImageUrl || '/assets/media/ether-panorama.png'}
                      alt={entry.title}
                      onError={(e) => {
                        const img = e.currentTarget;
                        if (!img.dataset.fallbackApplied) {
                          img.dataset.fallbackApplied = '1';
                          img.src = '/assets/media/ether-panorama.png';
                        }
                      }}
                    />
                  </button>
                  <div className="dispatch-meta">
                    <span>
                      {entry.pinned ? '★ ' : ''}
                      {CATEGORY_LABELS[entry.category] ?? entry.category}
                    </span>
                    <span>{formatDispatchDate(entry.publishedAt)}</span>
                  </div>
                  <h3>
                    <button
                      type="button"
                      onClick={() => navigateTo(`${ROUTES.news}/${entry.slug}`)}
                    >
                      {entry.title}
                    </button>
                  </h3>
                  <p>{entry.summary}</p>
                  {entry.tags && entry.tags.length > 0 ? (
                    <div style={{ display: 'flex', flexWrap: 'wrap', gap: '6px', marginTop: '12px' }}>
                      {entry.tags.slice(0, 3).map((tag) => (
                        <span key={tag} className="news-tag-chip">
                          #{tag}
                        </span>
                      ))}
                    </div>
                  ) : null}
                  <button
                    type="button"
                    className="dispatch-read"
                    onClick={() => navigateTo(`${ROUTES.news}/${entry.slug}`)}
                  >
                    Read dispatch <span>↗</span>
                  </button>
                </article>
              ))}
            </div>
          ) : null}

          {meta.totalPages > 1 ? (
            <nav className="news-pagination" aria-label="News Pagination">
              <button
                type="button"
                className="news-pagination-btn"
                disabled={page <= 1 || loading}
                onClick={() => goToPage(page - 1)}
              >
                ← Prev
              </button>
              {pageNumbers.map((pageNum) => (
                <button
                  key={pageNum}
                  type="button"
                  className="news-pagination-btn"
                  aria-current={pageNum === page ? 'page' : undefined}
                  disabled={loading}
                  onClick={() => goToPage(pageNum)}
                >
                  {pageNum}
                </button>
              ))}
              <button
                type="button"
                className="news-pagination-btn"
                disabled={!meta.hasMore || page >= meta.totalPages || loading}
                onClick={() => goToPage(page + 1)}
              >
                Next →
              </button>
            </nav>
          ) : null}
        </>
      )}

      <div className="news-bottom">
        <div>
          <p className="eyebrow">Stay close to Novus</p>
          <h3>The conversation continues.</h3>
          <p>Follow Synaptix Lab and join the community.</p>
        </div>
        <a
          href="https://discord.com/invite/gQM3JyNbcU"
          target="_blank"
          rel="noopener noreferrer"
          className="editorial-link"
        >
          Join our Discord ↗
        </a>
      </div>
    </main>
  );
}
