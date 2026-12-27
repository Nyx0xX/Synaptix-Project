import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type {
  CharacterSummary,
  MidtransCheckoutResponse,
  MidtransConfigResponse,
  MidtransPackage,
  PaymentOrder,
  PaymentOrderStatus,
  StoreOrder,
  StoreProduct,
} from '@reforged-faith/shared-contracts';
import { apiClient, ApiClientError } from '../../configuration/apiClient.js';
import { useIdempotencyIntent } from '../../configuration/idempotencyIntent.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { getCachedQuery, setCachedQuery } from '../../configuration/queryCache.js';
import { useAuth } from '../../contexts/AuthContext.js';
import { loadMidtransSnap } from './midtransSnapLoader.js';

type CatalogTab = 'cash' | 'premium' | 'items';

interface PremiumOption {
  id: string;
  days: 1 | 7 | 30;
  title: string;
  priceCashPoints: number;
}

const FALLBACK_CASH_PACKAGES: readonly MidtransPackage[] = [
  { id: 'cc_10k', name: '1,000 Cash Coin', idrAmount: 10_000, cashCoinAmount: 1_000, bonusCashCoin: 0, badge: 'Starter' },
  { id: 'cc_25k', name: '2,600 Cash Coin', idrAmount: 25_000, cashCoinAmount: 2_600, bonusCashCoin: 100, badge: '+100 Bonus' },
  { id: 'cc_50k', name: '5,400 Cash Coin', idrAmount: 50_000, cashCoinAmount: 5_400, bonusCashCoin: 400, badge: '+400 Bonus' },
  { id: 'cc_100k', name: '11,200 Cash Coin', idrAmount: 100_000, cashCoinAmount: 11_200, bonusCashCoin: 1_200, badge: 'Popular · +1,200' },
  { id: 'cc_250k', name: '29,000 Cash Coin', idrAmount: 250_000, cashCoinAmount: 29_000, bonusCashCoin: 4_000, badge: '+4,000 Bonus' },
  { id: 'cc_500k', name: '60,000 Cash Coin', idrAmount: 500_000, cashCoinAmount: 60_000, bonusCashCoin: 10_000, badge: 'Best Value · +10,000' },
];

function formatIdr(amount: number): string {
  return `Rp ${amount.toLocaleString('id-ID')}`;
}

function formatPaymentStatusLabel(status: PaymentOrderStatus): string {
  switch (status) {
    case 'credited':
      return 'Credited';
    case 'paid':
      return 'Paid · Crediting';
    case 'challenge':
      return 'Under Review';
    case 'expired':
      return 'Expired';
    case 'failed':
      return 'Failed';
    case 'pending':
    default:
      return 'Pending';
  }
}

function getPaymentStatusAccent(status: PaymentOrderStatus): string {
  switch (status) {
    case 'credited':
      return 'var(--rfo-status-success, #4ea885)';
    case 'paid':
    case 'pending':
    case 'challenge':
      return 'var(--rfo-accent-gold, #d8b065)';
    case 'expired':
    case 'failed':
    default:
      return 'var(--rfo-status-danger, #c95a5a)';
  }
}

const PREMIUM_OPTIONS: readonly PremiumOption[] = [
  { id: 'premium-1', days: 1, title: 'Premium 1D', priceCashPoints: 500 },
  { id: 'premium-7', days: 7, title: 'Premium 7D', priceCashPoints: 2400 },
  { id: 'premium-30', days: 30, title: 'Premium 30D', priceCashPoints: 7500 },
];

const IN_FLIGHT_CONFLICT_CODES = new Set([
  'IDEMPOTENCY_IN_PROGRESS',
  'STORE_ORDER_IN_PROGRESS',
]);

function shouldReleaseOrderKeyOnError(err: unknown): boolean {
  if (!(err instanceof ApiClientError)) {
    return false;
  }
  if (
    err.status === 400 ||
    err.status === 401 ||
    err.status === 403 ||
    err.status === 404 ||
    err.status === 422
  ) {
    return true;
  }
  if (err.status === 409 && !IN_FLIGHT_CONFLICT_CODES.has(err.code)) {
    return true;
  }
  return false;
}

