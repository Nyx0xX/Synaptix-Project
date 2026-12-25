import React, { useEffect, useRef, useState } from 'react';
import {
  ITEM_GRADE_METADATA,
  ItemCategory,
  RACE_TO_FACTION,
  RaceCode,
  TalicType,
  getItemGradeColor,
  type CatalogSearchItem,
} from '@reforged-faith/shared-contracts';
import { apiClient } from '../../../configuration/apiClient.js';
import { CharacterStudioCanvas } from '../../../engine-3d/index.js';
import {
  CatalogItemAutocomplete,
  CatalogSpriteThumb,
  formatCatalogCategory,
} from '../components/CatalogItemAutocomplete.js';
import {
  TalicUpgradeBuilder,
  encodeTalicBitmaskClient,
  formatTalicBitmaskHex,
  getSuggestedUpgradeForCategory,
  summarizeTalics,
} from '../components/TalicUpgradeBuilder.js';
import type {
  AdminAccountRow,
  CharacterLookupMatch,
  PendingConfirmAction,
} from '../types.js';

const MemoCharacterStudioCanvas = React.memo(CharacterStudioCanvas);

type CharacterLookupResponse =
  | CharacterLookupMatch[]
  | {
      items?: CharacterLookupMatch[];
      characters?: CharacterLookupMatch[];
    };

function formatCategoryTag(category: ItemCategory | number): string {
  if (typeof category === 'number') {
    const enumKey = ItemCategory[category];
    if (typeof enumKey === 'string') {
      return enumKey;
    }
  }
  return formatCatalogCategory(category).toUpperCase();
}

function resolveFactionLabel(race: number): string | null {
  if (race >= 0 && race <= 4) {
    return RACE_TO_FACTION[race as RaceCode] ?? null;
  }
  return null;
}

export interface StaffDistributionSectionProps {
  accounts: AdminAccountRow[];
  targetAccountId: string;
  canDistributeItems: boolean;
  canAdjustCurrency: boolean;
  onSelectAccount: (accountId: string) => void;
  onRequestConfirm: (action: PendingConfirmAction) => void;
}

