import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type {
  AdminActiveSession,
  AdminCoupon,
  AdminIpBlockEntry,
  AuditLogEntry,
  PublicServerStatus,
  SupportTicket,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../configuration/apiClient.js';
import { navigateTo, ROUTES } from '../../configuration/navigation.js';
import { useAuth } from '../../contexts/AuthContext.js';
import { handleTabListKeyDown } from '../../shared-interface/tabKeyboardNavigation.js';
import { TypedConfirmationModal } from './components/TypedConfirmationModal.js';
import { StaffAccountsSection } from './sections/StaffAccountsSection.js';
import { StaffAuditSection } from './sections/StaffAuditSection.js';
import { StaffCouponsSection } from './sections/StaffCouponsSection.js';
import { StaffDistributionSection } from './sections/StaffDistributionSection.js';
import { StaffNewsSection } from './sections/StaffNewsSection.js';
import { StaffOverviewSection } from './sections/StaffOverviewSection.js';
import { StaffSecurityBroadcastSection } from './sections/StaffSecurityBroadcastSection.js';
import { StaffStoreSection } from './sections/StaffStoreSection.js';
import { StaffTicketsSection } from './sections/StaffTicketsSection.js';
import {
  STAFF_NAV_ITEMS,
  type AdminAccountRow,
  type AdminOverviewResponse,
  type AdminProductRow,
  type PendingConfirmAction,
  type StaffFeedback,
  type StaffSectionId,
} from './types.js';

export { STAFF_NAV_ITEMS };

function normalizeActiveSession(raw: Record<string, unknown>): AdminActiveSession {
  return {
    accountId: String(raw['accountId'] ?? raw['account_id'] ?? 'unknown'),
    accountSerial: Number(raw['accountSerial'] ?? raw['account_serial'] ?? 0),
    characterName:
      raw['characterName'] !== undefined
        ? (raw['characterName'] as string | null)
        : ((raw['char_name'] as string | null) ?? null),
    level: Number(raw['level'] ?? 0),
    phase: String(raw['phase'] ?? 'IN_WORLD'),
    clientIp: String(raw['clientIp'] ?? raw['client_ip'] ?? '127.0.0.1'),
    connectedSeconds: Number(raw['connectedSeconds'] ?? raw['connected_secs'] ?? 0),
    chatLock: Boolean(raw['chatLock'] ?? raw['chat_lock'] ?? false),
    worldCode:
      raw['worldCode'] !== undefined
        ? (raw['worldCode'] as number | null)
        : ((raw['world_code'] as number | null) ?? null),
  };
}

export interface StaffPortalPageProps {
  initialSection?: string;
}

export function StaffPortalPage({ initialSection }: StaffPortalPageProps): React.ReactElement {
  const {
    isAuthenticated,
    isStaff,
    isLoading: authLoading,
    session,
    hasStaffPermission,
    openAuthModal,
    logout,
  } = useAuth();

  const canBroadcastNotices = hasStaffPermission('server:maintenance:manage');
  const canManageFirewall = hasStaffPermission('server:maintenance:manage');

  const visibleNav = useMemo(
    () =>
      STAFF_NAV_ITEMS.filter((item) => {
        if (item.id === 'security') {
          return canBroadcastNotices || canManageFirewall;
        }
        return hasStaffPermission(item.permission);
      }),
    [hasStaffPermission, canBroadcastNotices, canManageFirewall]
  );

  const [activeSection, setActiveSection] = useState<StaffSectionId>(() => {
    const candidate = initialSection as StaffSectionId | undefined;
    return candidate && STAFF_NAV_ITEMS.some((i) => i.id === candidate) ? candidate : 'overview';
  });

  const [overview, setOverview] = useState<AdminOverviewResponse | null>(null);
  const [serverStatus, setServerStatus] = useState<PublicServerStatus | null>(null);
  const [activeSessions, setActiveSessions] = useState<AdminActiveSession[]>([]);
  const [ipBlocks, setIpBlocks] = useState<AdminIpBlockEntry[]>([]);
  const [accounts, setAccounts] = useState<AdminAccountRow[]>([]);
  const [accountSearch, setAccountSearch] = useState('');
  const [tickets, setTickets] = useState<SupportTicket[]>([]);
  const [products, setProducts] = useState<AdminProductRow[]>([]);
  const [coupons, setCoupons] = useState<AdminCoupon[]>([]);
  const [auditLogs, setAuditLogs] = useState<AuditLogEntry[]>([]);
  const [feedback, setFeedback] = useState<StaffFeedback | null>(null);
  const [pendingAction, setPendingAction] = useState<PendingConfirmAction | null>(null);
  const [confirmLoading, setConfirmLoading] = useState(false);
  const [targetAccountId, setTargetAccountId] = useState('');
  const mountedRef = useRef(true);
  const sectionAbortRef = useRef<AbortController | null>(null);
  const accountSearchRef = useRef(accountSearch);
  accountSearchRef.current = accountSearch;
  const targetAccountIdRef = useRef(targetAccountId);
  targetAccountIdRef.current = targetAccountId;

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      sectionAbortRef.current?.abort();
    };
  }, []);

  useEffect(() => {
    if (visibleNav.length > 0 && !visibleNav.some((item) => item.id === activeSection)) {
      setActiveSection(visibleNav[0]!.id);
    }
  }, [visibleNav, activeSection]);

  const refreshLiveSessions = useCallback(async () => {
    if (!isAuthenticated || !isStaff || !hasStaffPermission('server:status:read')) return;
    try {
      const rawSessions = await apiClient.get<Array<Record<string, unknown>>>(
        '/administration/sessions'
      );
      if (!mountedRef.current) return;
      setActiveSessions(
        Array.isArray(rawSessions) ? rawSessions.map((row) => normalizeActiveSession(row)) : []
      );
    } catch {
      if (mountedRef.current) setActiveSessions([]);
    }
  }, [isAuthenticated, isStaff, hasStaffPermission]);

  const refreshIpBlocks = useCallback(async () => {
    if (!isAuthenticated || !isStaff || !canManageFirewall) return;
    try {
      const blocks = await apiClient.get<AdminIpBlockEntry[]>('/administration/firewall/blocks');
      if (!mountedRef.current) return;
      setIpBlocks(Array.isArray(blocks) ? blocks : []);
    } catch {
      if (mountedRef.current) setIpBlocks([]);
    }
  }, [isAuthenticated, isStaff, canManageFirewall]);

  const loadSectionData = useCallback(async () => {
    if (!isAuthenticated || !isStaff) return;
    sectionAbortRef.current?.abort();
    const controller = new AbortController();
    sectionAbortRef.current = controller;
    try {
      if (hasStaffPermission('server:status:read')) {
        const [ov, pub, rawSessions] = await Promise.all([
          apiClient.get<AdminOverviewResponse>('/administration/overview', {
            signal: controller.signal,
          }),
          apiClient.get<PublicServerStatus>('/public/server-status', {
            signal: controller.signal,
          }),
          apiClient
            .get<Array<Record<string, unknown>>>('/administration/sessions', {
              signal: controller.signal,
            })
            .catch(() => [] as Array<Record<string, unknown>>),
        ]);
        if (!mountedRef.current || controller.signal.aborted) return;
        setOverview(ov);
        setServerStatus(pub);
        setActiveSessions(
          Array.isArray(rawSessions) ? rawSessions.map((row) => normalizeActiveSession(row)) : []
        );
      }
      if (canManageFirewall) {
        const blocks = await apiClient
          .get<AdminIpBlockEntry[]>('/administration/firewall/blocks', {
            signal: controller.signal,
          })
          .catch(() => [] as AdminIpBlockEntry[]);
        if (!mountedRef.current || controller.signal.aborted) return;
        setIpBlocks(Array.isArray(blocks) ? blocks : []);
      }
      if (hasStaffPermission('accounts:read')) {
        const currentSearch = accountSearchRef.current.trim();
        const accs = await apiClient.get<AdminAccountRow[]>('/administration/accounts', {
          query: currentSearch ? { search: currentSearch } : undefined,
          signal: controller.signal,
        });
        if (!mountedRef.current || controller.signal.aborted) return;
        setAccounts(accs);
        if (accs.length > 0 && !targetAccountIdRef.current) {
          setTargetAccountId(accs[0]!.id);
        }
      }
      if (hasStaffPermission('tickets:read')) {
        const tix = await apiClient.get<SupportTicket[]>('/administration/tickets', {
          signal: controller.signal,
        });
        if (!mountedRef.current || controller.signal.aborted) return;
        setTickets(tix);
      }
      if (hasStaffPermission('store:catalog:manage')) {
        const prods = await apiClient.get<AdminProductRow[]>('/administration/store/products', {
          signal: controller.signal,
        });
        if (!mountedRef.current || controller.signal.aborted) return;
        setProducts(prods);
      }
      if (hasStaffPermission('store:coupons:manage')) {
        const cpns = await apiClient
          .get<AdminCoupon[]>('/administration/coupons', { signal: controller.signal })
          .catch(() => [] as AdminCoupon[]);
        if (!mountedRef.current || controller.signal.aborted) return;
        setCoupons(Array.isArray(cpns) ? cpns : []);
      }
      if (hasStaffPermission('audit:read')) {
        const logs = await apiClient.get<AuditLogEntry[]>('/administration/audit-logs', {
          signal: controller.signal,
        });
        if (!mountedRef.current || controller.signal.aborted) return;
        setAuditLogs(logs);
      }
    } catch (err) {
      if (!mountedRef.current || controller.signal.aborted) return;
      if (err instanceof DOMException && err.name === 'AbortError') return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to load staff telemetry.';
      setFeedback({ type: 'error', text: msg });
    }
  }, [isAuthenticated, isStaff, hasStaffPermission, canManageFirewall]);

  useEffect(() => {
    void loadSectionData();
  }, [loadSectionData]);

  const searchAccounts = useCallback(async () => {
    if (!isAuthenticated || !isStaff || !hasStaffPermission('accounts:read')) return;
    try {
      const currentSearch = accountSearchRef.current.trim();
      const accs = await apiClient.get<AdminAccountRow[]>('/administration/accounts', {
        query: currentSearch ? { search: currentSearch } : undefined,
      });
      if (!mountedRef.current) return;
      setAccounts(accs);
      if (accs.length > 0 && !accs.some((a) => a.id === targetAccountIdRef.current)) {
        setTargetAccountId(accs[0]!.id);
      }
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Failed to search accounts.';
      setFeedback({ type: 'error', text: msg });
    }
  }, [isAuthenticated, isStaff, hasStaffPermission]);

  const handleJumpToModeration = useCallback(
    (accountUsername: string, accountSerial: number) => {
      if (!hasStaffPermission('accounts:read')) return;
      const existing = accounts.find(
        (acc) =>
          acc.account_serial === accountSerial ||
          acc.username.toLowerCase() === accountUsername.toLowerCase()
      );
      if (existing) {
        setTargetAccountId(existing.id);
      } else {
        setAccountSearch(accountUsername);
        accountSearchRef.current = accountUsername;
        void searchAccounts();
      }
      setActiveSection('accounts');
    },
    [accounts, hasStaffPermission, searchAccounts]
  );

  const executeConfirmedAction = async (): Promise<void> => {
    if (!pendingAction) return;
    setConfirmLoading(true);
    setFeedback(null);
    try {
      const endpoint =
        pendingAction.kind === 'CURRENCY'
          ? '/administration/accounts/currency'
          : pendingAction.kind === 'MODERATION'
            ? '/administration/accounts/moderate'
            : '/administration/characters/items';

      await apiClient.post(
        endpoint,
        {
          ...pendingAction.payload,
          confirmationPhrase: pendingAction.phrase,
        },
        { includeIdempotencyKey: true }
      );

      setFeedback({
        type: 'success',
        text: `${pendingAction.title} completed and recorded in immutable audit logs.`,
      });
      setPendingAction(null);
      await loadSectionData();
    } catch (err) {
      const msg = err instanceof ApiClientError ? err.message : 'Administrative action failed.';
      setFeedback({ type: 'error', text: msg });
    } finally {
      setConfirmLoading(false);
    }
  };

  if (authLoading) {
    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">Synaptix Lab · Staff Administration</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <p style={{ color: 'var(--frost-400)' }}>Verifying staff clearance...</p>
      </main>
    );
  }

  if (!isAuthenticated || !isStaff) {
    return (
      <main id="contentPage" className="commerce-page pointer" tabIndex={-1}>
        <div className="page-topline">
          <span className="eyebrow">Synaptix Lab · Restricted Sector</span>
          <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
            ← Return to Ether
          </button>
        </div>
        <div className="page-intro">
          <h2>Staff Administration</h2>
          <p>
            Granular RBAC clearance required across Administrator, Developer, Game Master, Customer
            Support, and Content Manager roles.
          </p>
        </div>
        <div style={{ display: 'flex', gap: '12px' }}>
          <button type="button" className="cta" onClick={() => openAuthModal('login')}>
            Sign In as Staff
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

  return (
    <main
      id="contentPage"
      className="commerce-page pointer"
      tabIndex={-1}
      aria-label="Staff Administration"
    >
      <div className="page-topline">
        <span className="eyebrow">
          Synaptix Lab · Role: {session?.staffRole ?? 'unknown'}
        </span>
        <button type="button" className="back-home" onClick={() => navigateTo(ROUTES.home)}>
          ← Return to Ether
        </button>
      </div>

      <div className="page-intro">
        <h2>Staff Administration</h2>
        <p>Authorized realm governance, ItemCharge delivery, and weekly editorial publishing.</p>
      </div>

      <div className="store-account">
        <span>
          <i />
          Authorized Staff:{' '}
          <strong style={{ color: 'var(--frost-100)' }}>{session?.username}</strong>{' '}
          <span className="account-separator">/</span> Driver:{' '}
          {overview?.driver?.toUpperCase() ?? 'SANDBOX'}{' '}
          <span className="account-separator">·</span> Live Writes:{' '}
          {overview?.liveWritesAllowed ? 'ON' : 'OFF'}
        </span>
        <button type="button" onClick={() => void logout()}>
          Sign out <span>↗</span>
        </button>
      </div>

      {feedback ? (
        <div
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
        aria-label="Staff Portal Sections"
        style={{ flexWrap: 'wrap', rowGap: '12px' }}
        onKeyDown={(event) =>
          handleTabListKeyDown(
            event,
            visibleNav.map((item) => item.id),
            activeSection,
            setActiveSection,
            (id) => `staff-tab-${id}`
          )
        }
      >
        {visibleNav.map((item) => (
          <button
            key={item.id}
            type="button"
            role="tab"
            id={`staff-tab-${item.id}`}
            aria-controls="staff-tabpanel"
            aria-selected={activeSection === item.id}
            tabIndex={activeSection === item.id ? 0 : -1}
            onClick={() => setActiveSection(item.id)}
          >
            {item.label}
          </button>
        ))}
      </div>

      <div
        role="tabpanel"
        id="staff-tabpanel"
        aria-labelledby={`staff-tab-${activeSection}`}
        tabIndex={0}
      >
        {activeSection === 'overview' && !overview ? (
          <div
            className="cp-showcase"
            style={{ minHeight: '320px', display: 'grid', placeItems: 'center' }}
          >
            <p style={{ color: 'var(--frost-400)', margin: 0 }}>
              Synchronizing dual-engine realm governance telemetry...
            </p>
          </div>
        ) : null}

        {activeSection === 'overview' && overview ? (
          <div style={{ display: 'grid', gap: '28px' }}>
            <StaffOverviewSection
              overview={overview}
              serverStatus={serverStatus}
              sessions={activeSessions}
              canModerateAccounts={hasStaffPermission('accounts:read')}
              onRefreshSessions={refreshLiveSessions}
              onJumpToModeration={handleJumpToModeration}
            />
            {canBroadcastNotices || canManageFirewall ? (
              <StaffSecurityBroadcastSection
                ipBlocks={ipBlocks}
                canBroadcast={canBroadcastNotices}
                canManageFirewall={canManageFirewall}
                onFeedback={setFeedback}
                onRefreshBlocks={refreshIpBlocks}
              />
            ) : null}
          </div>
        ) : null}

        {activeSection === 'security' && (canBroadcastNotices || canManageFirewall) ? (
          <StaffSecurityBroadcastSection
            ipBlocks={ipBlocks}
            canBroadcast={canBroadcastNotices}
            canManageFirewall={canManageFirewall}
            onFeedback={setFeedback}
            onRefreshBlocks={refreshIpBlocks}
          />
        ) : null}

        {activeSection === 'accounts' && hasStaffPermission('accounts:read') ? (
          <StaffAccountsSection
            accounts={accounts}
            accountSearch={accountSearch}
            targetAccountId={targetAccountId}
            canModerate={hasStaffPermission('accounts:moderate')}
            onSearchChange={setAccountSearch}
            onSearchSubmit={() => void searchAccounts()}
            onSelectAccount={setTargetAccountId}
            onRequestConfirm={setPendingAction}
          />
        ) : null}

        {activeSection === 'distribution' ? (
          <StaffDistributionSection
            accounts={accounts}
            targetAccountId={targetAccountId}
            canDistributeItems={hasStaffPermission('characters:items:distribute')}
            canAdjustCurrency={hasStaffPermission('accounts:currency:adjust')}
            onSelectAccount={setTargetAccountId}
            onRequestConfirm={setPendingAction}
          />
        ) : null}

        {activeSection === 'coupons' && hasStaffPermission('store:coupons:manage') ? (
          <StaffCouponsSection
            coupons={coupons}
            onFeedback={setFeedback}
            onRefresh={loadSectionData}
          />
        ) : null}

        {activeSection === 'news' && hasStaffPermission('news:publish') ? (
          <StaffNewsSection onFeedback={setFeedback} onRefresh={loadSectionData} />
        ) : null}

        {activeSection === 'store' && hasStaffPermission('store:catalog:manage') ? (
          <StaffStoreSection
            products={products}
            onFeedback={setFeedback}
            onRefresh={loadSectionData}
          />
        ) : null}

        {activeSection === 'tickets' && hasStaffPermission('tickets:read') ? (
          <StaffTicketsSection
            tickets={tickets}
            canRespond={hasStaffPermission('tickets:respond')}
            onFeedback={setFeedback}
            onRefresh={loadSectionData}
          />
        ) : null}

        {activeSection === 'audit' && hasStaffPermission('audit:read') ? (
          <StaffAuditSection auditLogs={auditLogs} />
        ) : null}
      </div>

      <TypedConfirmationModal
        open={Boolean(pendingAction)}
        onClose={() => setPendingAction(null)}
        onConfirm={() => void executeConfirmedAction()}
        title={pendingAction?.title ?? ''}
        message={pendingAction?.message ?? ''}
        confirmationPhrase={pendingAction?.phrase ?? 'CONFIRM'}
        loading={confirmLoading}
      />
    </main>
  );
}
