import React, { useState } from 'react';
import type {
  AdminCoupon,
  CatalogSearchItem,
  TalicType,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import { CatalogItemAutocomplete } from '../components/CatalogItemAutocomplete.js';
import {
  TalicUpgradeBuilder,
  getSuggestedUpgradeForCategory,
  summarizeTalics,
} from '../components/TalicUpgradeBuilder.js';
import { TypedConfirmationModal } from '../components/TypedConfirmationModal.js';
import type { StaffFeedback } from '../types.js';

export interface StaffCouponsSectionProps {
  coupons: AdminCoupon[];
  onFeedback: (feedback: StaffFeedback | null) => void;
  onRefresh: () => Promise<void>;
}

function formatCouponRewards(coupon: AdminCoupon): string {
  const parts: string[] = [];
  if (coupon.rewardCashPoints > 0) {
    parts.push(`+${coupon.rewardCashPoints.toLocaleString()} CC`);
  }
  if (coupon.rewardPremiumDays > 0) {
    parts.push(`+${coupon.rewardPremiumDays}d Premium`);
  }
  if (coupon.rewardItemCode) {
    const slots = Math.max(0, Math.min(7, Math.trunc(coupon.rewardUpgradeSlots ?? 0)));
    const talics = Array.isArray(coupon.rewardTalics) ? coupon.rewardTalics : [];
    const upgradeSuffix = slots > 0 ? ` (${summarizeTalics(slots, talics)})` : '';
    parts.push(`${Math.max(1, coupon.rewardItemQuantity)}x ${coupon.rewardItemCode}${upgradeSuffix}`);
  }
  return parts.length > 0 ? parts.join(' · ') : '—';
}

function resolveCouponStatus(coupon: AdminCoupon): { label: string; isGold: boolean } {
  const isActive = Boolean(coupon.active);
  if (!isActive) {
    return { label: 'Disabled', isGold: false };
  }
  if (coupon.expiresAt && new Date(coupon.expiresAt).getTime() < Date.now()) {
    return { label: 'Expired', isGold: false };
  }
  if (coupon.redemptionCount >= coupon.maxRedemptions) {
    return { label: 'Depleted', isGold: false };
  }
  return { label: 'Active', isGold: true };
}

const PROMO_CODE_ALPHABET = 'ABCDEFGHJKMNPQRSTVWXYZ23456789';

function generateCryptographicPromoCode(): string {
  const bytes = new Uint8Array(12);
  crypto.getRandomValues(bytes);
  let raw = '';
  for (let i = 0; i < bytes.length; i += 1) {
    // 32 divides 256 evenly (256 / 32 = 8), so bitwise mask (& 31) has zero modulo bias.
    raw += PROMO_CODE_ALPHABET[bytes[i]! & 31]!;
  }
  return `NOVUS-${raw.slice(0, 4)}-${raw.slice(4, 8)}-${raw.slice(8, 12)}`;
}

export function StaffCouponsSection({
  coupons,
  onFeedback,
  onRefresh,
}: StaffCouponsSectionProps): React.ReactElement {
  const [code, setCode] = useState('');
  const [title, setTitle] = useState('');
  const [rewardCashPoints, setRewardCashPoints] = useState<number>(500);
  const [rewardPremiumDays, setRewardPremiumDays] = useState<number>(0);
  const [rewardItemCode, setRewardItemCode] = useState('');
  const [rewardItemCategory, setRewardItemCategory] = useState<number | null>(null);
  const [rewardUpgradeSlots, setRewardUpgradeSlots] = useState<number>(0);
  const [rewardTalics, setRewardTalics] = useState<TalicType[]>([]);
  const [rewardItemQuantity, setRewardItemQuantity] = useState<number>(1);
  const [maxRedemptions, setMaxRedemptions] = useState<number>(100);
  const [expiresAt, setExpiresAt] = useState('');
  const [submitting, setSubmitting] = useState(false);
  const [togglingId, setTogglingId] = useState<string | null>(null);
  const [pendingCreate, setPendingCreate] = useState<Record<string, unknown> | null>(null);

  const generatePromoCode = (): void => {
    setCode(generateCryptographicPromoCode());
  };

  const handleToggleCoupon = async (coupon: AdminCoupon): Promise<void> => {
    setTogglingId(coupon.id);
    onFeedback(null);
    try {
      await apiClient.patch(`/administration/coupons/${encodeURIComponent(coupon.id)}/toggle`, {});
      const nextVerb = Boolean(coupon.active) ? 'disabled' : 'enabled';
      onFeedback({
        type: 'success',
        text: `Promo coupon '${coupon.code}' ${nextVerb} and recorded in audit logs.`,
      });
      await onRefresh();
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to toggle coupon state.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      setTogglingId(null);
    }
  };

  const handleCreateCoupon = (event: React.FormEvent): void => {
    event.preventDefault();
    onFeedback(null);

    const normalizedCode = code.trim().toUpperCase();
    const normalizedTitle = title.trim();
    const normalizedItemCode = rewardItemCode.trim() || null;

    if (rewardCashPoints <= 0 && rewardPremiumDays <= 0 && !normalizedItemCode) {
      onFeedback({
        type: 'error',
        text: 'Specify at least one reward (Cash Coins, Premium Days, or Item Code).',
      });
      return;
    }

    let isoExpiresAt: string | null = null;
    if (expiresAt.trim()) {
      const parsedDate = new Date(expiresAt);
      if (Number.isNaN(parsedDate.getTime())) {
        onFeedback({ type: 'error', text: 'Invalid expiration timestamp.' });
        return;
      }
      isoExpiresAt = parsedDate.toISOString();
    }

    setPendingCreate({
      code: normalizedCode,
      title: normalizedTitle,
      rewardCashPoints: Math.min(100_000, Math.max(0, Math.trunc(rewardCashPoints))),
      rewardPremiumDays: Math.min(365, Math.max(0, Math.trunc(rewardPremiumDays))),
      rewardItemCode: normalizedItemCode,
      rewardItemQuantity: Math.max(1, Math.min(999, Math.trunc(rewardItemQuantity))),
      rewardUpgradeSlots: normalizedItemCode ? rewardUpgradeSlots : 0,
      rewardTalics: normalizedItemCode ? rewardTalics : [],
      maxRedemptions: Math.min(100_000, Math.max(1, Math.trunc(maxRedemptions))),
      expiresAt: isoExpiresAt,
    });
  };

  const executeCreateCoupon = async (): Promise<void> => {
    if (!pendingCreate) return;
    const createdCode = String(pendingCreate['code']);
    const createdTitle = String(pendingCreate['title']);
    setSubmitting(true);
    try {
      await apiClient.post(
        '/administration/coupons',
        { ...pendingCreate, confirmationPhrase: 'CONFIRM_COUPON_CREATE' },
        { includeIdempotencyKey: true }
      );

      onFeedback({
        type: 'success',
        text: `Created promo coupon '${createdCode}' (${createdTitle}).`,
      });
      setPendingCreate(null);
      setCode('');
      setTitle('');
      setRewardCashPoints(500);
      setRewardPremiumDays(0);
      setRewardItemCode('');
      setRewardItemCategory(null);
      setRewardUpgradeSlots(0);
      setRewardTalics([]);
      setRewardItemQuantity(1);
      setMaxRedemptions(100);
      setExpiresAt('');
      await onRefresh();
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Failed to create promo coupon.';
      onFeedback({ type: 'error', text: msg });
      setPendingCreate(null);
    } finally {
      setSubmitting(false);
    }
  };

  const activeCount = coupons.filter((c) => resolveCouponStatus(c).isGold).length;

  return (
    <div className="store-layout">
      <div style={{ display: 'grid', gap: '16px' }}>
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'baseline',
            flexWrap: 'wrap',
            gap: '12px',
          }}
        >
          <div>
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Promotional Registry · ACID Single-Claim Ledger
            </span>
            <h3 style={{ margin: '6px 0 0', font: '500 22px var(--display)' }}>
              Coupons &amp; Drops Studio
            </h3>
          </div>
          <span className="cp-badge is-gold">
            {activeCount} Active / {coupons.length} Total
          </span>
        </div>

        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Code</th>
                <th>Title</th>
                <th>Rewards</th>
                <th>Usage</th>
                <th>Status</th>
                <th>Action</th>
              </tr>
            </thead>
            <tbody>
              {coupons.length === 0 ? (
                <tr>
                  <td colSpan={6} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No promotional coupons configured yet. Create your first drop code on the right.
                  </td>
                </tr>
              ) : (
                coupons.map((coupon) => {
                  const status = resolveCouponStatus(coupon);
                  const isActive = Boolean(coupon.active);
                  return (
                    <tr key={coupon.id}>
                      <td>
                        <strong style={{ color: 'var(--cora-gold)', letterSpacing: '0.08em' }}>
                          {coupon.code}
                        </strong>
                        {coupon.expiresAt ? (
                          <div
                            style={{
                              fontSize: '10px',
                              color: 'var(--frost-400)',
                              marginTop: '3px',
                            }}
                          >
                            Exp: {new Date(coupon.expiresAt).toLocaleDateString()}
                          </div>
                        ) : null}
                      </td>
                      <td>{coupon.title}</td>
                      <td>{formatCouponRewards(coupon)}</td>
                      <td>
                        {coupon.redemptionCount.toLocaleString()} /{' '}
                        {coupon.maxRedemptions.toLocaleString()}
                      </td>
                      <td>
                        <span className={`cp-badge${status.isGold ? ' is-gold' : ''}`}>
                          {status.label}
                        </span>
                      </td>
                      <td>
                        <button
                          type="button"
                          className="cta"
                          disabled={togglingId === coupon.id}
                          onClick={() => void handleToggleCoupon(coupon)}
                          style={{
                            padding: '6px 12px',
                            fontSize: '9px',
                            borderColor: isActive ? 'var(--rule-strong)' : undefined,
                            color: isActive ? 'var(--frost-200)' : undefined,
                          }}
                        >
                          {togglingId === coupon.id
                            ? 'Updating…'
                            : isActive
                              ? 'Disable'
                              : 'Enable'}
                        </button>
                      </td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        </div>
      </div>

      <aside className="order-panel" aria-label="Create Promo Coupon">
        <span className="eyebrow">Drops &amp; Entitlements</span>
        <h3>Create Promo Coupon</h3>
        <form onSubmit={handleCreateCoupon} className="login-form" style={{ marginTop: '12px' }}>
          <div
            style={{
              display: 'flex',
              justifyContent: 'space-between',
              alignItems: 'baseline',
              marginTop: '12px',
              marginBottom: '8px',
            }}
          >
            <label htmlFor="coupon-code" style={{ margin: 0 }}>
              Promo Code
            </label>
            <button
              type="button"
              onClick={generatePromoCode}
              style={{
                background: 'none',
                border: 0,
                padding: 0,
                color: 'var(--cora-gold)',
                fontSize: '10px',
                fontFamily: 'var(--tech)',
                letterSpacing: '0.1em',
                textTransform: 'uppercase',
                cursor: 'pointer',
              }}
            >
              Auto-Generate
            </button>
          </div>
          <input
            id="coupon-code"
            type="text"
            required
            minLength={4}
            maxLength={32}
            value={code}
            onChange={(e) => setCode(e.target.value.toUpperCase())}
            placeholder="e.g. ETHERLAUNCH26"
          />

          <label htmlFor="coupon-title">Campaign Title</label>
          <input
            id="coupon-title"
            type="text"
            required
            minLength={2}
            maxLength={120}
            value={title}
            onChange={(e) => setTitle(e.target.value)}
            placeholder="Founder Supply Drop"
          />

          <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: '10px' }}>
            <div>
              <label htmlFor="coupon-cc">Cash Coins (CC)</label>
              <input
                id="coupon-cc"
                type="number"
                min={0}
                max={100000}
                value={rewardCashPoints}
                onChange={(e) => setRewardCashPoints(Math.max(0, Number(e.target.value)))}
              />
            </div>
            <div>
              <label htmlFor="coupon-prem">Premium Days</label>
              <input
                id="coupon-prem"
                type="number"
                min={0}
                max={365}
                value={rewardPremiumDays}
                onChange={(e) => setRewardPremiumDays(Math.max(0, Number(e.target.value)))}
              />
            </div>
          </div>

          <CatalogItemAutocomplete
            id="coupon-item-code"
            label="Reward Item Code (Optional)"
            searchLabel="Catalog Item Lookup"
            value={rewardItemCode}
            onChange={(nextCode) => {
              setRewardItemCode(nextCode);
              if (!nextCode.trim()) {
                setRewardItemCategory(null);
                setRewardUpgradeSlots(0);
                setRewardTalics([]);
              }
            }}
            onSelectItem={(item: CatalogSearchItem) => {
              setRewardItemCategory(item.category);
              const suggestion = getSuggestedUpgradeForCategory(item.category);
              setRewardUpgradeSlots(suggestion.upgradeSlots);
              setRewardTalics([...suggestion.talics]);
            }}
            placeholder="Optional item code (leave blank for CC/Premium only)"
            searchPlaceholder="Search AoP 4.15 catalog items for coupon drop..."
            required={false}
          />

          {rewardItemCode.trim().length > 0 ? (
            <TalicUpgradeBuilder
              compact
              upgradeSlots={rewardUpgradeSlots}
              talics={rewardTalics}
              itemCategory={rewardItemCategory}
              onChange={({ upgradeSlots, talics }) => {
                setRewardUpgradeSlots(upgradeSlots);
                setRewardTalics(talics);
              }}
            />
          ) : null}

          <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: '10px' }}>
            <div>
              <label htmlFor="coupon-item-qty">Item Quantity</label>
              <input
                id="coupon-item-qty"
                type="number"
                min={1}
                max={999}
                value={rewardItemQuantity}
                onChange={(e) => setRewardItemQuantity(Math.max(1, Number(e.target.value)))}
              />
            </div>
            <div>
              <label htmlFor="coupon-max-uses">Max Redemptions</label>
              <input
                id="coupon-max-uses"
                type="number"
                min={1}
                max={100000}
                value={maxRedemptions}
                onChange={(e) => setMaxRedemptions(Math.max(1, Number(e.target.value)))}
              />
            </div>
          </div>

          <label htmlFor="coupon-expires">Expires At (Optional)</label>
          <input
            id="coupon-expires"
            type="datetime-local"
            value={expiresAt}
            onChange={(e) => setExpiresAt(e.target.value)}
          />

          <button
            type="submit"
            className="cta"
            disabled={submitting || code.trim().length < 4 || title.trim().length < 2}
          >
            {submitting ? 'Publishing Coupon…' : 'Create Promo Coupon'}
          </button>
        </form>
      </aside>

      <TypedConfirmationModal
        open={Boolean(pendingCreate)}
        onClose={() => setPendingCreate(null)}
        onConfirm={() => void executeCreateCoupon()}
        title="Create Promo Coupon"
        message={
          pendingCreate
            ? `Create coupon '${String(pendingCreate['code'])}' allowing up to ${String(pendingCreate['maxRedemptions'])} redemptions of the configured rewards.`
            : ''
        }
        confirmationPhrase="CONFIRM_COUPON_CREATE"
        loading={submitting}
      />
    </div>
  );
}
