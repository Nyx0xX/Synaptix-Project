import React, { useEffect, useId, useMemo, useRef, useState } from 'react';
import { ItemCategory, TALIC_METADATA, TalicType } from '@reforged-faith/shared-contracts';

export const NO_UPGRADE_BITMASK = 0x0fffffff;

export const ALL_TALIC_TYPES: readonly TalicType[] = [
  TalicType.KEEN,
  TalicType.DESTRUCTION,
  TalicType.DARKNESS,
  TalicType.CHAOS,
  TalicType.HATRED,
  TalicType.FAVOR,
  TalicType.WISDOM,
  TalicType.SACRED_FIRE,
  TalicType.BELIEF,
  TalicType.GUARD,
  TalicType.GLORY,
  TalicType.GRACE,
  TalicType.MERCY,
  TalicType.IGNORANT,
] as const;

export function getTalicDisplayName(talic: TalicType): string {
  const meta = TALIC_METADATA[talic];
  if (!meta) return `Talic #${talic}`;
  return meta.name.replace(/\s+Talic$/i, '');
}

/**
 * Pure client-side mirror of backend `encodeTalicBitmask(upgradeSlots, talics)`.
 * - `upgradeSlots === 0` -> `0x0fffffff` (268435455)
 * - otherwise `(upgradeSlots << 28) | sum(nibble_i << (i * 4)) >>> 0`
 *   where filled sockets = `0..13` and empty/unopened sockets = `0xF`.
 */
export function encodeTalicBitmaskClient(
  upgradeSlots: number,
  talics: readonly TalicType[]
): number {
  const clampedSlots = Math.max(0, Math.min(7, Math.trunc(upgradeSlots)));
  if (clampedSlots === 0) {
    return NO_UPGRADE_BITMASK;
  }

  let bitmask = (clampedSlots & 0xf) << 28;
  for (let i = 0; i < 7; i += 1) {
    const talic = i < talics.length ? talics[i] : undefined;
    const nibble =
      i < clampedSlots && talic !== undefined && talic >= 0 && talic <= 13
        ? talic & 0xf
        : 0xf;
    bitmask |= (nibble & 0xf) << (i * 4);
  }
  return bitmask >>> 0;
}

export function formatTalicBitmaskHex(bitmask: number): string {
  return `0x${(bitmask >>> 0).toString(16).padStart(8, '0')}`;
}

export function summarizeTalics(upgradeSlots: number, talics: readonly TalicType[]): string {
  const clampedSlots = Math.max(0, Math.min(7, Math.trunc(upgradeSlots)));
  const effectiveTalics = talics.slice(0, clampedSlots);

  if (clampedSlots === 0) {
    return 'Clean (+0)';
  }
  if (effectiveTalics.length === 0) {
    return `+0 (${clampedSlots}-Slot Clean)`;
  }

  const counts = new Map<TalicType, number>();
  for (const t of effectiveTalics) {
    counts.set(t, (counts.get(t) ?? 0) + 1);
  }

  const levelPrefix = `+${effectiveTalics.length}`;
  if (counts.size === 1) {
    const onlyTalic = effectiveTalics[0]!;
    return `${levelPrefix} ${getTalicDisplayName(onlyTalic)}`;
  }

  const entries = Array.from(counts.entries());
  const breakdown = entries
    .map(([t, count]) =>
      entries.length <= 2
        ? `${count} ${getTalicDisplayName(t)}`
        : `${count} ${TALIC_METADATA[t]?.shortCode ?? t}`
    )
    .join(' + ');

  return `${levelPrefix} (${breakdown})`;
}

export function isEquipmentCategory(category: number | null | undefined): boolean {
  return typeof category === 'number' && Number.isFinite(category) && category >= 0 && category <= 9;
}

export interface CategoryUpgradeSuggestion {
  upgradeSlots: number;
  talics: TalicType[];
  primaryTalic: TalicType;
  label: string;
}

