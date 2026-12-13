import React, { useState } from 'react';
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

  const handleCreateProduct = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);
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
      onFeedback({ type: 'success', text: `Created Web Store product '${prodName}'.` });
      setProdCode('');
      setProdName('');
      setProdDesc('');
      await onRefresh();
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to create store product.';
      onFeedback({ type: 'error', text: msg });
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
            {products.map((p) => (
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
            ))}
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
          <button type="submit" className="cta">
            Create Product
          </button>
        </form>
      </aside>
    </div>
  );
}
