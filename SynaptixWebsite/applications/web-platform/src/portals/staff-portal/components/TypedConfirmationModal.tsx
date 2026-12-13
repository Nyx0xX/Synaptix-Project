import React, { useEffect, useState } from 'react';

export interface TypedConfirmationModalProps {
  open: boolean;
  onClose: () => void;
  onConfirm: () => void;
  title: string;
  message: string;
  confirmationPhrase: string;
  confirmLabel?: string;
  loading?: boolean;
}

export function TypedConfirmationModal({
  open,
  onClose,
  onConfirm,
  title,
  message,
  confirmationPhrase,
  confirmLabel = 'Execute Action',
  loading = false,
}: TypedConfirmationModalProps): React.ReactElement | null {
  const [typedValue, setTypedValue] = useState('');

  useEffect(() => {
    if (open) {
      setTypedValue('');
    }
  }, [open, confirmationPhrase]);

  useEffect(() => {
    if (!open) return;
    const onKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        onClose();
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [open, onClose]);

  if (!open) return null;

  const matches = typedValue.trim() === confirmationPhrase;

  return (
    <div
      role="dialog"
      aria-modal="true"
      aria-label={title}
      style={{
        position: 'fixed',
        inset: 0,
        zIndex: 60,
        display: 'grid',
        placeItems: 'center',
        background: 'rgba(2, 5, 10, 0.78)',
        backdropFilter: 'blur(6px)',
        padding: '16px',
      }}
    >
      <div
        id="sitePanel"
        style={{
          display: 'block',
          position: 'relative',
          width: 'min(480px, 100%)',
          margin: 0,
        }}
      >
        <button
          type="button"
          className="panel-close"
          onClick={onClose}
          disabled={loading}
          aria-label="Close confirmation dialog"
        >
          ×
        </button>
        <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
          Staff Authorization · Audited
        </span>
        <h2 style={{ marginTop: '6px' }}>{title}</h2>
        <div id="sitePanelBody" style={{ marginTop: '12px' }}>
          <p style={{ lineHeight: 1.6, marginBottom: '14px' }}>{message}</p>
          <div className="login-form">
            <label htmlFor="typed-confirmation-input">
              Type <strong style={{ color: 'var(--cora-gold)' }}>{confirmationPhrase}</strong> to
              confirm
            </label>
            <input
              id="typed-confirmation-input"
              type="text"
              value={typedValue}
              onChange={(e) => setTypedValue(e.target.value)}
              placeholder={confirmationPhrase}
              autoComplete="off"
            />
            <div style={{ display: 'flex', justifyContent: 'flex-end', gap: '10px', marginTop: '8px' }}>
              <button
                type="button"
                className="cta"
                style={{ borderColor: 'var(--rule)', color: 'var(--frost-400)' }}
                onClick={onClose}
                disabled={loading}
              >
                Cancel
              </button>
              <button
                type="button"
                className="cta"
                disabled={!matches || loading}
                style={{ opacity: !matches || loading ? 0.45 : 1 }}
                onClick={onConfirm}
              >
                {loading ? 'Executing...' : confirmLabel}
              </button>
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}
