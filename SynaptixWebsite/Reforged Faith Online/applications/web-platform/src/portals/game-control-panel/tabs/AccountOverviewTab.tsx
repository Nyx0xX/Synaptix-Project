import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  PRINTABLE_ASCII_PASSWORD_REGEX,
  type ResetGamePinResult,
  type StoreOrder,
  type WebSessionInfo,
} from '@reforged-faith/shared-contracts';
import { ApiClientError, apiClient } from '../../../configuration/apiClient.js';
import type {
  AccountOverviewWithLedger,
  CashTransactionEntry,
  PortalFeedback,
} from '../types.js';

function condenseUserAgent(userAgent: string | null | undefined): string {
  if (!userAgent || !userAgent.trim()) {
    return 'Web Client · Unknown OS';
  }

  let browser = 'Web Browser';
  const edgeMatch = userAgent.match(/Edg(?:e|A|iOS)?\/(\d+)/i);
  const operaMatch = userAgent.match(/OPR\/(\d+)/i);
  const firefoxMatch = userAgent.match(/Firefox\/(\d+)/i);
  const headlessChromeMatch = userAgent.match(/HeadlessChrome\/(\d+)/i);
  const chromeMatch = userAgent.match(/Chrome\/(\d+)/i);
  const safariMatch = userAgent.match(/Version\/(\d+).*Safari/i);
  const curlMatch = userAgent.match(/curl\/([\d.]+)/i);

  if (edgeMatch) {
    browser = `Microsoft Edge ${edgeMatch[1]}`;
  } else if (operaMatch) {
    browser = `Opera ${operaMatch[1]}`;
  } else if (firefoxMatch) {
    browser = `Firefox ${firefoxMatch[1]}`;
  } else if (headlessChromeMatch) {
    browser = `Chromium ${headlessChromeMatch[1]}`;
  } else if (chromeMatch) {
    browser = `Chrome ${chromeMatch[1]}`;
  } else if (safariMatch) {
    browser = `Safari ${safariMatch[1]}`;
  } else if (/Safari\//i.test(userAgent)) {
    browser = 'Safari';
  } else if (curlMatch) {
    browser = `curl ${curlMatch[1]}`;
  } else if (/Playwright/i.test(userAgent)) {
    browser = 'Playwright Browser';
  } else if (/node|undici/i.test(userAgent)) {
    return 'Node HTTP Client · API';
  } else {
    browser = userAgent.trim().slice(0, 28);
  }

  let os = 'Desktop';
  if (/Windows NT 10\.0/i.test(userAgent)) {
    os = 'Windows 10/11';
  } else if (/Windows/i.test(userAgent)) {
    os = 'Windows';
  } else if (/iPhone|iPad|iPod/i.test(userAgent)) {
    os = 'iOS';
  } else if (/Mac OS X|Macintosh/i.test(userAgent)) {
    os = 'macOS';
  } else if (/Android/i.test(userAgent)) {
    os = 'Android';
  } else if (/Linux/i.test(userAgent)) {
    os = 'Linux';
  }

  return `${browser} · ${os}`;
}

function formatSessionTimestamp(iso: string | null | undefined): string {
  if (!iso) return '—';
  const parsed = Date.parse(iso);
  if (Number.isNaN(parsed)) return iso;
  return new Date(parsed).toLocaleString(undefined, {
    month: 'short',
    day: '2-digit',
    hour: '2-digit',
    minute: '2-digit',
  });
}

export interface AccountOverviewTabProps {
  overview: AccountOverviewWithLedger;
  orders: StoreOrder[];
  cashTransactions: CashTransactionEntry[];
  sessions: WebSessionInfo[];
  onFeedback: (feedback: PortalFeedback | null) => void;
  onRefreshSessions: () => Promise<void>;
  onRequestPasswordRecovery: (email: string) => Promise<{ message: string }>;
}

