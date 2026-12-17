import React, { Suspense, useCallback, useDeferredValue, useEffect, useMemo, useState } from 'react';
import {
  RACE_TO_FACTION,
  RaceCode,
  TALIC_METADATA,
  type CharacterFullDetails,
  type EquippedSlot,
  type InventoryItem,
  type TrunkItem,
} from '@reforged-faith/shared-contracts';
import { ItemSlot, ItemTooltip } from '@reforged-faith/design-system';
import { navigateTo } from '../../../configuration/navigation.js';
import { useAuth } from '../../../contexts/AuthContext.js';
import type { PortalFeedback } from '../types.js';

const LazyCharacterStudioCanvas = React.lazy(() =>
  import('../../../engine-3d/character-viewer/CharacterStudioCanvas.js').then((module) => ({
    default: module.CharacterStudioCanvas,
  }))
);
const MemoCharacterStudioCanvas = React.memo(LazyCharacterStudioCanvas);
const SLOT_OFFSETS = Array.from({ length: 20 }, (_, i) => i);

export type ArchetypeModelId = 'BELFEMALE' | 'BELMALE' | 'CORMALE' | 'CORFEMALE' | 'ACCRETIA';
export type CameraPreset = 'stance' | 'armor' | 'weapon';

const RACE_TO_ARCHETYPE_MODEL: Record<RaceCode, ArchetypeModelId> = {
  [RaceCode.BELMALE]: 'BELMALE',
  [RaceCode.BELFEMALE]: 'BELFEMALE',
  [RaceCode.CORMALE]: 'CORMALE',
  [RaceCode.CORFEMALE]: 'CORFEMALE',
  [RaceCode.ACCRETIA]: 'ACCRETIA',
};

const ROMAN_NUMERALS = ['I', 'II', 'III', 'IV', 'V'] as const;
const BAG_INDICES = [0, 1, 2, 3, 4] as const;

const PAPERDOLL_LEFT_SLOTS = [
  { label: 'Helmet', slotIndex: 4 },
  { label: 'Upper', slotIndex: 0 },
  { label: 'Lower', slotIndex: 1 },
  { label: 'Gloves', slotIndex: 2 },
  { label: 'Shoes', slotIndex: 3 },
] as const;

const PAPERDOLL_RIGHT_SLOTS = [
  { label: 'Amulet L', slotIndex: 10 },
  { label: 'Amulet R', slotIndex: 11 },
  { label: 'Ring L', slotIndex: 8 },
  { label: 'Ring R', slotIndex: 9 },
  { label: 'Ammo 1', slotIndex: 12 },
  { label: 'Ammo 2', slotIndex: 13 },
  { label: 'Ammo 3', slotIndex: 14 },
  { label: 'Mount', slotIndex: 15 },
] as const;

const PAPERDOLL_BOTTOM_SLOTS = [
  { label: 'Weapon', slotIndex: 6 },
  { label: 'Shield', slotIndex: 5 },
  { label: 'Cloak', slotIndex: 7 },
] as const;

interface SelectedInspectItem {
  selectionKey: string;
  itemName: string;
  itemCode: string;
  itemGrade?: number;
  category?: EquippedSlot['category'];
  upgradeSlots?: number;
  talics?: EquippedSlot['talics'];
  quantity?: number;
  durability?: number;
  description?: string;
}

const CELL_STYLE_VISIBLE: React.CSSProperties = { opacity: 1, transition: 'opacity 160ms ease' };
const CELL_STYLE_DIMMED: React.CSSProperties = { opacity: 0.25, transition: 'opacity 160ms ease' };

interface PaperdollSlotCellProps {
  label: string;
  slot: EquippedSlot | undefined;
  selected: boolean;
  onSelect: (item: SelectedInspectItem) => void;
}

const PaperdollSlotCell = React.memo(function PaperdollSlotCell({
  label,
  slot,
  selected,
  onSelect,
}: PaperdollSlotCellProps): React.ReactElement {
  const handleClick = useCallback(() => {
    if (!slot) return;
    onSelect({
      selectionKey: `eq-${slot.slotIndex}-${slot.itemCode}`,
      itemName: slot.itemName,
      itemCode: slot.itemCode,
      itemGrade: slot.itemGrade,
      category: slot.category,
      upgradeSlots: slot.upgradeSlots,
      talics: slot.talics,
      durability: slot.durability,
      description: `Equipped in ${slot.slotName || label}.`,
    });
  }, [slot, label, onSelect]);

  return (
    <div className="cp-paperdoll-slot">
      <ItemSlot
        itemName={slot?.itemName}
        itemCode={slot?.itemCode}
        spriteIcon={slot?.spriteIcon}
        spriteUrl={slot?.spriteUrl}
        size="lg"
        upgradeSlots={slot?.upgradeSlots}
        talics={slot?.talics}
        itemGrade={slot?.itemGrade}
        slotLabel={label}
        selected={selected}
        onClick={slot ? handleClick : undefined}
      />
      <span className="cp-paperdoll-slot-caption">{label}</span>
    </div>
  );
});

