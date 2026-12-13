import React, { useEffect, useRef } from 'react';
import { X } from 'lucide-react';
import { mergeClassNames } from '../utilities/classNames.js';

export interface ModalDialogProps {
  open: boolean;
  onClose: () => void;
  title: string;
  subtitle?: string;
  maxWidthClassName?: string;
  children: React.ReactNode;
  footer?: React.ReactNode;
}

const FOCUSABLE_SELECTOR =
  'a[href], button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), [tabindex]:not([tabindex="-1"])';

export function ModalDialog({
  open,
  onClose,
  title,
  subtitle,
  maxWidthClassName = 'max-w-lg',
  children,
  footer,
}: ModalDialogProps): React.ReactElement | null {
  const dialogRef = useRef<HTMLDivElement | null>(null);

  useEffect(() => {
    if (!open) return;
    const previouslyFocused = document.activeElement as HTMLElement | null;
    const dialog = dialogRef.current;
    const focusables = dialog
      ? Array.from(dialog.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR))
      : [];
    focusables[0]?.focus();
    return () => {
      previouslyFocused?.focus?.();
    };
  }, [open]);

  useEffect(() => {
    if (!open) return;
    const handleKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        onClose();
        return;
      }
      if (event.key !== 'Tab') return;
      const dialog = dialogRef.current;
      if (!dialog) return;
      const focusables = Array.from(dialog.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR));
      if (focusables.length === 0) {
        event.preventDefault();
        return;
      }
      const first = focusables[0]!;
      const last = focusables[focusables.length - 1]!;
      const active = document.activeElement;
      if (event.shiftKey && (active === first || !dialog.contains(active))) {
        event.preventDefault();
        last.focus();
      } else if (!event.shiftKey && (active === last || !dialog.contains(active))) {
        event.preventDefault();
        first.focus();
      }
    };
    window.addEventListener('keydown', handleKeyDown);
    return () => window.removeEventListener('keydown', handleKeyDown);
  }, [open, onClose]);

  if (!open) return null;

  return (
    <div
      ref={dialogRef}
      role="dialog"
      aria-modal="true"
      aria-label={title}
      className="fixed inset-0 z-50 flex items-center justify-center p-4"
      style={{ backgroundColor: 'rgba(4, 7, 13, 0.78)' }}
    >
      <div
        className={mergeClassNames('w-full rounded-sm shadow-2xl', maxWidthClassName)}
        style={{
          backgroundColor: 'var(--rfo-bg-surface, #070c15)',
          border: '1px solid var(--rfo-border-strong, rgba(216, 176, 101, 0.36))',
        }}
      >
        <div
          className="flex items-start justify-between gap-4 px-5 py-4"
          style={{
            borderBottom: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
          }}
        >
          <div>
            <h3
              className="text-base font-semibold tracking-wide"
              style={{
                color: 'var(--rfo-text-primary, #eef5fd)',
                fontFamily: 'var(--rfo-font-display)',
              }}
            >
              {title}
            </h3>
            {subtitle ? (
              <p className="mt-0.5 text-xs" style={{ color: 'var(--rfo-text-muted, #7f93ab)' }}>
                {subtitle}
              </p>
            ) : null}
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="Close dialog"
            className="rounded-sm p-1 transition-colors hover:bg-white/5"
            style={{ color: 'var(--rfo-text-muted, #7f93ab)' }}
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        <div className="px-5 py-4 text-sm" style={{ color: 'var(--rfo-text-secondary, #cfdeef)' }}>
          {children}
        </div>

        {footer ? (
          <div
            className="flex items-center justify-end gap-3 px-5 py-3"
            style={{
              borderTop: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
            }}
          >
            {footer}
          </div>
        ) : null}
      </div>
    </div>
  );
}
