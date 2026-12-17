import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { NewsArticle } from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import type { StaffFeedback } from '../types.js';

type NewsCategory = NewsArticle['category'];
type NewsStatus = NonNullable<NewsArticle['status']>;

const COVER_IMAGE_PRESETS: Array<{ label: string; url: string }> = [
  { label: 'Ether Panorama', url: '/assets/media/ether-panorama.png' },
  { label: 'Ether Stratosphere', url: '/assets/media/ether-stratosphere.png' },
  { label: 'Platform 01', url: '/assets/media/PLATFORM01.png' },
  { label: 'Crag Mine Transport', url: '/assets/media/TRANSPORT01.png' },
  { label: 'Elan Plateau', url: '/assets/media/elan.png' },
  { label: 'Cora Alliance', url: '/assets/media/CORA.png' },
  { label: 'Bellato Union', url: '/assets/media/BELLATO.png' },
  { label: 'Accretia Empire', url: '/assets/media/ACCRETIA.png' },
  { label: 'Grade Ani · Isis', url: '/assets/media/grade-ani-isis.png' },
  { label: 'Grade Ani · Paimon', url: '/assets/media/grade-ani-paimon.png' },
  { label: 'Grade Ani · Hecate', url: '/assets/media/grade-ani-hecate.png' },
  { label: 'Grade Ani · Inanna', url: '/assets/media/grade-ani-inanna.png' },
];

const LOCAL_COVER_IMAGE_REGEX =
  /^\/assets\/media\/[a-zA-Z0-9/_-]+\.(?:webp|png|jpg|jpeg|avif)$/i;

function validateNewsCoverImageUrl(rawUrl: string): string | null {
  const trimmed = rawUrl.trim();
  if (!trimmed) {
    return null;
  }
  if (trimmed.includes('..') || trimmed.startsWith('//')) {
    return 'Cover image path cannot contain ".." or protocol-relative "//" URLs.';
  }
  if (trimmed.startsWith('/')) {
    if (LOCAL_COVER_IMAGE_REGEX.test(trimmed)) {
      return null;
    }
    return 'Local cover images must use a /assets/media/... path ending in .webp, .png, .jpg, .jpeg, or .avif.';
  }
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol === 'https:') {
      return null;
    }
  } catch {
    // Fall through to invalid URL message
  }
  return 'Cover image URL must be a local /assets/media/... image path or an approved https:// image URL.';
}

function slugifyTitle(title: string): string {
  return title
    .toLowerCase()
    .trim()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 72);
}

