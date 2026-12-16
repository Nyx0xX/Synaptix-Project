import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  type CharacterFullDetails,
  type CharacterSummary,
  type StoreOrder,
  type StoreProduct,
  type SupportTicket,
  type WebSessionInfo,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { useAuth } from '../../contexts/AuthContext.js';
import { handleTabListKeyDown } from '../../shared-interface/tabKeyboardNavigation.js';
import { AccountOverviewTab } from './tabs/AccountOverviewTab.js';
import { CharactersTab } from './tabs/CharactersTab.js';
import { ServicesTab } from './tabs/ServicesTab.js';
import { SupportTab } from './tabs/SupportTab.js';
import type {
  AccountOverviewWithLedger,
  CashTransactionEntry,
  GameCpTab,
  NotificationEntry,
  PortalFeedback,
} from './types.js';

function normalizeSessionsResponse(raw: unknown): WebSessionInfo[] {
  if (Array.isArray(raw)) {
    return raw as WebSessionInfo[];
  }
  if (
    raw &&
    typeof raw === 'object' &&
    'sessions' in raw &&
    Array.isArray((raw as { sessions: unknown }).sessions)
  ) {
    return (raw as { sessions: WebSessionInfo[] }).sessions;
  }
  return [];
}

function resolveInitialTab(initialSection?: string): GameCpTab {
  if (initialSection === 'characters') return 'characters';
  if (initialSection === 'services' || initialSection === 'coupons' || initialSection === 'store') {
    return 'services';
  }
  if (
    initialSection === 'support' ||
    initialSection === 'tickets' ||
    initialSection === 'notifications'
  ) {
    return 'support';
  }
  return 'overview';
}

export interface GameControlPanelPageProps {
  initialSection?: string;
}

const GCP_TAB_IDS = ['overview', 'characters', 'services', 'support'] as const;