function formatOrderErrorMessage(err: unknown): string {
  if (!(err instanceof ApiClientError)) {
    return 'Connection interrupted before the server confirmed your order. Retry safely — your order key is preserved so you will not be double-charged.';
  }
  if (err.status === 409 && IN_FLIGHT_CONFLICT_CODES.has(err.code)) {
    return 'Your previous order request is still being processed. Wait a moment and retry — your order key is preserved so you will not be double-charged.';
  }
  if (err.status === 408 || err.status === 429 || err.status >= 500) {
    const base = err.message.trim().replace(/\.+$/, '');
    return `${base}. Your order key has been preserved — retrying will safely resume without double-charging.`;
  }
  return err.message;
}

export function WebStorePage(): React.ReactElement {
  const { isAuthenticated, session, openAuthModal } = useAuth();
  const [tab, setTab] = useState<CatalogTab>('cash');
  const [selectedCashIdx, setSelectedCashIdx] = useState(0);
  const [selectedPremiumIdx, setSelectedPremiumIdx] = useState(1);
  const cachedItems = getCachedQuery<StoreProduct[]>('/public/store/catalog?kind=ITEM')?.data;
  const cachedPremium = getCachedQuery<StoreProduct[]>('/public/store/catalog?kind=PREMIUM')?.data;
  const cachedMidtrans = getCachedQuery<MidtransConfigResponse>('/payments/midtrans/config')?.data;
  const mountedRef = useRef(true);
  const [products, setProducts] = useState<StoreProduct[]>(cachedItems ?? []);
  const [premiumProducts, setPremiumProducts] = useState<StoreProduct[]>(cachedPremium ?? []);
  const [midtransConfig, setMidtransConfig] = useState<MidtransConfigResponse | null>(
    cachedMidtrans ?? null
  );
  const [topUpOrders, setTopUpOrders] = useState<PaymentOrder[]>([]);
  const [reconcilingOrderId, setReconcilingOrderId] = useState<string | null>(null);
  const [expiringOrderId, setExpiringOrderId] = useState<string | null>(null);
  const { keyFor: orderKeyFor, release: releaseOrderKey } = useIdempotencyIntent();
  const [selectedProductId, setSelectedProductId] = useState<string | null>(
    cachedItems?.[0]?.id ?? null
  );
  const [characters, setCharacters] = useState<CharacterSummary[]>([]);
  const [selectedCharSerial, setSelectedCharSerial] = useState<number | ''>('');
  const [submitting, setSubmitting] = useState(false);
  const [statusMessage, setStatusMessage] = useState<string | null>(null);

  const loadTopUpOrders = useCallback(
    async (signal?: AbortSignal): Promise<void> => {
      if (!isAuthenticated) {
        setTopUpOrders([]);
        return;
      }
      try {
        const list = await apiClient.get<PaymentOrder[]>('/payments/midtrans/orders', {
          query: { limit: 10 },
          signal,
        });
        if (mountedRef.current && Array.isArray(list)) {
          setTopUpOrders(list);
        }
      } catch {
        // Ignore transient history fetch errors
      }
    },
    [isAuthenticated]
  );

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<MidtransConfigResponse>('/payments/midtrans/config', { signal: controller.signal })
      .then((cfg) => {
        if (!mounted || !cfg) return;
        setMidtransConfig(cfg);
        setCachedQuery('/payments/midtrans/config', cfg);
      })
      .catch(() => undefined);
    return () => {
      mounted = false;
      controller.abort();
    };
  }, []);

  useEffect(() => {
    const controller = new AbortController();
    void loadTopUpOrders(controller.signal);
    return () => controller.abort();
  }, [loadTopUpOrders]);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<StoreProduct[]>('/public/store/catalog', {
        query: { kind: 'ITEM' },
        signal: controller.signal,
      })
      .then((data) => {
        if (!mounted) return;
        const active = Array.isArray(data)
          ? data.filter(
              (p) =>
                p.active &&
                !p.itemCode.startsWith('cc_pack_') &&
                !p.itemCode.startsWith('prem_service_')
            )
          : [];
        setProducts(active);
        setCachedQuery('/public/store/catalog?kind=ITEM', active);
        if (active[0]) {
          setSelectedProductId((prev) => prev ?? active[0]!.id);
        }
      })
      .catch(() => undefined);
    return () => {
      mounted = false;
      controller.abort();
    };
  }, []);

  useEffect(() => {
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<StoreProduct[]>('/public/store/catalog', {
        query: { kind: 'PREMIUM' },
        signal: controller.signal,
      })
      .then((data) => {
        if (!mounted) return;
        const list = Array.isArray(data)
          ? data.filter((p) => p.active && p.productKind === 'PREMIUM')
          : [];
        setPremiumProducts(list);
        setCachedQuery('/public/store/catalog?kind=PREMIUM', list);
      })
      .catch(() => undefined);
    return () => {
      mounted = false;
      controller.abort();
    };
  }, []);

  useEffect(() => {
    if (!isAuthenticated) {
      setCharacters([]);
      setSelectedCharSerial('');
      return;
    }
    const controller = new AbortController();
    let mounted = true;
    apiClient
      .get<CharacterSummary[]>('/account/characters', { signal: controller.signal })
      .then((list) => {
        if (!mounted) return;
        const chars = Array.isArray(list) ? list : [];
        setCharacters(chars);
        if (chars[0]) setSelectedCharSerial(chars[0].serial);
      })
      .catch(() => undefined);
    return () => {
      mounted = false;
      controller.abort();
    };
  }, [isAuthenticated]);

  const cashPackages =
    midtransConfig && midtransConfig.packages.length > 0
      ? midtransConfig.packages
      : FALLBACK_CASH_PACKAGES;
  const selectedCash = cashPackages[selectedCashIdx] ?? cashPackages[0]!;
  const midtransEnabled = Boolean(midtransConfig?.enabled);
  const selectedPremium = PREMIUM_OPTIONS[selectedPremiumIdx] ?? PREMIUM_OPTIONS[1]!;
  const premiumProductFor = (days: number): StoreProduct | undefined =>
    premiumProducts.find((p) => p.itemCode === `prem_service_${days}d`);
  const selectedPremiumProduct = premiumProductFor(selectedPremium.days);
  const selectedPremiumPrice =
    selectedPremiumProduct?.priceCashPoints ?? selectedPremium.priceCashPoints;
  const selectedItemProduct = useMemo(
    () => products.find((p) => p.id === selectedProductId) ?? products[0] ?? null,
    [products, selectedProductId]
  );

  const orderSummary = useMemo(() => {
    if (tab === 'cash') {
      return {
        name: selectedCash.name,
        kind: 'Reforged Faith Cash Coin',
        duration: selectedCash.bonusCashCoin > 0
          ? `Includes +${selectedCash.bonusCashCoin.toLocaleString('en-US')} bonus CC`
          : 'Instant Cash Coin Top-Up',
        price: formatIdr(selectedCash.idrAmount),
        description: midtransEnabled
          ? midtransConfig?.isProduction
            ? 'Pay securely via QRIS, Virtual Account, E-Wallet, or Card (Midtrans Snap).'
            : 'Sandbox checkout mode active via Midtrans Snap. Use test payment methods.'
          : 'Payment gateway is currently offline. Top-up packages will activate once enabled.',
      };
    }
    if (tab === 'premium') {
      return {
        name: selectedPremium.title,
        kind: 'Premium access',
        duration: `${selectedPremium.days} ${selectedPremium.days === 1 ? 'day' : 'days'}`,
        price: `${selectedPremiumPrice.toLocaleString('en-US')} CC`,
        description:
          'Activates account-wide EXP, Animus EXP, and Drop Rate bonuses on your account.',
      };
    }
    return {
      name: selectedItemProduct?.name ?? 'Select an item',
      kind: selectedItemProduct ? `Item · ${selectedItemProduct.itemCode}` : 'Sanctioned Item',
      duration: selectedItemProduct ? `Qty ${selectedItemProduct.stackQuantity}` : '—',
      price: selectedItemProduct
        ? `${selectedItemProduct.priceCashPoints.toLocaleString('en-US')} CC`
        : '—',
      description:
        selectedItemProduct?.description ??
        'Delivered directly to your selected character in-game.',
    };
  }, [tab, selectedCash, midtransEnabled, midtransConfig?.isProduction, selectedPremium, selectedPremiumPrice, selectedItemProduct]);

  const cashPurchaseUnavailable = isAuthenticated && tab === 'cash' && !midtransEnabled;
  const premiumPurchaseUnavailable =
    isAuthenticated && tab === 'premium' && !selectedPremiumProduct;

  const handleReconcileOrder = async (orderId: string): Promise<void> => {
    if (reconcilingOrderId) return;
    setReconcilingOrderId(orderId);
    setStatusMessage(null);
    try {
      const updated = await apiClient.post<PaymentOrder>(
        `/payments/midtrans/orders/${encodeURIComponent(orderId)}/reconcile`,
        {}
      );
      if (mountedRef.current) {
        setTopUpOrders((prev) =>
          prev.map((item) => (item.orderId === updated.orderId ? updated : item))
        );
        setStatusMessage(
          updated.status === 'credited'
            ? `Order ${updated.orderId} confirmed — ${updated.cashCoinAmount.toLocaleString('en-US')} CC credited to your wallet.`
            : `Order ${updated.orderId} status: ${formatPaymentStatusLabel(updated.status)}.`
        );
      }
    } catch (err) {
      if (mountedRef.current) {
        setStatusMessage(
          err instanceof ApiClientError ? err.message : 'Unable to check order status right now.'
        );
      }
    } finally {
      if (mountedRef.current) {
        setReconcilingOrderId(null);
      }
    }
  };

  const handleExpireOrder = async (orderId: string): Promise<void> => {
    if (expiringOrderId) return;
    setExpiringOrderId(orderId);
    setStatusMessage(null);
    try {
      const updated = await apiClient.post<PaymentOrder>(
        `/payments/midtrans/orders/${encodeURIComponent(orderId)}/expire`,
        {}
      );
      if (mountedRef.current) {
        setTopUpOrders((prev) =>
          prev.map((item) => (item.orderId === updated.orderId ? updated : item))
        );
        setStatusMessage(`Order ${updated.orderId} has been cancelled.`);
      }
    } catch (err) {
      if (mountedRef.current) {
        setStatusMessage(
          err instanceof ApiClientError ? err.message : 'Unable to cancel order right now.'
        );
      }
    } finally {
      if (mountedRef.current) {
        setExpiringOrderId(null);
      }
    }
  };

  const handleConfirmOrder = async (): Promise<void> => {
    if (!isAuthenticated) {
      openAuthModal('login');
      return;
    }
    setStatusMessage(null);

    if (tab === 'cash') {
      if (!midtransEnabled || !midtransConfig) {
        setStatusMessage('Top-up payment gateway is not currently enabled.');
        return;
      }

      setSubmitting(true);
      try {
        const checkoutPayload = { packageId: selectedCash.id };
        const checkout = await apiClient.post<MidtransCheckoutResponse>(
          '/payments/midtrans/checkout',
          checkoutPayload,
          {
            idempotencyKey: orderKeyFor(JSON.stringify(checkoutPayload)),
          }
        );
        releaseOrderKey();
        void loadTopUpOrders();

        try {
          const snap = await loadMidtransSnap(midtransConfig.snapJsUrl, midtransConfig.clientKey);
          snap.pay(checkout.snapToken, {
            onSuccess: () => {
              if (!mountedRef.current) return;
              setStatusMessage(
                `Payment received for ${checkout.orderId}. Syncing Cash Coin balance...`
              );
              void handleReconcileOrder(checkout.orderId);
            },
            onPending: () => {
              if (!mountedRef.current) return;
              setStatusMessage(
                `Order ${checkout.orderId} is awaiting payment. Use "Check Status" below once paid.`
              );
              void loadTopUpOrders();
            },
            onError: () => {
              if (!mountedRef.current) return;
              setStatusMessage(
                `Payment could not be completed for ${checkout.orderId}. You can retry anytime.`
              );
              void loadTopUpOrders();
            },
            onClose: () => {
              if (!mountedRef.current) return;
              setStatusMessage(
                `Checkout closed for ${checkout.orderId}. Resume or check status in Top-Up History below.`
              );
              void loadTopUpOrders();
            },
          });
        } catch {
          if (checkout.redirectUrl) {
            window.open(checkout.redirectUrl, '_blank', 'noopener,noreferrer');
            if (mountedRef.current) {
              setStatusMessage(
                `Opened hosted checkout for ${checkout.orderId}. Click "Check Status" below once paid.`
              );
            }
          } else if (mountedRef.current) {
            setStatusMessage(
              `Order ${checkout.orderId} created, but the payment popup was blocked by your browser.`
            );
          }
        }
      } catch (err) {
        if (shouldReleaseOrderKeyOnError(err)) {
          releaseOrderKey();
        }
        if (mountedRef.current) {
          setStatusMessage(formatOrderErrorMessage(err));
        }
      } finally {
        if (mountedRef.current) {
          setSubmitting(false);
        }
      }
      return;
    }

    setSubmitting(true);
    try {
      if (tab === 'premium') {
        if (!selectedPremiumProduct) {
          setStatusMessage('This Premium package is not currently available.');
          return;
        }
        const premiumPayload = { productId: selectedPremiumProduct.id, quantity: 1 };
        await apiClient.post('/account/store/orders', premiumPayload, {
          idempotencyKey: orderKeyFor(JSON.stringify(premiumPayload)),
        });
        releaseOrderKey();
        if (mountedRef.current) {
          setStatusMessage(`${selectedPremium.title} activated on ${session?.username}.`);
        }
      } else if (selectedItemProduct) {
        if (selectedCharSerial === '') {
          setStatusMessage('Select a target character before confirming.');
          setSubmitting(false);
          return;
        }
        const itemPayload = {
          productId: selectedItemProduct.id,
          characterSerial: Number(selectedCharSerial),
          quantity: 1,
        };
        const order = await apiClient.post<StoreOrder>('/account/store/orders', itemPayload, {
          idempotencyKey: orderKeyFor(JSON.stringify(itemPayload)),
        });
        releaseOrderKey();
        if (mountedRef.current) {
          setStatusMessage(
            `Order ${order.id} confirmed (${order.status}) for ${order.characterName}.`
          );
        }
      }
    } catch (err) {
      if (shouldReleaseOrderKeyOnError(err)) {
        releaseOrderKey();
      }
      if (mountedRef.current) {
        setStatusMessage(formatOrderErrorMessage(err));
      }
    } finally {
      if (mountedRef.current) {
        setSubmitting(false);
      }
    }
  };

  return (
    <main id="contentPage" className="commerce-page pointer" tabIndex={-1} aria-label="Web Store">
      <div className="page-topline">
        <span className="eyebrow">Reforged Faith Online</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Web Store</h2>
        <p>Reforged Faith Cash Coin and Premium access. Your journey continues.</p>
      </div>

      <div className="store-account">
        <span>
          <i />
          {isAuthenticated && session ? (
            <>
              Signed in as <strong style={{ color: 'var(--frost-100)' }}>{session.username}</strong>{' '}
              <span className="account-separator">/</span> Sandbox Quartermaster
            </>
          ) : (
            <>
              Store preview <span className="account-separator">/</span> You are browsing as a
              guest
            </>
          )}
        </span>
        {isAuthenticated ? (
          <button type="button" onClick={() => navigateTo(ROUTES.account)}>
            Open Game CP <span>↗</span>
          </button>
        ) : (
          <button type="button" onClick={() => openAuthModal('login')}>
            Log in to your account <span>↗</span>
          </button>
        )}
      </div>

      <div className="store-layout">
        <section className="store-catalog" aria-label="Store catalog">
          <div className="catalog-tabs" role="group" aria-label="Product type">
            <button
              type="button"
              aria-pressed={tab === 'cash'}
              onClick={() => {
                setTab('cash');
                setStatusMessage(null);
              }}
            >
              Cash Coin <span>CC</span>
            </button>
            <button
              type="button"
              aria-pressed={tab === 'premium'}
              onClick={() => {
                setTab('premium');
                setStatusMessage(null);
              }}
            >
              Premium <span>1D · 7D · 30D</span>
            </button>
            <button
              type="button"
              aria-pressed={tab === 'items'}
              onClick={() => {
                setTab('items');
                setStatusMessage(null);
              }}
            >
              Cosmetic Skins <span>{products.length}</span>
            </button>
          </div>

          {tab === 'cash' ? (
            <>
              <div className="product-showcase cash-showcase">
                <div className="product-art">
                  <div className="currency-medal" aria-hidden="true">
                    <div className="medal-inner">
                      <span>REFORGED FAITH</span>
                      <svg viewBox="0 0 100 100" fill="none">
                        <path
                          d="m50 9 10 27 26 14-26 14-10 27-10-27-26-14 26-14Z"
                          stroke="currentColor"
                          strokeWidth="2"
                        />
                        <circle cx="50" cy="50" r="11" stroke="currentColor" />
                        <path d="M50 33v34M33 50h34" stroke="currentColor" />
                      </svg>
                      <b>CC</b>
                    </div>
                  </div>
                  <span className="product-art-caption">Reforged Faith Cash Coin</span>
                </div>
                <div className="product-copy">
                  <p className="eyebrow">Reforged Faith Online</p>
                  <h3>Cash Coin</h3>
                  <p>Choose a CC package for your Reforged Faith Online account.</p>
                  <div className="product-spec">
                    <strong>CC</strong>
                    <span>
                      Reforged Faith
                      <br />
                      Cash Coin
                    </span>
                  </div>
                </div>
              </div>

              <div className="package-heading">
                <h4>Select your CC package</h4>
                <span>
                  {midtransEnabled
                    ? midtransConfig?.isProduction
                      ? 'IDR · Instant Top-Up'
                      : 'IDR · Sandbox Test Mode'
                    : 'IDR · Gateway Offline'}
                </span>
              </div>

              <div className="package-options">
                {cashPackages.map((pkg, idx) => (
                  <button
                    key={pkg.id}
                    type="button"
                    aria-pressed={selectedCashIdx === idx}
                    onClick={() => setSelectedCashIdx(idx)}
                  >
                    <span className="package-check" aria-hidden="true" />
                    <strong style={{ color: 'var(--rfo-accent-gold, var(--cora-gold))' }}>
                      {pkg.cashCoinAmount.toLocaleString('en-US')}
                    </strong>
                    <span>{pkg.badge ? `Cash Coin · ${pkg.badge}` : 'Cash Coin'}</span>
                    <small>{formatIdr(pkg.idrAmount)}</small>
                  </button>
                ))}
              </div>
              <p className="catalog-note">
                {midtransEnabled
                  ? 'Cash Coins are credited automatically upon verified payment settlement.'
                  : 'Top-up checkout will unlock automatically once payment gateway keys are configured.'}
              </p>

              {isAuthenticated && topUpOrders.length > 0 ? (
                <div
                  style={{
                    marginTop: '24px',
                    padding: '16px',
                    border: '1px solid var(--rfo-border-hairline, var(--rule))',
                    background: 'var(--rfo-bg-surface, rgba(7, 12, 21, 0.72))',
                  }}
                >
                  <div className="package-heading" style={{ marginTop: 0, marginBottom: '12px' }}>
                    <h4>Recent Top-Up Orders</h4>
                    <span>{topUpOrders.length} orders</span>
                  </div>
                  <div style={{ display: 'grid', gap: '10px' }}>
                    {topUpOrders.map((ord) => (
                      <div
                        key={ord.orderId}
                        style={{
                          display: 'flex',
                          flexWrap: 'wrap',
                          alignItems: 'center',
                          justifyContent: 'space-between',
                          gap: '10px',
                          padding: '10px 12px',
                          border: '1px solid var(--rfo-border-hairline, var(--rule))',
                          background: 'var(--rfo-bg-elevated, rgba(11, 18, 32, 0.65))',
                          fontSize: '12px',
                        }}
                      >
                        <div style={{ display: 'grid', gap: '2px' }}>
                          <strong style={{ color: 'var(--rfo-text-primary, var(--frost-100))' }}>
                            {ord.packageName}{' '}
                            <span style={{ color: 'var(--rfo-accent-gold, var(--cora-gold))' }}>
                              ({formatIdr(ord.idrAmount)})
                            </span>
                          </strong>
                          <span style={{ color: 'var(--rfo-text-muted, var(--frost-400))', fontSize: '11px' }}>
                            {ord.orderId} · {new Date(ord.createdAt).toLocaleString()}
                            {ord.paymentType ? ` · ${ord.paymentType}` : ''}
                          </span>
                        </div>
                        <div style={{ display: 'flex', alignItems: 'center', gap: '8px' }}>
                          <span
                            style={{
                              padding: '3px 8px',
                              border: `1px solid ${getPaymentStatusAccent(ord.status)}`,
                              color: getPaymentStatusAccent(ord.status),
                              fontSize: '10px',
                              textTransform: 'uppercase',
                              letterSpacing: '0.08em',
                            }}
                          >
                            {formatPaymentStatusLabel(ord.status)}
                          </span>
                          {(ord.status === 'pending' || ord.status === 'challenge' || ord.status === 'paid') ? (
                            <button
                              type="button"
                              className="editorial-link"
                              disabled={reconcilingOrderId === ord.orderId}
                              onClick={() => void handleReconcileOrder(ord.orderId)}
                              style={{ fontSize: '11px', padding: '4px 8px' }}
                            >
                              {reconcilingOrderId === ord.orderId ? 'Checking...' : 'Check Status'}
                            </button>
                          ) : null}
                          {ord.status === 'pending' && ord.snapToken && midtransEnabled && midtransConfig ? (
                            <button
                              type="button"
                              className="editorial-link"
                              onClick={() => {
                                void loadMidtransSnap(midtransConfig.snapJsUrl, midtransConfig.clientKey)
                                  .then((snap) =>
                                    snap.pay(ord.snapToken!, {
                                      onSuccess: () => void handleReconcileOrder(ord.orderId),
                                      onPending: () => void loadTopUpOrders(),
                                      onClose: () => void loadTopUpOrders(),
                                    })
                                  )
                                  .catch(() => {
                                    if (ord.redirectUrl) {
                                      window.open(ord.redirectUrl, '_blank', 'noopener,noreferrer');
                                    }
                                  });
                              }}
                              style={{ fontSize: '11px', padding: '4px 8px' }}
                            >
                              Pay Now
                            </button>
                          ) : null}
                          {ord.status === 'pending' ? (
                            <button
                              type="button"
                              className="editorial-link"
                              disabled={expiringOrderId === ord.orderId}
                              onClick={() => void handleExpireOrder(ord.orderId)}
                              style={{ fontSize: '11px', padding: '4px 8px' }}
                            >
                              {expiringOrderId === ord.orderId ? 'Cancelling...' : 'Cancel'}
                            </button>
                          ) : null}
                        </div>
                      </div>
                    ))}
                  </div>
                </div>
              ) : null}
            </>
          ) : null}

          {tab === 'premium' ? (
            <>
              <div className="product-showcase premium-showcase">
                <div className="product-art">
                  <div className="premium-emblem" aria-hidden="true">
                    <svg viewBox="0 0 160 160" fill="none">
                      <path
                        d="m80 12 45 25v52c0 23-24 44-45 59-21-15-45-36-45-59V37Z"
                        stroke="currentColor"
                      />
                      <path
                        d="m80 24 34 20v44c0 18-16 35-34 48-18-13-34-30-34-48V44Z"
                        stroke="currentColor"
                        opacity=".4"
                      />
                      <path
                        d="m80 43 10 26 24 11-24 11-10 27-10-27-24-11 24-11Z"
                        fill="currentColor"
                        opacity=".75"
                      />
                      <path
                        d="M22 45 8 61l16 23M138 45l14 16-16 23M28 97l-7 17 24 9M132 97l7 17-24 9"
                        stroke="currentColor"
                      />
                    </svg>
                  </div>
                  <span className="product-art-caption">Reforged Faith Premium</span>
                </div>
                <div className="product-copy">
                  <p className="eyebrow">Premium access</p>
                  <h3>Premium</h3>
                  <p>Choose the duration that fits your time on Novus.</p>
                  <div className="product-spec">
                    <strong id="premiumDuration">{selectedPremium.days}D</strong>
                    <span>
                      Premium
                      <br />
                      access duration
                    </span>
                  </div>
                </div>
              </div>

              <div className="package-heading">
                <h4>Select your duration</h4>
                <span>One-time activation</span>
              </div>

              <div className="package-options premium-options">
                {PREMIUM_OPTIONS.map((plan, idx) => (
                  <button
                    key={plan.id}
                    type="button"
                    aria-pressed={selectedPremiumIdx === idx}
                    onClick={() => setSelectedPremiumIdx(idx)}
                  >
                    <span className="package-check" aria-hidden="true" />
                    <strong>{plan.days}D</strong>
                    <span>{plan.days === 1 ? '1 day' : `${plan.days} days`}</span>
                    <small>
                      {(premiumProductFor(plan.days)?.priceCashPoints ?? plan.priceCashPoints).toLocaleString(
                        'en-US'
                      )}{' '}
                      CC
                    </small>
                  </button>
                ))}
              </div>
              <p className="catalog-note">
                Premium benefits apply immediately to your sandbox account upon activation.
              </p>
            </>
          ) : null}

          {tab === 'items' ? (
            <>
              <div className="package-heading" style={{ marginTop: 0 }}>
                <h4>Cosmetic Skins &amp; Visual Glamour</h4>
                <span>Appearance Only</span>
              </div>
              <div className="package-options premium-options">
                {products.map((product) => (
                  <button
                    key={product.id}
                    type="button"
                    aria-pressed={selectedItemProduct?.id === product.id}
                    onClick={() => setSelectedProductId(product.id)}
                  >
                    <span className="package-check" aria-hidden="true" />
                    <strong style={{ fontSize: '16px' }}>{product.name}</strong>
                    <span>
                      Cosmetic Skin · {product.itemCode}
                    </span>
                    <small>{product.priceCashPoints.toLocaleString('en-US')} CC</small>
                  </button>
                ))}
              </div>
              <p className="catalog-note">
                All skins carry zero combat stats and are delivered to your selected character via
                tbl_ItemCharge.
              </p>
            </>
          ) : null}

          <div className="store-questions">
            <details>
              <summary>Are there any Pay-to-Win items?</summary>
              <p>
                Never. Reforged Faith Online sells only Cosmetic Skins, Premium convenience, and
                Cash Coin. No stat weapons, armor, or Talics are ever sold.
              </p>
            </details>
            <details>
              <summary>When can I purchase?</summary>
              <p>
                Sandbox purchases and Premium activations are active when signed in. Live billing
                remains disabled until launch.
              </p>
            </details>
            <details>
              <summary>How will Premium work?</summary>
              <p>
                Premium is available in 1-day, 7-day, and 30-day durations, granting EXP, Animus,
                and Drop Rate bonuses.
              </p>
            </details>
            <details>
              <summary>What does CC stand for?</summary>
              <p>CC stands for Reforged Faith Cash Coin.</p>
            </details>
          </div>
        </section>

        <aside className="order-panel" aria-label="Order summary">
          <p className="eyebrow">Your selection</p>
          <h3>Order summary</h3>
          <div className="order-product" aria-live="polite" aria-atomic="true">
            <span className="order-seal" aria-hidden="true">
              ✧
            </span>
            <div>
              <strong id="orderName">{orderSummary.name}</strong>
              <span id="orderKind">{orderSummary.kind}</span>
            </div>
          </div>

          <dl className="order-facts">
            <div>
              <dt>Selection</dt>
              <dd id="orderDuration">{orderSummary.duration}</dd>
            </div>
            <div>
              <dt>Quantity</dt>
              <dd>1</dd>
            </div>
            <div>
              <dt>Account</dt>
              <dd>{isAuthenticated && session ? session.username : 'Not signed in'}</dd>
            </div>
          </dl>

          {isAuthenticated && tab === 'items' && characters.length > 0 ? (
            <div style={{ marginBottom: '16px' }}>
              <label
                htmlFor="storeTargetChar"
                className="eyebrow"
                style={{ display: 'block', marginBottom: '6px' }}
              >
                Deliver To Character
              </label>
              <select
                id="storeTargetChar"
                value={selectedCharSerial}
                onChange={(e) => setSelectedCharSerial(Number(e.target.value))}
                style={{
                  width: '100%',
                  padding: '10px',
                  background: '#070c15',
                  border: '1px solid var(--rule-strong)',
                  color: 'var(--frost-100)',
                  fontSize: '11px',
                }}
              >
                {characters.map((c) => (
                  <option key={c.serial} value={c.serial}>
                    {c.name} (Lv.{c.level})
                  </option>
                ))}
              </select>
            </div>
          ) : null}

          <div className="order-total">
            <span>Price</span>
            <strong id="orderPrice">{orderSummary.price}</strong>
          </div>

          <p id="orderDescription" className="order-note">
            {statusMessage || orderSummary.description}
          </p>

          <button
            type="button"
            className="cta order-review"
            disabled={submitting || cashPurchaseUnavailable || premiumPurchaseUnavailable}
            onClick={() => void handleConfirmOrder()}
          >
            <span>
              {submitting
                ? 'Processing...'
                : cashPurchaseUnavailable
                  ? 'Payment gateway offline'
                  : premiumPurchaseUnavailable
                    ? 'Package unavailable'
                    : isAuthenticated
                      ? tab === 'cash'
                        ? 'Top Up Cash Coin'
                        : 'Confirm selection'
                      : 'Log in to order'}
            </span>
            <span>→</span>
          </button>

          {!isAuthenticated ? (
            <button
              type="button"
              className="order-login"
              onClick={() => openAuthModal('login')}
            >
              Already have an account? Log in
            </button>
          ) : null}

          <p className="checkout-note">
            {tab === 'cash' && midtransEnabled
              ? midtransConfig?.isProduction
                ? 'Secured by Midtrans Snap · Instant IDR to Cash Coin.'
                : 'Midtrans Sandbox Mode · Test transactions only.'
              : 'Protected by Synaptix · Instant account delivery.'}
          </p>
        </aside>
      </div>

      <div className="store-footnote">
        <span>Synaptix Lab · Reforged Faith Online</span>
        <span>CC, Premium &amp; Sanctioned Items</span>
      </div>
    </main>
  );
}
