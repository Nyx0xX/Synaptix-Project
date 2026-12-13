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

export function HairlineButton({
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
          backgroundColor: 'rgba(216, 176, 101, 0.08)',
        }
      : variant === 'danger'
        ? {
            border: '1px solid var(--rfo-status-danger, #c95a5a)',
            color: 'var(--rfo-status-danger, #c95a5a)',
            backgroundColor: 'rgba(201, 90, 90, 0.08)',
          }
        : variant === 'ghost'
          ? {
              border: '1px solid transparent',
              color: 'var(--rfo-text-secondary, #cfdeef)',
              backgroundColor: 'transparent',
            }
          : {
              border: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
              color: 'var(--rfo-text-secondary, #cfdeef)',
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
            };

  return (
    <button
      type="button"
      disabled={isDisabled}
      className={mergeClassNames(
        'inline-flex items-center justify-center gap-2 rounded-sm font-medium uppercase transition-all duration-150',
        'focus:outline-none focus-visible:ring-1',
        isDisabled ? 'cursor-not-allowed opacity-50' : 'cursor-pointer hover:brightness-110 active:scale-[0.99]',
        SIZE_CLASSES[size],
        className
      )}
      style={{
        ...variantStyles,
        ...style,
      }}
      {...rest}
    >
      {loading ? <span aria-hidden="true">...</span> : null}
      {children}
    </button>
  );
}