export function GameControlPanelPage({
  initialSection,
}: GameControlPanelPageProps): React.ReactElement {
  const {
    isAuthenticated,
    isLoading: authLoading,
    session,
    openAuthModal,
    logout,
    requestPasswordRecovery,
  } = useAuth();

  const [activeTab, setActiveTab] = useState<GameCpTab>(() => resolveInitialTab(initialSection));
  const [overview, setOverview] = useState<AccountOverviewWithLedger | null>(null);
  const [characters, setCharacters] = useState<CharacterSummary[]>([]);
  const [selectedSerial, setSelectedSerial] = useState<number | null>(null);
  const [characterCache, setCharacterCache] = useState<Record<number, CharacterFullDetails>>({});
  const [orders, setOrders] = useState<StoreOrder[]>([]);
  const [cashTransactions, setCashTransactions] = useState<CashTransactionEntry[]>([]);
  const [storeCatalog, setStoreCatalog] = useState<StoreProduct[]>([]);
  const [tickets, setTickets] = useState<SupportTicket[]>([]);
  const [notifications, setNotifications] = useState<NotificationEntry[]>([]);
  const [sessions, setSessions] = useState<WebSessionInfo[]>([]);
  const [loading, setLoading] = useState<boolean>(false);
  const [characterLoading, setCharacterLoading] = useState<boolean>(false);
  const [feedback, setFeedback] = useState<PortalFeedback | null>(null);
  const mountedRef = useRef(true);
  const accountAbortRef = useRef<AbortController | null>(null);
  const characterCacheRef = useRef<Record<number, CharacterFullDetails>>(characterCache);
  characterCacheRef.current = characterCache;

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      accountAbortRef.current?.abort();
    };
  }, []);

  useEffect(() => {
    setActiveTab(resolveInitialTab(initialSection));
  }, [initialSection]);

  const loadAccountData = useCallback(async () => {
    if (!isAuthenticated) return;
    accountAbortRef.current?.abort();
    const controller = new AbortController();
    accountAbortRef.current = controller;
    setLoading(true);
    try {
      const [ov, chars, ords, tix, notifs, catalog, cashTxs, sessRaw] = await Promise.all([
        apiClient.get<AccountOverviewWithLedger>('/account/overview', { signal: controller.signal }),
        apiClient.get<CharacterSummary[]>('/account/characters', { signal: controller.signal }),
        apiClient.get<StoreOrder[]>('/account/store/orders', { signal: controller.signal }),
        apiClient.get<SupportTicket[]>('/account/tickets', { signal: controller.signal }),
        apiClient.get<NotificationEntry[]>('/account/notifications', { signal: controller.signal }),
        apiClient.get<StoreProduct[]>('/public/store/catalog', { signal: controller.signal }),
        apiClient
          .get<CashTransactionEntry[]>('/account/cash-transactions', { signal: controller.signal })
          .catch(() => []),
        apiClient.get<unknown>('/account/sessions', { signal: controller.signal }).catch(() => []),
      ]);
      if (!mountedRef.current || controller.signal.aborted) return;
      setOverview(ov);
      setCharacters(chars);
      setOrders(ords);
      setTickets(tix);
      setNotifications(notifs);
      setStoreCatalog(catalog);
      setCashTransactions(
        Array.isArray(cashTxs) && cashTxs.length > 0 ? cashTxs : (ov.cashTransactions ?? [])
      );
      setSessions(normalizeSessionsResponse(sessRaw));

      if (chars.length > 0) {
        setSelectedSerial((prev) => prev ?? chars[0]!.serial);
      }
    } catch (err) {
      if (!mountedRef.current || controller.signal.aborted) return;
      if (err instanceof DOMException && err.name === 'AbortError') return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to load account data.';
      setFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current && accountAbortRef.current === controller) {
        setLoading(false);
      }
    }
  }, [isAuthenticated]);

  const refreshSessions = useCallback(async (): Promise<void> => {
    if (!isAuthenticated) return;
    try {
      const sessRaw = await apiClient.get<unknown>('/account/sessions');
      if (!mountedRef.current) return;
      setSessions(normalizeSessionsResponse(sessRaw));
    } catch (err) {
      if (!mountedRef.current) return;
      const msg =
        err instanceof ApiClientError ? err.message : 'Failed to refresh active web sessions.';
      setFeedback({ type: 'error', text: msg });
    }
  }, [isAuthenticated]);

  const refreshCharacterDetails = useCallback(
    async (serial: number): Promise<void> => {
      if (!isAuthenticated) return;
      setCharacterLoading(true);
      try {
        const [details, chars] = await Promise.all([
          apiClient.get<CharacterFullDetails>(`/account/characters/${serial}`),
          apiClient.get<CharacterSummary[]>('/account/characters').catch(() => null),
        ]);
        if (!mountedRef.current) return;
        setCharacterCache((prev) => ({ ...prev, [serial]: details }));
        if (chars) {
          setCharacters(chars);
        }
      } catch (err) {
        if (!mountedRef.current) return;
        const msg =
          err instanceof ApiClientError ? err.message : 'Failed to refresh character details.';
        setFeedback({ type: 'error', text: msg });
      } finally {
        if (mountedRef.current) {
          setCharacterLoading(false);
        }
      }
    },
    [isAuthenticated]
  );

  const accountId = session?.accountId ?? null;

  useEffect(() => {
    accountAbortRef.current?.abort();
    setOverview(null);
    setCharacters([]);
    setSelectedSerial(null);
    setCharacterCache({});
    characterCacheRef.current = {};
    setOrders([]);
    setCashTransactions([]);
    setStoreCatalog([]);
    setTickets([]);
    setNotifications([]);
    setSessions([]);
    setFeedback(null);
  }, [isAuthenticated, accountId]);

  useEffect(() => {
    void loadAccountData();
  }, [loadAccountData, accountId]);

  useEffect(() => {
    if (!isAuthenticated || selectedSerial === null) return;
    if (characterCacheRef.current[selectedSerial]) return;

    const controller = new AbortController();
    let cancelled = false;
    setCharacterLoading(true);
    apiClient
      .get<CharacterFullDetails>(`/account/characters/${selectedSerial}`, {
        signal: controller.signal,
      })
      .then((details) => {
        if (!cancelled && mountedRef.current) {
          setCharacterCache((prev) => ({ ...prev, [selectedSerial]: details }));
        }
      })
      .catch((err) => {
        if (cancelled || !mountedRef.current || controller.signal.aborted) return;
        if (err instanceof DOMException && err.name === 'AbortError') return;
        const msg =
          err instanceof ApiClientError ? err.message : 'Failed to load character details.';
        setFeedback({ type: 'error', text: msg });
      })
      .finally(() => {
        if (!cancelled && mountedRef.current) setCharacterLoading(false);
      });
    return () => {
      cancelled = true;
      controller.abort();
    };
  }, [isAuthenticated, selectedSerial]);

  const handleMarkNotificationRead = useCallback(async (id: string): Promise<void> => {
    try {
      await apiClient.patch(`/account/notifications/${id}/read`, {});
      if (!mountedRef.current) return;
      setNotifications((prev) =>
        prev.map((item) => (item.id === id ? { ...item, isRead: true } : item))
      );
    } catch {
      // Ignore transient read error.
    }
  }, []);

  if (authLoading) {
    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">Reforged Faith Online · Covenant Archive</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <p style={{ color: 'var(--frost-400)' }}>Verifying account session...</p>
      </main>
    );
  }

  if (!isAuthenticated) {
    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">Reforged Faith Online · Covenant Archive</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <div className="page-intro">
          <h2>Game Control Panel</h2>
          <p>
            Sign in with your Reforged Faith Online account (or use the Sandbox quick-fill) to
            inspect your 5-archetype roster, 3D equipment, coupons, and support dispatches.
          </p>
        </div>
        <div style={{ display: 'flex', gap: '12px' }}>
          <button type="button" className="cta" onClick={() => openAuthModal('login')}>
            Sign In
          </button>
          <button
            type="button"
            className="cta"
            style={{ borderColor: 'var(--rule)', color: 'var(--frost-200)' }}
            onClick={() => navigateTo(ROUTES.home)}
          >
            Return to Ether
          </button>
        </div>
      </main>
    );
  }

  const unreadCount = notifications.filter((n) => !n.isRead).length;
  const premiumActive = Boolean(
    overview?.premiumActiveUntil && Date.parse(overview.premiumActiveUntil) > Date.now()
  );
  const selectedCharacterDetails =
    selectedSerial !== null ? (characterCache[selectedSerial] ?? null) : null;

  return (
    <main
      id="contentPage"
      className="commerce-page pointer"
      tabIndex={-1}
      aria-label="Game Control Panel"
    >
      <div className="page-topline">
        <span className="eyebrow">Reforged Faith Online · Covenant Archive</span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Game Control Panel</h2>
        <p>Account stewardship, Novus character roster, and covenant services.</p>
      </div>

      <div className="store-account">
        <span>
          <i />
          Signed in as{' '}
          <strong style={{ color: 'var(--frost-100)' }}>
            {overview?.username ?? session?.username ?? 'Commander'}
          </strong>{' '}
          <span className="account-separator">/</span>{' '}
          {(overview?.cashPoints ?? 0).toLocaleString()} CC{' '}
          <span className="account-separator">·</span>{' '}
          {premiumActive ? 'Premium Active' : 'Standard Tier'}
        </span>
        <button type="button" onClick={() => void logout()}>
          Sign out <span>↗</span>
        </button>
      </div>

      {feedback ? (
        <div
          role="status"
          aria-live="polite"
          style={{
            marginBottom: '20px',
            padding: '12px 16px',
            border: `1px solid ${
              feedback.type === 'success' ? 'var(--cora-gold)' : 'rgba(201, 90, 90, 0.65)'
            }`,
            background: 'rgba(7, 12, 21, 0.72)',
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'center',
            gap: '12px',
            fontSize: '12px',
          }}
        >
          <span>{feedback.text}</span>
          <button
            type="button"
            style={{ color: 'var(--frost-400)', background: 'none', border: 0, cursor: 'pointer' }}
            onClick={() => setFeedback(null)}
          >
            Dismiss
          </button>
        </div>
      ) : null}

      <div
        className="catalog-tabs"
        role="tablist"
        aria-label="Game Control Panel Sections"
        onKeyDown={(event) =>
          handleTabListKeyDown(event, GCP_TAB_IDS, activeTab, setActiveTab, (id) => `gcp-tab-${id}`)
        }
      >
        <button
          type="button"
          role="tab"
          id="gcp-tab-overview"
          aria-controls="gcp-tabpanel"
          aria-selected={activeTab === 'overview'}
          tabIndex={activeTab === 'overview' ? 0 : -1}
          onClick={() => setActiveTab('overview')}
        >
          Account <span>Overview</span>
        </button>
        <button
          type="button"
          role="tab"
          id="gcp-tab-characters"
          aria-controls="gcp-tabpanel"
          aria-selected={activeTab === 'characters'}
          tabIndex={activeTab === 'characters' ? 0 : -1}
          onClick={() => setActiveTab('characters')}
        >
          Characters <span>{characters.length}</span>
        </button>
        <button
          type="button"
          role="tab"
          id="gcp-tab-services"
          aria-controls="gcp-tabpanel"
          aria-selected={activeTab === 'services'}
          tabIndex={activeTab === 'services' ? 0 : -1}
          onClick={() => setActiveTab('services')}
        >
          Services <span>Coupons &amp; CC</span>
        </button>
        <button
          type="button"
          role="tab"
          id="gcp-tab-support"
          aria-controls="gcp-tabpanel"
          aria-selected={activeTab === 'support'}
          tabIndex={activeTab === 'support' ? 0 : -1}
          onClick={() => setActiveTab('support')}
        >
          Support <span>{unreadCount > 0 ? `${unreadCount} Unread` : 'Tickets'}</span>
        </button>
      </div>
      {loading && !overview ? (
        <div
          className="cp-showcase"
          style={{ minHeight: '320px', display: 'grid', placeItems: 'center', marginBottom: '20px' }}
        >
          <p style={{ color: 'var(--frost-400)', margin: 0 }}>Synchronizing account telemetry...</p>
        </div>
      ) : null}

      <div
        role="tabpanel"
        id="gcp-tabpanel"
        aria-labelledby={`gcp-tab-${activeTab}`}
        tabIndex={0}
      >
        {activeTab === 'overview' && overview ? (
          <AccountOverviewTab
            overview={overview}
            orders={orders}
            cashTransactions={cashTransactions}
            sessions={sessions}
            onFeedback={setFeedback}
            onRefreshSessions={refreshSessions}
            onRequestPasswordRecovery={requestPasswordRecovery}
          />
        ) : null}

        {activeTab === 'characters' ? (
          <CharactersTab
            characters={characters}
            selectedSerial={selectedSerial}
            characterDetails={selectedCharacterDetails}
            characterLoading={characterLoading}
            onSelectCharacter={setSelectedSerial}
            onFeedback={setFeedback}
            onRefreshCharacter={refreshCharacterDetails}
          />
        ) : null}

        {activeTab === 'services' ? (
          <ServicesTab
            characters={characters}
            selectedSerial={selectedSerial}
            storeCatalog={storeCatalog}
            orders={orders}
            onFeedback={setFeedback}
            onRefresh={loadAccountData}
          />
        ) : null}

        {activeTab === 'support' ? (
          <SupportTab
            tickets={tickets}
            characters={characters}
            notifications={notifications}
            onFeedback={setFeedback}
            onRefresh={loadAccountData}
            onMarkNotificationRead={handleMarkNotificationRead}
          />
        ) : null}
      </div>
    </main>
  );
}
