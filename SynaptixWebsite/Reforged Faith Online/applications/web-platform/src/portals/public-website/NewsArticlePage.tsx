import React, { useEffect, useMemo, useRef, useState } from 'react';
import type { NewsArticle } from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { applySeoMeta } from '../../configuration/seoMeta.js';

export interface NewsArticlePageProps {
  slug: string;
}

interface ParsedSection {
  id: string;
  heading: string;
  paragraphs: string[];
}

const DEFAULT_COVER_IMAGE_URL = '/assets/media/ether-panorama.png';

function sanitizeCoverImageUrl(raw: string | null | undefined): string {
  if (!raw) return DEFAULT_COVER_IMAGE_URL;
  const trimmed = raw.trim();
  if (!trimmed) return DEFAULT_COVER_IMAGE_URL;
  if (trimmed.startsWith('/assets/') && !trimmed.startsWith('//') && !trimmed.includes('..')) {
    return trimmed;
  }
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol === 'https:') {
      return parsed.toString();
    }
  } catch {
    // Fall back to default local asset on invalid URL.
  }
  return DEFAULT_COVER_IMAGE_URL;
}

const PUBLIC_AUTHOR_FALLBACK = 'Reforged Faith Online Team';

function formatPublicAuthorName(raw: string | null | undefined): string {
  const trimmed = (raw ?? '').trim();
  if (!trimmed) return PUBLIC_AUTHOR_FALLBACK;
  if (
    trimmed.startsWith('!') ||
    trimmed.includes('_') ||
    /^(dev|admin|gm|cm|mod|staff|support|synaptix)\b/i.test(trimmed)
  ) {
    return PUBLIC_AUTHOR_FALLBACK;
  }
  return trimmed;
}

/**
 * Safe inline Markdown renderer (pure React nodes, zero dangerouslySetInnerHTML):
 * supports **bold**, *italic*, and `inline code`.
 */
