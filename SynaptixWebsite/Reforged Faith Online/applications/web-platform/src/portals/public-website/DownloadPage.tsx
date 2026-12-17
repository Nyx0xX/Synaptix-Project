/// <reference types="vite/client" />
import React, { useCallback, useEffect, useRef, useState } from 'react';
import type { PublicServerStatus } from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useAuth } from '../../contexts/AuthContext.js';

type DownloadPackageId = 'launcher' | 'full-primary' | 'full-mirror' | 'patch';
type CopyTargetId = DownloadPackageId | 'powershell';

interface DownloadPackageMeta {
  id: DownloadPackageId;
  name: string;
  region: string;
  version: string;
  size: string;
  badge: string;
  fileName: string;
  url: string | null;
  sha256: string | null;
}

function normalizeConfiguredDownloadUrl(raw: unknown): string | null {
  if (typeof raw !== 'string') return null;
  const trimmed = raw.trim();
  if (!trimmed || trimmed.startsWith('#') || trimmed.startsWith('//') || trimmed.includes('..')) {
    return null;
  }
  if (trimmed.startsWith('/downloads/')) {
    return trimmed;
  }
  try {
    const parsed = new URL(trimmed);
    if (parsed.protocol === 'https:') {
      return parsed.toString();
    }
  } catch {
    return null;
  }
  return null;
}

function normalizeConfiguredSha256(raw: unknown): string | null {
  if (typeof raw !== 'string') return null;
  const trimmed = raw.trim().toLowerCase();
  return /^[0-9a-f]{64}$/.test(trimmed) ? trimmed : null;
}

function formatShortHash(hash: string | null): string {
  if (!hash) return 'Pending release manifest';
  return `${hash.slice(0, 8)}...${hash.slice(-8)}`;
}

const CLIENT_VERSION =
  typeof import.meta.env.VITE_CLIENT_VERSION === 'string' &&
  import.meta.env.VITE_CLIENT_VERSION.trim().length > 0
    ? import.meta.env.VITE_CLIENT_VERSION.trim()
    : 'v4.15.2026.1';

const DISCORD_FALLBACK_URL = normalizeConfiguredDownloadUrl(
  import.meta.env.VITE_DISCORD_INVITE_URL
);

const LAUNCHER_URL = normalizeConfiguredDownloadUrl(import.meta.env.VITE_DOWNLOAD_LAUNCHER_URL);
const FULL_PRIMARY_URL = normalizeConfiguredDownloadUrl(
  import.meta.env.VITE_DOWNLOAD_FULL_PRIMARY_URL
);
const FULL_MIRROR_URL = normalizeConfiguredDownloadUrl(
  import.meta.env.VITE_DOWNLOAD_FULL_MIRROR_URL
);
const PATCH_URL = normalizeConfiguredDownloadUrl(import.meta.env.VITE_DOWNLOAD_PATCH_URL);

const LAUNCHER_SHA256 = normalizeConfiguredSha256(import.meta.env.VITE_DOWNLOAD_LAUNCHER_SHA256);
const FULL_PRIMARY_SHA256 = normalizeConfiguredSha256(
  import.meta.env.VITE_DOWNLOAD_FULL_PRIMARY_SHA256
);
const FULL_MIRROR_SHA256 =
  normalizeConfiguredSha256(import.meta.env.VITE_DOWNLOAD_FULL_MIRROR_SHA256) ??
  FULL_PRIMARY_SHA256;
const PATCH_SHA256 = normalizeConfiguredSha256(import.meta.env.VITE_DOWNLOAD_PATCH_SHA256);

const ARCHIVE_FILENAME = `RFO_EoH_Client_${CLIENT_VERSION}.7z`;
const LAUNCHER_FILENAME = `Synaptix_Launcher_Setup_${CLIENT_VERSION}.exe`;
const PATCH_FILENAME = `RFO_EoH_ManualPatch_${CLIENT_VERSION}.7z`;

