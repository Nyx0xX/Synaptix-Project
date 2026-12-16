import React from 'react';
import { mergeClassNames } from '../utilities/classNames.js';

export type StatusBadgeTone = 'neutral' | 'gold' | 'ice' | 'faction' | 'success' | 'warning' | 'danger';

export interface StatusBadgeProps extends React.HTMLAttributes<HTMLSpanElement> {
  tone?: StatusBadgeTone;
  dot?: boolean;
}

const TONE_COLOR_VAR: Record<StatusBadgeTone, string> = {
  neutral: 'var(--rfo-text-secondary, #cfdeef)',
  gold: 'var(--rfo-accent-gold, #d8b065)',
  ice: 'var(--rfo-accent-secondary, #8fc9ea)',
  faction: 'var(--rfo-accent-faction, #a98fd4)',
  success: 'var(--rfo-status-success, #4ea885)',
  warning: 'var(--rfo-status-warning, #d8b065)',
  danger: 'var(--rfo-status-danger, #c95a5a)',
};

export const StatusBadge = React.memo(function StatusBadge({
  tone = 'neutral',
  dot = false,
  className,
  style,
  children,
  ...rest
}: StatusBadgeProps): React.ReactElement {
  const accentColor = TONE_COLOR_VAR[tone];

  return (
    <span
      className={mergeClassNames(
        'inline-flex items-center gap-1.5 rounded-sm px-2 py-0.5 text-[11px] font-medium uppercase tracking-[0.1em]',
        className
      )}
      style={{
        color: accentColor,
        border: `1px solid ${accentColor}`,
        backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
        boxShadow: 'inset 0 1px 0 rgba(255, 255, 255, 0.05)',
        ...style,
      }}
      {...rest}
    >
      {dot ? (
        <span
          aria-hidden="true"
          className="h-1.5 w-1.5 rounded-full"
          style={{ backgroundColor: accentColor }}
        />
      ) : null}
      {children}
    </span>
  );
});