function renderInlineMarkdown(text: string): React.ReactNode[] {
  const nodes: React.ReactNode[] = [];
  const tokenRegex = /(\*\*[^*]+\*\*|`[^`]+`|\*[^*\n]+\*)/g;
  let lastIndex = 0;
  let match: RegExpExecArray | null;
  let keyIdx = 0;

  while ((match = tokenRegex.exec(text)) !== null) {
    if (match.index > lastIndex) {
      nodes.push(text.slice(lastIndex, match.index));
    }
    const token = match[0];
    if (token.startsWith('**') && token.endsWith('**')) {
      nodes.push(<strong key={`md-${keyIdx++}`}>{token.slice(2, -2)}</strong>);
    } else if (token.startsWith('`') && token.endsWith('`')) {
      nodes.push(<code key={`md-${keyIdx++}`}>{token.slice(1, -1)}</code>);
    } else if (token.startsWith('*') && token.endsWith('*')) {
      nodes.push(<em key={`md-${keyIdx++}`}>{token.slice(1, -1)}</em>);
    } else {
      nodes.push(token);
    }
    lastIndex = match.index + token.length;
  }

  if (lastIndex < text.length) {
    nodes.push(text.slice(lastIndex));
  }
  return nodes;
}

function parseMarkdownSections(markdown: string): ParsedSection[] {
  const lines = markdown.split(/\r?\n/);
  const sections: ParsedSection[] = [];
  let current: ParsedSection | null = null;

  for (const raw of lines) {
    const line = raw.trim();
    const match = line.match(/^#{2,3}\s+(.+)$/);
    if (match) {
      const heading = (match[1] ?? '').trim();
      current = {
        id: `dispatch-section-${sections.length}`,
        heading,
        paragraphs: [],
      };
      sections.push(current);
    } else if (line) {
      if (!current) {
        current = {
          id: `dispatch-section-${sections.length}`,
          heading: 'Dispatch',
          paragraphs: [],
        };
        sections.push(current);
      }
      current.paragraphs.push(line.replace(/^[-*]\s+/, '• '));
    }
  }

  return sections;
}

async function fetchArticleWithRelated(
  slug: string,
  signal?: AbortSignal
): Promise<{ article: NewsArticle | null; related: NewsArticle[] }> {
  const response = await fetch(`/api/v1/public/news/${encodeURIComponent(slug)}`, {
    method: 'GET',
    headers: {
      Accept: 'application/json',
      'X-RFO-Request': '1',
    },
    credentials: 'include',
    signal,
  });

  if (!response.ok) {
    return { article: null, related: [] };
  }

  let payload: {
    success?: boolean;
    data?: NewsArticle | null;
    meta?: { relatedArticles?: NewsArticle[] };
  } | null = null;
  try {
    payload = (await response.json()) as {
      success?: boolean;
      data?: NewsArticle | null;
      meta?: { relatedArticles?: NewsArticle[] };
    };
  } catch {
    return { article: null, related: [] };
  }

  if (!payload || payload.success === false || !payload.data) {
    return { article: null, related: [] };
  }

  return {
    article: payload.data,
    related: Array.isArray(payload.meta?.relatedArticles) ? payload.meta.relatedArticles : [],
  };
}

export function NewsArticlePage({ slug }: NewsArticlePageProps): React.ReactElement {
  const mainRef = useRef<HTMLElement | null>(null);
  const [article, setArticle] = useState<NewsArticle | null>(null);
  const [related, setRelated] = useState<NewsArticle[]>([]);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [progress, setProgress] = useState(0);
  const [copied, setCopied] = useState(false);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    setLoading(true);
    setCopied(false);

    fetchArticleWithRelated(slug, controller.signal)
      .then(async (res) => {
        if (!mounted) return;
        if (res.article) {
          setArticle(res.article);
          setError(null);
          if (res.related.length > 0) {
            setRelated(res.related.slice(0, 3));
          } else {
            const fallbackList = await apiClient
              .get<NewsArticle[]>('/public/news', {
                query: { limit: 6 },
                signal: controller.signal,
              })
              .catch(() => [] as NewsArticle[]);
            if (!mounted) return;
            setRelated(
              (Array.isArray(fallbackList) ? fallbackList : [])
                .filter((item) => item.id !== res.article!.id)
                .slice(0, 3)
            );
          }
          return;
        }

        const all = await apiClient
          .get<NewsArticle[]>('/public/news', {
            query: { limit: 24 },
            signal: controller.signal,
          })
          .catch(() => [] as NewsArticle[]);
        if (!mounted) return;
        const list = Array.isArray(all) ? all : [];
        const resolved = list.find((item) => item.slug === slug || item.id === slug) ?? null;

        if (!resolved) {
          setError('Dispatch not found.');
          setArticle(null);
          setRelated([]);
        } else {
          setArticle(resolved);
          setError(null);
          setRelated(
            list
              .filter((item) => item.id !== resolved.id)
              .sort(
                (a, b) =>
                  Number(b.category === resolved.category) -
                  Number(a.category === resolved.category)
              )
              .slice(0, 3)
          );
        }
      })
      .catch((err: unknown) => {
        if (!mounted) return;
        if (err instanceof DOMException && err.name === 'AbortError') return;
        setError('Dispatch not found.');
        setArticle(null);
      })
      .finally(() => {
        if (mounted) setLoading(false);
      });

    return () => {
      mounted = false;
      controller.abort();
    };
  }, [slug]);

  useEffect(() => {
    if (!article) return;
    applySeoMeta({
      title: `${article.title} — Reforged Faith Online`,
      description: article.summary || 'Official dispatch from Reforged Faith Online.',
      image: sanitizeCoverImageUrl(article.coverImageUrl),
    });
  }, [article]);

  useEffect(() => {
    const el = mainRef.current;
    if (!el) return;
    const onScroll = (): void => {
      const range = el.scrollHeight - el.clientHeight;
      setProgress(range > 0 ? Math.min(1, el.scrollTop / range) : 1);
    };
    onScroll();
    el.addEventListener('scroll', onScroll, { passive: true });
    return () => el.removeEventListener('scroll', onScroll);
  }, [article]);

  const sections = useMemo(
    () => parseMarkdownSections(article?.contentMarkdown ?? ''),
    [article?.contentMarkdown]
  );

  const readMinutes = useMemo(() => {
    if (!article) return 1;
    const words = `${article.summary} ${article.contentMarkdown}`.trim().split(/\s+/).length;
    return Math.max(1, Math.ceil(words / 200));
  }, [article]);

  const handleCopyLink = async (): Promise<void> => {
    try {
      await navigator.clipboard.writeText(window.location.href);
      setCopied(true);
    } catch {
      setCopied(false);
    }
  };

  return (
    <main
      ref={mainRef}
      id="contentPage"
      className="news-page article-page pointer"
      tabIndex={-1}
      aria-label="News Article"
    >
      <div className="reading-progress" aria-hidden="true">
        <i id="readingProgress" style={{ transform: `scaleX(${progress})` }} />
      </div>

      <div className="article-topline">
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.news)}>
          ← All dispatches
        </button>
        <span className="eyebrow">Reforged Faith Online · Official dispatch</span>
        <button
          type="button"
          className="copy-article"
          aria-live="polite"
          onClick={() => void handleCopyLink()}
        >
          {copied ? 'Link copied ✓' : 'Copy link ↗'}
        </button>
      </div>

      {loading ? (
        <div className="news-empty">
          <span className="eyebrow">Novus Archive</span>
          <h3>Decrypting dispatch...</h3>
        </div>
      ) : error || !article ? (
        <div className="news-empty">
          <span className="eyebrow">Archive</span>
          <h3>{error || 'Dispatch not found.'}</h3>
          <button
            type="button"
            className="editorial-link"
            onClick={() => navigateTo(ROUTES.news)}
          >
            Return to News →
          </button>
        </div>
      ) : (
        <>
          <article className="news-reader">
            <header className="reader-heading">
              <div className="dispatch-meta">
                <span>{article.category.replace('_', ' ')}</span>
                <span>{new Date(article.publishedAt).toLocaleDateString()}</span>
                <span>{readMinutes} min read</span>
                {typeof article.viewCount === 'number' && article.viewCount > 0 ? (
                  <span>{article.viewCount.toLocaleString()} views</span>
                ) : null}
              </div>
              {article.pinned ? (
                <div style={{ marginTop: '12px' }}>
                  <span className="news-pin-badge">★ Pinned Dispatch</span>
                </div>
              ) : null}
              <h2>{article.title}</h2>
              <p>{article.summary}</p>
              {article.tags && article.tags.length > 0 ? (
                <div style={{ display: 'flex', flexWrap: 'wrap', gap: '8px', marginTop: '16px' }}>
                  {article.tags.map((tag) => (
                    <span key={tag} className="news-tag-chip">
                      #{tag}
                    </span>
                  ))}
                </div>
              ) : null}
            </header>

            <figure className="reader-image">
              <img
                src={sanitizeCoverImageUrl(article.coverImageUrl)}
                alt={article.title}
                width={1254}
                height={884}
                fetchPriority="high"
                decoding="async"
                referrerPolicy="no-referrer"
                onError={(e) => {
                  const img = e.currentTarget;
                  if (!img.dataset.fallbackApplied) {
                    img.dataset.fallbackApplied = '1';
                    img.src = DEFAULT_COVER_IMAGE_URL;
                  }
                }}
              />
              <figcaption>{formatPublicAuthorName(article.authorName)} · Reforged Faith Online</figcaption>
            </figure>

            <div className="reader-layout">
              <nav className="reader-contents" aria-label="Article contents">
                <p className="eyebrow">In this dispatch</p>
                {sections.map((sec) => (
                  <button
                    key={sec.id}
                    type="button"
                    onClick={() => {
                      const target = document.getElementById(sec.id);
                      const container = mainRef.current;
                      if (target && container) {
                        const top =
                          container.scrollTop +
                          target.getBoundingClientRect().top -
                          container.getBoundingClientRect().top -
                          28;
                        container.scrollTo({ top, behavior: 'smooth' });
                      }
                    }}
                  >
                    {sec.heading}
                  </button>
                ))}
              </nav>

              <div className="reader-body news-article-body">
                {sections.map((sec) => (
                  <section key={sec.id} id={sec.id}>
                    <h3>{sec.heading}</h3>
                    {sec.paragraphs.map((p, idx) => (
                      <p key={idx}>{renderInlineMarkdown(p)}</p>
                    ))}
                  </section>
                ))}
                <div className="reader-signature">
                  <span className="eyebrow">From Ether, with faith</span>
                  <strong>{formatPublicAuthorName(article.authorName)}</strong>
                </div>
              </div>
            </div>

            {related.length > 0 ? (
              <section className="related-dispatches" aria-label="Related Dispatches">
                <p className="eyebrow">Related Dispatches</p>
                <div
                  className="related-grid"
                  style={{
                    gridTemplateColumns: `repeat(${Math.min(3, related.length)}, minmax(0, 1fr))`,
                  }}
                >
                  {related.map((item) => (
                    <button
                      key={item.id}
                      type="button"
                      onClick={() => navigateTo(`${ROUTES.news}/${item.slug}`)}
                    >
                      <span>{item.category.replace('_', ' ')}</span>
                      <strong>{item.title}</strong>
                      <span>Read dispatch ↗</span>
                    </button>
                  ))}
                </div>
              </section>
            ) : null}
          </article>

          <div className="article-end">
            <button
              type="button"
              className="editorial-link"
              onClick={() => navigateTo(ROUTES.news)}
            >
              ← Back to News
            </button>
            <button
              type="button"
              className="editorial-link"
              onClick={() => navigateTo(ROUTES.home)}
            >
              Return to Ether ↗
            </button>
          </div>
        </>
      )}
    </main>
  );
}