const DOWNLOAD_PACKAGES: readonly DownloadPackageMeta[] = [
  {
    id: 'launcher',
    name: 'Synaptix Auto-Patch Launcher',
    region: 'Incremental Delta Updater',
    version: CLIENT_VERSION,
    size: '184 MB',
    badge: 'Recommended · Launcher',
    fileName: LAUNCHER_FILENAME,
    url: LAUNCHER_URL,
    sha256: LAUNCHER_SHA256,
  },
  {
    id: 'full-primary',
    name: 'Primary Novus CDN (Global)',
    region: 'Anycast Edge',
    version: CLIENT_VERSION,
    size: '4.28 GB',
    badge: 'Primary · Full Client',
    fileName: ARCHIVE_FILENAME,
    url: FULL_PRIMARY_URL,
    sha256: FULL_PRIMARY_SHA256,
  },
  {
    id: 'full-mirror',
    name: 'Regional Mirror (SEA / EU)',
    region: 'Redundant CDN Mirror',
    version: CLIENT_VERSION,
    size: '4.28 GB',
    badge: 'Secondary Mirror · Full Client',
    fileName: ARCHIVE_FILENAME,
    url: FULL_MIRROR_URL,
    sha256: FULL_MIRROR_SHA256,
  },
  {
    id: 'patch',
    name: 'Manual DataTable Patch Archive',
    region: 'Offline Incremental Archive',
    version: CLIENT_VERSION,
    size: '312 MB',
    badge: 'Manual Patch Only',
    fileName: PATCH_FILENAME,
    url: PATCH_URL,
    sha256: PATCH_SHA256,
  },
];

const SYSTEM_SPECS = [
  {
    component: 'Operating System',
    minimum: 'Windows 10 64-bit (1909+)',
    recommended: 'Windows 11 64-bit (23H2+)',
  },
  {
    component: 'Processor (CPU)',
    minimum: 'Intel Core i3-8100 / Ryzen 3 2200G',
    recommended: 'Intel Core i5-12400 / Ryzen 5 5600X+',
  },
  {
    component: 'Memory (RAM)',
    minimum: '8 GB Dual-Channel RAM',
    recommended: '16 GB DDR4 / DDR5 RAM',
  },
  {
    component: 'Graphics (GPU)',
    minimum: 'DirectX 9.0c / 11 · 2 GB VRAM',
    recommended: 'GeForce GTX 1660 / Radeon RX 5600 XT+',
  },
  {
    component: 'Storage Drive',
    minimum: '12 GB Free SSD Space',
    recommended: '16 GB NVMe M.2 SSD (Fast Zone Load)',
  },
  {
    component: 'Network Latency',
    minimum: 'Broadband < 180 ms RTT',
    recommended: 'Low-Jitter Fiber < 60 ms (Chip War Ready)',
  },
];

