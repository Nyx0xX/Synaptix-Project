import React from 'react';
import { mergeClassNames } from '../utilities/classNames.js';

export interface PanelProps extends React.HTMLAttributes<HTMLDivElement> {
  variant?: 'surface' | 'elevated' | 'abyss';
  bordered?: boolean;
  padding?: 'none' | 'sm' | 'md' | 'lg';
}

const PADDING_CLASSES: Record<NonNullable<PanelProps['padding']>, string> = {
  none: 'p-0',
  sm: 'p-3',
  md: 'p-5',
  lg: 'p-7',
};

function PanelComponent({
  variant = 'surface',
  bordered = true,
  padding = 'md',
  className,
  style,
  children,
  ...rest
}: PanelProps): React.ReactElement {
  const backgroundColor =
    variant === 'abyss'
      ? 'var(--rfo-bg-abyss, #04070d)'
      : variant === 'elevated'
        ? 'var(--rfo-bg-elevated, #0b1220)'
        : 'var(--rfo-bg-surface, #070c15)';

  return (
    <div
      className={mergeClassNames(
        'relative rounded-sm transition-colors duration-200 motion-reduce:transition-none',
        PADDING_CLASSES[padding],
        className
      )}
      style={{
        backgroundColor,
        border: bordered ? '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))' : 'none',
        boxShadow: bordered
          ? 'inset 0 1px 0 rgba(255, 255, 255, 0.05), 0 12px 32px rgba(0, 0, 0, 0.28)'
          : undefined,
        ...style,
      }}
      {...rest}
    >
      {children}
    </div>
  );
}

export const Panel = React.memo(PanelComponent);