interface StorageCellProps {
  kind: 'inventory' | 'trunk';
  item: InventoryItem | TrunkItem | undefined;
  slotIndex: number;
  pageIdx: number;
  dimmed: boolean;
  selected: boolean;
  isStaff: boolean;
  onSelect: (item: SelectedInspectItem) => void;
}

const StorageCell = React.memo(function StorageCell({
  kind,
  item,
  slotIndex,
  pageIdx,
  dimmed,
  selected,
  isStaff,
  onSelect,
}: StorageCellProps): React.ReactElement {
  const handleClick = useCallback(() => {
    if (!item) return;
    const prefix = kind === 'inventory' ? 'inv' : 'tr';
    const place =
      kind === 'inventory'
        ? `Inventory Bag ${ROMAN_NUMERALS[pageIdx]}`
        : `Account Trunk Page ${ROMAN_NUMERALS[pageIdx]}`;
    onSelect({
      selectionKey: `${prefix}-${slotIndex}-${item.itemCode}`,
      itemName: item.itemName,
      itemCode: item.itemCode,
      itemGrade: item.itemGrade,
      category: item.category,
      upgradeSlots: item.upgradeSlots,
      talics: item.talics,
      quantity: item.quantity,
      description: `${place}, Slot #${slotIndex + 1}${isStaff ? ` (Serial ${item.itemSerial})` : ''}.`,
    });
  }, [item, kind, slotIndex, pageIdx, isStaff, onSelect]);

  return (
    <div className="rf-bag-cell" style={dimmed ? CELL_STYLE_DIMMED : CELL_STYLE_VISIBLE}>
      <ItemSlot
        itemName={item?.itemName}
        itemCode={item?.itemCode}
        spriteIcon={item?.spriteIcon}
        spriteUrl={item?.spriteUrl}
        size="md"
        quantity={item?.quantity}
        upgradeSlots={item?.upgradeSlots}
        talics={item?.talics}
        itemGrade={item?.itemGrade}
        slotLabel={`${kind === 'inventory' ? '#' : 'T#'}${slotIndex + 1}`}
        selected={selected}
        onClick={item ? handleClick : undefined}
      />
    </div>
  );
});
interface StoragePageGridProps {
  kind: 'inventory' | 'trunk';
  pageIdx: number;
  itemsByIndex: ReadonlyMap<number, InventoryItem | TrunkItem>;
  normalizedFilter: string;
  pageSelectedKey: string;
  isStaff: boolean;
  onSelect: (item: SelectedInspectItem) => void;
}

const StoragePageGrid = React.memo(function StoragePageGrid({
  kind,
  pageIdx,
  itemsByIndex,
  normalizedFilter,
  pageSelectedKey,
  isStaff,
  onSelect,
}: StoragePageGridProps): React.ReactElement {
  const start = pageIdx * 20;
  const prefix = kind === 'inventory' ? 'inv' : 'tr';

  return (
    <div
      className="rf-bag-grid"
      aria-label={
        kind === 'inventory'
          ? `Inventory Bag ${ROMAN_NUMERALS[pageIdx]} (5x4)`
          : `Account Trunk Page ${ROMAN_NUMERALS[pageIdx]} (5x4)`
      }
    >
      {SLOT_OFFSETS.map((offset) => {
        const slotIndex = start + offset;
        const item = itemsByIndex.get(slotIndex);
        let matchesFilter = true;
        if (normalizedFilter) {
          matchesFilter = Boolean(
            item &&
              (item.itemName.toLowerCase().includes(normalizedFilter) ||
                (isStaff && item.itemCode.toLowerCase().includes(normalizedFilter)))
          );
        }
        const selKey = item ? `${prefix}-${slotIndex}-${item.itemCode}` : '';
        return (
          <StorageCell
            key={slotIndex}
            kind={kind}
            item={item}
            slotIndex={slotIndex}
            pageIdx={pageIdx}
            dimmed={Boolean(normalizedFilter && !matchesFilter)}
            selected={Boolean(item && pageSelectedKey === selKey)}
            isStaff={isStaff}
            onSelect={onSelect}
          />
        );
      })}
    </div>
  );
});

