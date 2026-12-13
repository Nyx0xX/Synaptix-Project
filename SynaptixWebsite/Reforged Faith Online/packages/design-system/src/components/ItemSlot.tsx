import React from 'react';
import {
  getItemGradeColor,
  ITEM_GRADE_METADATA,
  type ItemSpriteDescriptor,
  type TalicType,
} from '@reforged-faith/shared-contracts';
import { mergeClassNames } from '../utilities/classNames.js';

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
    const localIdx = Math.max(0, spriteIcon.iconIndex - spriteIcon.rangeStart);
    const col = localIdx % spriteIcon.columns;
    const row = Math.floor(localIdx / spriteIcon.columns);
    spriteStyle = {
      width: `${iconPx}px`,
      height: `${iconPx}px`,
      backgroundImage: `url(${spriteIcon.url})`,
      backgroundRepeat: 'no-repeat',
      backgroundSize: `${spriteIcon.columns * iconPx}px auto`,
      backgroundPosition: `-${col * iconPx}px -${row * iconPx}px`,
    };
  }

  return (
    <button
      type="button"
      onClick={onClick}
      disabled={!onClick}
      title={itemName ?? slotLabel ?? 'Empty Slot'}
      aria-label={accessibleName}
      className={mergeClassNames(
        'group relative flex items-center justify-center overflow-hidden rounded-sm p-0 transition-all duration-150',
        sizeClass,
        isEmpty
          ? 'cursor-default'
          : isInteractive
            ? 'cursor-pointer hover:brightness-[1.15]'
            : 'cursor-default',
        className
      )}
      style={{
        backgroundColor: isEmpty ? 'rgba(4, 8, 15, 0.56)' : '#0a1220',
        border: isEmpty
          ? '1px dashed rgba(207, 222, 239, 0.14)'
          : selected
            ? '1px solid var(--rfo-accent-gold, #d8b065)'
            : '1px solid rgba(10, 18, 32, 0.92)',
        boxShadow:
          !isEmpty && selected
            ? '0 0 0 1px rgba(216, 176, 101, 0.72), 0 0 14px rgba(216, 176, 101, 0.42)'
            : undefined,
        cursor: isInteractive ? 'pointer' : 'default',
      }}
    >
      {isEmpty ? (
        <span
          className="px-1 text-center text-[10px] uppercase leading-tight tracking-wider"
          style={{ color: 'var(--rfo-text-muted, #7f93ab)', opacity: 0.52 }}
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
              className="h-full w-full object-contain"
              loading="lazy"
              decoding="async"
            />
          ) : (
            <span
              className="line-clamp-2 px-1 text-center text-[10px] font-medium leading-tight"
              style={{ color: 'var(--rfo-text-primary, #eef5fd)' }}
            >
              {itemName ?? itemCode}
            </span>
          )}

          {gradeHex ? (
            <div
              aria-hidden="true"
              className="pointer-events-none absolute inset-0 z-[5]"
              style={{ boxShadow: `inset 0 0 9px ${gradeHex}38` }}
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
            <span className="pointer-events-none absolute left-0.5 top-0.5 z-10 rounded-[2px] bg-black/75 px-1 py-0 text-[10px] font-bold leading-tight text-[#f0d08c]">
              +{talics.length}
            </span>
          ) : null}

          {quantity !== undefined && quantity > 1 ? (
            <span className="pointer-events-none absolute bottom-0.5 right-0.5 z-10 rounded-[2px] bg-black/75 px-1 py-0 text-[10px] font-semibold leading-tight tabular-nums text-[#eef5fd]">
              {quantity}
            </span>
          ) : null}
        </>
      )}
    </button>
  );
}

export const ItemSlot = React.memo(ItemSlotComponent);