export function StaffDistributionSection({
  accounts,
  targetAccountId,
  canDistributeItems,
  canAdjustCurrency,
  onSelectAccount,
  onRequestConfirm,
}: StaffDistributionSectionProps): React.ReactElement {
  const [distCharSerial, setDistCharSerial] = useState<number>(1);
  const [charLookupQuery, setCharLookupQuery] = useState('');
  const [charMatches, setCharMatches] = useState<CharacterLookupMatch[]>([]);
  const [charLookupLoading, setCharLookupLoading] = useState(false);
  const [charLookupError, setCharLookupError] = useState<string | null>(null);
  const [selectedCharacter, setSelectedCharacter] = useState<CharacterLookupMatch | null>(null);
  const charLookupSeqRef = useRef(0);

  const [distItemCode, setDistItemCode] = useState('iwstf65');
  const [selectedCatalogItem, setSelectedCatalogItem] = useState<CatalogSearchItem | null>(null);
  const [autoPresetNote, setAutoPresetNote] = useState<string | null>(null);
  const [distQuantity, setDistQuantity] = useState<number>(1);
  const [distUpgradeSlots, setDistUpgradeSlots] = useState<number>(7);
  const [distTalics, setDistTalics] = useState<TalicType[]>(() =>
    Array.from({ length: 7 }, () => TalicType.KEEN)
  );
  const [distReason, setDistReason] = useState('');
  const [catalogCount, setCatalogCount] = useState<number>(72_831);
  const [previewArchetype, setPreviewArchetype] = useState<
    'BELFEMALE' | 'BELMALE' | 'CORMALE' | 'CORFEMALE' | 'ACCRETIA'
  >('CORFEMALE');

  const formattedCatalogCount = catalogCount.toLocaleString('en-US');

  const [currencyType, setCurrencyType] = useState<'CASH_POINTS' | 'VOTE_POINTS'>('CASH_POINTS');
  const [currencyDelta, setCurrencyDelta] = useState<number>(1000);
  const [currencyReason, setCurrencyReason] = useState('');

  // Debounced character lookup by Name or Serial
  useEffect(() => {
    const trimmed = charLookupQuery.trim();
    if (trimmed.length === 0) {
      setCharMatches([]);
      setCharLookupLoading(false);
      setCharLookupError(null);
      return;
    }

    const seq = ++charLookupSeqRef.current;
    const controller = new AbortController();
    setCharLookupLoading(true);
    setCharLookupError(null);

    const timer = window.setTimeout(async () => {
      try {
        const res = await apiClient.get<CharacterLookupResponse>(
          '/administration/characters/lookup',
          {
            query: { query: trimmed },
            signal: controller.signal,
          }
        );
        if (charLookupSeqRef.current !== seq || controller.signal.aborted) return;

        let rows: CharacterLookupMatch[] = [];
        if (Array.isArray(res)) {
          rows = res;
        } else if (res && typeof res === 'object') {
          if (Array.isArray(res.items)) {
            rows = res.items;
          } else if (Array.isArray(res.characters)) {
            rows = res.characters;
          }
        }
        setCharMatches(rows);
      } catch {
        if (charLookupSeqRef.current !== seq || controller.signal.aborted) return;
        setCharMatches([]);
        setCharLookupError('Character lookup unavailable — you can still enter Character Serial manually.');
      } finally {
        if (charLookupSeqRef.current === seq && !controller.signal.aborted) {
          setCharLookupLoading(false);
        }
      }
    }, 250);

    return () => {
      window.clearTimeout(timer);
      controller.abort();
    };
  }, [charLookupQuery]);

  const handleSelectCatalogItem = (item: CatalogSearchItem): void => {
    setSelectedCatalogItem(item);
    const suggestion = getSuggestedUpgradeForCategory(item.category);
    setDistUpgradeSlots(suggestion.upgradeSlots);
    setDistTalics([...suggestion.talics]);
    setAutoPresetNote(suggestion.label);
  };

  const activeSelectedItem =
    selectedCatalogItem &&
    selectedCatalogItem.code.toLowerCase() === distItemCode.trim().toLowerCase()
      ? selectedCatalogItem
      : null;

  const selectedGradeColor = activeSelectedItem
    ? getItemGradeColor(activeSelectedItem.itemGrade)
    : undefined;
  const selectedGradeName =
    activeSelectedItem &&
    typeof activeSelectedItem.itemGrade === 'number' &&
    ITEM_GRADE_METADATA[activeSelectedItem.itemGrade]
      ? ITEM_GRADE_METADATA[activeSelectedItem.itemGrade]!.name
      : null;

  const currentBitmask = encodeTalicBitmaskClient(distUpgradeSlots, distTalics);
  const currentBitmaskHex = formatTalicBitmaskHex(currentBitmask);
  const currentUpgradeSummary = summarizeTalics(distUpgradeSlots, distTalics);
  const activeUpgradeTier = distTalics.length;

  return (
    <div className="store-layout">
      {canDistributeItems ? (
        <div className="cp-showcase cp-showcase-split">
          <div
            style={{
              position: 'relative',
              height: '360px',
              border: '1px solid var(--rule)',
              background: 'rgba(4, 7, 13, 0.72)',
            }}
          >
            <MemoCharacterStudioCanvas
              archetype={previewArchetype}
              weaponUpgradeTier={activeUpgradeTier}
              armorUpgradeTier={activeUpgradeTier}
              cameraPreset="weapon"
              autoRotate
            />
          </div>
          <div className="login-form">
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              tbl_ItemCharge Delivery
            </span>
            <h3 style={{ marginTop: '4px' }}>Distribute Item</h3>
            <label htmlFor="dist-arch">3D Preview Archetype</label>
            <select
              id="dist-arch"
              value={previewArchetype}
              onChange={(e) => setPreviewArchetype(e.target.value as typeof previewArchetype)}
            >
              <option value="CORFEMALE">CORFEMALE</option>
              <option value="CORMALE">CORMALE</option>
              <option value="BELFEMALE">BELFEMALE</option>
              <option value="BELMALE">BELMALE</option>
              <option value="ACCRETIA">ACCRETIA</option>
            </select>

            {/* Character Search (Name or Serial) + Manual Character Serial */}
            <div
              style={{
                display: 'grid',
                gridTemplateColumns: 'minmax(0, 1.35fr) minmax(0, 0.85fr)',
                gap: '10px',
                alignItems: 'end',
              }}
            >
              <div>
                <label htmlFor="dist-char-search">Character Search (Name or Serial)</label>
                <input
                  id="dist-char-search"
                  type="search"
                  value={charLookupQuery}
                  onChange={(e) => setCharLookupQuery(e.target.value)}
                  placeholder="Search character name or #serial..."
                  autoComplete="off"
                />
              </div>
              <div>
                <label htmlFor="dist-serial">Character Serial</label>
                <input
                  id="dist-serial"
                  type="number"
                  min={0}
                  value={distCharSerial}
                  onChange={(e) => {
                    const nextSerial = Number(e.target.value);
                    setDistCharSerial(nextSerial);
                    if (selectedCharacter && selectedCharacter.serial !== nextSerial) {
                      setSelectedCharacter(null);
                    }
                  }}
                />
              </div>
            </div>

            {charLookupLoading ? (
              <div style={{ marginTop: '6px', fontSize: '11.5px', color: 'var(--cora-gold)' }}>
                Searching characters…
              </div>
            ) : charLookupError ? (
              <div style={{ marginTop: '6px', fontSize: '11.5px', color: 'var(--frost-400)' }}>
                {charLookupError}
              </div>
            ) : charLookupQuery.trim().length > 0 && charMatches.length === 0 ? (
              <div style={{ marginTop: '6px', fontSize: '11.5px', color: 'var(--frost-400)' }}>
                No matching characters found for &ldquo;{charLookupQuery.trim()}&rdquo;.
              </div>
            ) : charMatches.length > 0 ? (
              <div
                role="listbox"
                aria-label="Matching characters"
                style={{
                  marginTop: '8px',
                  display: 'flex',
                  flexWrap: 'wrap',
                  gap: '6px',
                }}
              >
                {charMatches.map((ch) => {
                  const isPicked = distCharSerial === ch.serial;
                  const faction = resolveFactionLabel(ch.race);
                  return (
                    <button
                      key={ch.serial}
                      type="button"
                      role="option"
                      aria-selected={isPicked}
                      onClick={() => {
                        setDistCharSerial(ch.serial);
                        setSelectedCharacter(ch);
                      }}
                      style={{
                        display: 'inline-flex',
                        alignItems: 'center',
                        gap: '6px',
                        padding: '5px 10px',
                        border: isPicked
                          ? '1px solid var(--cora-gold)'
                          : '1px solid var(--rule-strong)',
                        background: isPicked
                          ? 'rgba(216, 176, 101, 0.16)'
                          : 'rgba(7, 12, 21, 0.72)',
                        color: isPicked ? 'var(--frost-100)' : 'var(--frost-200)',
                        fontSize: '11.5px',
                        fontFamily: 'var(--tech)',
                        cursor: 'pointer',
                      }}
                    >
                      <strong style={{ color: 'var(--cora-gold)', fontWeight: 600 }}>
                        {ch.name}
                      </strong>
                      <span>· Lv.{ch.level}</span>
                      <span style={{ color: 'var(--frost-400)' }}>· #{ch.serial}</span>
                      {faction ? (
                        <span
                          style={{
                            fontSize: '10px',
                            color: 'var(--frost-400)',
                            textTransform: 'uppercase',
                          }}
                        >
                          {faction}
                        </span>
                      ) : null}
                    </button>
                  );
                })}
              </div>
            ) : null}

            {selectedCharacter && selectedCharacter.serial === distCharSerial ? (
              <div
                style={{
                  marginTop: '6px',
                  fontSize: '11.5px',
                  color: 'var(--frost-200)',
                }}
              >
                Target:{' '}
                <strong style={{ color: 'var(--cora-gold)' }}>{selectedCharacter.name}</strong> ·
                Lv.{selectedCharacter.level} · Serial #{selectedCharacter.serial}
              </div>
            ) : null}

            <CatalogItemAutocomplete
              id="dist-code"
              label="Item Code"
              searchLabel={`Live ${formattedCatalogCount}-Item Catalog Search`}
              value={distItemCode}
              onChange={(nextCode) => {
                setDistItemCode(nextCode);
                if (
                  selectedCatalogItem &&
                  selectedCatalogItem.code.toLowerCase() !== nextCode.trim().toLowerCase()
                ) {
                  setSelectedCatalogItem(null);
                  setAutoPresetNote(null);
                }
              }}
              onSelectItem={handleSelectCatalogItem}
              onCatalogCountChange={setCatalogCount}
              placeholder="e.g. ikcm001 or iwstf65"
              searchPlaceholder={`Search ${formattedCatalogCount} AoP 4.15 items by name or code (min 2 chars)...`}
              required
            />

            {/* Crisp Selected-Item Banner with Grade Border & Category Tag */}
            {activeSelectedItem ? (
              <div
                role="status"
                aria-label="Selected catalog item details"
                style={{
                  marginTop: '10px',
                  padding: '10px 12px',
                  border: `1px solid ${selectedGradeColor ?? 'rgba(216, 176, 101, 0.45)'}`,
                  background: 'var(--panel, rgba(7, 12, 21, 0.78))',
                  boxShadow: selectedGradeColor
                    ? `inset 0 0 14px ${selectedGradeColor}1f`
                    : undefined,
                  display: 'flex',
                  alignItems: 'center',
                  gap: '12px',
                }}
              >
                <CatalogSpriteThumb
                  item={activeSelectedItem}
                  tilePx={42}
                  borderColor={selectedGradeColor}
                />
                <div style={{ minWidth: 0, flex: 1 }}>
                  <div
                    style={{
                      fontSize: '14px',
                      fontWeight: 600,
                      color: selectedGradeColor ?? 'var(--frost-100)',
                      whiteSpace: 'nowrap',
                      overflow: 'hidden',
                      textOverflow: 'ellipsis',
                    }}
                  >
                    {activeSelectedItem.name}
                  </div>
                  <div
                    style={{
                      display: 'flex',
                      flexWrap: 'wrap',
                      alignItems: 'center',
                      gap: '6px',
                      marginTop: '4px',
                      fontSize: '11.5px',
                      color: 'var(--frost-400)',
                    }}
                  >
                    <code style={{ color: 'var(--cora-gold)', fontFamily: 'var(--tech)' }}>
                      {activeSelectedItem.code}
                    </code>
                    <span>·</span>
                    <span className="cp-badge is-gold" style={{ fontSize: '10px', padding: '2px 7px' }}>
                      {formatCategoryTag(activeSelectedItem.category)}
                    </span>
                    {selectedGradeName ? (
                      <span
                        style={{
                          fontSize: '10.5px',
                          color: selectedGradeColor ?? 'var(--frost-200)',
                        }}
                      >
                        {selectedGradeName}
                      </span>
                    ) : null}
                    {activeSelectedItem.level > 0 ? (
                      <span>· Lv.{activeSelectedItem.level}</span>
                    ) : null}
                    {autoPresetNote ? (
                      <span style={{ color: 'var(--frost-400)', marginLeft: 'auto' }}>
                        Preset: {autoPresetNote}
                      </span>
                    ) : null}
                  </div>
                </div>
              </div>
            ) : null}

            <div style={{ marginTop: '4px' }}>
              <label htmlFor="dist-qty">Quantity</label>
              <input
                id="dist-qty"
                type="number"
                min={1}
                max={999}
                value={distQuantity}
                onChange={(e) => setDistQuantity(Math.max(1, Math.min(999, Number(e.target.value))))}
              />
            </div>

            <TalicUpgradeBuilder
              upgradeSlots={distUpgradeSlots}
              talics={distTalics}
              itemCategory={activeSelectedItem?.category ?? null}
              onChange={({ upgradeSlots, talics }) => {
                setDistUpgradeSlots(upgradeSlots);
                setDistTalics(talics);
              }}
            />

            <label htmlFor="dist-reason">Audit Reason</label>
            <input
              id="dist-reason"
              type="text"
              value={distReason}
              onChange={(e) => setDistReason(e.target.value)}
              placeholder="Distribution reason (min 5 chars)"
            />
            <button
              type="button"
              className="cta"
              disabled={!distItemCode.trim() || distReason.trim().length < 5}
              onClick={() => {
                const targetDisplay =
                  selectedCharacter && selectedCharacter.serial === distCharSerial
                    ? `${selectedCharacter.name} (#${distCharSerial})`
                    : `#${distCharSerial}`;
                onRequestConfirm({
                  kind: 'ITEM_DISTRIBUTE',
                  phrase: 'CONFIRM_ITEM_DISTRIBUTE',
                  title: 'Distribute Item via tbl_ItemCharge',
                  message: `Send ${distQuantity}x ${distItemCode.trim()} (${currentUpgradeSummary} · ${distTalics.length}/${distUpgradeSlots} slots · U=${currentBitmaskHex}) to character ${targetDisplay}.`,
                  payload: {
                    characterSerial: distCharSerial,
                    itemCode: distItemCode.trim(),
                    quantity: distQuantity,
                    upgradeSlots: distUpgradeSlots,
                    talics: distTalics,
                    reason: distReason.trim(),
                  },
                });
              }}
            >
              Distribute Item
            </button>
          </div>
        </div>
      ) : null}

      {canAdjustCurrency ? (
        <aside className="order-panel" aria-label="Currency Adjustment">
          <span className="eyebrow">ACID Ledger Mutation</span>
          <h3>Cash Coin Adjustment</h3>
          <div className="login-form" style={{ marginTop: '12px' }}>
            <label htmlFor="curr-acc">Target Account</label>
            <select
              id="curr-acc"
              value={targetAccountId}
              onChange={(e) => onSelectAccount(e.target.value)}
            >
              {accounts.map((a) => (
                <option key={a.id} value={a.id}>
                  {a.username} ({a.cash_points.toLocaleString()} CC)
                </option>
              ))}
            </select>
            <label htmlFor="curr-type">Currency</label>
            <select
              id="curr-type"
              value={currencyType}
              onChange={(e) => setCurrencyType(e.target.value as 'CASH_POINTS' | 'VOTE_POINTS')}
            >
              <option value="CASH_POINTS">CASH_POINTS</option>
              <option value="VOTE_POINTS">VOTE_POINTS</option>
            </select>
            <label htmlFor="curr-delta">Delta</label>
            <input
              id="curr-delta"
              type="number"
              value={currencyDelta}
              onChange={(e) => setCurrencyDelta(Number(e.target.value))}
            />
            <label htmlFor="curr-reason">Audit Reason</label>
            <input
              id="curr-reason"
              type="text"
              value={currencyReason}
              onChange={(e) => setCurrencyReason(e.target.value)}
              placeholder="Audit reason (min 5 chars)"
            />
            <button
              type="button"
              className="cta"
              disabled={!targetAccountId || currencyDelta === 0 || currencyReason.trim().length < 5}
              onClick={() =>
                onRequestConfirm({
                  kind: 'CURRENCY',
                  phrase: 'CONFIRM_CURRENCY_ADJUST',
                  title: 'Adjust Account Currency',
                  message: `Adjust ${currencyType} by ${currencyDelta} for account ${targetAccountId}.`,
                  payload: {
                    accountId: targetAccountId,
                    currencyType,
                    delta: currencyDelta,
                    reason: currencyReason.trim(),
                  },
                })
              }
            >
              Adjust Currency
            </button>
          </div>
        </aside>
      ) : null}
    </div>
  );
}