export function DownloadPage(): React.ReactElement {
  const { isAuthenticated, session, openAuthModal } = useAuth();
  const cachedStatus = getCachedQuery<PublicServerStatus>('/public/server-status');
  const [serverStatus, setServerStatus] = useState<PublicServerStatus | null>(
    cachedStatus?.data ?? null
  );
  const [copiedKey, setCopiedKey] = useState<CopyTargetId | null>(null);
  const copyTimerRef = useRef<number | null>(null);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<PublicServerStatus>('/public/server-status', { signal: controller.signal })
      .then((data) => {
        if (mounted && data) {
          setServerStatus(data);
          setCachedQuery('/public/server-status', data);
        }
      })
      .catch(() => {});
    return () => {
      mounted = false;
      controller.abort();
      if (copyTimerRef.current !== null) {
        window.clearTimeout(copyTimerRef.current);
        copyTimerRef.current = null;
      }
    };
  }, []);

  const copyToClipboard = useCallback((key: CopyTargetId, value: string): void => {
    const finishCopy = (): void => {
      setCopiedKey(key);
      if (copyTimerRef.current !== null) {
        window.clearTimeout(copyTimerRef.current);
      }
      copyTimerRef.current = window.setTimeout(() => {
        copyTimerRef.current = null;
        setCopiedKey((prev) => (prev === key ? null : prev));
      }, 2400);
    };

    if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
      void navigator.clipboard
        .writeText(value)
        .then(finishCopy)
        .catch(() => {
          finishCopy();
        });
      return;
    }

    if (typeof document !== 'undefined') {
      try {
        const textarea = document.createElement('textarea');
        textarea.value = value;
        textarea.setAttribute('readonly', '');
        textarea.style.position = 'fixed';
        textarea.style.opacity = '0';
        document.body.appendChild(textarea);
        textarea.select();
        document.execCommand('copy');
        document.body.removeChild(textarea);
      } catch {
        // Ignore clipboard fallback errors in restricted environments
      }
    }
    finishCopy();
  }, []);

  const configuredMirrorCount = DOWNLOAD_PACKAGES.filter((pkg) => pkg.url !== null).length;
  const powershellVerifyCommand = `Get-FileHash .\\${ARCHIVE_FILENAME} -Algorithm SHA256`;

  return (
    <main id="contentPage" className="pointer" tabIndex={-1} aria-label="Download Client">
      <div className="page-topline">
        <span className="eyebrow">64-Bit Client Deployment &amp; Quickstart Hub</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Return to Novus</h2>
        <p>
          Verified Age of Patron 4.15 64-bit client archives, Synaptix Launcher auto-patcher, and
          cryptographic SHA-256 checksums.
        </p>
      </div>

      {/* Live Realm Status Bar */}
      <div className="store-account">
        <span>
          <i />
          {serverStatus?.online !== false ? 'Realm Online' : 'Maintenance Window'}{' '}
          <span className="account-separator">/</span>{' '}
          {serverStatus?.realmName ?? 'Novus — Ether of Heaven'} ·{' '}
          {serverStatus
            ? `${serverStatus.populationCount.toLocaleString()} / ${serverStatus.maxPopulation.toLocaleString()} Active`
            : '64-Bit Gateway Ready'}
        </span>
        {isAuthenticated ? (
          <button type="button" onClick={() => navigateTo(ROUTES.account)}>
            Signed in as {session?.username} · Open Game CP <span>→</span>
          </button>
        ) : (
          <button type="button" onClick={() => openAuthModal('register')}>
            Register Game Account <span>→</span>
          </button>
        )}
      </div>

      {/* 3-Step Quickstart Onboarding */}
      <div
        className="cp-metrics"
        style={{ marginTop: 0, marginBottom: '28px', paddingTop: 0, borderTop: 0 }}
      >
        <div className="cp-metric">
          <span className="cp-metric-label" style={{ color: 'var(--cora-gold)' }}>
            01. Register 3-12 Alphanumeric ID
          </span>
          <strong className="cp-metric-value" style={{ fontSize: '18px' }}>
            Unified Synaptix SSO
          </strong>
          <span className="cp-metric-sub">
            Create one 3–12 ASCII alphanumeric login ID used directly in both Web Game CP and the
            RF Online client.
          </span>
          {!isAuthenticated ? (
            <button
              type="button"
              className="cp-badge is-gold"
              style={{ marginTop: '12px', cursor: 'pointer' }}
              onClick={() => openAuthModal('register')}
            >
              Create Account ↗
            </button>
          ) : (
            <span className="cp-badge is-gold" style={{ marginTop: '12px' }}>
              ✓ Account Ready ({session?.username})
            </span>
          )}
        </div>

        <div className="cp-metric">
          <span className="cp-metric-label" style={{ color: 'var(--cora-gold)' }}>
            02. Download &amp; Verify SHA-256
          </span>
          <strong className="cp-metric-value" style={{ fontSize: '18px' }}>
            Clean SSD Extraction
          </strong>
          <span className="cp-metric-sub">
            Extract <code>{ARCHIVE_FILENAME}</code> to <code>C:\Games\ReforgedFaith</code> and
            verify its SHA-256 hash below.
          </span>
        </div>

        <div className="cp-metric">
          <span className="cp-metric-label" style={{ color: 'var(--cora-gold)' }}>
            03. Launch via Synaptix Launcher
          </span>
          <strong className="cp-metric-value" style={{ fontSize: '18px' }}>
            Enter Planet Novus
          </strong>
          <span className="cp-metric-sub">
            Run <code>SynaptixLauncher.exe</code> as Administrator to sync DataTable patches and
            enter Ether of Heaven.
          </span>
        </div>
      </div>

      <div className="store-layout">
        <section className="store-catalog">
          <div className="package-heading" style={{ marginTop: 0 }}>
            <h4>Official Client &amp; Launcher Mirrors</h4>
            <span>
              Build {CLIENT_VERSION} ·{' '}
              {configuredMirrorCount > 0
                ? `${configuredMirrorCount} Active Mirror${configuredMirrorCount === 1 ? '' : 's'}`
                : 'Pre-Launch Mirror Staging'}
            </span>
          </div>

          <div
            className="package-options premium-options"
            style={{ gridTemplateColumns: 'repeat(2, minmax(0, 1fr))' }}
          >
            {DOWNLOAD_PACKAGES.map((pkg) => {
              const isExternal = Boolean(pkg.url && pkg.url.startsWith('https://'));
              const fallbackHref =
                pkg.id !== 'launcher' && LAUNCHER_URL
                  ? LAUNCHER_URL
                  : DISCORD_FALLBACK_URL;
              const fallbackLabel =
                pkg.id !== 'launcher' && LAUNCHER_URL
                  ? 'Use Synaptix Launcher Instead ↗'
                  : DISCORD_FALLBACK_URL
                    ? 'Get Release Alerts on Discord ↗'
                    : null;

              return (
                <div
                  key={pkg.id}
                  style={{
                    padding: '20px',
                    border: '1px solid var(--rule)',
                    background: '#ffffff03',
                    display: 'flex',
                    flexDirection: 'column',
                    justifyContent: 'space-between',
                    gap: '14px',
                  }}
                >
                  <div>
                    <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                      {pkg.badge}
                    </span>
                    <h3
                      style={{
                        fontFamily: 'var(--display)',
                        fontSize: '18px',
                        margin: '8px 0 6px',
                      }}
                    >
                      {pkg.name}
                    </h3>
                    <p style={{ fontSize: '11px', color: 'var(--frost-400)', margin: 0 }}>
                      {pkg.region} · {pkg.version} · {pkg.size}
                    </p>
                    <p
                      style={{
                        fontSize: '10.5px',
                        color: 'var(--frost-400)',
                        margin: '8px 0 0',
                        fontFamily: 'var(--tech)',
                      }}
                    >
                      SHA-256: <code style={{ color: 'var(--frost-200)' }}>{formatShortHash(pkg.sha256)}</code>
                    </p>
                  </div>

                  <div style={{ display: 'grid', gap: '8px' }}>
                    {pkg.url ? (
                      <a
                        href={pkg.url}
                        target={isExternal ? '_blank' : undefined}
                        rel={isExternal ? 'noopener noreferrer' : undefined}
                        download={!isExternal ? pkg.fileName : undefined}
                        className="cta"
                        style={{ justifyContent: 'center', textDecoration: 'none' }}
                      >
                        Download Package
                      </a>
                    ) : (
                      <>
                        <button
                          type="button"
                          className="cta"
                          disabled
                          aria-disabled="true"
                          style={{
                            justifyContent: 'center',
                            opacity: 0.58,
                            cursor: 'not-allowed',
                            borderColor: 'var(--rule-strong)',
                            color: 'var(--frost-400)',
                          }}
                        >
                          Mirror publishing at launch
                        </button>
                        {fallbackHref && fallbackLabel ? (
                          <a
                            href={fallbackHref}
                            target={fallbackHref.startsWith('https://') ? '_blank' : undefined}
                            rel={
                              fallbackHref.startsWith('https://')
                                ? 'noopener noreferrer'
                                : undefined
                            }
                            style={{
                              fontSize: '11px',
                              textAlign: 'center',
                              color: 'var(--cora-gold)',
                              textDecoration: 'underline',
                              textUnderlineOffset: '3px',
                            }}
                          >
                            {fallbackLabel}
                          </a>
                        ) : (
                          <button
                            type="button"
                            onClick={() => navigateTo(ROUTES.news)}
                            style={{
                              background: 'none',
                              border: 0,
                              padding: 0,
                              fontSize: '11px',
                              color: 'var(--ether-ice)',
                              textDecoration: 'underline',
                              textUnderlineOffset: '3px',
                              cursor: 'pointer',
                            }}
                          >
                            Check Launch Dispatch &amp; Discord Mirror Notices →
                          </button>
                        )}
                      </>
                    )}

                    {pkg.sha256 ? (
                      <button
                        type="button"
                        className="cp-badge"
                        onClick={() => copyToClipboard(pkg.id, pkg.sha256!)}
                        style={{
                          cursor: 'pointer',
                          justifyContent: 'center',
                          width: '100%',
                          padding: '7px 10px',
                          background: 'rgba(4, 7, 13, 0.58)',
                          borderColor:
                            copiedKey === pkg.id ? 'var(--cora-gold)' : 'var(--rule-strong)',
                          color: copiedKey === pkg.id ? 'var(--cora-gold)' : 'var(--frost-200)',
                        }}
                      >
                        {copiedKey === pkg.id ? '✓ Copied!' : 'Copy SHA-256'}
                      </button>
                    ) : null}
                  </div>
                </div>
              );
            })}
          </div>

          {/* Cryptographic SHA-256 Checksum Verification Panel */}
          <div className="package-heading">
            <h4>Cryptographic SHA-256 Checksum Verification</h4>
            <span>Anti-Tamper Binary Integrity</span>
          </div>
          <div className="cp-showcase" style={{ padding: '22px 26px' }}>
            <div style={{ display: 'grid', gap: '16px' }}>
              {DOWNLOAD_PACKAGES.map((pkg, idx) => (
                <div
                  key={`sha-${pkg.id}`}
                  style={{
                    display: 'flex',
                    flexWrap: 'wrap',
                    justifyContent: 'space-between',
                    alignItems: 'center',
                    gap: '12px',
                    paddingBottom: idx < DOWNLOAD_PACKAGES.length - 1 ? '14px' : 0,
                    borderBottom:
                      idx < DOWNLOAD_PACKAGES.length - 1 ? '1px solid var(--rule)' : 'none',
                  }}
                >
                  <div style={{ minWidth: 0, flex: '1 1 320px' }}>
                    <span
                      className="eyebrow"
                      style={{
                        color: idx === 0 ? 'var(--ether-ice)' : 'var(--cora-gold)',
                      }}
                    >
                      {pkg.name} ({pkg.size}) · {pkg.fileName}
                    </span>
                    <code
                      style={{
                        display: 'block',
                        marginTop: '6px',
                        fontSize: '11px',
                        color: pkg.sha256 ? 'var(--frost-100)' : 'var(--frost-400)',
                        wordBreak: 'break-all',
                      }}
                    >
                      {pkg.sha256 ?? 'SHA-256 checksum will be published alongside launch release binaries.'}
                    </code>
                  </div>
                  <button
                    type="button"
                    className="cta"
                    disabled={!pkg.sha256}
                    style={{
                      padding: '8px 14px',
                      fontSize: '9.5px',
                      flexShrink: 0,
                      opacity: pkg.sha256 ? 1 : 0.5,
                      cursor: pkg.sha256 ? 'pointer' : 'not-allowed',
                    }}
                    onClick={() => {
                      if (pkg.sha256) {
                        copyToClipboard(pkg.id, pkg.sha256);
                      }
                    }}
                  >
                    {!pkg.sha256
                      ? 'Pending Release'
                      : copiedKey === pkg.id
                        ? '✓ Copied!'
                        : 'Copy SHA-256'}
                  </button>
                </div>
              ))}
            </div>
          </div>

          <div className="package-heading">
            <h4>Minimum vs Recommended Hardware Matrix</h4>
            <span>AoP 4.15 64-Bit Engine Specifications</span>
          </div>
          <div className="cp-table-wrap">
            <table className="cp-table">
              <thead>
                <tr>
                  <th>Hardware Component</th>
                  <th>Minimum Specification</th>
                  <th>Recommended (Chip War 60+ FPS)</th>
                </tr>
              </thead>
              <tbody>
                {SYSTEM_SPECS.map((spec) => (
                  <tr key={spec.component}>
                    <td style={{ color: 'var(--frost-100)' }}>{spec.component}</td>
                    <td>{spec.minimum}</td>
                    <td style={{ color: 'var(--cora-gold)' }}>{spec.recommended}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </section>

        <aside className="order-panel" aria-label="Verification Guide">
          <p className="eyebrow">Integrity Protocol</p>
          <h3>PowerShell Verification</h3>
          <p className="order-note" style={{ minHeight: 0 }}>
            Verify downloaded packages natively on Windows 10/11 before launching{' '}
            <code>SynaptixLauncher.exe</code>:
          </p>
          <pre
            style={{
              padding: '12px',
              background: 'rgba(4, 7, 13, 0.78)',
              border: '1px solid var(--rule)',
              color: 'var(--cora-gold)',
              fontSize: '10px',
              overflowX: 'auto',
              margin: '0 0 18px',
            }}
          >
            <code>{powershellVerifyCommand}</code>
          </pre>
          <dl className="registry-stats">
            <div>
              <dt>Client Build</dt>
              <dd>{CLIENT_VERSION} (x64)</dd>
            </div>
            <div>
              <dt>Full Client SHA-256</dt>
              <dd style={{ fontSize: '9.5px' }}>{formatShortHash(FULL_PRIMARY_SHA256)}</dd>
            </div>
            <div>
              <dt>Launcher SHA-256</dt>
              <dd style={{ fontSize: '9.5px' }}>{formatShortHash(LAUNCHER_SHA256)}</dd>
            </div>
            <div>
              <dt>Windows Defender</dt>
              <dd style={{ color: 'var(--cora-gold)' }}>EV Signed Binary</dd>
            </div>
          </dl>
          <div style={{ display: 'grid', gap: '10px', marginTop: '18px' }}>
            {FULL_PRIMARY_SHA256 ? (
              <button
                type="button"
                className="cta order-review"
                onClick={() => copyToClipboard('full-primary', FULL_PRIMARY_SHA256)}
              >
                <span>{copiedKey === 'full-primary' ? '✓ Copied!' : 'Copy Full SHA-256'}</span>
                <span>⧉</span>
              </button>
            ) : (
              <button
                type="button"
                className="cta order-review"
                onClick={() => copyToClipboard('powershell', powershellVerifyCommand)}
              >
                <span>
                  {copiedKey === 'powershell' ? '✓ Copied!' : 'Copy PowerShell Verify Command'}
                </span>
                <span>⧉</span>
              </button>
            )}
            <button
              type="button"
              className="cta order-review"
              onClick={() => navigateTo(ROUTES.world)}
            >
              <span>Explore World Atlas</span>
              <span>→</span>
            </button>
          </div>
        </aside>
      </div>
    </main>
  );
}
