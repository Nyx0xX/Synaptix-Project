import React from 'react';
import {
  getItemGradeColor,
  ITEM_GRADE_METADATA,
  TALIC_METADATA,
  type ItemCategory,
  type TalicType,
} from '@reforged-faith/shared-contracts';
import { mergeClassNames } from '../utilities/classNames.js';

export interface ItemTooltipProps {
  itemName: string;
  itemCode: string;
  showItemCode?: boolean;
  itemGrade?: number;
  category?: ItemCategory;
  upgradeSlots?: number;
  talics?: readonly TalicType[];
  quantity?: number;
  durability?: number;
  description?: string;
  className?: string;
}

function ItemTooltipComponent({
  itemName,
  itemCode,
  showItemCode = false,
  itemGrade,
  upgradeSlots = 0,
  talics = [],
  quantity,
  durability,
  description,
  className,
}: ItemTooltipProps): React.ReactElement {
  const socketCount = Math.min(7, Math.max(upgradeSlots, talics.length));
  const upgradeLevel = talics.length;
  const effectiveGrade = itemGrade ?? 0;
  const gradeHex = getItemGradeColor(effectiveGrade) ?? '#C8D9FF';
  const gradeMeta = ITEM_GRADE_METADATA[effectiveGrade] ?? ITEM_GRADE_METADATA[0];

  return (
    <div
      className={mergeClassNames(
        'relative z-20 w-72 max-w-full overflow-visible break-words rounded-sm p-4 text-xs shadow-xl',
        className
      )}
      style={{
        backgroundColor: 'var(--rfo-bg-abyss, #04070d)',
        border: gradeHex
          ? `1px solid ${gradeHex}72`
          : '1px solid var(--rfo-border-strong, rgba(216, 176, 101, 0.42))',
        boxShadow: gradeHex
          ? `inset 0 1px 0 rgba(255, 255, 255, 0.06), inset 0 0 20px ${gradeHex}1c, 0 16px 36px rgba(0, 0, 0, 0.52)`
          : 'inset 0 1px 0 rgba(255, 255, 255, 0.06), 0 16px 36px rgba(0, 0, 0, 0.52)',
        color: 'var(--rfo-text-secondary, #d4e2f2)',
      }}
    >
      <div className="flex items-start justify-between gap-2">
        <div className="min-w-0">
          <p
            className="break-words text-sm font-semibold leading-snug"
            style={{
              color:
                gradeHex ??
                (upgradeLevel > 0
                  ? 'var(--rfo-accent-gold, #d8b065)'
                  : 'var(--rfo-text-primary, #eef5fd)'),
              fontFamily: 'var(--rfo-font-display)',
            }}
          >
            {upgradeLevel > 0 ? `+${upgradeLevel} ` : ''}
            {itemName}
          </p>
          {gradeMeta ? (
            <span
              className="mt-1.5 inline-block rounded-sm px-2 py-0.5 text-[11px] font-medium uppercase tracking-wider"
              style={{
                color: gradeMeta.colorHex,
                border: `1px solid ${gradeMeta.colorHex}66`,
                backgroundColor: `${gradeMeta.colorHex}18`,
              }}
            >
              {gradeMeta.name}
            </span>
          ) : null}
          {showItemCode ? (
            <p className="mt-1.5 text-[11px]" style={{ color: 'var(--rfo-text-muted, #93a9c4)' }}>
              Code: {itemCode}
            </p>
          ) : null}
        </div>
        {quantity !== undefined ? (
          <span
            className="shrink-0 rounded-sm px-2 py-0.5 text-[11px] font-medium tabular-nums"
            style={{
              backgroundColor: 'var(--rfo-bg-elevated, #0b1220)',
              border: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
              color: 'var(--rfo-text-primary, #eef5fd)',
            }}
          >
            x{quantity}
          </span>
        ) : null}
      </div>

      {socketCount > 0 ? (
        <div
          className="mt-3 pt-2.5"
          style={{ borderTop: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))' }}
        >
          <p
            className="mb-2 text-[11px] uppercase tracking-[0.14em]"
            style={{ color: 'var(--rfo-text-muted, #93a9c4)' }}
          >
            Talic Sockets ({talics.length}/{socketCount})
          </p>
          <div className="flex flex-wrap items-center gap-1.5">
            {Array.from({ length: socketCount }).map((_, socketIndex) => {
              const talic = talics[socketIndex];
              const talicMeta = talic !== undefined ? TALIC_METADATA[talic] : undefined;
              if (talicMeta) {
                return (
                  <div
                    key={socketIndex}
                    title={talicMeta.name}
                    className="flex h-8 w-8 items-center justify-center rounded-[2px]"
                    style={{
                      background: 'var(--rfo-bg-elevated, rgba(11, 18, 32, 0.94))',
                      border: `1px solid ${talicMeta.colorHex}99`,
                      boxShadow: `inset 0 0 8px ${talicMeta.colorHex}2c`,
                    }}
                  >
                    <img
                      src={talicMeta.iconUrl}
                      alt={talicMeta.name}
                      title={talicMeta.name}
                      width={24}
                      height={24}
                      loading="lazy"
                      decoding="async"
                      className="h-6 w-6 object-contain"
                    />
                  </div>
                );
              }
              return (
                <div
                  key={socketIndex}
                  title="Empty Socket"
                  aria-label="Empty Socket"
                  className="flex h-8 w-8 items-center justify-center rounded-[2px]"
                  style={{
                    background: 'var(--rfo-bg-abyss, rgba(4, 7, 13, 0.88))',
                    border: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.2))',
                    boxShadow: 'inset 0 1px 4px rgba(0, 0, 0, 0.75)',
                  }}
                >
                  <svg
                    aria-hidden="true"
                    viewBox="0 0 16 16"
                    className="h-3.5 w-3.5"
                    fill="none"
                  >
                    <polygon
                      points="8,2 14,8 8,14 2,8"
                      stroke="rgba(207, 222, 239, 0.3)"
                      strokeWidth="1.25"
                    />
                  </svg>
                </div>
              );
            })}
          </div>
        </div>
      ) : null}

      {durability !== undefined ? (
        <p className="mt-2.5 text-[11px]" style={{ color: 'var(--rfo-text-muted, #93a9c4)' }}>
          Durability: {durability}
        </p>
      ) : null}

      {description ? (
        <p
          className="mt-2.5 pt-2.5 text-xs leading-relaxed"
          style={{
            borderTop: '1px solid var(--rfo-border-hairline, rgba(207, 222, 239, 0.14))',
            color: 'var(--rfo-text-secondary, #d4e2f2)',
          }}
        >
          {description}
        </p>
      ) : null}
    </div>
  );
}

export const ItemTooltip = React.memo(ItemTooltipComponent);
