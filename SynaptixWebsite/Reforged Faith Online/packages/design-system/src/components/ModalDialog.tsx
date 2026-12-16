import React, { useEffect, useId, useRef } from 'react';
import { createPortal } from 'react-dom';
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

function ModalDialogComponent({
  open,
  onClose,
  title,
  subtitle,
  maxWidthClassName = 'max-w-lg',
  children,
  footer,
}: ModalDialogProps): React.ReactElement | null {
  const dialogRef = useRef<HTMLDivElement | null>(null);
  const titleId = useId();
  const subtitleId = useId();

  useEffect(() => {
    if (!open) return;
    const previouslyFocused = document.activeElement as HTMLElement | null;
    const rafId = window.requestAnimationFrame(() => {
      const dialog = dialogRef.current;
      if (!dialog) return;
      const focusables = Array.from(dialog.querySelectorAll<HTMLElement>(FOCUSABLE_SELECTOR));
      if (focusables[0]) {
        focusables[0].focus();
      } else {
        dialog.focus();
      }
    });
    return () => {
      window.cancelAnimationFrame(rafId);
      previouslyFocused?.focus?.();
    };
  }, [open]);

  useEffect(() => {
    if (!open) return;
    const handleKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        event.stopPropagation();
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

  const content = (
    <div
      className="fixed inset-0 z-[95] flex items-center justify-center p-4"
      style={{ backgroundColor: 'rgba(4, 7, 13, 0.8)' }}
      onClick={(event) => {
        if (event.target === event.currentTarget) {
          onClose();
        }
      }}
    >
      <div
        ref={dialogRef}
        role="dialog"
        aria-modal="true"
        aria-labelledby={titleId}
        aria-describedby={subtitle ? subtitleId : undefined}
        tabIndex={-1}
        className={mergeClassNames(
          'flex max-h-[calc(100dvh-2rem)] w-full flex-col overflow-hidden rounded-sm shadow-2xl focus:outline-none',
          maxWidthClassName
        )}
        style={{
          backgroundColor: 'var(--rfo-bg-surface, #070c15)',
          border: '1px solid var(--rfo-border-strong, rgba(216, 176, 101, 0.42))',
          boxShadow:
            'inset 0 1px 0 rgba(255, 255, 255, 0.06), 0 28px 80px rgba(0, 0, 0, 0.65)',
        }}
      >
        <div
          className="flex shrink-0 items-start justify-between gap-4 px-5 py-4"
          style={{
            borderBottom: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
          }}
        >
          <div className="min-w-0">
            <h3
              id={titleId}
              className="text-base font-semibold tracking-wide"
              style={{
                color: 'var(--rfo-text-primary, #eef5fd)',
                fontFamily: 'var(--rfo-font-display)',
              }}
            >
              {title}
            </h3>
            {subtitle ? (
              <p
                id={subtitleId}
                className="mt-0.5 text-xs"
                style={{ color: 'var(--rfo-text-muted, #93a9c4)' }}
              >
                {subtitle}
              </p>
            ) : null}
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="Close dialog"
            className="shrink-0 rounded-sm p-1.5 transition-colors hover:bg-white/10 focus:outline-none focus-visible:ring-2 focus-visible:ring-[var(--rfo-accent-gold,#d8b065)] motion-reduce:transition-none"
            style={{ color: 'var(--rfo-text-muted, #93a9c4)' }}
          >
            <X className="h-4 w-4" />
          </button>
        </div>

        <div
          className="overflow-y-auto px-5 py-4 text-sm"
          style={{ color: 'var(--rfo-text-secondary, #d4e2f2)' }}
        >
          {children}
        </div>

        {footer ? (
          <div
            className="flex shrink-0 items-center justify-end gap-3 px-5 py-3"
            style={{
              borderTop: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
            }}
          >
            {footer}
          </div>
        ) : null}
      </div>
    </div>
  );

  if (typeof document !== 'undefined' && document.body) {
    return createPortal(content, document.body);
  }
  return content;
}

export const ModalDialog = React.memo(ModalDialogComponent);
