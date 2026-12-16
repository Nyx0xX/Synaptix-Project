import React, { useEffect, useMemo, useRef, useState } from 'react';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';

type MediaCategory = 'All' | 'Community' | 'Events & Chip War' | 'Videos';

interface MediaEntry {
  title: string;
  subject: string;
  category: Exclude<MediaCategory, 'All' | 'Videos'>;
  src: string;
  width: number;
  height: number;
}

interface VideoEntry {
  title: string;
  subtitle: string;
  duration: string;
  thumbnail: string;
  width: number;
  height: number;
  url: string;
}

const DEFAULT_MEDIA_FALLBACK = '/assets/media/ether-panorama.png';

const MEDIA_ENTRIES: readonly MediaEntry[] = [
  {
    title: 'Crag Mine Tri-Faction Siege & Control Terminal Clash',
    subject: 'Events & Chip War · 22:00 UTC',
    category: 'Events & Chip War',
    src: '/assets/media/TRANSPORT01.png',
    width: 1024,
    height: 1024,
  },
  {
    title: 'Three Brothers Pit Boss Raid Assembly',
    subject: 'Community Raid · Elan Plateau',
    category: 'Community',
    src: '/assets/media/elan.png',
    width: 1024,
    height: 1024,
  },
  {
    title: 'Bellato Union Guild Rally at Solus Hangar',
    subject: 'Community Gathering · NeutralB',
    category: 'Community',
    src: '/assets/media/NEUTRALB.png',
    width: 1024,
    height: 1024,
  },
  {
    title: 'Holy Alliance Cora Covenant Convocation',
    subject: 'Community Gathering · NeutralC',
    category: 'Community',
    src: '/assets/media/NEUTRALC.png',
    width: 1024,
    height: 1024,
  },
  {
    title: 'Accretia Empire Siege Formation Parade',
    subject: 'Events & Chip War · NeutralA',
    category: 'Events & Chip War',
    src: '/assets/media/NEUTRALA.png',
    width: 1024,
    height: 1024,
  },
  {
    title: 'Ether of Heaven Guild Territory Skirmish',
    subject: 'Events & Chip War · Platform01',
    category: 'Events & Chip War',
    src: '/assets/media/ether-panorama.png',
    width: 1254,
    height: 884,
  },
];

const FEATURED_VIDEOS: readonly VideoEntry[] = [
  {
    title: 'Crag Mine Chip War — Tri-Faction Highlights',
    subtitle: 'Full-scale guild clash over the Control Terminal & Holystone Keeper.',
    duration: '04:18',
    thumbnail: '/assets/media/TRANSPORT01.png',
    width: 1024,
    height: 1024,
    url: 'https://www.youtube.com/@SynaptixLab.0xX',
  },
  {
    title: '64-Bit Synaptix Engine & High-FPS Battlefield Showcase',
    subtitle: 'Native Direct3D 11 64-bit client rebuild running mass PvP smoothly.',
    duration: '03:05',
    thumbnail: '/assets/media/ether-stratosphere.png',
    width: 1254,
    height: 884,
    url: 'https://www.youtube.com/@SynaptixLab.0xX',
  },
  {
    title: 'Elan Plateau Pit Boss Hunt & Community Event',
    subtitle: 'Dagan, Dagon & Dagnu sequential spawn raid with server guilds.',
    duration: '05:42',
    thumbnail: '/assets/media/elan.png',
    width: 1024,
    height: 1024,
    url: 'https://www.youtube.com/@SynaptixLab.0xX',
  },
];

