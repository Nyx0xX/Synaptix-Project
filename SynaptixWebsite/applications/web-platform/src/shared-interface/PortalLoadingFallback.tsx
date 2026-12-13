import React from 'react';
import { navigateTo, ROUTES } from '../configuration/navigation.js';

export function PortalLoadingFallback(): React.ReactElement {
  return (
    <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
      <div className="page-topline">
        <span className="eyebrow">Reforged Faith Online</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>
      <div className="product-showcase" style={{ minHeight: '260px', placeItems: 'center' }}>
        <div style={{ textAlign: 'center' }}>
          <p className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Synchronizing Ether Telemetry
          </p>
          <p style={{ color: 'var(--frost-400)', marginTop: '8px', fontSize: '13px' }}>
            Loading portal module...
          </p>
        </div>
      </div>
    </main>
  );
}