export function getSuggestedUpgradeForCategory(
  category: number | null | undefined
): CategoryUpgradeSuggestion {
  if (category === ItemCategory.CLOAK) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.CHAOS),
      primaryTalic: TalicType.CHAOS,
      label: '+7 Chaos (Cloak/Booster)',
    };
  }
  if (category === ItemCategory.WEAPON) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.KEEN),
      primaryTalic: TalicType.KEEN,
      label: '+7 Keen (Weapon)',
    };
  }
  if (
    category === ItemCategory.UPPER_ARMOR ||
    category === ItemCategory.LOWER_ARMOR ||
    category === ItemCategory.SHIELD
  ) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.FAVOR),
      primaryTalic: TalicType.FAVOR,
      label: '+7 Favor (Armor/Shield)',
    };
  }
  if (category === ItemCategory.GLOVES) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.GRACE),
      primaryTalic: TalicType.GRACE,
      label: '+7 Grace (Gloves)',
    };
  }
  if (category === ItemCategory.SHOES) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.MERCY),
      primaryTalic: TalicType.MERCY,
      label: '+7 Mercy (Shoes)',
    };
  }
  if (category === ItemCategory.HELMET) {
    return {
      upgradeSlots: 7,
      talics: Array.from({ length: 7 }, () => TalicType.WISDOM),
      primaryTalic: TalicType.WISDOM,
      label: '+7 Wisdom (Helmet)',
    };
  }
  return {
    upgradeSlots: 0,
    talics: [],
    primaryTalic: TalicType.KEEN,
    label: 'Clean (+0)',
  };
}

export function parseTalicsJson(raw: string | undefined | null): TalicType[] {
  if (!raw || typeof raw !== 'string') return [];
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!Array.isArray(parsed)) return [];
    const valid: TalicType[] = [];
    for (const entry of parsed) {
      if (typeof entry === 'number' && Number.isInteger(entry) && entry >= 0 && entry <= 13) {
        valid.push(entry as TalicType);
      }
      if (valid.length >= 7) break;
    }
    return valid;
  } catch {
    return [];
  }
}

interface QuickPreset {
  id: string;
  label: string;
  hint: string;
  upgradeSlots: number;
  talics: TalicType[];
  accentHex?: string;
  primaryTalic?: TalicType;
  iconUrl?: string;
}

const QUICK_PRESETS: readonly QuickPreset[] = [
  {
    id: 'clean-0',
    label: 'Clean (+0)',
    hint: '0 slots · 0x0fffffff',
    upgradeSlots: 0,
    talics: [],
  },
  {
    id: 'clean-7',
    label: '7-Slot Clean',
    hint: '7 empty sockets · 0x7fffffff',
    upgradeSlots: 7,
    talics: [],
  },
  {
    id: 'chaos-7',
    label: '+7 Chaos',
    hint: 'Cloak / Booster · 0x73333333',
    upgradeSlots: 7,
    talics: Array.from({ length: 7 }, () => TalicType.CHAOS),
    accentHex: TALIC_METADATA[TalicType.CHAOS].colorHex,
    primaryTalic: TalicType.CHAOS,
    iconUrl: TALIC_METADATA[TalicType.CHAOS].iconUrl,
  },
  {
    id: 'favor-7',
    label: '+7 Favor',
    hint: 'Armor / Shield · 0x75555555',
    upgradeSlots: 7,
    talics: Array.from({ length: 7 }, () => TalicType.FAVOR),
    accentHex: TALIC_METADATA[TalicType.FAVOR].colorHex,
    primaryTalic: TalicType.FAVOR,
    iconUrl: TALIC_METADATA[TalicType.FAVOR].iconUrl,
  },
  {
    id: 'keen-7',
    label: '+7 Keen',
    hint: 'Weapon · 0x70000000',
    upgradeSlots: 7,
    talics: Array.from({ length: 7 }, () => TalicType.KEEN),
    accentHex: TALIC_METADATA[TalicType.KEEN].colorHex,
    primaryTalic: TalicType.KEEN,
    iconUrl: TALIC_METADATA[TalicType.KEEN].iconUrl,
  },
  {
    id: 'grace-7',
    label: '+7 Grace',
    hint: 'Gloves / Accuracy · 0x7bbbbbbb',
    upgradeSlots: 7,
    talics: Array.from({ length: 7 }, () => TalicType.GRACE),
    accentHex: TALIC_METADATA[TalicType.GRACE].colorHex,
    primaryTalic: TalicType.GRACE,
    iconUrl: TALIC_METADATA[TalicType.GRACE].iconUrl,
  },
  {
    id: 'mercy-7',
    label: '+7 Mercy',
    hint: 'Shoes / Dodge · 0x7ccccccc',
    upgradeSlots: 7,
    talics: Array.from({ length: 7 }, () => TalicType.MERCY),
    accentHex: TALIC_METADATA[TalicType.MERCY].colorHex,
    primaryTalic: TalicType.MERCY,
    iconUrl: TALIC_METADATA[TalicType.MERCY].iconUrl,
  },
];

function isSameTalicConfig(
  slotsA: number,
  talicsA: readonly TalicType[],
  slotsB: number,
  talicsB: readonly TalicType[]
): boolean {
  if (slotsA !== slotsB || talicsA.length !== talicsB.length) return false;
  for (let i = 0; i < talicsA.length; i += 1) {
    if (talicsA[i] !== talicsB[i]) return false;
  }
  return true;
}