export function MediaGalleryPage(): React.ReactElement {
  const [category, setCategory] = useState<MediaCategory>('All');
  const [lightboxIndex, setLightboxIndex] = useState<number | null>(null);
  const dialogRef = useRef<HTMLDialogElement | null>(null);

  const entries = useMemo(() => {
    if (category === 'Videos') return [];
    return category === 'All'
      ? MEDIA_ENTRIES
      : MEDIA_ENTRIES.filter((item) => item.category === category);
  }, [category]);

  const showVideos = category === 'All' || category === 'Videos';

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (lightboxIndex !== null && !dialog.open) {
      dialog.showModal();
    } else if (lightboxIndex === null && dialog.open) {
      dialog.close();
    }
  }, [lightboxIndex]);

  useEffect(() => {
    if (lightboxIndex === null || entries.length === 0) return;
    const onKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'ArrowLeft') {
        event.preventDefault();
        setLightboxIndex((prev) =>
          prev === null ? null : (prev - 1 + entries.length) % entries.length
        );
      } else if (event.key === 'ArrowRight') {
        event.preventDefault();
        setLightboxIndex((prev) => (prev === null ? null : (prev + 1) % entries.length));
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [lightboxIndex, entries.length]);

  const activeEntry = lightboxIndex !== null ? entries[lightboxIndex] ?? null : null;

  return (
    <main id="contentPage" className="gallery-page pointer" tabIndex={-1} aria-label="Media">
      <div className="page-topline">
        <span className="eyebrow">Community Moments · Live Events &amp; Official Videos</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Community Media &amp; Events</h2>
        <p>
          Player gatherings across Novus, Crag Mine Chip War sieges, GM event highlights, and
          official gameplay videos from the Synaptix Lab channel.
        </p>
      </div>

      <div className="gallery-lead">
        <div>
          <span className="eyebrow">Live Realm Chronicles</span>
          <h3>Captured by the Novus Community.</h3>
          <p>
            Share your guild raids, Chip War victories, and tournament clips in Discord to be
            featured here.
          </p>
        </div>
        <a
          className="gallery-channel"
          href="https://www.youtube.com/@SynaptixLab.0xX"
          target="_blank"
          rel="noopener noreferrer"
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" aria-hidden="true">
            <rect x="2" y="5" width="20" height="14" rx="4" />
            <path d="m10 9 6 3-6 3Z" fill="currentColor" stroke="none" />
          </svg>
          <span>
            Synaptix Lab
            <small>Watch on YouTube ↗</small>
          </span>
        </a>
      </div>

      <div className="gallery-toolbar">
        <div className="page-filters" aria-label="Media categories">
          {(['All', 'Community', 'Events & Chip War', 'Videos'] as const).map((cat) => (
            <button
              key={cat}
              type="button"
              aria-pressed={category === cat}
              onClick={() => {
                setCategory(cat);
                setLightboxIndex(null);
              }}
            >
              {cat}
            </button>
          ))}
        </div>
        <span role="status" aria-live="polite">
          {category === 'Videos'
            ? `${FEATURED_VIDEOS.length} videos`
            : `${entries.length} ${entries.length === 1 ? 'capture' : 'captures'}`}
        </span>
      </div>

      {showVideos ? (
        <section style={{ marginBottom: entries.length > 0 ? '42px' : 0 }} aria-label="Featured Videos">
          <div className="package-heading" style={{ marginTop: 0 }}>
            <h4>Featured Event &amp; Gameplay Videos</h4>
            <span>@SynaptixLab.0xX</span>
          </div>
          <div
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(auto-fit, minmax(260px, 1fr))',
              gap: '22px',
            }}
          >
            {FEATURED_VIDEOS.map((vid) => (
              <a
                key={vid.title}
                href={vid.url}
                target="_blank"
                rel="noopener noreferrer"
                className="cp-showcase"
                style={{
                  padding: 0,
                  textDecoration: 'none',
                  color: 'inherit',
                  display: 'grid',
                  overflow: 'hidden',
                }}
              >
                <div style={{ position: 'relative', aspectRatio: '16/9', overflow: 'hidden' }}>
                  <img
                    src={vid.thumbnail}
                    alt={vid.title}
                    width={vid.width}
                    height={vid.height}
                    loading="lazy"
                    decoding="async"
                    onError={(e) => {
                      const img = e.currentTarget;
                      if (!img.dataset.fallbackApplied) {
                        img.dataset.fallbackApplied = '1';
                        img.src = DEFAULT_MEDIA_FALLBACK;
                      }
                    }}
                    style={{ width: '100%', height: '100%', objectFit: 'cover', display: 'block' }}
                  />
                  <span
                    style={{
                      position: 'absolute',
                      inset: 0,
                      display: 'grid',
                      placeItems: 'center',
                      background: 'rgba(4, 7, 13, 0.32)',
                    }}
                    aria-hidden="true"
                  >
                    <span
                      style={{
                        width: '46px',
                        height: '46px',
                        borderRadius: '50%',
                        border: '1px solid rgba(216, 176, 101, 0.78)',
                        background: 'rgba(4, 7, 13, 0.78)',
                        color: 'var(--cora-gold)',
                        display: 'grid',
                        placeItems: 'center',
                        fontSize: '15px',
                      }}
                    >
                      ▶
                    </span>
                  </span>
                  <span
                    className="cp-badge is-gold"
                    style={{
                      position: 'absolute',
                      right: '10px',
                      bottom: '10px',
                      background: 'rgba(4, 7, 13, 0.86)',
                    }}
                  >
                    {vid.duration}
                  </span>
                </div>
                <div style={{ padding: '16px 18px' }}>
                  <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                    YouTube Showcase ↗
                  </span>
                  <h3 style={{ fontSize: '18px', margin: '6px 0 6px' }}>{vid.title}</h3>
                  <p className="cp-showcase-lead" style={{ fontSize: '13.5px' }}>
                    {vid.subtitle}
                  </p>
                </div>
              </a>
            ))}
          </div>
        </section>
      ) : null}

      {entries.length > 0 ? (
        <div className="collection-grid">
          {entries.map((entry, idx) => (
            <figure
              key={entry.title}
              className={`collection-item${idx === 0 ? ' collection-world' : ''}`}
            >
              <button
                type="button"
                aria-label={`View ${entry.title}`}
                onClick={() => setLightboxIndex(idx)}
              >
                <img
                  src={entry.src}
                  alt={`${entry.title} — ${entry.subject}`}
                  width={entry.width}
                  height={entry.height}
                  loading={idx === 0 ? 'eager' : 'lazy'}
                  fetchPriority={idx === 0 ? 'high' : undefined}
                  decoding="async"
                  onError={(e) => {
                    const img = e.currentTarget;
                    if (!img.dataset.fallbackApplied) {
                      img.dataset.fallbackApplied = '1';
                      img.src = DEFAULT_MEDIA_FALLBACK;
                    }
                  }}
                />
                <span className="collection-open" aria-hidden="true">
                  ↗
                </span>
              </button>
              <figcaption>
                <div>
                  <span className="eyebrow">{entry.subject}</span>
                  <h3>{entry.title}</h3>
                </div>
                <span className="collection-number">{String(idx + 1).padStart(2, '0')}</span>
              </figcaption>
            </figure>
          ))}
        </div>
      ) : null}

      <div className="gallery-foot">
        <p>Share your guild’s finest moments in Novus.</p>
        <a
          href="https://discord.com/invite/gQM3JyNbcU"
          target="_blank"
          rel="noopener noreferrer"
          className="editorial-link"
        >
          Submit Your Capture or Video on Discord ↗
        </a>
        <span>Featured screenshots and event clips are curated weekly by Synaptix Lab.</span>
      </div>

      {/* Lightbox Dialog */}
      <dialog
        ref={dialogRef}
        id="sitePanel"
        className="media-lightbox"
        aria-labelledby="lightboxTitle"
        onCancel={(e) => {
          e.preventDefault();
          setLightboxIndex(null);
        }}
        onClick={(e) => {
          if (e.target === dialogRef.current) {
            setLightboxIndex(null);
          }
        }}
      >
        <button
          type="button"
          className="panel-close"
          aria-label="Close panel"
          onClick={() => setLightboxIndex(null)}
        >
          ×
        </button>
        <p className="eyebrow">Reforged Faith Online</p>
        <h2 id="lightboxTitle">{activeEntry?.title ?? ''}</h2>
        {activeEntry ? (
          <div id="sitePanelBody">
            <div className="lightbox-frame">
              <img
                src={activeEntry.src}
                alt={`${activeEntry.title} — ${activeEntry.subject}`}
                width={activeEntry.width}
                height={activeEntry.height}
                decoding="async"
                onError={(e) => {
                  const img = e.currentTarget;
                  if (!img.dataset.fallbackApplied) {
                    img.dataset.fallbackApplied = '1';
                    img.src = DEFAULT_MEDIA_FALLBACK;
                  }
                }}
              />
              <button
                type="button"
                className="lightbox-arrow lightbox-prev"
                aria-label="Previous capture"
                disabled={entries.length < 2}
                onClick={() =>
                  setLightboxIndex((prev) =>
                    prev === null ? 0 : (prev - 1 + entries.length) % entries.length
                  )
                }
              >
                ‹
              </button>
              <button
                type="button"
                className="lightbox-arrow lightbox-next"
                aria-label="Next capture"
                disabled={entries.length < 2}
                onClick={() =>
                  setLightboxIndex((prev) =>
                    prev === null ? 0 : (prev + 1) % entries.length
                  )
                }
              >
                ›
              </button>
            </div>
            <div className="lightbox-caption">
              <span>{activeEntry.subject}</span>
              <span>
                {(lightboxIndex ?? 0) + 1} / {entries.length}
              </span>
            </div>
            <p className="lightbox-help">Use ← and → to explore. Escape to close.</p>
          </div>
        ) : null}
      </dialog>
    </main>
  );
}
