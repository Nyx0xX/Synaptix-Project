import React from 'react';
import { mergeClassNames } from '../utilities/classNames.js';

export interface HairlineButtonProps extends React.ButtonHTMLAttributes<HTMLButtonElement> {
  variant?: 'primary' | 'secondary' | 'ghost' | 'danger';
  size?: 'sm' | 'md' | 'lg';
  loading?: boolean;
}

const SIZE_CLASSES: Record<NonNullable<HairlineButtonProps['size']>, string> = {
  sm: 'px-3 py-1.5 text-xs tracking-wider',
  md: 'px-4 py-2 text-xs tracking-[0.12em]',
  lg: 'px-6 py-3 text-sm tracking-[0.14em]',
};

function HairlineButtonComponent({
  variant = 'primary',
  size = 'md',
  loading = false,
  disabled,
  className,
  style,
  children,
  ...rest
}: HairlineButtonProps): React.ReactElement {
  const isDisabled = Boolean(disabled || loading);

  const variantStyles: React.CSSProperties =
    variant === 'primary'
      ? {
          border: '1px solid var(--rfo-accent-gold, #d8b065)',
          color: 'var(--rfo-text-primary, #eef5fd)',
          backgroundColor: 'rgba(216, 176, 101, 0.1)',
          boxShadow: 'inset 0 1px 0 rgba(255, 238, 200, 0.14)',
        }
      : variant === 'danger'
        ? {
            border: '1px solid var(--rfo-status-danger, #c95a5a)',
            color: 'var(--rfo-status-danger, #c95a5a)',
            backgroundColor: 'rgba(201, 90, 90, 0.1)',
            boxShadow: 'inset 0 1px 0 rgba(255, 200, 200, 0.08)',
          }
        : variant === 'ghost'
          ? {
              border: '1px solid transparent',
              color: 'var(--rfo-text-secondary, #d4e2f2)',
              backgroundColor: 'transparent',
            }
          : {
              border: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
              color: 'var(--rfo-text-secondary, #d4e2f2)',
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
              boxShadow: 'inset 0 1px 0 rgba(255, 255, 255, 0.05)',
            };

  return (
    <button
      type="button"
      disabled={isDisabled}
      className={mergeClassNames(
        'group relative inline-flex items-center justify-center gap-2 overflow-hidden rounded-sm font-medium uppercase',
        'transition-[background-color,border-color,color,transform,box-shadow] duration-150 ease-out motion-reduce:transition-none',
        'focus:outline-none focus-visible:ring-2 focus-visible:ring-[var(--rfo-accent-gold,#d8b065)] focus-visible:ring-offset-2 focus-visible:ring-offset-[var(--rfo-bg-abyss,#04070d)]',
        isDisabled
          ? 'cursor-not-allowed opacity-50'
          : 'cursor-pointer hover:shadow-[0_0_20px_-6px_rgba(216,176,101,0.45)] motion-safe:active:scale-[0.985]',
        SIZE_CLASSES[size],
        className
      )}
      style={{
        ...variantStyles,
        ...style,
      }}
      {...rest}
    >
      {!isDisabled ? (
        <span
          aria-hidden="true"
          className="pointer-events-none absolute inset-0 bg-white/[0.07] opacity-0 transition-opacity duration-150 group-hover:opacity-100 motion-reduce:transition-none"
        />
      ) : null}
      {loading ? <span aria-hidden="true">...</span> : null}
      <span className="relative z-[1] inline-flex items-center justify-center gap-2">{children}</span>
    </button>
  );
}

export const HairlineButton = React.memo(HairlineButtonComponent);
