import React, { useEffect, useRef, useState } from 'react';
import {
  ItemCategory,
  type CatalogSearchItem,
  type ItemSpriteDescriptor,
} from '@reforged-faith/shared-contracts';
import { apiClient } from '../../../configuration/apiClient.js';

export function formatCatalogCategory(category: ItemCategory | number | string): string {
  if (typeof category === 'number') {
    const rawName = ItemCategory[category];
    if (typeof rawName === 'string') {
      return rawName
        .toLowerCase()
        .split('_')
        .map((part) => part.charAt(0).toUpperCase() + part.slice(1))
        .join(' ');
    }
    return `Cat #${category}`;
  }
  return String(category)
    .toLowerCase()
    .split('_')
    .map((part) => part.charAt(0).toUpperCase() + part.slice(1))
    .join(' ');
}

const DEFAULT_CATALOG_COUNT = 72_831;

type CatalogSearchResponse =
  | CatalogSearchItem[]
  | {
      items?: CatalogSearchItem[];
      totalCatalogCount?: number;
    };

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

function buildSpriteCropStyle(
  spriteIcon: ItemSpriteDescriptor | undefined,
  tilePx: number
): React.CSSProperties | null {
  if (!spriteIcon || !spriteIcon.url || spriteIcon.columns <= 0) {
    return null;
  }
  const safeBackgroundUrl = toSafeCssUrl(spriteIcon.url);
  if (!safeBackgroundUrl) {
    return null;
  }
  const localIdx = Math.max(0, spriteIcon.iconIndex - spriteIcon.rangeStart);
  const col = localIdx % spriteIcon.columns;
  const row = Math.floor(localIdx / spriteIcon.columns);
  return {
    width: `${tilePx}px`,
    height: `${tilePx}px`,
    backgroundImage: safeBackgroundUrl,
    backgroundRepeat: 'no-repeat',
    backgroundSize: `${spriteIcon.columns * tilePx}px auto`,
    backgroundPosition: `-${col * tilePx}px -${row * tilePx}px`,
  };
}

export function CatalogSpriteThumb({
  item,
  tilePx = 36,
  borderColor,
}: {
  item: CatalogSearchItem;
  tilePx?: number;
  borderColor?: string;
}): React.ReactElement {
  const spriteStyle = buildSpriteCropStyle(item.spriteIcon, tilePx);
  const resolvedBorder = borderColor ?? 'rgba(216, 176, 101, 0.32)';

  return (
    <span
      style={{
        position: 'relative',
        width: `${tilePx}px`,
        height: `${tilePx}px`,
        flex: `0 0 ${tilePx}px`,
        overflow: 'hidden',
        border: `1px solid ${resolvedBorder}`,
        boxShadow: borderColor ? `0 0 10px ${borderColor}33` : undefined,
        background: 'rgba(4, 8, 15, 0.92)',
        display: 'grid',
        placeItems: 'center',
      }}
      aria-hidden="true"
    >
      {spriteStyle ? (
        <span style={{ display: 'block', ...spriteStyle }} />
      ) : (
        <span
          style={{
            fontSize: '10px',
            letterSpacing: '0.08em',
            color: borderColor ?? 'var(--cora-gold)',
            textTransform: 'uppercase',
          }}
        >
          {item.code.slice(0, 3)}
        </span>
      )}
    </span>
  );
}

export interface CatalogItemAutocompleteProps {
  id: string;
  label: string;
  searchLabel: string;
  value: string;
  onChange: (nextCode: string, selectedItem?: CatalogSearchItem) => void;
  onSelectItem?: (item: CatalogSearchItem) => void;
  onCatalogCountChange?: (totalCatalogCount: number) => void;
  placeholder?: string;
  searchPlaceholder?: string;
  required?: boolean;
}