export interface CharacterEquipmentInspectorProps {
  character: CharacterFullDetails;
  showTrunkTab?: boolean;
  onShareArmory?: (characterName: string) => void;
  onUnstuckCharacter?: (serial: number) => Promise<void>;
  unstuckSubmitting?: boolean;
  unstuckFeedback?: PortalFeedback | null;
  onSyncLiveDb?: () => Promise<void>;
  syncingLiveDb?: boolean;
}

export function CharacterEquipmentInspector({
  character,
  showTrunkTab = true,
  onShareArmory,
  onUnstuckCharacter,
  unstuckSubmitting = false,
  unstuckFeedback = null,
  onSyncLiveDb,
  syncingLiveDb = false,
}: CharacterEquipmentInspectorProps): React.ReactElement {
  const { session } = useAuth();
  const isStaff = Boolean(session?.staffRole);

  const [autoRotate, setAutoRotate] = useState<boolean>(true);
  const [animatePose, setAnimatePose] = useState<boolean>(true);
  const [activeBag, setActiveBag] = useState<number | 'all'>(0);
  const [activeTrunkPage, setActiveTrunkPage] = useState<number | 'all'>(0);
  const [bagFilter, setBagFilter] = useState<string>('');
  const [trunkFilter, setTrunkFilter] = useState<string>('');
  const [storageTab, setStorageTab] = useState<'equipped' | 'inventory' | 'trunk'>('equipped');
  const [selectedItem, setSelectedItem] = useState<SelectedInspectItem | null>(null);

  const deferredBagFilter = useDeferredValue(bagFilter);
  const deferredTrunkFilter = useDeferredValue(trunkFilter);

  useEffect(() => {
    setSelectedItem(null);
  }, [character.serial]);

  const handleToggleAnimatePose = useCallback(() => setAnimatePose((prev) => !prev), []);
  const handleToggleAutoRotate = useCallback(() => setAutoRotate((prev) => !prev), []);

  const archetypeModel = RACE_TO_ARCHETYPE_MODEL[character.race] ?? 'CORFEMALE';
  const faction = RACE_TO_FACTION[character.race] ?? 'Cora';
  const unlockedBags = Math.min(5, Math.max(1, character.bagCount ?? 5));
  const trunkCapacity = Math.min(100, Math.max(20, character.trunkSlotCount ?? 100));
  const trunkPageCount = Math.max(1, Math.min(5, Math.ceil(trunkCapacity / 20)));

  const { weaponUpgradeTier, armorUpgradeTier } = useMemo(() => {
    let maxWeapon = 0;
    let maxArmor = 0;
    for (const slot of character.equipped) {
      const tier = slot.talics?.length ?? 0;
      const lowerName = slot.slotName.toLowerCase();
      if (lowerName.includes('weapon') || slot.slotIndex === 6) {
        maxWeapon = Math.max(maxWeapon, tier);
      } else if (slot.slotIndex >= 0 && slot.slotIndex <= 5) {
        maxArmor = Math.max(maxArmor, tier);
      }
    }
    return { weaponUpgradeTier: maxWeapon, armorUpgradeTier: maxArmor };
  }, [character.equipped]);

  const equippedByIndex = useMemo(() => {
    const map = new Map<number, EquippedSlot>();
    for (const slot of character.equipped) {
      map.set(slot.slotIndex, slot);
    }
    return map;
  }, [character.equipped]);

  const inventoryByIndex = useMemo(() => {
    const map = new Map<number, InventoryItem>();
    for (const item of character.inventory) {
      map.set(item.bagIndex, item);
    }
    return map;
  }, [character.inventory]);

  const trunkByIndex = useMemo(() => {
    const map = new Map<number, TrunkItem>();
    for (const item of character.trunk) {
      map.set(item.trunkIndex, item);
    }
    return map;
  }, [character.trunk]);

  const bagItemCounts = useMemo(() => {
    const counts = [0, 0, 0, 0, 0];
    for (const item of character.inventory) {
      const bagIdx = Math.floor(item.bagIndex / 20);
      if (bagIdx >= 0 && bagIdx < 5) {
        counts[bagIdx] = (counts[bagIdx] ?? 0) + 1;
      }
    }
    return counts;
  }, [character.inventory]);

  const trunkPageCounts = useMemo(() => {
    const counts = [0, 0, 0, 0, 0];
    for (const item of character.trunk) {
      const pageIdx = Math.floor(item.trunkIndex / 20);
      if (pageIdx >= 0 && pageIdx < 5) {
        counts[pageIdx] = (counts[pageIdx] ?? 0) + 1;
      }
    }
    return counts;
  }, [character.trunk]);

  const normalizedBagFilter = deferredBagFilter.trim().toLowerCase();

  const bagFilteredMatches = useMemo(() => {
    if (!normalizedBagFilter) return [];
    return character.inventory.filter(
      (item) =>
        item.itemName.toLowerCase().includes(normalizedBagFilter) ||
        (isStaff && item.itemCode.toLowerCase().includes(normalizedBagFilter))
    );
  }, [character.inventory, normalizedBagFilter, isStaff]);

  const bagMatchingIndices = useMemo(() => {
    if (bagFilteredMatches.length === 0) return [];
    return Array.from(new Set(bagFilteredMatches.map((m) => Math.floor(m.bagIndex / 20)))).sort(
      (a, b) => a - b
    );
  }, [bagFilteredMatches]);

  const normalizedTrunkFilter = deferredTrunkFilter.trim().toLowerCase();
  const selectedKey = selectedItem?.selectionKey ?? '';

  const getPageSelectedKey = (kind: 'inventory' | 'trunk', pageIdx: number): string => {
    const prefix = kind === 'inventory' ? 'inv-' : 'tr-';
    if (!selectedKey.startsWith(prefix)) return '';
    const slotStr = selectedKey.slice(prefix.length).split('-', 1)[0];
    const slotNum = Number(slotStr);
    if (!Number.isFinite(slotNum)) return '';
    return Math.floor(slotNum / 20) === pageIdx ? selectedKey : '';
  };

  const renderPaperdollSlot = (label: string, slot: EquippedSlot | undefined) => (
    <PaperdollSlotCell
      key={label}
      label={label}
      slot={slot}
      selected={Boolean(slot && selectedKey === `eq-${slot.slotIndex}-${slot.itemCode}`)}
      onSelect={setSelectedItem}
    />
  );

  const renderInventoryBagGrid = (bagIdx: number) => (
    <StoragePageGrid
      kind="inventory"
      pageIdx={bagIdx}
      itemsByIndex={inventoryByIndex}
      normalizedFilter={normalizedBagFilter}
      pageSelectedKey={getPageSelectedKey('inventory', bagIdx)}
      isStaff={isStaff}
      onSelect={setSelectedItem}
    />
  );

  const renderTrunkPageGrid = (pageIdx: number) => (
    <StoragePageGrid
      kind="trunk"
      pageIdx={pageIdx}
      itemsByIndex={trunkByIndex}
      normalizedFilter={normalizedTrunkFilter}
      pageSelectedKey={getPageSelectedKey('trunk', pageIdx)}
      isStaff={isStaff}
      onSelect={setSelectedItem}
    />
  );
  return (
    <div style={{ display: 'grid', gap: '24px' }}>
      {/* Character Dossier Header & Actions */}
      <section className="cp-showcase">
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'flex-start',
            flexWrap: 'wrap',
            gap: '16px',
          }}
        >
          <div style={{ minWidth: 0, flex: '1 1 320px' }}>
            <div style={{ display: 'flex', flexWrap: 'wrap', gap: '8px', alignItems: 'center' }}>
              <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                {faction} · {archetypeModel}
              </span>
              <span className={`cp-badge${character.online ? ' is-gold' : ''}`}>
                {character.online ? '● Online in Novus' : '○ Offline'}
              </span>
              <span className="cp-badge">
                Face #{character.baseAppearance?.faceIndex ?? 0} · Hair #
                {character.baseAppearance?.hairIndex ?? 0}
              </span>
            </div>

            <h3 style={{ margin: '10px 0 6px' }}>
              {character.name}{' '}
              <span style={{ fontSize: '15px', color: 'var(--frost-400)', fontWeight: 400 }}>
                Lv.{character.level} {character.className}
              </span>
            </h3>

            <p className="cp-showcase-lead">
              Guild: <strong style={{ color: 'var(--frost-100)' }}>{character.guildName ?? 'Unaffiliated'}</strong>{' '}
              · Map: {character.lastMapName} · Equipped: {character.equipped.length}/16
            </p>
          </div>

          <div style={{ display: 'flex', flexWrap: 'wrap', gap: '10px', alignItems: 'center' }}>
            {onSyncLiveDb ? (
              <button
                type="button"
                className="cta"
                disabled={syncingLiveDb}
                style={{
                  padding: '9px 15px',
                  fontSize: '11px',
                  letterSpacing: '0.14em',
                  background: 'rgba(7, 12, 21, 0.72)',
                  borderColor: 'var(--rule-strong)',
                  color: 'var(--frost-100)',
                }}
                onClick={() => void onSyncLiveDb()}
              >
                {syncingLiveDb ? 'Syncing Live DB…' : '↻ Sync Live DB'}
              </button>
            ) : null}

            <button
              type="button"
              className="cta"
              style={{
                padding: '9px 15px',
                fontSize: '11px',
                letterSpacing: '0.14em',
              }}
              onClick={() => {
                if (onShareArmory) {
                  onShareArmory(character.name);
                } else {
                  navigateTo(`/armory/${encodeURIComponent(character.name)}`);
                }
              }}
            >
              Share 3D Armory ↗
            </button>
          </div>
        </div>

        <div className="cp-metrics">
          <div className="cp-metric">
            <span className="cp-metric-label">PvP Points</span>
            <strong className="cp-metric-value">{character.pvpPoints.toLocaleString()}</strong>
            <span className="cp-metric-sub">
              CPT: {character.contributionPoints.toLocaleString()}
            </span>
          </div>
          <div className="cp-metric">
            <span className="cp-metric-label">Pocket Currency</span>
            <strong className="cp-metric-value is-gold">
              {character.dalant.toLocaleString()}
            </strong>
            <span className="cp-metric-sub">Gold: {character.gold.toLocaleString()}</span>
          </div>
          <div className="cp-metric">
            <span className="cp-metric-label">Combat Record</span>
            <strong className="cp-metric-value">
              {character.killCount} / {character.deathCount}
            </strong>
            <span className="cp-metric-sub">
              Weapon +{weaponUpgradeTier} · Armor +{armorUpgradeTier}
            </span>
          </div>
        </div>

        {onUnstuckCharacter ? (
          <div
            style={{
              marginTop: '18px',
              paddingTop: '16px',
              borderTop: '1px solid var(--rule)',
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'center',
              flexWrap: 'wrap',
              gap: '14px',
            }}
          >
            <div style={{ flex: '1 1 260px', minWidth: 0 }}>
              <span
                className="eyebrow"
                style={{
                  color: 'var(--cora-gold)',
                  display: 'block',
                  marginBottom: '4px',
                }}
              >
                Emergency HQ Rescue
              </span>
              <p
                style={{
                  margin: 0,
                  fontSize: '13.5px',
                  lineHeight: 1.5,
                  color: character.online
                    ? 'var(--frost-400)'
                    : unstuckFeedback
                      ? unstuckFeedback.type === 'success'
                        ? 'var(--cora-gold)'
                        : '#e66a54'
                      : 'var(--frost-400)',
                }}
              >
                {character.online
                  ? 'Log out of the game first to use Emergency HQ Rescue.'
                  : unstuckFeedback
                    ? unstuckFeedback.text
                    : 'Relocates offline warrior safely to Racial HQ (30-minute cooldown).'}
              </p>
            </div>

            <button
              type="button"
              className="cta"
              disabled={character.online || unstuckSubmitting}
              style={{
                padding: '9px 16px',
                fontSize: '11px',
                letterSpacing: '0.16em',
                borderColor: character.online ? 'var(--rule)' : 'rgba(216, 176, 101, 0.42)',
                color: character.online ? 'var(--frost-400)' : '#f3e4c4',
                background: character.online
                  ? 'rgba(4, 7, 13, 0.45)'
                  : 'linear-gradient(180deg, rgba(216, 176, 101, 0.14), rgba(216, 176, 101, 0.05))',
                opacity: character.online || unstuckSubmitting ? 0.52 : 1,
                cursor: character.online || unstuckSubmitting ? 'not-allowed' : 'pointer',
              }}
              onClick={() => {
                if (!character.online && !unstuckSubmitting) {
                  void onUnstuckCharacter(character.serial);
                }
              }}
            >
              {unstuckSubmitting ? 'Relocating to HQ...' : 'Emergency HQ Unstuck'}
            </button>
          </div>
        ) : null}
      </section>

      {/* Equipment Paperdoll / Inventory Bags I-V / Account Trunk Pages I-V */}
      <div>
        <div className="page-filters" style={{ marginBottom: '20px' }}>
          <button
            type="button"
            aria-pressed={storageTab === 'equipped'}
            onClick={() => setStorageTab('equipped')}
          >
            Equipped Paperdoll ({character.equipped.length}/16)
          </button>
          <button
            type="button"
            aria-pressed={storageTab === 'inventory'}
            onClick={() => setStorageTab('inventory')}
          >
            Inventory Bags I–V ({character.inventory.length}/{unlockedBags * 20})
          </button>
          {showTrunkTab ? (
            <button
              type="button"
              aria-pressed={storageTab === 'trunk'}
              onClick={() => setStorageTab('trunk')}
            >
              Account Trunk ({character.trunk.length}/{trunkCapacity})
            </button>
          ) : null}
        </div>

        <div className="store-layout">
          <div className="cp-showcase" style={{ padding: '24px 26px' }}>
            {storageTab === 'equipped' ? (
              <div className="cp-paperdoll" aria-label="RF Online Character Paperdoll">
                {/* Left Column: 5 Armor Slots */}
                <div className="cp-paperdoll-col">
                  <span className="cp-paperdoll-col-title">Armor</span>
                  {PAPERDOLL_LEFT_SLOTS.map(({ label, slotIndex }) =>
                    renderPaperdollSlot(label, equippedByIndex.get(slotIndex))
                  )}
                </div>

                {/* Center Column: 3D Basic Model + Weapon / Shield / Cloak */}
                <div className="cp-paperdoll-center">
                  <div className="cp-paperdoll-stage">
                    <Suspense
                      fallback={
                        <div
                          className="h-full w-full"
                          style={{
                            display: 'grid',
                            placeItems: 'center',
                            background: 'rgba(4, 7, 13, 0.72)',
                            color: 'var(--frost-400)',
                            fontSize: '12px',
                            letterSpacing: '0.16em',
                            textTransform: 'uppercase',
                          }}
                        >
                          Initializing 3D Rig…
                        </div>
                      }
                    >
                      <MemoCharacterStudioCanvas
                        archetype={archetypeModel}
                        baseAppearance={character.baseAppearance}
                        weaponUpgradeTier={weaponUpgradeTier}
                        armorUpgradeTier={armorUpgradeTier}
                        cameraPreset="stance"
                        autoRotate={autoRotate}
                        animatePose={animatePose}
                        className="h-full w-full"
                      />
                    </Suspense>
                    <div
                      style={{
                        position: 'absolute',
                        top: '10px',
                        left: '10px',
                        display: 'flex',
                        gap: '6px',
                        flexWrap: 'wrap',
                        pointerEvents: 'none',
                      }}
                    >
                      <span className="cp-badge is-gold">{faction}</span>
                      <span className="cp-badge">{archetypeModel}</span>
                    </div>
                    <div
                      style={{
                        position: 'absolute',
                        bottom: '10px',
                        left: '10px',
                        right: '10px',
                        display: 'flex',
                        justifyContent: 'flex-end',
                        alignItems: 'center',
                        gap: '6px',
                        flexWrap: 'wrap',
                      }}
                    >
                      <button
                        type="button"
                        className="cta"
                        style={{ padding: '7px 12px', fontSize: '10px', letterSpacing: '0.12em' }}
                        onClick={handleToggleAnimatePose}
                      >
                        {animatePose ? 'Pause Pose' : 'Animate'}
                      </button>
                      <button
                        type="button"
                        className="cta"
                        style={{ padding: '7px 12px', fontSize: '10px', letterSpacing: '0.12em' }}
                        onClick={handleToggleAutoRotate}
                      >
                        {autoRotate ? 'Orbit: Auto' : 'Orbit: Manual'}
                      </button>
                    </div>
                  </div>

                  <div className="cp-paperdoll-bottom" aria-label="Weapon, Shield and Cloak Slots">
                    {PAPERDOLL_BOTTOM_SLOTS.map(({ label, slotIndex }) =>
                      renderPaperdollSlot(label, equippedByIndex.get(slotIndex))
                    )}
                  </div>
                </div>

                {/* Right Column: 8 Accessory, Munition, Booster & Mount Slots (2 columns x 4 rows) */}
                <div className="cp-paperdoll-col">
                  <span className="cp-paperdoll-col-title">Relics</span>
                  <div className="cp-paperdoll-relics-grid">
                    {PAPERDOLL_RIGHT_SLOTS.map(({ label, slotIndex }) =>
                      renderPaperdollSlot(label, equippedByIndex.get(slotIndex))
                    )}
                  </div>
                </div>
              </div>
            ) : storageTab === 'inventory' ? (
              <div style={{ display: 'grid', gap: '18px' }}>
                <div
                  style={{
                    display: 'flex',
                    justifyContent: 'space-between',
                    alignItems: 'center',
                    flexWrap: 'wrap',
                    gap: '12px',
                  }}
                >
                  <div className="page-filters" style={{ marginBottom: 0, borderBottom: 0, gap: '16px' }}>
                    {BAG_INDICES.map((bagIdx) => {
                      const count = bagItemCounts[bagIdx] ?? 0;
                      const locked = bagIdx >= unlockedBags;
                      return (
                        <button
                          key={bagIdx}
                          type="button"
                          aria-pressed={activeBag === bagIdx}
                          onClick={() => setActiveBag(bagIdx)}
                          style={{ opacity: locked ? 0.55 : 1 }}
                        >
                          Bag {ROMAN_NUMERALS[bagIdx]}{' '}
                          <span style={{ color: 'var(--cora-gold)', marginLeft: '4px' }}>
                            ({count}/20)
                          </span>
                        </button>
                      );
                    })}
                    <button
                      type="button"
                      aria-pressed={activeBag === 'all'}
                      onClick={() => setActiveBag('all')}
                    >
                      All Bags{' '}
                      <span style={{ color: 'var(--cora-gold)', marginLeft: '4px' }}>(100)</span>
                    </button>
                  </div>

                  <input
                    type="search"
                    aria-label="Filter inventory items"
                    placeholder={
                      isStaff
                        ? 'Quick filter bags by name or code...'
                        : 'Quick filter bags by item name...'
                    }
                    value={bagFilter}
                    onChange={(e) => setBagFilter(e.target.value)}
                    style={{
                      width: '260px',
                      maxWidth: '100%',
                      padding: '9px 12px',
                      background: 'rgba(4, 7, 13, 0.75)',
                      border: '1px solid var(--rule-strong)',
                      color: 'var(--frost-100)',
                      font: '400 13px var(--tech)',
                    }}
                  />
                </div>

                {normalizedBagFilter ? (
                  <p style={{ margin: 0, fontSize: '13px', color: 'var(--frost-400)' }}>
                    Found <strong style={{ color: 'var(--cora-gold)' }}>{bagFilteredMatches.length}</strong>{' '}
                    matching {bagFilteredMatches.length === 1 ? 'item' : 'items'} across all bags.
                    {bagMatchingIndices.length > 0 ? (
                      <>
                        {' '}
                        Bags:{' '}
                        {bagMatchingIndices.map((bIdx) => (
                          <button
                            key={bIdx}
                            type="button"
                            onClick={() => setActiveBag(bIdx)}
                            style={{
                              marginLeft: '6px',
                              background: 'none',
                              border: '1px solid rgba(216, 176, 101, 0.45)',
                              color: 'var(--cora-gold)',
                              padding: '2px 8px',
                              fontSize: '11.5px',
                              cursor: 'pointer',
                            }}
                          >
                            Bag {ROMAN_NUMERALS[bIdx]}
                          </button>
                        ))}
                      </>
                    ) : null}
                  </p>
                ) : null}

                {activeBag === 'all' ? (
                  <div className="rf-all-bags-grid" aria-label="All Inventory Bags I-V (100 Slots)">
                    {BAG_INDICES.map((bagIdx) => {
                      const count = bagItemCounts[bagIdx] ?? 0;
                      const locked = bagIdx >= unlockedBags;
                      return (
                        <div
                          key={bagIdx}
                          className="rf-bag-block"
                          style={{ opacity: locked ? 0.65 : 1 }}
                        >
                          <div className="rf-bag-block-header">
                            <span>Bag {ROMAN_NUMERALS[bagIdx]}</span>
                            <span style={{ color: 'var(--cora-gold)' }}>({count}/20)</span>
                          </div>
                          {renderInventoryBagGrid(bagIdx)}
                        </div>
                      );
                    })}
                  </div>
                ) : (
                  renderInventoryBagGrid(activeBag)
                )}
              </div>
            ) : (
              <div style={{ display: 'grid', gap: '18px' }}>
                {/* Live Trunk Currency & Capacity Banner */}
                <div
                  style={{
                    display: 'flex',
                    justifyContent: 'space-between',
                    alignItems: 'center',
                    flexWrap: 'wrap',
                    gap: '14px',
                    padding: '14px 16px',
                    border: '1px solid rgba(216, 176, 101, 0.3)',
                    background: 'rgba(216, 176, 101, 0.05)',
                  }}
                >
                  <div style={{ display: 'flex', flexWrap: 'wrap', gap: '20px', alignItems: 'center' }}>
                    <div>
                      <span className="eyebrow" style={{ display: 'block', color: 'var(--cora-gold)' }}>
                        Trunk Dalant
                      </span>
                      <strong
                        style={{
                          font: '600 18px var(--display)',
                          color: 'var(--frost-100)',
                          fontVariantNumeric: 'tabular-nums',
                        }}
                      >
                        {(character.trunkDalant ?? 0).toLocaleString()}
                      </strong>
                    </div>
                    <div>
                      <span className="eyebrow" style={{ display: 'block', color: 'var(--cora-gold)' }}>
                        Trunk Gold
                      </span>
                      <strong
                        style={{
                          font: '600 18px var(--display)',
                          color: 'var(--cora-gold)',
                          fontVariantNumeric: 'tabular-nums',
                        }}
                      >
                        {(character.trunkGold ?? 0).toLocaleString()}
                      </strong>
                    </div>
                    <div>
                      <span className="eyebrow" style={{ display: 'block' }}>
                        Vault Capacity
                      </span>
                      <strong style={{ font: '500 16px var(--tech)', color: 'var(--frost-200)' }}>
                        {character.trunk.length} / {trunkCapacity} Slots
                      </strong>
                    </div>
                  </div>

                  <input
                    type="search"
                    aria-label="Filter account trunk items"
                    placeholder={
                      isStaff
                        ? 'Filter vault by name or code...'
                        : 'Filter vault by item name...'
                    }
                    value={trunkFilter}
                    onChange={(e) => setTrunkFilter(e.target.value)}
                    style={{
                      width: '220px',
                      maxWidth: '100%',
                      padding: '8px 12px',
                      background: 'rgba(4, 7, 13, 0.78)',
                      border: '1px solid var(--rule-strong)',
                      color: 'var(--frost-100)',
                      font: '400 13px var(--tech)',
                    }}
                  />
                </div>

                <div className="page-filters" style={{ marginBottom: 0, gap: '16px' }}>
                  {BAG_INDICES.map((pageIdx) => {
                    const count = trunkPageCounts[pageIdx] ?? 0;
                    const locked = pageIdx >= trunkPageCount;
                    return (
                      <button
                        key={pageIdx}
                        type="button"
                        aria-pressed={activeTrunkPage === pageIdx}
                        onClick={() => setActiveTrunkPage(pageIdx)}
                        style={{ opacity: locked ? 0.55 : 1 }}
                      >
                        Page {ROMAN_NUMERALS[pageIdx]}{' '}
                        <span style={{ color: 'var(--cora-gold)', marginLeft: '4px' }}>
                          ({count}/20)
                        </span>
                      </button>
                    );
                  })}
                  <button
                    type="button"
                    aria-pressed={activeTrunkPage === 'all'}
                    onClick={() => setActiveTrunkPage('all')}
                  >
                    All Pages{' '}
                    <span style={{ color: 'var(--cora-gold)', marginLeft: '4px' }}>(100)</span>
                  </button>
                </div>

                {activeTrunkPage === 'all' ? (
                  <div className="rf-all-bags-grid" aria-label="All Account Trunk Pages I-V (100 Slots)">
                    {BAG_INDICES.map((pageIdx) => {
                      const count = trunkPageCounts[pageIdx] ?? 0;
                      const locked = pageIdx >= trunkPageCount;
                      return (
                        <div
                          key={pageIdx}
                          className="rf-bag-block"
                          style={{ opacity: locked ? 0.65 : 1 }}
                        >
                          <div className="rf-bag-block-header">
                            <span>Page {ROMAN_NUMERALS[pageIdx]}</span>
                            <span style={{ color: 'var(--cora-gold)' }}>({count}/20)</span>
                          </div>
                          {renderTrunkPageGrid(pageIdx)}
                        </div>
                      );
                    })}
                  </div>
                ) : (
                  renderTrunkPageGrid(activeTrunkPage)
                )}
              </div>
            )}
          </div>

          {/* Sticky Dossier-styled Item Inspector */}
          <aside className="order-panel" aria-label="Item Inspector">
            <span className="eyebrow">Relic Dossier</span>
            <h3>Item Inspector</h3>
            {selectedItem ? (
              <div style={{ marginTop: '12px' }}>
                <ItemTooltip
                  itemName={selectedItem.itemName}
                  itemCode={selectedItem.itemCode}
                  showItemCode={isStaff}
                  itemGrade={selectedItem.itemGrade}
                  category={selectedItem.category}
                  upgradeSlots={selectedItem.upgradeSlots}
                  talics={selectedItem.talics}
                  quantity={selectedItem.quantity}
                  durability={selectedItem.durability}
                  description={selectedItem.description}
                  className="w-full"
                />
                {selectedItem.talics && selectedItem.talics.length > 0 ? (
                  <p style={{ marginTop: '12px', fontSize: '13px', color: 'var(--frost-400)' }}>
                    Talic Resonance:{' '}
                    {selectedItem.talics
                      .map((t) => TALIC_METADATA[t]?.name ?? String(t))
                      .join(', ')}
                  </p>
                ) : null}
              </div>
            ) : (
              <p className="order-note" style={{ marginTop: '10px' }}>
                {isStaff
                  ? 'Select any Paperdoll, Inventory Bag, or Account Trunk slot to inspect its RF AoP 4.15 item code, upgrade tier, and Talic sockets.'
                  : 'Select any Paperdoll, Inventory Bag, or Account Trunk slot to inspect its upgrade tier and Talic sockets.'}
              </p>
            )}
          </aside>
        </div>
      </div>
    </div>
  );
}
