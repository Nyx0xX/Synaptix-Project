import React, { useState } from 'react';
import { TalicType } from '@reforged-faith/shared-contracts';
import { CharacterStudioCanvas } from '../../../engine-3d/index.js';
import { CatalogItemAutocomplete } from '../components/CatalogItemAutocomplete.js';
import type { AdminAccountRow, PendingConfirmAction } from '../types.js';

const MemoCharacterStudioCanvas = React.memo(CharacterStudioCanvas);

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
  const [distItemCode, setDistItemCode] = useState('iwstf65');
  const [distQuantity, setDistQuantity] = useState<number>(1);
  const [distUpgradeSlots, setDistUpgradeSlots] = useState<number>(7);
  const [distReason, setDistReason] = useState('');
  const [catalogCount, setCatalogCount] = useState<number>(72_831);
  const [previewArchetype, setPreviewArchetype] = useState<
    'BELFEMALE' | 'BELMALE' | 'CORMALE' | 'CORFEMALE' | 'ACCRETIA'
  >('CORFEMALE');

  const formattedCatalogCount = catalogCount.toLocaleString('en-US');

  const [currencyType, setCurrencyType] = useState<'CASH_POINTS' | 'VOTE_POINTS'>('CASH_POINTS');
  const [currencyDelta, setCurrencyDelta] = useState<number>(1000);
  const [currencyReason, setCurrencyReason] = useState('');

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
              weaponUpgradeTier={distUpgradeSlots}
              armorUpgradeTier={distUpgradeSlots}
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
            <label htmlFor="dist-serial">Character Serial</label>
            <input
              id="dist-serial"
              type="number"
              min={0}
              value={distCharSerial}
              onChange={(e) => setDistCharSerial(Number(e.target.value))}
            />

            <CatalogItemAutocomplete
              id="dist-code"
              label="Item Code"
              searchLabel={`Live ${formattedCatalogCount}-Item Catalog Search`}
              value={distItemCode}
              onChange={(nextCode) => setDistItemCode(nextCode)}
              onCatalogCountChange={setCatalogCount}
              placeholder="e.g. iwstf65"
              searchPlaceholder={`Search ${formattedCatalogCount} AoP 4.15 items by name or code (min 2 chars)...`}
              required
            />

            <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: '10px' }}>
              <div>
                <label htmlFor="dist-qty">Quantity</label>
                <input
                  id="dist-qty"
                  type="number"
                  min={1}
                  max={999}
                  value={distQuantity}
                  onChange={(e) => setDistQuantity(Number(e.target.value))}
                />
              </div>
              <div>
                <label htmlFor="dist-talic">Talic Slots (0–7)</label>
                <input
                  id="dist-talic"
                  type="number"
                  min={0}
                  max={7}
                  value={distUpgradeSlots}
                  onChange={(e) => setDistUpgradeSlots(Number(e.target.value))}
                />
              </div>
            </div>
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
              onClick={() =>
                onRequestConfirm({
                  kind: 'ITEM_DISTRIBUTE',
                  phrase: 'CONFIRM_ITEM_DISTRIBUTE',
                  title: 'Distribute Item via tbl_ItemCharge',
                  message: `Send ${distQuantity}x ${distItemCode.trim()} (+${distUpgradeSlots}) to character #${distCharSerial}.`,
                  payload: {
                    characterSerial: distCharSerial,
                    itemCode: distItemCode.trim(),
                    quantity: distQuantity,
                    upgradeSlots: distUpgradeSlots,
                    talics: Array.from({ length: distUpgradeSlots }, () => TalicType.KEEN),
                    reason: distReason.trim(),
                  },
                })
              }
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