export function CatalogItemAutocomplete({
  id,
  label,
  searchLabel,
  value,
  onChange,
  onSelectItem,
  onCatalogCountChange,
  placeholder = 'e.g. iwstf65',
  searchPlaceholder,
  required = false,
}: CatalogItemAutocompleteProps): React.ReactElement {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const requestSeqRef = useRef(0);
  const lastNotifiedCodeRef = useRef<string | null>(null);
  const valueRef = useRef(value);
  valueRef.current = value;
  const onSelectItemRef = useRef(onSelectItem);
  onSelectItemRef.current = onSelectItem;

  const [searchTerm, setSearchTerm] = useState('');
  const [activeQuery, setActiveQuery] = useState('');
  const [results, setResults] = useState<CatalogSearchItem[]>([]);
  const [totalCatalogCount, setTotalCatalogCount] = useState<number>(DEFAULT_CATALOG_COUNT);
  const [loading, setLoading] = useState(false);
  const [open, setOpen] = useState(false);
  const [highlightedIndex, setHighlightedIndex] = useState<number>(-1);
  const [selectedItem, setSelectedItem] = useState<CatalogSearchItem | null>(null);

  const formattedCatalogCount = totalCatalogCount.toLocaleString('en-US');
  const resolvedSearchPlaceholder =
    searchPlaceholder ??
    `Search ${formattedCatalogCount} AoP 4.15 items by name or code (min 2 chars)...`;

  useEffect(() => {
    const handlePointerDown = (event: MouseEvent): void => {
      if (containerRef.current && !containerRef.current.contains(event.target as Node)) {
        setOpen(false);
      }
    };
    document.addEventListener('mousedown', handlePointerDown);
    return () => document.removeEventListener('mousedown', handlePointerDown);
  }, []);

  useEffect(() => {
    const q = activeQuery.trim();
    if (q.length < 2) {
      setResults([]);
      setLoading(false);
      setOpen(false);
      return;
    }

    const seq = ++requestSeqRef.current;
    const controller = new AbortController();
    setLoading(true);

    const timer = window.setTimeout(async () => {
      try {
        const response = await apiClient.get<CatalogSearchResponse>(
          '/administration/catalog/items',
          {
            query: { q, limit: 12 },
            signal: controller.signal,
          }
        );
        if (requestSeqRef.current !== seq || controller.signal.aborted) return;

        let nextItems: CatalogSearchItem[] = [];
        if (Array.isArray(response)) {
          nextItems = response;
        } else if (response && typeof response === 'object') {
          if (Array.isArray(response.items)) {
            nextItems = response.items;
          }
          if (
            typeof response.totalCatalogCount === 'number' &&
            Number.isFinite(response.totalCatalogCount) &&
            response.totalCatalogCount > 0
          ) {
            const normalizedCount = Math.trunc(response.totalCatalogCount);
            setTotalCatalogCount(normalizedCount);
            onCatalogCountChange?.(normalizedCount);
          }
        }

        setResults(nextItems);
        setHighlightedIndex(nextItems.length > 0 ? 0 : -1);
        setOpen(true);

        const currentCode = valueRef.current.trim().toLowerCase();
        if (currentCode.length >= 2) {
          const exactMatch = nextItems.find(
            (candidate) => candidate.code.toLowerCase() === currentCode
          );
          if (exactMatch && lastNotifiedCodeRef.current?.toLowerCase() !== exactMatch.code.toLowerCase()) {
            lastNotifiedCodeRef.current = exactMatch.code;
            setSelectedItem(exactMatch);
            onSelectItemRef.current?.(exactMatch);
          }
        }
      } catch {
        if (requestSeqRef.current !== seq || controller.signal.aborted) return;
        setResults([]);
        setOpen(true);
      } finally {
        if (requestSeqRef.current === seq && !controller.signal.aborted) {
          setLoading(false);
        }
      }
    }, 200);

    return () => {
      window.clearTimeout(timer);
      controller.abort();
    };
  }, [activeQuery, onCatalogCountChange]);

  const selectCatalogItem = (item: CatalogSearchItem): void => {
    lastNotifiedCodeRef.current = item.code;
    onChange(item.code, item);
    onSelectItem?.(item);
    setSelectedItem(item);
    setSearchTerm('');
    setActiveQuery('');
    setOpen(false);
  };

  const handleKeyDown = (event: React.KeyboardEvent<HTMLInputElement>): void => {
    if (!open) return;
    if (event.key === 'Escape') {
      event.preventDefault();
      setOpen(false);
      return;
    }
    if (event.key === 'ArrowDown' && results.length > 0) {
      event.preventDefault();
      setHighlightedIndex((prev) => (prev + 1) % results.length);
      return;
    }
    if (event.key === 'ArrowUp' && results.length > 0) {
      event.preventDefault();
      setHighlightedIndex((prev) => (prev <= 0 ? results.length - 1 : prev - 1));
      return;
    }
    if (event.key === 'Enter' && highlightedIndex >= 0 && results[highlightedIndex]) {
      event.preventDefault();
      selectCatalogItem(results[highlightedIndex]!);
    }
  };

  const searchInputId = `${id}-catalog-search`;
  const listboxId = `${id}-catalog-listbox`;

  return (
    <div ref={containerRef} style={{ position: 'relative' }}>
      <div
        style={{
          display: 'flex',
          justifyContent: 'space-between',
          alignItems: 'baseline',
          gap: '8px',
          marginTop: '18px',
          marginBottom: '8px',
        }}
      >
        <label htmlFor={searchInputId} style={{ margin: 0 }}>
          {searchLabel}
        </label>
        <span
          style={{
            fontSize: '11px',
            letterSpacing: '0.12em',
            textTransform: 'uppercase',
            color: 'var(--cora-gold)',
          }}
        >
          {loading ? 'Searching…' : `${formattedCatalogCount} Relics`}
        </span>
      </div>

      <input
        id={searchInputId}
        type="search"
        role="combobox"
        aria-expanded={open}
        aria-controls={listboxId}
        aria-autocomplete="list"
        value={searchTerm}
        placeholder={resolvedSearchPlaceholder}
        onChange={(e) => {
          const next = e.target.value;
          setSearchTerm(next);
          setActiveQuery(next);
        }}
        onFocus={() => {
          if (searchTerm.trim().length >= 2) {
            setActiveQuery(searchTerm);
            setOpen(true);
          }
        }}
        onKeyDown={handleKeyDown}
        autoComplete="off"
      />

      {selectedItem && selectedItem.code === value ? (
        <div
          style={{
            marginTop: '8px',
            padding: '10px 12px',
            border: '1px solid rgba(216, 176, 101, 0.35)',
            background: 'rgba(216, 176, 101, 0.06)',
            display: 'flex',
            alignItems: 'center',
            gap: '12px',
          }}
        >
          <CatalogSpriteThumb item={selectedItem} />
          <div style={{ minWidth: 0, flex: 1 }}>
            <div
              style={{
                fontSize: '14px',
                color: 'var(--frost-100)',
                fontWeight: 500,
                whiteSpace: 'nowrap',
                overflow: 'hidden',
                textOverflow: 'ellipsis',
              }}
            >
              {selectedItem.name}
            </div>
            <div style={{ fontSize: '12px', color: 'var(--frost-400)', marginTop: '2px' }}>
              <span style={{ color: 'var(--cora-gold)' }}>{selectedItem.code}</span> ·{' '}
              {formatCatalogCategory(selectedItem.category)}
              {selectedItem.level > 0 ? ` · Lv.${selectedItem.level}` : ''}
            </div>
          </div>
          {!required ? (
            <button
              type="button"
              onClick={() => {
                lastNotifiedCodeRef.current = null;
                setSelectedItem(null);
                onChange('');
              }}
              style={{
                background: 'none',
                border: '1px solid var(--rule-strong)',
                color: 'var(--frost-400)',
                padding: '5px 10px',
                fontSize: '11px',
                letterSpacing: '0.1em',
                textTransform: 'uppercase',
                cursor: 'pointer',
              }}
            >
              Clear
            </button>
          ) : null}
        </div>
      ) : null}

      <label htmlFor={id}>{label}</label>
      <input
        id={id}
        type="text"
        required={required}
        value={value}
        placeholder={placeholder}
        autoComplete="off"
        onChange={(e) => {
          const next = e.target.value;
          onChange(next);
          if (selectedItem && selectedItem.code !== next) {
            setSelectedItem(null);
          }
          if (lastNotifiedCodeRef.current && lastNotifiedCodeRef.current.toLowerCase() !== next.trim().toLowerCase()) {
            lastNotifiedCodeRef.current = null;
          }
          setActiveQuery(next);
        }}
        onKeyDown={handleKeyDown}
      />

      {open && activeQuery.trim().length >= 2 ? (
        <div
          id={listboxId}
          role="listbox"
          aria-label={`${formattedCatalogCount}-Item Catalog Results`}
          style={{
            position: 'absolute',
            left: 0,
            right: 0,
            top: '100%',
            marginTop: '4px',
            zIndex: 45,
            maxHeight: '320px',
            overflowY: 'auto',
            border: '1px solid rgba(216, 176, 101, 0.45)',
            background: 'rgba(6, 11, 19, 0.98)',
            boxShadow: '0 20px 52px rgba(0, 0, 0, 0.82)',
          }}
        >
          {results.length === 0 && !loading ? (
            <div
              style={{
                padding: '14px 16px',
                fontSize: '13px',
                color: 'var(--frost-400)',
              }}
            >
              No matching RF AoP 4.15 items found for &ldquo;{activeQuery.trim()}&rdquo;.
            </div>
          ) : (
            results.map((item, index) => {
              const isHighlighted = index === highlightedIndex;
              return (
                <button
                  key={`${item.id}-${item.code}`}
                  type="button"
                  role="option"
                  aria-selected={isHighlighted}
                  onMouseEnter={() => setHighlightedIndex(index)}
                  onClick={() => selectCatalogItem(item)}
                  style={{
                    width: '100%',
                    display: 'flex',
                    alignItems: 'center',
                    gap: '12px',
                    padding: '10px 14px',
                    border: 0,
                    borderBottom: '1px solid var(--rule)',
                    background: isHighlighted ? 'rgba(216, 176, 101, 0.11)' : 'transparent',
                    color: 'var(--frost-100)',
                    textAlign: 'left',
                    cursor: 'pointer',
                  }}
                >
                  <CatalogSpriteThumb item={item} />
                  <span style={{ minWidth: 0, flex: 1 }}>
                    <strong
                      style={{
                        display: 'block',
                        fontSize: '14px',
                        fontWeight: 500,
                        color: 'var(--frost-100)',
                        whiteSpace: 'nowrap',
                        overflow: 'hidden',
                        textOverflow: 'ellipsis',
                      }}
                    >
                      {item.name}
                    </strong>
                    <span
                      style={{
                        display: 'flex',
                        alignItems: 'center',
                        gap: '8px',
                        marginTop: '3px',
                        fontSize: '12px',
                        color: 'var(--frost-400)',
                      }}
                    >
                      <code style={{ color: 'var(--cora-gold)', fontFamily: 'var(--tech)' }}>
                        {item.code}
                      </code>
                      {item.level > 0 ? <span>Lv.{item.level}</span> : null}
                      {item.raceCode ? <span>{item.raceCode}</span> : null}
                    </span>
                  </span>
                  <span className="cp-badge is-gold" style={{ flexShrink: 0 }}>
                    {formatCatalogCategory(item.category)}
                  </span>
                </button>
              );
            })
          )}
        </div>
      ) : null}
    </div>
  );
}