function renderMarkdownPreview(markdown: string): React.ReactNode {
  const lines = markdown.split(/\r?\n/);
  const blocks: React.ReactNode[] = [];
  let listItems: string[] = [];

  const flushList = (keyPrefix: string) => {
    if (listItems.length === 0) return;
    blocks.push(
      <ul key={`${keyPrefix}-ul`} style={{ margin: '10px 0 16px 20px', color: 'var(--frost-200)' }}>
        {listItems.map((item, idx) => (
          <li key={idx} style={{ marginBottom: '6px', lineHeight: 1.6 }}>
            {item}
          </li>
        ))}
      </ul>
    );
    listItems = [];
  };

  lines.forEach((raw, idx) => {
    const line = raw.trim();
    if (!line) {
      flushList(`blank-${idx}`);
      return;
    }
    const h2 = line.match(/^##\s+(.+)$/);
    const h3 = line.match(/^###\s+(.+)$/);
    const bullet = line.match(/^[-*]\s+(.+)$/);

    if (h2) {
      flushList(`h2-${idx}`);
      blocks.push(
        <h3
          key={`h2-${idx}`}
          style={{ font: '500 22px var(--display)', margin: '20px 0 10px', color: 'var(--frost-100)' }}
        >
          {h2[1]}
        </h3>
      );
    } else if (h3) {
      flushList(`h3-${idx}`);
      blocks.push(
        <h4
          key={`h3-${idx}`}
          style={{ font: '600 17px var(--display)', margin: '16px 0 8px', color: 'var(--cora-gold)' }}
        >
          {h3[1]}
        </h4>
      );
    } else if (bullet) {
      listItems.push(bullet[1] ?? '');
    } else {
      flushList(`p-${idx}`);
      blocks.push(
        <p
          key={`p-${idx}`}
          style={{ font: '400 17px/1.65 var(--lore)', color: 'var(--frost-200)', margin: '0 0 12px' }}
        >
          {line}
        </p>
      );
    }
  });

  flushList('end');

  if (blocks.length === 0) {
    return (
      <p style={{ color: 'var(--frost-400)', fontSize: '14px' }}>
        Start writing Markdown (`## Heading`, `- Bullet`, paragraphs) to preview the live dispatch.
      </p>
    );
  }
  return blocks;
}

export interface StaffNewsSectionProps {
  onFeedback: (feedback: StaffFeedback | null) => void;
  onRefresh: () => Promise<void>;
}

export function StaffNewsSection({
  onFeedback,
  onRefresh,
}: StaffNewsSectionProps): React.ReactElement {
  const [articles, setArticles] = useState<NewsArticle[]>([]);
  const [loadingList, setLoadingList] = useState<boolean>(true);
  const [statusFilter, setStatusFilter] = useState<'ALL' | NewsStatus>('ALL');
  const [searchTerm, setSearchTerm] = useState<string>('');

  const [editingId, setEditingId] = useState<string | null>(null);
  const [slugTouched, setSlugTouched] = useState<boolean>(false);
  const [newsTitle, setNewsTitle] = useState('');
  const [newsSlug, setNewsSlug] = useState('');
  const [newsCategory, setNewsCategory] = useState<NewsCategory>('PATCH_NOTES');
  const [newsStatus, setNewsStatus] = useState<NewsStatus>('PUBLISHED');
  const [newsPinned, setNewsPinned] = useState<boolean>(false);
  const [newsFeatured, setNewsFeatured] = useState<boolean>(true);
  const [newsCoverImageUrl, setNewsCoverImageUrl] = useState<string>(
    '/assets/media/ether-panorama.png'
  );
  const [newsTagsInput, setNewsTagsInput] = useState<string>('');
  const [newsSummary, setNewsSummary] = useState('');
  const [newsMarkdown, setNewsMarkdown] = useState('');
  const [editorTab, setEditorTab] = useState<'write' | 'preview'>('write');
  const [submitting, setSubmitting] = useState<boolean>(false);
  const [confirmDeleteId, setConfirmDeleteId] = useState<string | null>(null);
  const mountedRef = useRef(true);
  const listAbortRef = useRef<AbortController | null>(null);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      listAbortRef.current?.abort();
    };
  }, []);

  const loadArticles = useCallback(async (): Promise<void> => {
    listAbortRef.current?.abort();
    const controller = new AbortController();
    listAbortRef.current = controller;
    setLoadingList(true);
    try {
      const data = await apiClient.get<NewsArticle[]>('/administration/news', {
        query: {
          status: statusFilter === 'ALL' ? undefined : statusFilter,
          search: searchTerm.trim() || undefined,
        },
        signal: controller.signal,
      });
      if (!mountedRef.current || controller.signal.aborted) return;
      setArticles(Array.isArray(data) ? data : []);
    } catch (err) {
      if (!mountedRef.current || controller.signal.aborted) return;
      if (err instanceof DOMException && err.name === 'AbortError') return;
      const msg = err instanceof ApiClientError ? err.message : 'Unable to load news dispatches.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current && listAbortRef.current === controller) {
        setLoadingList(false);
      }
    }
  }, [statusFilter, searchTerm, onFeedback]);

  useEffect(() => {
    const timer = window.setTimeout(() => {
      void loadArticles();
    }, 180);
    return () => window.clearTimeout(timer);
  }, [loadArticles]);

  const resetForm = (): void => {
    setEditingId(null);
    setSlugTouched(false);
    setNewsTitle('');
    setNewsSlug('');
    setNewsCategory('PATCH_NOTES');
    setNewsStatus('PUBLISHED');
    setNewsPinned(false);
    setNewsFeatured(true);
    setNewsCoverImageUrl('/assets/media/ether-panorama.png');
    setNewsTagsInput('');
    setNewsSummary('');
    setNewsMarkdown('');
    setEditorTab('write');
  };

  const beginEdit = (article: NewsArticle): void => {
    setEditingId(article.id);
    setSlugTouched(true);
    setNewsTitle(article.title);
    setNewsSlug(article.slug);
    setNewsCategory(article.category);
    setNewsStatus(article.status ?? 'PUBLISHED');
    setNewsPinned(Boolean(article.pinned));
    setNewsFeatured(Boolean(article.featured));
    setNewsCoverImageUrl(article.coverImageUrl || '/assets/media/ether-panorama.png');
    setNewsTagsInput((article.tags ?? []).join(', '));
    setNewsSummary(article.summary);
    setNewsMarkdown(article.contentMarkdown);
    setEditorTab('write');
    setConfirmDeleteId(null);
  };

  const handleSaveNews = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);

    const coverValidationError = validateNewsCoverImageUrl(newsCoverImageUrl);
    if (coverValidationError) {
      onFeedback({ type: 'error', text: coverValidationError });
      return;
    }

    setSubmitting(true);

    const parsedTags = Array.from(
      new Set(
        newsTagsInput
          .split(',')
          .map((t) => t.trim())
          .filter((t) => t.length > 0)
      )
    );

    const payload = {
      title: newsTitle.trim(),
      slug: (newsSlug.trim() || slugifyTitle(newsTitle)).toLowerCase(),
      category: newsCategory,
      status: newsStatus,
      pinned: newsPinned,
      featured: newsFeatured,
      coverImageUrl: newsCoverImageUrl.trim() || '/assets/media/ether-panorama.png',
      tags: parsedTags,
      summary: newsSummary.trim(),
      contentMarkdown: newsMarkdown.trim(),
    };

    try {
      if (editingId) {
        await apiClient.patch<NewsArticle>(`/administration/news/${encodeURIComponent(editingId)}`, payload);
        onFeedback({
          type: 'success',
          text: `Updated article '${payload.title}' (${payload.status}).`,
        });
      } else {
        await apiClient.post<NewsArticle>('/administration/news', payload);
        onFeedback({
          type: 'success',
          text: `Created article '${payload.title}' (${payload.status}).`,
        });
      }
      resetForm();
      await Promise.all([loadArticles(), onRefresh()]);
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to save news dispatch.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      setSubmitting(false);
    }
  };

  const handleDeleteArticle = async (article: NewsArticle): Promise<void> => {
    onFeedback(null);
    try {
      await apiClient.delete(`/administration/news/${encodeURIComponent(article.id)}`);
      if (editingId === article.id) {
        resetForm();
      }
      setConfirmDeleteId(null);
      onFeedback({ type: 'success', text: `Deleted dispatch '${article.title}'.` });
      await Promise.all([loadArticles(), onRefresh()]);
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to delete dispatch.';
      onFeedback({ type: 'error', text: msg });
    }
  };

  const coverImageError = useMemo(
    () => validateNewsCoverImageUrl(newsCoverImageUrl),
    [newsCoverImageUrl]
  );

  const safePreviewCoverUrl =
    !coverImageError && newsCoverImageUrl.trim()
      ? newsCoverImageUrl.trim()
      : '/assets/media/ether-panorama.png';

  const statusCounts = useMemo(() => {
    const counts = { ALL: articles.length, PUBLISHED: 0, DRAFT: 0, ARCHIVED: 0 };
    for (const art of articles) {
      const st = art.status ?? 'PUBLISHED';
      counts[st] += 1;
    }
    return counts;
  }, [articles]);

  return (
    <div style={{ display: 'grid', gap: '28px' }}>
      {/* Create / Edit News CMS Editor */}
      <section className="cp-showcase" aria-label="News CMS Studio">
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            flexWrap: 'wrap',
            gap: '12px',
          }}
        >
          <div>
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Editorial CMS Studio
            </span>
            <h3 style={{ marginTop: '6px' }}>
              {editingId ? 'Edit News Dispatch' : 'Create Weekly News Dispatch'}
            </h3>
          </div>
          {editingId ? (
            <button
              type="button"
              className="cta"
              style={{
                padding: '8px 14px',
                background: 'rgba(7, 12, 21, 0.7)',
                borderColor: 'var(--rule-strong)',
                color: 'var(--frost-200)',
              }}
              onClick={resetForm}
            >
              + New Dispatch
            </button>
          ) : null}
        </div>

        <form onSubmit={handleSaveNews} className="login-form" style={{ marginTop: '14px' }}>
          <div
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(auto-fit, minmax(180px, 1fr))',
              gap: '12px',
            }}
          >
            <div>
              <label htmlFor="cms-news-title">Title</label>
              <input
                id="cms-news-title"
                type="text"
                required
                minLength={5}
                value={newsTitle}
                onChange={(e) => {
                  const next = e.target.value;
                  setNewsTitle(next);
                  if (!slugTouched) {
                    setNewsSlug(slugifyTitle(next));
                  }
                }}
                placeholder="Patch 4.15.6 — Ether Citadel Balance"
              />
            </div>

            <div>
              <label htmlFor="cms-news-slug">URL Slug (auto-unique)</label>
              <input
                id="cms-news-slug"
                type="text"
                required
                minLength={3}
                value={newsSlug}
                onChange={(e) => {
                  setSlugTouched(true);
                  setNewsSlug(e.target.value);
                }}
                placeholder="patch-4-15-6-ether-citadel"
              />
            </div>

            <div>
              <label htmlFor="cms-news-category">Category</label>
              <select
                id="cms-news-category"
                value={newsCategory}
                onChange={(e) => setNewsCategory(e.target.value as NewsCategory)}
              >
                <option value="PATCH_NOTES">Patch Notes</option>
                <option value="EVENT">Event</option>
                <option value="ANNOUNCEMENT">Announcement</option>
                <option value="DEV_BLOG">Dev Blog</option>
              </select>
            </div>

            <div>
              <label htmlFor="cms-news-status">Status</label>
              <select
                id="cms-news-status"
                value={newsStatus}
                onChange={(e) => setNewsStatus(e.target.value as NewsStatus)}
              >
                <option value="PUBLISHED">PUBLISHED</option>
                <option value="DRAFT">DRAFT</option>
                <option value="ARCHIVED">ARCHIVED</option>
              </select>
            </div>
          </div>

          {/* Cover Image Preset Selector + Tags + Toggles */}
          <div
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))',
              gap: '14px',
              alignItems: 'end',
            }}
          >
            <div>
              <label htmlFor="cms-news-cover">Cover Image URL / Media Preset</label>
              <input
                id="cms-news-cover"
                type="text"
                value={newsCoverImageUrl}
                onChange={(e) => setNewsCoverImageUrl(e.target.value)}
                placeholder="/assets/media/ether-panorama.png"
                aria-invalid={Boolean(coverImageError)}
                aria-describedby="cms-news-cover-hint"
                style={
                  coverImageError
                    ? { borderColor: 'rgba(230, 106, 84, 0.85)' }
                    : undefined
                }
              />
              <p
                id="cms-news-cover-hint"
                role={coverImageError ? 'alert' : undefined}
                style={{
                  margin: '6px 0 0',
                  fontSize: '11.5px',
                  lineHeight: 1.45,
                  color: coverImageError ? '#f28b78' : 'var(--frost-400)',
                }}
              >
                {coverImageError ??
                  'Use a local /assets/media/... image path (.webp, .png, .jpg, .jpeg, .avif) or an approved https:// image URL.'}
              </p>
            </div>

            <div>
              <label htmlFor="cms-news-tags">Tags (comma-separated)</label>
              <input
                id="cms-news-tags"
                type="text"
                value={newsTagsInput}
                onChange={(e) => setNewsTagsInput(e.target.value)}
                placeholder="chip-war, patch-4.15, cora"
              />
            </div>

            <div
              style={{
                display: 'flex',
                gap: '16px',
                alignItems: 'center',
                paddingBottom: '12px',
              }}
            >
              <label
                style={{
                  display: 'inline-flex',
                  alignItems: 'center',
                  gap: '8px',
                  margin: 0,
                  cursor: 'pointer',
                }}
              >
                <input
                  type="checkbox"
                  checked={newsPinned}
                  onChange={(e) => setNewsPinned(e.target.checked)}
                  style={{ width: 'auto', margin: 0 }}
                />
                Pinned
              </label>
              <label
                style={{
                  display: 'inline-flex',
                  alignItems: 'center',
                  gap: '8px',
                  margin: 0,
                  cursor: 'pointer',
                }}
              >
                <input
                  type="checkbox"
                  checked={newsFeatured}
                  onChange={(e) => setNewsFeatured(e.target.checked)}
                  style={{ width: 'auto', margin: 0 }}
                />
                Featured
              </label>
            </div>
          </div>

          <div
            style={{
              marginTop: '12px',
              display: 'flex',
              flexWrap: 'wrap',
              gap: '8px',
              alignItems: 'center',
            }}
          >
            <span className="eyebrow" style={{ marginRight: '4px' }}>
              Presets:
            </span>
            {COVER_IMAGE_PRESETS.map((preset) => (
              <button
                key={preset.url}
                type="button"
                className={`cp-badge${newsCoverImageUrl === preset.url ? ' is-gold' : ''}`}
                style={{ cursor: 'pointer', background: 'rgba(4, 7, 13, 0.6)' }}
                onClick={() => setNewsCoverImageUrl(preset.url)}
              >
                {preset.label}
              </button>
            ))}
          </div>

          <label htmlFor="cms-news-summary">Summary</label>
          <input
            id="cms-news-summary"
            type="text"
            required
            minLength={10}
            value={newsSummary}
            onChange={(e) => setNewsSummary(e.target.value)}
            placeholder="Concise dispatch summary shown in the /news grid and hero card..."
          />

          {/* Write / Live Preview Tabs */}
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'center',
              marginTop: '18px',
              marginBottom: '8px',
            }}
          >
            <label htmlFor="cms-news-markdown" style={{ margin: 0 }}>
              Content (Markdown)
            </label>
            <div style={{ display: 'flex', gap: '8px' }}>
              <button
                type="button"
                className={`cp-badge${editorTab === 'write' ? ' is-gold' : ''}`}
                style={{ cursor: 'pointer', background: 'rgba(4, 7, 13, 0.65)' }}
                onClick={() => setEditorTab('write')}
              >
                Write
              </button>
              <button
                type="button"
                className={`cp-badge${editorTab === 'preview' ? ' is-gold' : ''}`}
                style={{ cursor: 'pointer', background: 'rgba(4, 7, 13, 0.65)' }}
                onClick={() => setEditorTab('preview')}
              >
                Live Markdown Preview
              </button>
            </div>
          </div>

          {editorTab === 'write' ? (
            <textarea
              id="cms-news-markdown"
              required
              minLength={20}
              rows={8}
              value={newsMarkdown}
              onChange={(e) => setNewsMarkdown(e.target.value)}
              placeholder={'## Overview\n\nWrite dispatch details using Markdown headings and bullet lists...\n\n- Improved 60 FPS Ether animations\n- Updated Crag Mine Pit Boss cadence'}
            />
          ) : (
            <div
              style={{
                padding: '20px 24px',
                border: '1px solid var(--rule-strong)',
                background: 'rgba(4, 7, 13, 0.72)',
                minHeight: '210px',
              }}
            >
              {safePreviewCoverUrl ? (
                <img
                  src={safePreviewCoverUrl}
                  alt={newsTitle || 'Cover preview'}
                  width={1254}
                  height={884}
                  decoding="async"
                  onError={(e) => {
                    const img = e.currentTarget;
                    if (!img.dataset.fallbackApplied) {
                      img.dataset.fallbackApplied = '1';
                      img.src = '/assets/media/ether-panorama.png';
                    }
                  }}
                  style={{
                    width: '100%',
                    height: '220px',
                    objectFit: 'cover',
                    display: 'block',
                    marginBottom: '16px',
                    border: '1px solid var(--rule)',
                  }}
                />
              ) : null}
              <h3 style={{ margin: '0 0 8px' }}>{newsTitle || 'Untitled Dispatch'}</h3>
              {newsSummary ? (
                <p style={{ color: 'var(--frost-400)', font: '400 17px/1.5 var(--lore)', marginBottom: '16px' }}>
                  {newsSummary}
                </p>
              ) : null}
              {renderMarkdownPreview(newsMarkdown)}
            </div>
          )}

          <div style={{ display: 'flex', gap: '12px', flexWrap: 'wrap', marginTop: '18px' }}>
            <button
              type="submit"
              className="cta"
              disabled={submitting || Boolean(coverImageError)}
              style={{ width: 'auto', marginTop: 0 }}
            >
              {submitting
                ? 'Saving Dispatch…'
                : editingId
                  ? 'Save Changes'
                  : newsStatus === 'PUBLISHED'
                    ? 'Publish Live to /news'
                    : `Save as ${newsStatus}`}
            </button>
            {editingId ? (
              <button
                type="button"
                className="cta"
                style={{
                  width: 'auto',
                  marginTop: 0,
                  background: 'rgba(7, 12, 21, 0.7)',
                  borderColor: 'var(--rule-strong)',
                  color: 'var(--frost-200)',
                }}
                onClick={resetForm}
              >
                Cancel Edit
              </button>
            ) : null}
          </div>
        </form>
      </section>

      {/* Managed Dispatches Table */}
      <section className="cp-showcase" aria-label="Managed News Dispatches">
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            flexWrap: 'wrap',
            gap: '14px',
            marginBottom: '16px',
          }}
        >
          <div>
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Dispatch Archive
            </span>
            <h3 style={{ marginTop: '6px' }}>All Articles ({articles.length})</h3>
          </div>

          <input
            type="search"
            aria-label="Search CMS articles"
            placeholder="Search title, slug, tag..."
            value={searchTerm}
            onChange={(e) => setSearchTerm(e.target.value)}
            style={{
              width: '260px',
              maxWidth: '100%',
              padding: '10px 14px',
              background: 'rgba(4, 7, 13, 0.78)',
              border: '1px solid var(--rule-strong)',
              color: 'var(--frost-100)',
              font: '400 13.5px var(--tech)',
            }}
          />
        </div>

        <div className="page-filters" style={{ marginBottom: '18px' }}>
          {(['ALL', 'PUBLISHED', 'DRAFT', 'ARCHIVED'] as const).map((st) => (
            <button
              key={st}
              type="button"
              aria-pressed={statusFilter === st}
              onClick={() => setStatusFilter(st)}
            >
              {st} {statusFilter === 'ALL' ? `(${statusCounts[st]})` : ''}
            </button>
          ))}
        </div>

        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Dispatch</th>
                <th>Category</th>
                <th>Status</th>
                <th>Flags</th>
                <th>Views</th>
                <th>Actions</th>
              </tr>
            </thead>
            <tbody>
              {loadingList ? (
                <tr>
                  <td colSpan={6} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    Loading dispatches...
                  </td>
                </tr>
              ) : articles.length === 0 ? (
                <tr>
                  <td colSpan={6} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No articles match the current filter.
                  </td>
                </tr>
              ) : (
                articles.map((art) => {
                  const st = art.status ?? 'PUBLISHED';
                  return (
                    <tr key={art.id}>
                      <td>
                        <strong style={{ display: 'block', color: 'var(--frost-100)' }}>
                          {art.title}
                        </strong>
                        <span style={{ fontSize: '12px', color: 'var(--frost-400)' }}>
                          /{art.slug} · {new Date(art.publishedAt).toLocaleDateString()}
                        </span>
                      </td>
                      <td>{art.category.replace('_', ' ')}</td>
                      <td>
                        <span className={`cp-badge${st === 'PUBLISHED' ? ' is-gold' : ''}`}>
                          {st}
                        </span>
                      </td>
                      <td>
                        <div style={{ display: 'flex', gap: '6px', flexWrap: 'wrap' }}>
                          {art.pinned ? <span className="news-pin-badge">Pinned</span> : null}
                          {art.featured ? <span className="cp-badge">Featured</span> : null}
                          {!art.pinned && !art.featured ? (
                            <span style={{ color: 'var(--frost-400)' }}>—</span>
                          ) : null}
                        </div>
                      </td>
                      <td>{(art.viewCount ?? 0).toLocaleString()}</td>
                      <td>
                        <div style={{ display: 'flex', gap: '8px', flexWrap: 'wrap' }}>
                          <button
                            type="button"
                            className="cp-badge is-gold"
                            style={{ cursor: 'pointer' }}
                            onClick={() => beginEdit(art)}
                          >
                            Edit
                          </button>
                          {confirmDeleteId === art.id ? (
                            <>
                              <button
                                type="button"
                                className="cp-badge"
                                style={{
                                  cursor: 'pointer',
                                  borderColor: 'rgba(230, 106, 84, 0.7)',
                                  color: '#f28b78',
                                  background: 'rgba(230, 106, 84, 0.12)',
                                }}
                                onClick={() => void handleDeleteArticle(art)}
                              >
                                Confirm Delete
                              </button>
                              <button
                                type="button"
                                className="cp-badge"
                                style={{ cursor: 'pointer' }}
                                onClick={() => setConfirmDeleteId(null)}
                              >
                                Cancel
                              </button>
                            </>
                          ) : (
                            <button
                              type="button"
                              className="cp-badge"
                              style={{ cursor: 'pointer', color: '#e68c7c' }}
                              onClick={() => setConfirmDeleteId(art.id)}
                            >
                              Delete
                            </button>
                          )}
                        </div>
                      </td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
}
