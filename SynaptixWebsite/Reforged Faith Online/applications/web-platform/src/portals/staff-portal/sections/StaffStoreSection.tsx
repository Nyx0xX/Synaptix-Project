import React, { useEffect, useRef, useState } from 'react';
import {
  ItemCategory,
  type CatalogSearchItem,
  type TalicType,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import { CatalogItemAutocomplete } from '../components/CatalogItemAutocomplete.js';
import {
  TalicUpgradeBuilder,
  encodeTalicBitmaskClient,
  formatTalicBitmaskHex,
  getSuggestedUpgradeForCategory,
  isEquipmentCategory,
  parseTalicsJson,
  summarizeTalics,
} from '../components/TalicUpgradeBuilder.js';
import type { AdminProductRow, StaffFeedback } from '../types.js';

export interface StaffStoreSectionProps {
  products: AdminProductRow[];
  onFeedback: (feedback: StaffFeedback | null) => void;
  onRefresh: () => Promise<void>;
}

export function StaffStoreSection({
  products,
  onFeedback,
  onRefresh,
}: StaffStoreSectionProps): React.ReactElement {
  const [prodCode, setProdCode] = useState('');
  const [prodName, setProdName] = useState('');
  const [prodDesc, setProdDesc] = useState('');
  const [prodPrice, setProdPrice] = useState(500);
  const [prodCategory, setProdCategory] = useState<ItemCategory>(ItemCategory.BOX);
  const [prodUpgradeSlots, setProdUpgradeSlots] = useState<number>(0);
  const [prodTalics, setProdTalics] = useState<TalicType[]>([]);
  const [upgradeBuilderOpen, setUpgradeBuilderOpen] = useState(false);
  const [submitting, setSubmitting] = useState(false);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

  const showUpgradeBuilder = isEquipmentCategory(prodCategory) || upgradeBuilderOpen;

  const handleSelectCatalogItem = (item: CatalogSearchItem): void => {
    setProdCategory(item.category);
    if (!prodName.trim()) {
      setProdName(item.name);
    }
    if (isEquipmentCategory(item.category)) {
      const suggestion = getSuggestedUpgradeForCategory(item.category);
      setProdUpgradeSlots(suggestion.upgradeSlots);
      setProdTalics([...suggestion.talics]);
      setUpgradeBuilderOpen(true);
    } else {
      setProdUpgradeSlots(0);
      setProdTalics([]);
      setUpgradeBuilderOpen(false);
    }
  };

  const handleCreateProduct = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    if (submitting) return;
    onFeedback(null);
    setSubmitting(true);
    try {
      await apiClient.post('/administration/store/products', {
        itemCode: prodCode.trim(),
        name: prodName.trim(),
        description: prodDesc.trim(),
        category: prodCategory,
        priceCashPoints: prodPrice,
        stackQuantity: 1,
        featured: false,
        upgradeSlots: prodUpgradeSlots,
        talics: prodTalics,
      });
      if (!mountedRef.current) return;
      onFeedback({ type: 'success', text: `Created Web Store product '${prodName}'.` });
      setProdCode('');
      setProdName('');
      setProdDesc('');
      setProdCategory(ItemCategory.BOX);
      setProdUpgradeSlots(0);
      setProdTalics([]);
      setUpgradeBuilderOpen(false);
      await onRefresh();
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to create store product.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setSubmitting(false);
    }
  };

  return (
    <div className="store-layout">
      <div className="cp-table-wrap">
        <table className="cp-table">
          <thead>
            <tr>
              <th>Product Name</th>
              <th>Item Code</th>
              <th>Price</th>
              <th>Status</th>
            </tr>
          </thead>
          <tbody>
            {products.length === 0 ? (
              <tr>
                <td colSpan={4} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                  No Web Store products registered yet.
                </td>
              </tr>
            ) : (
              products.map((p) => {
                const slots = Math.max(0, Math.min(7, Math.trunc(p.upgrade_slots ?? 0)));
                const parsedTalics = parseTalicsJson(p.talics_json).slice(0, slots);
                const upgradeSummary = slots > 0 ? summarizeTalics(slots, parsedTalics) : null;
                const upgradeHex =
                  slots > 0
                    ? formatTalicBitmaskHex(encodeTalicBitmaskClient(slots, parsedTalics))
                    : null;

                return (
                  <tr key={p.id}>
                    <td>{p.name}</td>
                    <td>
                      <span
                        style={{
                          display: 'inline-flex',
                          alignItems: 'center',
                          flexWrap: 'wrap',
                          gap: '6px',
                        }}
                      >
                        <span>{p.item_code}</span>
                        {slots > 0 ? (
                          <span
                            className="cp-badge is-gold"
                            title={
                              upgradeSummary && upgradeHex
                                ? `${upgradeSummary} · ${parsedTalics.length}/${slots} slots · U=${upgradeHex}`
                                : undefined
                            }
                            style={{ fontSize: '10px', padding: '2px 7px' }}
                          >
                            +{parsedTalics.length}
                            {parsedTalics.length < slots ? ` (${slots}s)` : ''}
                          </span>
                        ) : null}
                      </span>
                    </td>
                    <td>{p.price_cash_points.toLocaleString()} CC</td>
                    <td>
                      <span className={`cp-badge${p.active === 1 ? ' is-gold' : ''}`}>
                        {p.active === 1 ? 'Active' : 'Archived'}
                      </span>
                    </td>
                  </tr>
                );
              })
            )}
          </tbody>
        </table>
      </div>

      <aside className="order-panel" aria-label="Add Store Product">
        <span className="eyebrow">Catalog</span>
        <h3>Add Store Product</h3>
        <form onSubmit={handleCreateProduct} className="login-form" style={{ marginTop: '12px' }}>
          <CatalogItemAutocomplete
            id="store-item-code"
            label="Item Code"
            searchLabel="Catalog Item Lookup"
            value={prodCode}
            onChange={(nextCode) => setProdCode(nextCode)}
            onSelectItem={handleSelectCatalogItem}
            placeholder="e.g. ikcm001"
            searchPlaceholder="Search AoP 4.15 items by name or code..."
            required
          />

          <label htmlFor="store-prod-name">Product Name</label>
          <input
            id="store-prod-name"
            type="text"
            required
            value={prodName}
            onChange={(e) => setProdName(e.target.value)}
            placeholder="Product Name"
          />

          <label htmlFor="store-prod-price">Price (CC)</label>
          <input
            id="store-prod-price"
            type="number"
            required
            min={1}
            value={prodPrice}
            onChange={(e) => setProdPrice(Number(e.target.value))}
            placeholder="Price (CC)"
          />

          <label htmlFor="store-prod-desc">Description</label>
          <input
            id="store-prod-desc"
            type="text"
            required
            minLength={5}
            value={prodDesc}
            onChange={(e) => setProdDesc(e.target.value)}
            placeholder="Product description..."
          />

          {!isEquipmentCategory(prodCategory) ? (
            <div style={{ marginTop: '12px' }}>
              <button
                type="button"
                onClick={() => setUpgradeBuilderOpen((prev) => !prev)}
                style={{
                  background: 'none',
                  border: '1px solid var(--rule-strong)',
                  color: 'var(--cora-gold)',
                  padding: '6px 10px',
                  fontSize: '11px',
                  fontFamily: 'var(--tech)',
                  letterSpacing: '0.08em',
                  textTransform: 'uppercase',
                  cursor: 'pointer',
                  width: '100%',
                }}
              >
                {upgradeBuilderOpen ? 'Hide Talic Upgrades' : '+ Configure Talic Upgrades (+0..+7)'}
              </button>
            </div>
          ) : null}

          {showUpgradeBuilder ? (
            <TalicUpgradeBuilder
              compact
              upgradeSlots={prodUpgradeSlots}
              talics={prodTalics}
              itemCategory={prodCategory}
              onChange={({ upgradeSlots, talics }) => {
                setProdUpgradeSlots(upgradeSlots);
                setProdTalics(talics);
              }}
            />
          ) : null}

          <button type="submit" className="cta" disabled={submitting}>
            {submitting ? 'Creating...' : 'Create Product'}
          </button>
        </form>
      </aside>
    </div>
  );
}
