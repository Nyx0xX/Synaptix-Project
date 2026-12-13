import React from 'react';
import { mergeClassNames } from '../utilities/classNames.js';

export interface SectionHeaderProps {
  eyebrow?: string;
  title: string;
  subtitle?: string;
  action?: React.ReactNode;
  className?: string;
}

export function SectionHeader({
  eyebrow,
  title,
  subtitle,
  action,
  className,
}: SectionHeaderProps): React.ReactElement {
  return (
    <div
      className={mergeClassNames(
        'flex flex-col gap-2 pb-4 sm:flex-row sm:items-end sm:justify-between',
        className
      )}
      style={{
        borderBottom: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.12))',
      }}
    >
      <div className="space-y-1">
        {eyebrow ? (
          <p
            className="text-[11px] font-medium uppercase tracking-[0.2em]"
            style={{ color: 'var(--rfo-accent-gold, #d8b065)' }}
          >
            {eyebrow}
          </p>
        ) : null}
        <h2
          className="text-xl font-semibold tracking-wide sm:text-2xl"
          style={{
            color: 'var(--rfo-text-primary, #eef5fd)',
            fontFamily: 'var(--rfo-font-display)',
          }}
        >
          {title}
        </h2>
        {subtitle ? (
          <p
            className="text-sm"
            style={{
              color: 'var(--rfo-text-secondary, #cfdeef)',
              fontFamily: 'var(--rfo-font-serif)',
            }}
          >
            {subtitle}
          </p>
        ) : null}
      </div>
      {action ? <div className="shrink-0">{action}</div> : null}
    </div>
  );
}
