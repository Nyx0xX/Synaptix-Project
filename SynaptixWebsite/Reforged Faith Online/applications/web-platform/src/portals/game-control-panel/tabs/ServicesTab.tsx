import React, { useEffect, useRef, useState } from 'react';
import { ConfirmationModal } from '@reforged-faith/design-system';
import type {
  CharacterSummary,
  StoreOrder,
  StoreProduct,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import { useIdempotencyIntent } from '../../../configuration/idempotencyIntent.js';
import type { PortalFeedback } from '../types.js';

export interface ServicesTabProps {
  characters: CharacterSummary[];
  selectedSerial: number | null;
  storeCatalog: StoreProduct[];
  orders: StoreOrder[];
  onFeedback: (feedback: PortalFeedback | null) => void;
  onRefresh: () => Promise<void>;
}

export const ServicesTab = React.memo(function ServicesTab({
  characters,
  selectedSerial,
  storeCatalog,
  orders,
  onFeedback,
  onRefresh,
}: ServicesTabProps): React.ReactElement {
  const mountedRef = useRef(true);
  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);
  const [couponCode, setCouponCode] = useState('');
  const [couponCharSerial, setCouponCharSerial] = useState<number>(
    () => selectedSerial ?? characters[0]?.serial ?? 0
  );
  const [couponSubmitting, setCouponSubmitting] = useState(false);
  const { keyFor: couponKeyFor, release: releaseCouponKey } = useIdempotencyIntent();
  const { keyFor: orderKeyFor, release: releaseOrderKey } = useIdempotencyIntent();

  const [pendingProduct, setPendingProduct] = useState<StoreProduct | null>(null);
  const [purchasing, setPurchasing] = useState(false);

  const effectiveCharSerial =
    couponCharSerial > 0 ? couponCharSerial : (selectedSerial ?? characters[0]?.serial ?? 0);

  const handleCouponRedeem = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);
    setCouponSubmitting(true);
    try {
      const redeemPayload = {
        code: couponCode.trim(),
        characterSerial: effectiveCharSerial,
      };
      const result = await apiClient.post<{
        couponCode: string;
        title: string;
        characterName: string;
      }>('/account/coupons/redeem', redeemPayload, {
        idempotencyKey: couponKeyFor(JSON.stringify(redeemPayload)),
      });
      releaseCouponKey();
      if (!mountedRef.current) return;
      onFeedback({
        type: 'success',
        text: `Redeemed ${result.couponCode} (${result.title}) for ${result.characterName}.`,
      });
      setCouponCode('');
      await onRefresh();
    } catch (err) {
      if (err instanceof ApiClientError) {
        releaseCouponKey();
      }
      if (!mountedRef.current) return;
      const msg =
        err instanceof ApiClientError
          ? err.status === 409
            ? `Duplicate blocked: ${err.message}`
            : err.message
          : 'Coupon redemption failed.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setCouponSubmitting(false);
    }
  };

  const handleQuickStoreOrder = async (product: StoreProduct): Promise<void> => {
    onFeedback(null);
    try {
      const orderPayload = {
        productId: product.id,
        characterSerial: selectedSerial ?? characters[0]?.serial,
        quantity: 1,
      };
      const order = await apiClient.post<StoreOrder>('/account/store/orders', orderPayload, {
        idempotencyKey: orderKeyFor(JSON.stringify(orderPayload)),
      });
      releaseOrderKey();
      if (!mountedRef.current) return;
      onFeedback({
        type: 'success',
        text: `Order ${order.id} delivered: ${order.productName} (${order.characterName}).`,
      });
      await onRefresh();
    } catch (err) {
      if (err instanceof ApiClientError) {
        releaseOrderKey();
      }
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Purchase failed.';
      onFeedback({ type: 'error', text: msg });
    }
  };

  const handleConfirmPurchase = async (): Promise<void> => {
    if (!pendingProduct || purchasing) return;
    setPurchasing(true);
    try {
      await handleQuickStoreOrder(pendingProduct);
    } finally {
      if (mountedRef.current) {
        setPurchasing(false);
        setPendingProduct(null);
      }
    }
  };

  return (
    <div className="store-layout">
      <div style={{ display: 'grid', gap: '24px' }}>
        <section className="cp-showcase">
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Cash Coin &amp; Premium Quartermaster
          </span>
          <h3>Web Store Packages</h3>
          <div className="package-options" style={{ marginTop: '16px' }}>
            {storeCatalog.slice(0, 6).map((prod) => {
              const gatewayRequired = prod.productKind === 'CASH_PACK';
              return (
                <button
                  key={prod.id}
                  type="button"
                  disabled={gatewayRequired}
                  onClick={() => setPendingProduct(prod)}
                >
                  <span className="package-check" aria-hidden="true" />
                  <strong>{prod.name}</strong>
                  <span>{prod.priceCashPoints.toLocaleString()} CC</span>
                  <small>{gatewayRequired ? 'Payment gateway coming soon' : 'Activate / Deliver'}</small>
                </button>
              );
            })}
          </div>
        </section>

        <div>
          <span className="eyebrow" style={{ display: 'block', marginBottom: '12px' }}>
            Order History
          </span>
          <div className="cp-table-wrap">
            <table className="cp-table">
              <thead>
                <tr>
                  <th>Order ID</th>
                  <th>Product</th>
                  <th>Character</th>
                  <th>Total</th>
                  <th>Status</th>
                </tr>
              </thead>
              <tbody>
                {orders.length === 0 ? (
                  <tr>
                    <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                      No orders placed yet.
                    </td>
                  </tr>
                ) : (
                  orders.map((ord) => (
                    <tr key={ord.id}>
                      <td>{ord.id}</td>
                      <td>{ord.productName}</td>
                      <td>{ord.characterName}</td>
                      <td>{ord.totalCashPoints.toLocaleString()} CC</td>
                      <td>
                        <span className="cp-badge is-gold">{ord.status.replace(/_/g, ' ')}</span>
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </div>
        </div>
      </div>

      <aside className="order-panel" aria-label="Coupon Redemption">
        <span className="eyebrow">Covenant Voucher</span>
        <h3>Coupon Redemption</h3>
        <p className="order-note" style={{ marginTop: '6px', marginBottom: '14px' }}>
          Delivers rewards directly to your in-game character mailbox with idempotency protection.
        </p>
        <form onSubmit={handleCouponRedeem} className="login-form">
          <label htmlFor="gcp-coupon-code">Coupon Code</label>
          <input
            id="gcp-coupon-code"
            type="text"
            required
            value={couponCode}
            onChange={(e) => setCouponCode(e.target.value)}
            placeholder="ETHER-WELCOME-2026"
            style={{ textTransform: 'uppercase' }}
          />
          <label htmlFor="gcp-coupon-char">Target Character</label>
          <select
            id="gcp-coupon-char"
            value={effectiveCharSerial}
            onChange={(e) => setCouponCharSerial(Number(e.target.value))}
          >
            {characters.map((c) => (
              <option key={c.serial} value={c.serial}>
                {c.name} (Lv.{c.level} {c.className})
              </option>
            ))}
          </select>
          <button
            type="submit"
            className="cta"
            disabled={couponSubmitting}
            style={{ marginTop: '8px' }}
          >
            {couponSubmitting ? 'Redeeming...' : 'Redeem Coupon'}
          </button>
        </form>
      </aside>

      <ConfirmationModal
        open={Boolean(pendingProduct)}
        onClose={() => {
          if (!purchasing) setPendingProduct(null);
        }}
        onConfirm={() => void handleConfirmPurchase()}
        title="Confirm purchase"
        message={
          pendingProduct
            ? `${pendingProduct.name} for ${pendingProduct.priceCashPoints.toLocaleString()} Cash Points. This will be charged to your account immediately.`
            : ''
        }
        confirmLabel="Buy now"
        cancelLabel="Cancel"
        loading={purchasing}
      />
    </div>
  );
});