export interface TalicUpgradeBuilderProps {
  upgradeSlots: number;
  talics: TalicType[];
  itemCategory?: number | null;
  compact?: boolean;
  onChange: (next: { upgradeSlots: number; talics: TalicType[] }) => void;
}

export function TalicUpgradeBuilder({
  upgradeSlots,
  talics,
  itemCategory,
  compact = false,
  onChange,
}: TalicUpgradeBuilderProps): React.ReactElement {
  const baseId = useId();
  const rootRef = useRef<HTMLDivElement | null>(null);

  const clampedSlots = Math.max(0, Math.min(7, Math.trunc(upgradeSlots)));
  const normalizedTalics = useMemo(
    () => talics.slice(0, clampedSlots),
    [talics, clampedSlots]
  );

  const [primaryTalic, setPrimaryTalic] = useState<TalicType>(() => {
    if (normalizedTalics.length > 0) return normalizedTalics[0]!;
    return getSuggestedUpgradeForCategory(itemCategory).primaryTalic;
  });
  const [editingSlotIndex, setEditingSlotIndex] = useState<number | null>(null);

  // Sync primaryTalic when itemCategory changes and slots are empty, or when uniform talics change externally
  useEffect(() => {
    if (normalizedTalics.length > 0) {
      const first = normalizedTalics[0]!;
      if (normalizedTalics.every((t) => t === first)) {
        setPrimaryTalic(first);
      }
    } else if (itemCategory !== undefined && itemCategory !== null) {
      const suggested = getSuggestedUpgradeForCategory(itemCategory);
      setPrimaryTalic(suggested.primaryTalic);
    }
  }, [itemCategory, normalizedTalics]);

  // Close slot popover if editingSlotIndex becomes out of range or on Escape / outside click
  useEffect(() => {
    if (editingSlotIndex !== null && editingSlotIndex >= normalizedTalics.length) {
      setEditingSlotIndex(null);
    }
  }, [editingSlotIndex, normalizedTalics.length]);

  useEffect(() => {
    if (editingSlotIndex === null) return;
    const handlePointerDown = (event: MouseEvent): void => {
      if (rootRef.current && !rootRef.current.contains(event.target as Node)) {
        setEditingSlotIndex(null);
      }
    };
    const handleKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        setEditingSlotIndex(null);
      }
    };
    document.addEventListener('mousedown', handlePointerDown);
    document.addEventListener('keydown', handleKeyDown);
    return () => {
      document.removeEventListener('mousedown', handlePointerDown);
      document.removeEventListener('keydown', handleKeyDown);
    };
  }, [editingSlotIndex]);

  const bitmask = encodeTalicBitmaskClient(clampedSlots, normalizedTalics);
  const bitmaskHex = formatTalicBitmaskHex(bitmask);
  const summaryText = summarizeTalics(clampedSlots, normalizedTalics);
  const primaryMeta = TALIC_METADATA[primaryTalic] ?? TALIC_METADATA[TalicType.KEEN];

  const handleSetTotalSockets = (nextSlots: number): void => {
    const safeSlots = Math.max(0, Math.min(7, nextSlots));
    setEditingSlotIndex(null);
    onChange({
      upgradeSlots: safeSlots,
      talics: normalizedTalics.slice(0, safeSlots),
    });
  };

  const handleSetUpgradeLevel = (nextLevel: number): void => {
    const safeLevel = Math.max(0, Math.min(clampedSlots, nextLevel));
    setEditingSlotIndex(null);
    if (safeLevel <= normalizedTalics.length) {
      onChange({
        upgradeSlots: clampedSlots,
        talics: normalizedTalics.slice(0, safeLevel),
      });
      return;
    }
    const extraCount = safeLevel - normalizedTalics.length;
    onChange({
      upgradeSlots: clampedSlots,
      talics: [
        ...normalizedTalics,
        ...Array.from({ length: extraCount }, () => primaryTalic),
      ],
    });
  };

  const handleApplyPreset = (preset: QuickPreset): void => {
    setEditingSlotIndex(null);
    if (preset.primaryTalic !== undefined) {
      setPrimaryTalic(preset.primaryTalic);
    }
    onChange({
      upgradeSlots: preset.upgradeSlots,
      talics: [...preset.talics],
    });
  };

  const handleFillAllSlots = (): void => {
    const targetSlots = clampedSlots > 0 ? clampedSlots : 7;
    setEditingSlotIndex(null);
    onChange({
      upgradeSlots: targetSlots,
      talics: Array.from({ length: targetSlots }, () => primaryTalic),
    });
  };

  const handleSocketClick = (slotIndex: number): void => {
    if (slotIndex >= clampedSlots) {
      return;
    }
    if (slotIndex < normalizedTalics.length) {
      setEditingSlotIndex((prev) => (prev === slotIndex ? null : slotIndex));
      return;
    }
    // Empty open socket: fill up through slotIndex with primaryTalic (contiguous RF bitmask)
    const fillCount = slotIndex - normalizedTalics.length + 1;
    setEditingSlotIndex(null);
    onChange({
      upgradeSlots: clampedSlots,
      talics: [
        ...normalizedTalics,
        ...Array.from({ length: fillCount }, () => primaryTalic),
      ],
    });
  };

  const handleAssignSlotTalic = (slotIndex: number, nextTalic: TalicType): void => {
    if (slotIndex < 0 || slotIndex >= normalizedTalics.length) return;
    const next = [...normalizedTalics];
    next[slotIndex] = nextTalic;
    onChange({
      upgradeSlots: clampedSlots,
      talics: next,
    });
    setEditingSlotIndex(null);
  };

  const handleClearFromSlot = (slotIndex: number): void => {
    if (slotIndex < 0 || slotIndex >= normalizedTalics.length) return;
    onChange({
      upgradeSlots: clampedSlots,
      talics: normalizedTalics.slice(0, slotIndex),
    });
    setEditingSlotIndex(null);
  };

  const pad = compact ? '10px 12px' : '14px 16px';
  const sectionGap = compact ? '10px' : '13px';

  return (
    <section
      ref={rootRef}
      aria-label="RF Online Talic Upgrade Builder"
      style={{
        marginTop: compact ? '12px' : '16px',
        padding: pad,
        border: '1px solid rgba(216, 176, 101, 0.34)',
        background: 'var(--panel, rgba(7, 12, 21, 0.72))',
        display: 'grid',
        gap: sectionGap,
      }}
    >
      {/* Header */}
      <div
        style={{
          display: 'flex',
          justifyContent: 'space-between',
          alignItems: 'center',
          flexWrap: 'wrap',
          gap: '8px',
        }}
      >
        <span
          style={{
            fontSize: compact ? '10px' : '11px',
            letterSpacing: '0.16em',
            textTransform: 'uppercase',
            color: 'var(--cora-gold)',
            fontWeight: 600,
          }}
        >
          Talic Upgrade Forge (+0..+7)
        </span>
        <span
          className={`cp-badge${normalizedTalics.length > 0 ? ' is-gold' : ''}`}
          style={{ fontSize: '10.5px', padding: '2px 8px' }}
        >
          {summaryText} · {normalizedTalics.length}/{clampedSlots} slots
        </span>
      </div>

      {/* Quick Presets Row */}
      <div>
        <div
          style={{
            fontSize: '10px',
            letterSpacing: '0.12em',
            textTransform: 'uppercase',
            color: 'var(--frost-400)',
            marginBottom: '6px',
          }}
        >
          Quick Presets
        </div>
        <div
          role="group"
          aria-label="Talic upgrade quick presets"
          style={{
            display: 'flex',
            flexWrap: 'wrap',
            gap: '6px',
          }}
        >
          {QUICK_PRESETS.map((preset) => {
            const isActive = isSameTalicConfig(
              clampedSlots,
              normalizedTalics,
              preset.upgradeSlots,
              preset.talics
            );
            return (
              <button
                key={preset.id}
                type="button"
                title={preset.hint}
                aria-pressed={isActive}
                onClick={() => handleApplyPreset(preset)}
                style={{
                  display: 'inline-flex',
                  alignItems: 'center',
                  gap: '5px',
                  padding: compact ? '4px 8px' : '5px 10px',
                  border: isActive
                    ? `1px solid ${preset.accentHex ?? 'var(--cora-gold)'}`
                    : '1px solid var(--rule-strong)',
                  background: isActive
                    ? 'rgba(216, 176, 101, 0.16)'
                    : 'rgba(255, 255, 255, 0.03)',
                  color: isActive ? 'var(--frost-100)' : 'var(--frost-200)',
                  fontSize: compact ? '10.5px' : '11.5px',
                  fontFamily: 'var(--tech)',
                  letterSpacing: '0.03em',
                  cursor: 'pointer',
                  transition: 'border-color 140ms ease, background 140ms ease',
                }}
              >
                {preset.iconUrl ? (
                  <img
                    src={preset.iconUrl}
                    alt=""
                    aria-hidden="true"
                    width={14}
                    height={14}
                    style={{ display: 'block', objectFit: 'contain' }}
                  />
                ) : null}
                <span>{preset.label}</span>
              </button>
            );
          })}
        </div>
      </div>

      {/* Total Sockets (0-7) + Upgrade Level (+0..+Total) Pill Bars */}
      <div
        style={{
          display: 'grid',
          gridTemplateColumns: compact ? '1fr' : 'repeat(auto-fit, minmax(195px, 1fr))',
          gap: '10px',
        }}
      >
        <div>
          <div
            style={{
              fontSize: '10px',
              letterSpacing: '0.12em',
              textTransform: 'uppercase',
              color: 'var(--frost-400)',
              marginBottom: '6px',
            }}
          >
            Total Sockets (0–7)
          </div>
          <div
            role="radiogroup"
            aria-label="Total upgrade sockets"
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(8, minmax(0, 1fr))',
              gap: '4px',
            }}
          >
            {[0, 1, 2, 3, 4, 5, 6, 7].map((count) => {
              const active = clampedSlots === count;
              return (
                <button
                  key={count}
                  type="button"
                  role="radio"
                  aria-checked={active}
                  aria-label={`${count} total sockets`}
                  onClick={() => handleSetTotalSockets(count)}
                  style={{
                    padding: compact ? '5px 0' : '6px 0',
                    border: active
                      ? '1px solid var(--cora-gold)'
                      : '1px solid var(--rule)',
                    background: active
                      ? 'rgba(216, 176, 101, 0.2)'
                      : 'rgba(4, 7, 13, 0.65)',
                    color: active ? 'var(--cora-gold)' : 'var(--frost-200)',
                    fontSize: '11.5px',
                    fontWeight: active ? 600 : 400,
                    fontFamily: 'var(--tech)',
                    cursor: 'pointer',
                  }}
                >
                  {count}
                </button>
              );
            })}
          </div>
        </div>

        <div>
          <div
            style={{
              fontSize: '10px',
              letterSpacing: '0.12em',
              textTransform: 'uppercase',
              color: 'var(--frost-400)',
              marginBottom: '6px',
            }}
          >
            Upgrade Level (+0..+{clampedSlots})
          </div>
          <div
            role="radiogroup"
            aria-label="Upgrade level"
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(8, minmax(0, 1fr))',
              gap: '4px',
            }}
          >
            {[0, 1, 2, 3, 4, 5, 6, 7].map((level) => {
              const disabled = level > clampedSlots;
              const active = !disabled && normalizedTalics.length === level;
              return (
                <button
                  key={level}
                  type="button"
                  role="radio"
                  aria-checked={active}
                  aria-label={`Upgrade level +${level}`}
                  disabled={disabled}
                  onClick={() => handleSetUpgradeLevel(level)}
                  style={{
                    padding: compact ? '5px 0' : '6px 0',
                    border: active
                      ? `1px solid ${primaryMeta.colorHex}`
                      : '1px solid var(--rule)',
                    background: active
                      ? 'rgba(216, 176, 101, 0.18)'
                      : disabled
                        ? 'rgba(4, 7, 13, 0.25)'
                        : 'rgba(4, 7, 13, 0.65)',
                    color: disabled
                      ? 'var(--frost-600)'
                      : active
                        ? 'var(--frost-100)'
                        : 'var(--frost-200)',
                    opacity: disabled ? 0.35 : 1,
                    fontSize: '11.5px',
                    fontWeight: active ? 600 : 400,
                    fontFamily: 'var(--tech)',
                    cursor: disabled ? 'not-allowed' : 'pointer',
                  }}
                >
                  +{level}
                </button>
              );
            })}
          </div>
        </div>
      </div>

      {/* Primary Talic Selector + Fill All Button */}
      <div>
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            gap: '8px',
            marginBottom: '6px',
            flexWrap: 'wrap',
          }}
        >
          <label
            htmlFor={`${baseId}-primary-talic`}
            style={{
              margin: 0,
              fontSize: '10px',
              letterSpacing: '0.12em',
              textTransform: 'uppercase',
              color: 'var(--frost-400)',
            }}
          >
            Primary Talic (All 14 AoP 4.15 Talics)
          </label>
          <button
            type="button"
            onClick={handleFillAllSlots}
            style={{
              display: 'inline-flex',
              alignItems: 'center',
              gap: '6px',
              padding: '4px 10px',
              border: `1px solid ${primaryMeta.colorHex}`,
              background: 'rgba(216, 176, 101, 0.12)',
              color: 'var(--frost-100)',
              fontSize: '10.5px',
              fontFamily: 'var(--tech)',
              letterSpacing: '0.08em',
              textTransform: 'uppercase',
              cursor: 'pointer',
            }}
          >
            <img
              src={primaryMeta.iconUrl}
              alt=""
              aria-hidden="true"
              width={13}
              height={13}
              style={{ display: 'block', objectFit: 'contain' }}
            />
            <span>Fill All +{clampedSlots > 0 ? clampedSlots : 7} Slots</span>
          </button>
        </div>

        {compact ? (
          <div style={{ display: 'flex', alignItems: 'center', gap: '8px' }}>
            <span
              style={{
                width: '32px',
                height: '32px',
                flex: '0 0 32px',
                border: `1px solid ${primaryMeta.colorHex}`,
                background: 'rgba(4, 7, 13, 0.85)',
                display: 'grid',
                placeItems: 'center',
              }}
              aria-hidden="true"
            >
              <img
                src={primaryMeta.iconUrl}
                alt={primaryMeta.name}
                width={22}
                height={22}
                style={{ display: 'block', objectFit: 'contain' }}
              />
            </span>
            <select
              id={`${baseId}-primary-talic`}
              aria-label="Primary Talic type"
              value={primaryTalic}
              onChange={(e) => setPrimaryTalic(Number(e.target.value) as TalicType)}
              style={{
                padding: '7px 10px',
                fontSize: '12px',
                minHeight: '32px',
              }}
            >
              {ALL_TALIC_TYPES.map((talic) => {
                const meta = TALIC_METADATA[talic];
                return (
                  <option key={talic} value={talic}>
                    {meta.shortCode} · {getTalicDisplayName(talic)} (#{talic})
                  </option>
                );
              })}
            </select>
          </div>
        ) : (
          <div
            id={`${baseId}-primary-talic`}
            role="radiogroup"
            aria-label="Primary Talic type"
            style={{
              display: 'grid',
              gridTemplateColumns: 'repeat(auto-fill, minmax(104px, 1fr))',
              gap: '5px',
            }}
          >
            {ALL_TALIC_TYPES.map((talic) => {
              const meta = TALIC_METADATA[talic];
              const isSelected = primaryTalic === talic;
              return (
                <button
                  key={talic}
                  type="button"
                  role="radio"
                  aria-checked={isSelected}
                  onClick={() => setPrimaryTalic(talic)}
                  style={{
                    display: 'flex',
                    alignItems: 'center',
                    gap: '6px',
                    padding: '5px 7px',
                    border: isSelected
                      ? `1px solid ${meta.colorHex}`
                      : '1px solid var(--rule)',
                    background: isSelected
                      ? 'rgba(216, 176, 101, 0.14)'
                      : 'rgba(4, 7, 13, 0.65)',
                    color: isSelected ? 'var(--frost-100)' : 'var(--frost-200)',
                    fontSize: '11px',
                    fontFamily: 'var(--tech)',
                    textAlign: 'left',
                    cursor: 'pointer',
                    minWidth: 0,
                  }}
                >
                  <img
                    src={meta.iconUrl}
                    alt=""
                    aria-hidden="true"
                    width={16}
                    height={16}
                    style={{ display: 'block', flexShrink: 0, objectFit: 'contain' }}
                  />
                  <span
                    style={{
                      width: '6px',
                      height: '6px',
                      borderRadius: '50%',
                      background: meta.colorHex,
                      flexShrink: 0,
                    }}
                    aria-hidden="true"
                  />
                  <span
                    style={{
                      overflow: 'hidden',
                      textOverflow: 'ellipsis',
                      whiteSpace: 'nowrap',
                    }}
                  >
                    {getTalicDisplayName(talic)}
                  </span>
                </button>
              );
            })}
          </div>
        )}
      </div>

      {/* Per-Slot Visual Socket Editor (Slots 1..7) */}
      <div>
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'baseline',
            gap: '8px',
            marginBottom: '6px',
          }}
        >
          <span
            style={{
              fontSize: '10px',
              letterSpacing: '0.12em',
              textTransform: 'uppercase',
              color: 'var(--frost-400)',
            }}
          >
            Per-Slot Sockets (Click filled to mix · Click ○ to fill)
          </span>
          {editingSlotIndex !== null ? (
            <span style={{ fontSize: '10px', color: 'var(--cora-gold)' }}>
              Editing Slot #{editingSlotIndex + 1}
            </span>
          ) : null}
        </div>

        <div
          role="group"
          aria-label="Per-slot Talic sockets 1 through 7"
          style={{
            display: 'grid',
            gridTemplateColumns: 'repeat(7, minmax(0, 1fr))',
            gap: compact ? '4px' : '6px',
          }}
        >
          {[0, 1, 2, 3, 4, 5, 6].map((slotIndex) => {
            const isFilled = slotIndex < normalizedTalics.length;
            const isOpenEmpty = slotIndex >= normalizedTalics.length && slotIndex < clampedSlots;
            const isLocked = slotIndex >= clampedSlots;
            const slotTalic = isFilled ? normalizedTalics[slotIndex]! : null;
            const slotMeta = slotTalic !== null ? TALIC_METADATA[slotTalic] : null;
            const isEditing = editingSlotIndex === slotIndex;

            return (
              <button
                key={slotIndex}
                type="button"
                disabled={isLocked}
                aria-disabled={isLocked}
                aria-expanded={isFilled ? isEditing : undefined}
                aria-label={
                  isFilled && slotMeta
                    ? `Slot ${slotIndex + 1}: ${slotMeta.name}. Click to change Talic.`
                    : isOpenEmpty
                      ? `Slot ${slotIndex + 1}: Empty socket. Click to fill with ${primaryMeta.name}.`
                      : `Slot ${slotIndex + 1}: Locked socket.`
                }
                title={
                  isFilled && slotMeta
                    ? `Slot #${slotIndex + 1}: ${slotMeta.name} (click to customize)`
                    : isOpenEmpty
                      ? `Slot #${slotIndex + 1}: Empty (0xF) — click to insert ${getTalicDisplayName(primaryTalic)}`
                      : `Slot #${slotIndex + 1}: Locked — raise Total Sockets above to open`
                }
                onClick={() => handleSocketClick(slotIndex)}
                style={{
                  position: 'relative',
                  minHeight: compact ? '46px' : '56px',
                  padding: compact ? '4px 2px' : '6px 4px',
                  display: 'flex',
                  flexDirection: 'column',
                  alignItems: 'center',
                  justifyContent: 'center',
                  gap: '2px',
                  border: isEditing
                    ? '1px solid var(--cora-gold)'
                    : isFilled && slotMeta
                      ? `1px solid ${slotMeta.colorHex}`
                      : isOpenEmpty
                        ? '1px dashed rgba(216, 176, 101, 0.55)'
                        : '1px solid var(--rule)',
                  background: isFilled
                    ? 'rgba(11, 18, 32, 0.92)'
                    : isOpenEmpty
                      ? 'rgba(216, 176, 101, 0.05)'
                      : 'rgba(4, 7, 13, 0.35)',
                  boxShadow:
                    isFilled && slotMeta
                      ? `inset 0 0 12px ${slotMeta.colorHex}26, 0 0 8px ${slotMeta.colorHex}22`
                      : undefined,
                  opacity: isLocked ? 0.32 : 1,
                  color: 'var(--frost-100)',
                  cursor: isLocked ? 'not-allowed' : 'pointer',
                  fontFamily: 'var(--tech)',
                }}
              >
                <span
                  style={{
                    position: 'absolute',
                    top: '2px',
                    left: '4px',
                    fontSize: '8.5px',
                    color: 'var(--frost-600)',
                  }}
                >
                  {slotIndex + 1}
                </span>

                {isFilled && slotMeta ? (
                  <>
                    <img
                      src={slotMeta.iconUrl}
                      alt={slotMeta.name}
                      width={compact ? 18 : 22}
                      height={compact ? 18 : 22}
                      style={{ display: 'block', objectFit: 'contain' }}
                    />
                    <span
                      style={{
                        fontSize: compact ? '9px' : '10px',
                        letterSpacing: '0.06em',
                        color: slotMeta.colorHex,
                        fontWeight: 600,
                      }}
                    >
                      {slotMeta.shortCode}
                    </span>
                  </>
                ) : isOpenEmpty ? (
                  <>
                    <span
                      style={{
                        fontSize: compact ? '14px' : '16px',
                        lineHeight: 1,
                        color: 'var(--cora-gold)',
                      }}
                      aria-hidden="true"
                    >
                      ○
                    </span>
                    <span style={{ fontSize: '8.5px', color: 'var(--frost-400)' }}>0xF</span>
                  </>
                ) : (
                  <span style={{ fontSize: '11px', color: 'var(--frost-600)' }} aria-hidden="true">
                    —
                  </span>
                )}
              </button>
            );
          })}
        </div>

        {/* Individual Slot Talic Picker Popover/Inline Panel */}
        {editingSlotIndex !== null && editingSlotIndex < normalizedTalics.length ? (
          <div
            role="dialog"
            aria-label={`Assign Talic for Slot ${editingSlotIndex + 1}`}
            style={{
              marginTop: '8px',
              padding: '10px',
              border: '1px solid rgba(216, 176, 101, 0.5)',
              background: 'rgba(4, 7, 13, 0.96)',
              display: 'grid',
              gap: '8px',
            }}
          >
            <div
              style={{
                display: 'flex',
                justifyContent: 'space-between',
                alignItems: 'center',
                gap: '8px',
                flexWrap: 'wrap',
              }}
            >
              <span style={{ fontSize: '11px', color: 'var(--cora-gold)', fontWeight: 500 }}>
                Select Talic for Socket #{editingSlotIndex + 1}
              </span>
              <div style={{ display: 'flex', gap: '6px' }}>
                <button
                  type="button"
                  onClick={() => handleClearFromSlot(editingSlotIndex)}
                  style={{
                    background: 'none',
                    border: '1px solid var(--rule-strong)',
                    color: 'var(--frost-400)',
                    padding: '3px 8px',
                    fontSize: '10px',
                    fontFamily: 'var(--tech)',
                    cursor: 'pointer',
                  }}
                >
                  Empty from #{editingSlotIndex + 1}
                </button>
                <button
                  type="button"
                  onClick={() => setEditingSlotIndex(null)}
                  style={{
                    background: 'none',
                    border: '1px solid var(--rule-strong)',
                    color: 'var(--frost-200)',
                    padding: '3px 8px',
                    fontSize: '10px',
                    fontFamily: 'var(--tech)',
                    cursor: 'pointer',
                  }}
                >
                  Close
                </button>
              </div>
            </div>
            <div
              style={{
                display: 'grid',
                gridTemplateColumns: compact
                  ? 'repeat(auto-fill, minmax(84px, 1fr))'
                  : 'repeat(auto-fill, minmax(100px, 1fr))',
                gap: '4px',
              }}
            >
              {ALL_TALIC_TYPES.map((talic) => {
                const meta = TALIC_METADATA[talic];
                const isCurrent = normalizedTalics[editingSlotIndex] === talic;
                return (
                  <button
                    key={talic}
                    type="button"
                    onClick={() => handleAssignSlotTalic(editingSlotIndex, talic)}
                    style={{
                      display: 'flex',
                      alignItems: 'center',
                      gap: '5px',
                      padding: '4px 6px',
                      border: isCurrent
                        ? `1px solid ${meta.colorHex}`
                        : '1px solid var(--rule)',
                      background: isCurrent
                        ? 'rgba(216, 176, 101, 0.16)'
                        : 'rgba(255, 255, 255, 0.02)',
                      color: 'var(--frost-100)',
                      fontSize: '10.5px',
                      fontFamily: 'var(--tech)',
                      cursor: 'pointer',
                      minWidth: 0,
                    }}
                  >
                    <img
                      src={meta.iconUrl}
                      alt=""
                      aria-hidden="true"
                      width={14}
                      height={14}
                      style={{ display: 'block', flexShrink: 0, objectFit: 'contain' }}
                    />
                    <span
                      style={{
                        overflow: 'hidden',
                        textOverflow: 'ellipsis',
                        whiteSpace: 'nowrap',
                      }}
                    >
                      {getTalicDisplayName(talic)}
                    </span>
                  </button>
                );
              })}
            </div>
          </div>
        ) : null}
      </div>

      {/* Live RF nItemCode_U Bitmask Preview */}
      <div
        role="status"
        aria-live="polite"
        style={{
          padding: compact ? '7px 9px' : '9px 12px',
          border: '1px solid var(--rule)',
          background: 'rgba(4, 7, 13, 0.85)',
          fontFamily: 'var(--tech)',
          fontSize: compact ? '11px' : '12px',
          color: 'var(--frost-200)',
          display: 'flex',
          flexWrap: 'wrap',
          alignItems: 'center',
          justifyContent: 'space-between',
          gap: '6px',
        }}
      >
        <span>
          <span style={{ color: 'var(--frost-400)' }}>nItemCode_U: </span>
          <code style={{ color: 'var(--cora-gold)', fontWeight: 600 }}>{bitmaskHex}</code>{' '}
          <span style={{ color: 'var(--frost-400)' }}>({bitmask})</span>
        </span>
        <span style={{ color: 'var(--frost-200)' }}>
          {summaryText} [{normalizedTalics.length}/{clampedSlots} slots]
        </span>
      </div>
    </section>
  );
}
