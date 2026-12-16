import React, { useCallback, useEffect, useRef, useState } from 'react';
import type { PublicServerStatus } from '@reforged-faith/shared-contracts';
import { apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useAuth } from '../../contexts/AuthContext.js';

const FULL_CLIENT_SHA256 =
  '9f4c2a8e71d03b65c4e8a9201f7b3d56e82a40c917d6e3f8a52c1b07b904d5a1';
const PATCH_LAUNCHER_SHA256 =
  '3c81e7b40a92d6f518e04c73b9a6d2e150f8c4a792b1d6e304a8f5c27e19b6d4';

const MIRRORS = [
  {
    name: 'Primary Novus CDN (Global)',
    region: 'Anycast Edge',
    version: 'v4.15.2026.1',
    size: '4.28 GB',
    badge: 'Recommended · Full Client',
    checksumKey: 'client' as const,
    sha256: FULL_CLIENT_SHA256,
    url: '#download-primary',
  },
  {
    name: 'Asia-Pacific Mirror (Singapore)',
    region: 'SG-01',
    version: 'v4.15.2026.1',
    size: '4.28 GB',
    badge: 'Fastest SEA · Full Client',
    checksumKey: 'client' as const,
    sha256: FULL_CLIENT_SHA256,
    url: '#download-sg',
  },
  {
    name: 'European Mirror (Frankfurt)',
    region: 'EU-01',
    version: 'v4.15.2026.1',
    size: '4.28 GB',
    badge: 'EU Mirror · Full Client',
    checksumKey: 'client' as const,
    sha256: FULL_CLIENT_SHA256,
    url: '#download-eu',
  },
  {
    name: 'Synaptix Patch Launcher',
    region: 'Incremental Auto-Updater',
    version: 'v4.15.2026.1',
    size: '184 MB',
    badge: 'Patch Launcher Only',
    checksumKey: 'launcher' as const,
    sha256: PATCH_LAUNCHER_SHA256,
    url: '#download-patch',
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
  const [copiedKey, setCopiedKey] = useState<'client' | 'launcher' | null>(null);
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

  const copyChecksum = useCallback((key: 'client' | 'launcher', hash: string): void => {
    if (typeof navigator !== 'undefined' && navigator.clipboard?.writeText) {
      void navigator.clipboard.writeText(hash).catch(() => {});
    }
    setCopiedKey(key);
    if (copyTimerRef.current !== null) {
      window.clearTimeout(copyTimerRef.current);
    }
    copyTimerRef.current = window.setTimeout(() => {
      copyTimerRef.current = null;
      setCopiedKey((prev) => (prev === key ? null : prev));
    }, 2400);
  }, []);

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
            Extract <code>RFO_EoH_Client_v4.15.2026.1.7z</code> to <code>C:\Games\ReforgedFaith</code>{' '}
            and verify its SHA-256 hash below.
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
            <span>Build v4.15.2026.1 · 64-Bit Verified</span>
          </div>

          <div
            className="package-options premium-options"
            style={{ gridTemplateColumns: 'repeat(2, minmax(0, 1fr))' }}
          >
            {MIRRORS.map((mirror) => (
              <div
                key={mirror.name}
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
                    {mirror.badge}
                  </span>
                  <h3
                    style={{
                      fontFamily: 'var(--display)',
                      fontSize: '18px',
                      margin: '8px 0 6px',
                    }}
                  >
                    {mirror.name}
                  </h3>
                  <p style={{ fontSize: '11px', color: 'var(--frost-400)', margin: 0 }}>
                    {mirror.region} · {mirror.version} · {mirror.size}
                  </p>
                </div>
                <a
                  href={mirror.url}
                  className="cta"
                  style={{ justifyContent: 'center', textDecoration: 'none' }}
                >
                  Download Package
                </a>
              </div>
            ))}
          </div>

          {/* Cryptographic SHA-256 Checksum Verification Panel */}
          <div className="package-heading">
            <h4>Cryptographic SHA-256 Checksum Verification</h4>
            <span>Anti-Tamper Binary Integrity</span>
          </div>
          <div className="cp-showcase" style={{ padding: '22px 26px' }}>
            <div style={{ display: 'grid', gap: '16px' }}>
              <div
                style={{
                  display: 'flex',
                  flexWrap: 'wrap',
                  justifyContent: 'space-between',
                  alignItems: 'center',
                  gap: '12px',
                  paddingBottom: '14px',
                  borderBottom: '1px solid var(--rule)',
                }}
              >
                <div style={{ minWidth: 0 }}>
                  <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                    Full Client Archive (4.28 GB) · RFO_EoH_Client_v4.15.2026.1.7z
                  </span>
                  <code
                    style={{
                      display: 'block',
                      marginTop: '6px',
                      fontSize: '11px',
                      color: 'var(--frost-100)',
                      wordBreak: 'break-all',
                    }}
                  >
                    {FULL_CLIENT_SHA256}
                  </code>
                </div>
                <button
                  type="button"
                  className="cta"
                  style={{ padding: '8px 14px', fontSize: '9.5px', flexShrink: 0 }}
                  onClick={() => copyChecksum('client', FULL_CLIENT_SHA256)}
                >
                  {copiedKey === 'client' ? '✓ Full Client SHA-256 Copied' : 'Copy SHA-256 Checksum'}
                </button>
              </div>

              <div
                style={{
                  display: 'flex',
                  flexWrap: 'wrap',
                  justifyContent: 'space-between',
                  alignItems: 'center',
                  gap: '12px',
                }}
              >
                <div style={{ minWidth: 0 }}>
                  <span className="eyebrow" style={{ color: 'var(--ether-ice)' }}>
                    Synaptix Patch Launcher (184 MB) · Synaptix_Launcher_Setup_v4.15.2.exe
                  </span>
                  <code
                    style={{
                      display: 'block',
                      marginTop: '6px',
                      fontSize: '11px',
                      color: 'var(--frost-100)',
                      wordBreak: 'break-all',
                    }}
                  >
                    {PATCH_LAUNCHER_SHA256}
                  </code>
                </div>
                <button
                  type="button"
                  className="cta"
                  style={{ padding: '8px 14px', fontSize: '9.5px', flexShrink: 0 }}
                  onClick={() => copyChecksum('launcher', PATCH_LAUNCHER_SHA256)}
                >
                  {copiedKey === 'launcher' ? '✓ Launcher SHA-256 Copied' : 'Copy SHA-256 Checksum'}
                </button>
              </div>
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
            <code>Get-FileHash .\RFO_EoH_Client_v4.15.2026.1.7z -Algorithm SHA256</code>
          </pre>
          <dl className="registry-stats">
            <div>
              <dt>Client Build</dt>
              <dd>4.15.2026.1 (x64)</dd>
            </div>
            <div>
              <dt>Full Client SHA-256</dt>
              <dd style={{ fontSize: '9.5px' }}>9f4c2a8e...b904d5a1</dd>
            </div>
            <div>
              <dt>Launcher SHA-256</dt>
              <dd style={{ fontSize: '9.5px' }}>3c81e7b4...7e19b6d4</dd>
            </div>
            <div>
              <dt>Windows Defender</dt>
              <dd style={{ color: 'var(--cora-gold)' }}>EV Signed Binary</dd>
            </div>
          </dl>
          <div style={{ display: 'grid', gap: '10px', marginTop: '18px' }}>
            <button
              type="button"
              className="cta order-review"
              onClick={() => copyChecksum('client', FULL_CLIENT_SHA256)}
            >
              <span>{copiedKey === 'client' ? '✓ Full SHA-256 Copied' : 'Copy Full SHA-256'}</span>
              <span>⧉</span>
            </button>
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
