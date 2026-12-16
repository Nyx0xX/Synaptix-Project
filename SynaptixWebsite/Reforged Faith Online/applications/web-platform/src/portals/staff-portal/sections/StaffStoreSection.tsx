import React, { useEffect, useRef, useState } from 'react';
import { ItemCategory } from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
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
  const [submitting, setSubmitting] = useState(false);
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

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
        category: ItemCategory.BOX,
        priceCashPoints: prodPrice,
        stackQuantity: 1,
        featured: false,
      });
      if (!mountedRef.current) return;
      onFeedback({ type: 'success', text: `Created Web Store product '${prodName}'.` });
      setProdCode('');
      setProdName('');
      setProdDesc('');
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
              products.map((p) => (
                <tr key={p.id}>
                  <td>{p.name}</td>
                  <td>{p.item_code}</td>
                  <td>{p.price_cash_points.toLocaleString()} CC</td>
                  <td>
                    <span className={`cp-badge${p.active === 1 ? ' is-gold' : ''}`}>
                      {p.active === 1 ? 'Active' : 'Archived'}
                    </span>
                  </td>
                </tr>
              ))
            )}
          </tbody>
        </table>
      </div>

      <aside className="order-panel" aria-label="Add Store Product">
        <span className="eyebrow">Catalog</span>
        <h3>Add Store Product</h3>
        <form onSubmit={handleCreateProduct} className="login-form" style={{ marginTop: '12px' }}>
          <input
            type="text"
            required
            value={prodCode}
            onChange={(e) => setProdCode(e.target.value)}
            placeholder="Item Code"
          />
          <input
            type="text"
            required
            value={prodName}
            onChange={(e) => setProdName(e.target.value)}
            placeholder="Product Name"
          />
          <input
            type="number"
            required
            min={1}
            value={prodPrice}
            onChange={(e) => setProdPrice(Number(e.target.value))}
            placeholder="Price (CC)"
          />
          <input
            type="text"
            required
            minLength={5}
            value={prodDesc}
            onChange={(e) => setProdDesc(e.target.value)}
            placeholder="Product description..."
          />
          <button type="submit" className="cta" disabled={submitting}>
            {submitting ? 'Creating...' : 'Create Product'}
          </button>
        </form>
      </aside>
    </div>
  );
}
