import React from 'react';
import { useTheme } from '@reforged-faith/design-system';
import { navigateTo, ROUTES } from '../configuration/navigation.js';

function FooterComponent(): React.ReactElement | null {
  const { theme } = useTheme();
  if (typeof window !== 'undefined' && window.location.pathname === ROUTES.home) {
    return null;
  }

  return (
    <footer className="store-footnote" style={{ padding: '24px max(6vw, 24px)', marginTop: 0 }}>
      <span>
        Synaptix Lab · Reforged Faith Online · {theme.episodeLabel}: {theme.name}
      </span>
      <div style={{ display: 'flex', gap: '20px' }}>
        <button
          type="button"
          className="back-home"
          style={{ padding: 0 }}
          onClick={() => navigateTo(ROUTES.home)}
        >
          ← Ether Stage
        </button>
        <button
          type="button"
          className="back-home"
          style={{ padding: 0 }}
          onClick={() => navigateTo(ROUTES.status)}
        >
          Realm Status
        </button>
        <button
          type="button"
          className="back-home"
          style={{ padding: 0 }}
          onClick={() => navigateTo(ROUTES.download)}
        >
          Client Download
        </button>
      </div>
    </footer>
  );
}

export const Footer = React.memo(FooterComponent);
