import React from 'react';
import {
  getItemGradeColor,
  ITEM_GRADE_METADATA,
  type ItemSpriteDescriptor,
  type TalicType,
} from '@reforged-faith/shared-contracts';
import { mergeClassNames } from '../utilities/classNames.js';

export function toSafeCssUrl(rawUrl: string): string | undefined {
  if (typeof rawUrl !== 'string') {
    return undefined;
  }
  const trimmed = rawUrl.trim();
  if (!trimmed) {
    return undefined;
  }

  const lower = trimmed.toLowerCase();
  if (
    lower.startsWith('javascript:') ||
    lower.startsWith('data:') ||
    lower.startsWith('vbscript:')
  ) {
    return undefined;
  }

  const isSafeRelativePath = trimmed.startsWith('/') && !trimmed.startsWith('//');
  let isSafeHttps = false;
  if (!isSafeRelativePath) {
    try {
      const parsed = new URL(trimmed);
      isSafeHttps = parsed.protocol === 'https:';
    } catch {
      isSafeHttps = false;
    }
  }

  if (!isSafeRelativePath && !isSafeHttps) {
    return undefined;
  }

  const escaped = trimmed
    .replace(/\\/g, '\\\\')
    .replace(/"/g, '\\"')
    .replace(/\r/g, '\\d ')
    .replace(/\n/g, '\\a ');

  return `url("${escaped}")`;
}

export interface ItemSlotProps {
  itemName?: string;
  itemCode?: string;
  spriteUrl?: string;
  spriteIcon?: ItemSpriteDescriptor;
  size?: 'md' | 'lg';
  quantity?: number;
  upgradeSlots?: number;
  talics?: readonly TalicType[];
  itemGrade?: number;
  slotLabel?: string;
  selected?: boolean;
  onClick?: () => void;
  className?: string;
}

function ItemSlotComponent({
  itemName,
  itemCode,
  spriteUrl,
  spriteIcon,
  size = 'md',
  quantity,
  talics = [],
  itemGrade,
  slotLabel,
  selected = false,
  onClick,
  className,
}: ItemSlotProps): React.ReactElement {
  const isEmpty = !itemCode && !itemName;
  const iconPx = size === 'lg' ? 60 : 56;
  const sizeClass = size === 'lg' ? 'h-[60px] w-[60px]' : 'h-[56px] w-[56px]';
  const effectiveGrade = !isEmpty ? (itemGrade ?? 0) : undefined;
  const gradeHex =
    effectiveGrade !== undefined ? (getItemGradeColor(effectiveGrade) ?? '#C8D9FF') : undefined;
  const isInteractive = !isEmpty && Boolean(onClick);
  const gradeName =
    !isEmpty && itemGrade !== undefined ? ITEM_GRADE_METADATA[Math.round(itemGrade)]?.name : undefined;
  const accessibleName = isEmpty
    ? undefined
    : gradeName
      ? `${itemName ?? itemCode ?? 'Item'}, ${gradeName} grade`
      : undefined;

  let spriteStyle: React.CSSProperties | undefined;
  if (spriteIcon && spriteIcon.url && spriteIcon.columns > 0) {
    const safeBackgroundUrl = toSafeCssUrl(spriteIcon.url);
    if (safeBackgroundUrl) {
      const localIdx = Math.max(0, spriteIcon.iconIndex - spriteIcon.rangeStart);
      const col = localIdx % spriteIcon.columns;
      const row = Math.floor(localIdx / spriteIcon.columns);
      spriteStyle = {
        width: `${iconPx}px`,
        height: `${iconPx}px`,
        backgroundImage: safeBackgroundUrl,
        backgroundRepeat: 'no-repeat',
        backgroundSize: `${spriteIcon.columns * iconPx}px auto`,
        backgroundPosition: `-${col * iconPx}px -${row * iconPx}px`,
      };
    }
  }

  return (
    <button
      type="button"
      onClick={onClick}
      disabled={!onClick}
      title={itemName ?? slotLabel ?? 'Empty Slot'}
      aria-label={accessibleName}
      className={mergeClassNames(
        'group relative flex items-center justify-center overflow-hidden rounded-sm p-0',
        'transition-[border-color,box-shadow] duration-150 ease-out motion-reduce:transition-none',
        'focus:outline-none focus-visible:z-10 focus-visible:ring-2 focus-visible:ring-[var(--rfo-accent-gold,#d8b065)] focus-visible:ring-offset-1 focus-visible:ring-offset-[var(--rfo-bg-abyss,#04070d)]',
        sizeClass,
        isEmpty
          ? 'cursor-default'
          : isInteractive
            ? 'cursor-pointer'
            : 'cursor-default',
        className
      )}
      style={{
        backgroundColor: isEmpty ? 'rgba(4, 8, 15, 0.62)' : 'var(--rfo-bg-elevated, #0a1220)',
        border: isEmpty
          ? '1px dashed var(--rfo-border-hairline, rgba(207, 222, 239, 0.18))'
          : selected
            ? '1px solid var(--rfo-accent-gold, #d8b065)'
            : '1px solid rgba(10, 18, 32, 0.94)',
        boxShadow:
          !isEmpty && selected
            ? '0 0 0 1px rgba(216, 176, 101, 0.78), 0 0 16px rgba(216, 176, 101, 0.45)'
            : 'inset 0 1px 0 rgba(255, 255, 255, 0.04)',
        cursor: isInteractive ? 'pointer' : 'default',
      }}
    >
      {isEmpty ? (
        <span
          className="max-w-full truncate px-1 text-center text-[11px] uppercase leading-tight tracking-wide"
          style={{ color: 'var(--rfo-text-muted, #93a9c4)', opacity: 0.72 }}
        >
          {slotLabel ?? 'Empty'}
        </span>
      ) : (
        <>
          {spriteStyle ? (
            <span
              role="img"
              aria-label={itemName ?? itemCode ?? 'Item'}
              className="block shrink-0"
              style={spriteStyle}
            />
          ) : spriteUrl ? (
            <img
              src={spriteUrl}
              alt={itemName ?? itemCode ?? 'Item'}
              width={iconPx}
              height={iconPx}
              className="h-full w-full object-contain"
              loading="lazy"
              decoding="async"
            />
          ) : (
            <span
              className="line-clamp-2 px-1 text-center text-[11px] font-medium leading-tight"
              style={{ color: 'var(--rfo-text-primary, #eef5fd)' }}
            >
              {itemName ?? itemCode}
            </span>
          )}

          {isInteractive ? (
            <span
              aria-hidden="true"
              className="pointer-events-none absolute inset-0 z-[4] bg-white/[0.11] opacity-0 transition-opacity duration-150 group-hover:opacity-100 motion-reduce:transition-none"
            />
          ) : null}

          {gradeHex ? (
            <div
              aria-hidden="true"
              className="pointer-events-none absolute inset-0 z-[5]"
              style={{ boxShadow: `inset 0 0 11px ${gradeHex}48` }}
            >
              <span
                className="absolute left-0 right-0 top-0 h-[2px]"
                style={{ background: `linear-gradient(90deg, ${gradeHex} 0%, transparent 100%)` }}
              />
              <span
                className="absolute bottom-0 left-0 top-0 w-[2px]"
                style={{ background: `linear-gradient(180deg, ${gradeHex} 0%, transparent 100%)` }}
              />
              <span
                className="absolute bottom-0 left-0 right-0 h-[2px]"
                style={{ background: `linear-gradient(90deg, transparent 0%, ${gradeHex} 100%)` }}
              />
              <span
                className="absolute bottom-0 right-0 top-0 w-[2px]"
                style={{ background: `linear-gradient(180deg, transparent 0%, ${gradeHex} 100%)` }}
              />
            </div>
          ) : null}

          {talics.length > 0 ? (
            <span className="pointer-events-none absolute left-0.5 top-0.5 z-10 rounded-[2px] border border-white/10 bg-[#04070d]/85 px-1 py-0 text-[11px] font-bold leading-tight text-[#f4d795]">
              +{talics.length}
            </span>
          ) : null}

          {quantity !== undefined && quantity > 1 ? (
            <span className="pointer-events-none absolute bottom-0.5 right-0.5 z-10 rounded-[2px] border border-white/10 bg-[#04070d]/85 px-1 py-0 text-[11px] font-semibold leading-tight tabular-nums text-[#eef5fd]">
              {quantity}
            </span>
          ) : null}
        </>
      )}
    </button>
  );
}

export const ItemSlot = React.memo(ItemSlotComponent);