export const AccountOverviewTab = React.memo(function AccountOverviewTab({
  overview,
  orders,
  cashTransactions,
  sessions,
  onFeedback,
  onRefreshSessions,
  onRequestPasswordRecovery,
}: AccountOverviewTabProps): React.ReactElement {
  const mountedRef = useRef(true);
  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);
  const [currentPassword, setCurrentPassword] = useState('');
  const [newPassword, setNewPassword] = useState('');
  const [confirmPassword, setConfirmPassword] = useState('');
  const [passwordTotpCode, setPasswordTotpCode] = useState('');
  const [passwordTotpRequired, setPasswordTotpRequired] = useState(false);
  const [changingPassword, setChangingPassword] = useState(false);
  const [pinResetPassword, setPinResetPassword] = useState('');
  const [pinResetTotpCode, setPinResetTotpCode] = useState('');
  const [pinResetTotpRequired, setPinResetTotpRequired] = useState(false);
  const [resettingPin, setResettingPin] = useState(false);
  const [lastPinResetAt, setLastPinResetAt] = useState<string | null>(null);
  const [revokingSessionId, setRevokingSessionId] = useState<string | null>(null);
  const [revokingOthers, setRevokingOthers] = useState(false);

  const sortedSessions = useMemo(
    () =>
      [...sessions].sort((a, b) => {
        if (a.isCurrent !== b.isCurrent) return a.isCurrent ? -1 : 1;
        return Date.parse(b.createdAt) - Date.parse(a.createdAt);
      }),
    [sessions]
  );

  const otherSessionCount = useMemo(
    () => sortedSessions.filter((s) => !s.isCurrent).length,
    [sortedSessions]
  );

  const premiumActive = Boolean(
    overview.premiumActiveUntil && Date.parse(overview.premiumActiveUntil) > Date.now()
  );

  const ledgerEntries =
    cashTransactions.length > 0 ? cashTransactions : (overview.cashTransactions ?? []);

  const handlePasswordChange = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);

    if (!PRINTABLE_ASCII_PASSWORD_REGEX.test(newPassword)) {
      onFeedback({
        type: 'error',
        text: 'New password must be 8–64 printable ASCII characters with no spaces.',
      });
      return;
    }

    if (newPassword !== confirmPassword) {
      onFeedback({
        type: 'error',
        text: 'New password and confirmation do not match.',
      });
      return;
    }

    setChangingPassword(true);
    try {
      const trimmedTotp = passwordTotpCode.trim();
      const res = await apiClient.post<{ message?: string }>('/account/password', {
        currentPassword,
        newPassword,
        ...(passwordTotpRequired && trimmedTotp ? { totpCode: trimmedTotp } : {}),
      });
      if (!mountedRef.current) return;
      setCurrentPassword('');
      setNewPassword('');
      setConfirmPassword('');
      setPasswordTotpCode('');
      setPasswordTotpRequired(false);
      onFeedback({
        type: 'success',
        text:
          res?.message ??
          'Game & Web password updated and synced (PBKDF2-HMAC-SHA512) to SynaptixAuthServer.',
      });
    } catch (err) {
      if (!mountedRef.current) return;
      if (
        err instanceof ApiClientError &&
        (err.code === '2FA_REQUIRED' ||
          err.code === 'INVALID_2FA_CODE' ||
          err.code === 'REUSED_2FA_CODE')
      ) {
        setPasswordTotpRequired(true);
      }
      const msg = err instanceof ApiClientError ? err.message : 'Unable to update password.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setChangingPassword(false);
    }
  };

  const handleResetGamePin = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    onFeedback(null);

    if (!pinResetPassword) {
      onFeedback({
        type: 'error',
        text: 'Enter your current account password to verify ownership.',
      });
      return;
    }

    setResettingPin(true);
    try {
      const trimmedTotp = pinResetTotpCode.trim();
      const res = await apiClient.post<ResetGamePinResult>('/account/reset-pin', {
        password: pinResetPassword,
        ...(pinResetTotpRequired && trimmedTotp ? { totpCode: trimmedTotp } : {}),
      });
      if (!mountedRef.current) return;
      setPinResetPassword('');
      setPinResetTotpCode('');
      setPinResetTotpRequired(false);
      setLastPinResetAt(res.resetAt);
      onFeedback({
        type: 'success',
        text:
          res.message ||
          'Fireguard PIN (UILock) has been cleared on Synaptix-AuthServer. Set a new PIN upon your next in-game bank access.',
      });
    } catch (err) {
      if (!mountedRef.current) return;
      if (
        err instanceof ApiClientError &&
        (err.code === '2FA_REQUIRED' ||
          err.code === 'INVALID_2FA_CODE' ||
          err.code === 'REUSED_2FA_CODE')
      ) {
        setPinResetTotpRequired(true);
      }
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to reset Fireguard PIN (UILock).';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setResettingPin(false);
    }
  };

  const handlePasswordResetTrigger = async (): Promise<void> => {
    if (!overview.email) return;
    try {
      const res = await onRequestPasswordRecovery(overview.email);
      onFeedback({ type: 'success', text: res.message });
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to request password reset.';
      onFeedback({ type: 'error', text: msg });
    }
  };

  const handleRevokeSession = async (sessionId: string): Promise<void> => {
    onFeedback(null);
    setRevokingSessionId(sessionId);
    try {
      await apiClient.delete(`/account/sessions/${encodeURIComponent(sessionId)}`);
      await onRefreshSessions();
      if (!mountedRef.current) return;
      onFeedback({
        type: 'success',
        text: 'Web device session revoked immediately.',
      });
    } catch (err) {
      if (!mountedRef.current) return;
      const msg = err instanceof ApiClientError ? err.message : 'Unable to revoke web session.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setRevokingSessionId(null);
    }
  };

  const handleRevokeOtherSessions = async (): Promise<void> => {
    onFeedback(null);
    setRevokingOthers(true);
    try {
      const res = await apiClient.post<{ revokedCount?: number; message?: string }>(
        '/account/sessions/revoke-others',
        {}
      );
      await onRefreshSessions();
      if (!mountedRef.current) return;
      const revokedCount = res?.revokedCount;
      onFeedback({
        type: 'success',
        text:
          res?.message ??
          (typeof revokedCount === 'number'
            ? revokedCount > 0
              ? `Signed out ${revokedCount} other device session${revokedCount === 1 ? '' : 's'}.`
              : 'All other device sessions are already signed out.'
            : 'Signed out all other devices.'),
      });
    } catch (err) {
      if (!mountedRef.current) return;
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to sign out other device sessions.';
      onFeedback({ type: 'error', text: msg });
    } finally {
      if (mountedRef.current) setRevokingOthers(false);
    }
  };

  return (
    <div style={{ display: 'grid', gap: '28px' }}>
      <div className="store-layout">
        <section className="cp-showcase">
          <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
            Account Registry · {overview.accountStatus}
          </span>
          <h3>{overview.username}</h3>
          <p className="cp-showcase-lead">
            Created {new Date(overview.createdAt).toLocaleDateString()} · Last Login{' '}
            {overview.lastLoginAt
              ? new Date(overview.lastLoginAt).toLocaleString()
              : 'Current Session'}
          </p>

          <div className="cp-metrics">
            <div className="cp-metric">
              <span className="cp-metric-label">Cash Coins</span>
              <strong className="cp-metric-value is-gold">
                {overview.cashPoints.toLocaleString()}
              </strong>
              <span className="cp-metric-sub">
                Vote Points: {overview.votePoints.toLocaleString()}
              </span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">Premium Window</span>
              <strong className="cp-metric-value">
                {premiumActive ? 'Active' : 'Standard'}
              </strong>
              <span className="cp-metric-sub">
                {overview.premiumActiveUntil
                  ? new Date(overview.premiumActiveUntil).toLocaleDateString()
                  : 'No expiry'}
              </span>
            </div>
            <div className="cp-metric">
              <span className="cp-metric-label">Novus Roster</span>
              <strong className="cp-metric-value">{overview.characterCount}</strong>
              <span className="cp-metric-sub">Active Archetypes</span>
            </div>
          </div>
        </section>

        <aside className="order-panel" aria-label="Security & Fireguard">
          <span className="eyebrow">Security &amp; Fireguard</span>
          <h3>Account Stewardship</h3>
          <dl className="order-facts">
            <div>
              <dt>Email</dt>
              <dd>{overview.email}</dd>
            </div>
            <div>
              <dt>Status</dt>
              <dd>{overview.accountStatus}</dd>
            </div>
            <div>
              <dt>2FA / Fireguard</dt>
              <dd>{lastPinResetAt ? 'UILock Cleared' : 'Protected (UILock)'}</dd>
            </div>
          </dl>

          <form
            onSubmit={(e) => void handleResetGamePin(e)}
            className="login-form"
            style={{ marginTop: '18px', paddingTop: '16px', borderTop: '1px solid var(--rule)' }}
          >
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Self-Service Reset Fireguard PIN (UILock)
            </span>
            <label htmlFor="gcp-pin-pw">Verify Account Password</label>
            <input
              id="gcp-pin-pw"
              type="password"
              required
              autoComplete="current-password"
              value={pinResetPassword}
              onChange={(e) => setPinResetPassword(e.target.value)}
              placeholder="Current account password"
            />
            {pinResetTotpRequired ? (
              <>
                <label htmlFor="gcp-pin-totp">Authenticator / Backup Code (2FA)</label>
                <input
                  id="gcp-pin-totp"
                  type="text"
                  inputMode="numeric"
                  autoComplete="one-time-code"
                  required
                  minLength={6}
                  maxLength={32}
                  value={pinResetTotpCode}
                  onChange={(e) => setPinResetTotpCode(e.target.value)}
                  placeholder="6-digit code or backup code"
                />
              </>
            ) : null}
            <p className="order-note" style={{ marginTop: '2px' }}>
              Clears your in-game Bank &amp; UILock PIN on Synaptix-AuthServer so you can register a
              new PIN on next login.
            </p>
            <button
              type="submit"
              className="cta"
              disabled={resettingPin || !pinResetPassword}
              style={{ width: '100%', justifyContent: 'center', marginTop: '8px' }}
            >
              {resettingPin ? 'Clearing Fireguard PIN...' : 'Reset Fireguard PIN (UILock)'}
            </button>
          </form>

          <form
            onSubmit={handlePasswordChange}
            className="login-form"
            style={{ marginTop: '18px', paddingTop: '16px', borderTop: '1px solid var(--rule)' }}
          >
            <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
              Change Game &amp; Web Password
            </span>
            <label htmlFor="gcp-curr-pw">Current Password</label>
            <input
              id="gcp-curr-pw"
              type="password"
              required
              autoComplete="current-password"
              value={currentPassword}
              onChange={(e) => setCurrentPassword(e.target.value)}
              placeholder="Current password"
            />
            <label htmlFor="gcp-new-pw">New Password</label>
            <input
              id="gcp-new-pw"
              type="password"
              required
              minLength={8}
              maxLength={64}
              autoComplete="new-password"
              value={newPassword}
              onChange={(e) => setNewPassword(e.target.value)}
              placeholder="8–64 printable ASCII characters"
            />
            <label htmlFor="gcp-confirm-pw">Confirm New Password</label>
            <input
              id="gcp-confirm-pw"
              type="password"
              required
              minLength={8}
              maxLength={64}
              autoComplete="new-password"
              value={confirmPassword}
              onChange={(e) => setConfirmPassword(e.target.value)}
              placeholder="Repeat new password"
            />
            {passwordTotpRequired ? (
              <>
                <label htmlFor="gcp-pw-totp">Authenticator / Backup Code (2FA)</label>
                <input
                  id="gcp-pw-totp"
                  type="text"
                  inputMode="numeric"
                  autoComplete="one-time-code"
                  required
                  minLength={6}
                  maxLength={32}
                  value={passwordTotpCode}
                  onChange={(e) => setPasswordTotpCode(e.target.value)}
                  placeholder="6-digit code or backup code"
                />
              </>
            ) : null}
            <p className="order-note" style={{ marginTop: '2px' }}>
              Syncs PBKDF2-HMAC-SHA512 (SynaptixAuthServer) credentials directly for both Web &amp;
              Game.
            </p>
            <button
              type="submit"
              className="cta"
              disabled={changingPassword}
              style={{ width: '100%', justifyContent: 'center', marginTop: '8px' }}
            >
              {changingPassword ? 'Syncing Password...' : 'Update Game & Web Password'}
            </button>
          </form>

          <button
            type="button"
            className="cta"
            style={{
              width: '100%',
              justifyContent: 'center',
              marginTop: '12px',
              borderColor: 'var(--rule)',
              color: 'var(--frost-200)',
            }}
            onClick={() => void handlePasswordResetTrigger()}
          >
            Request Email Recovery Token
          </button>
        </aside>
      </div>

      <section className="cp-showcase" aria-label="Active Web Sessions & Device Security">
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            alignItems: 'flex-start',
            flexWrap: 'wrap',
            gap: '16px',
            marginBottom: '20px',
          }}
        >
          <div>
            <div style={{ display: 'flex', flexWrap: 'wrap', alignItems: 'center', gap: '10px' }}>
              <span className="eyebrow" style={{ color: 'var(--cora-gold)' }}>
                Session Shield · HttpOnly Cookie Guard
              </span>
              <span className="cp-badge">
                {sortedSessions.length} Active {sortedSessions.length === 1 ? 'Device' : 'Devices'}
                {otherSessionCount > 0 ? ` · ${otherSessionCount} Other` : ''}
              </span>
            </div>
            <h3 style={{ margin: '8px 0 6px' }}>Active Web Sessions &amp; Device Security</h3>
            <p className="cp-showcase-lead" style={{ fontSize: '14px' }}>
              Inspect authenticated browser sessions and immediately revoke unrecognized devices.
            </p>
          </div>

          <button
            type="button"
            className="cta"
            disabled={revokingOthers}
            style={{
              padding: '11px 18px',
              fontSize: '9.5px',
              letterSpacing: '0.2em',
              opacity: revokingOthers ? 0.55 : 1,
              cursor: revokingOthers ? 'not-allowed' : 'pointer',
            }}
            onClick={() => void handleRevokeOtherSessions()}
          >
            {revokingOthers ? 'Signing Out Others...' : 'Sign Out All Other Devices'}
          </button>
        </div>

        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Device &amp; Browser</th>
                <th>Session Status</th>
                <th>IP Address</th>
                <th>Created</th>
                <th>Expires</th>
                <th style={{ textAlign: 'right' }}>Action</th>
              </tr>
            </thead>
            <tbody>
              {sortedSessions.length === 0 ? (
                <tr>
                  <td colSpan={6} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No active web sessions detected.
                  </td>
                </tr>
              ) : (
                sortedSessions.map((sess) => {
                  const isBusy = revokingSessionId === sess.id;
                  const canRevoke = !sess.isCurrent && !isBusy;
                  return (
                    <tr key={sess.id}>
                      <td>
                        <strong
                          style={{
                            display: 'block',
                            color: 'var(--frost-100)',
                            fontWeight: 500,
                          }}
                        >
                          {condenseUserAgent(sess.userAgent)}
                        </strong>
                        <span
                          style={{
                            display: 'block',
                            marginTop: '2px',
                            fontSize: '10px',
                            color: 'var(--frost-400)',
                          }}
                        >
                          ID: {sess.id.slice(0, 12)}
                        </span>
                      </td>
                      <td>
                        {sess.isCurrent ? (
                          <span className="cp-badge is-gold">Current Session</span>
                        ) : (
                          <span className="cp-badge">Authorized Device</span>
                        )}
                      </td>
                      <td>{sess.ipAddress || '127.0.0.1'}</td>
                      <td>{formatSessionTimestamp(sess.createdAt)}</td>
                      <td>{formatSessionTimestamp(sess.expiresAt)}</td>
                      <td style={{ textAlign: 'right' }}>
                        <button
                          type="button"
                          className="cta"
                          disabled={!canRevoke}
                          title={
                            sess.isCurrent
                              ? 'Active browser session — use Sign out in the top bar to end this session'
                              : 'Revoke this device session immediately'
                          }
                          style={{
                            padding: '6px 12px',
                            fontSize: '9px',
                            letterSpacing: '0.18em',
                            borderColor: sess.isCurrent
                              ? 'var(--rule)'
                              : 'rgba(230, 106, 84, 0.5)',
                            color: sess.isCurrent ? 'var(--frost-400)' : '#f3c0b6',
                            background: sess.isCurrent
                              ? 'rgba(4, 7, 13, 0.35)'
                              : 'rgba(201, 90, 90, 0.12)',
                            opacity: canRevoke ? 1 : 0.48,
                            cursor: canRevoke ? 'pointer' : 'not-allowed',
                          }}
                          onClick={() => {
                            if (canRevoke) {
                              void handleRevokeSession(sess.id);
                            }
                          }}
                        >
                          {isBusy ? 'Revoking...' : 'Revoke'}
                        </button>
                      </td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        </div>
      </section>

      <div>
        <span className="eyebrow" style={{ display: 'block', marginBottom: '12px' }}>
          Live Cash Coin Ledger ({ledgerEntries.length})
        </span>
        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Timestamp</th>
                <th>Type</th>
                <th>Delta</th>
                <th>Balance After</th>
                <th>Details</th>
              </tr>
            </thead>
            <tbody>
              {ledgerEntries.length === 0 ? (
                <tr>
                  <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No Cash Coin transactions recorded yet.
                  </td>
                </tr>
              ) : (
                ledgerEntries.slice(0, 10).map((tx) => {
                  const deltaVal = tx.delta ?? tx.amount ?? 0;
                  const balanceVal = tx.balanceAfter ?? tx.balance_after;
                  const created = tx.createdAt ?? tx.created_at;
                  const txLabel = tx.txType ?? tx.type ?? 'ADJUSTMENT';
                  const detailText =
                    tx.description ??
                    tx.reason ??
                    (tx.characterName ? `Character: ${tx.characterName}` : tx.referenceId) ??
                    '—';
                  return (
                    <tr key={tx.id}>
                      <td>{created ? new Date(created).toLocaleString() : '—'}</td>
                      <td>
                        <span className="cp-badge is-gold">{txLabel}</span>
                      </td>
                      <td style={{ color: deltaVal >= 0 ? 'var(--cora-gold)' : '#e66a54' }}>
                        {deltaVal >= 0 ? `+${deltaVal.toLocaleString()}` : deltaVal.toLocaleString()}{' '}
                        CC
                      </td>
                      <td>{typeof balanceVal === 'number' ? `${balanceVal.toLocaleString()} CC` : '—'}</td>
                      <td>{detailText}</td>
                    </tr>
                  );
                })
              )}
            </tbody>
          </table>
        </div>
      </div>

      <div>
        <span className="eyebrow" style={{ display: 'block', marginBottom: '12px' }}>
          Recent Store &amp; Premium Transactions
        </span>
        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Order ID</th>
                <th>Product</th>
                <th>Character</th>
                <th>Cash Coins</th>
                <th>Status</th>
              </tr>
            </thead>
            <tbody>
              {orders.length === 0 ? (
                <tr>
                  <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No store orders recorded yet.
                  </td>
                </tr>
              ) : (
                orders.slice(0, 6).map((ord) => (
                  <tr key={ord.id}>
                    <td>{ord.id}</td>
                    <td>{ord.productName}</td>
                    <td>{ord.characterName}</td>
                    <td>{ord.totalCashPoints.toLocaleString()} CC</td>
                    <td>
                      <span className="cp-badge is-gold">{ord.status}</span>
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
});
