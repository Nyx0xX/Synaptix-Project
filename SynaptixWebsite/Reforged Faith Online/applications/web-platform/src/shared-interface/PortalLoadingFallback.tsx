import React from 'react';
import { navigateTo, ROUTES } from '../configuration/navigation.js';

export function PortalLoadingFallback(): React.ReactElement {
  return (
    <main
      id="contentPage"
      className="commerce-page pointer"
      tabIndex={-1}
      aria-busy="true"
      aria-live="polite"
    >
      <div className="page-topline">
        <span className="eyebrow">Reforged Faith Online</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>
      <div
        className="cp-showcase"
        style={{
          marginTop: '24px',
          minHeight: '360px',
          display: 'grid',
          placeItems: 'center',
        }}
      >
        <div style={{ textAlign: 'center', width: 'min(360px, 100%)' }}>
          <p className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Synchronizing Ether Telemetry
          </p>
          <p style={{ color: 'var(--frost-400)', marginTop: '10px', fontSize: '13.5px' }}>
            Loading portal module...
          </p>
          <div style={{ display: 'grid', gap: '10px', marginTop: '22px' }} aria-hidden="true">
            <div className="portal-skeleton-bar" style={{ width: '100%' }} />
            <div className="portal-skeleton-bar" style={{ width: '78%', marginInline: 'auto' }} />
            <div className="portal-skeleton-bar" style={{ width: '56%', marginInline: 'auto' }} />
          </div>
        </div>
      </div>
    </main>
  );
}
