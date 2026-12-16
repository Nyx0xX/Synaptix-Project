import React, { useState } from 'react';
import type { AdminAccountRow, PendingConfirmAction } from '../types.js';

export interface StaffAccountsSectionProps {
  accounts: AdminAccountRow[];
  accountSearch: string;
  targetAccountId: string;
  canModerate: boolean;
  onSearchChange: (value: string) => void;
  onSearchSubmit: () => void;
  onSelectAccount: (accountId: string) => void;
  onRequestConfirm: (action: PendingConfirmAction) => void;
}

export function StaffAccountsSection({
  accounts,
  accountSearch,
  targetAccountId,
  canModerate,
  onSearchChange,
  onSearchSubmit,
  onSelectAccount,
  onRequestConfirm,
}: StaffAccountsSectionProps): React.ReactElement {
  const [modAction, setModAction] = useState<'BAN' | 'SUSPEND' | 'UNBAN' | 'MUTE' | 'UNMUTE'>(
    'SUSPEND'
  );
  const [modReason, setModReason] = useState('');

  const handleSearchForm = (event: React.FormEvent): void => {
    event.preventDefault();
    onSearchSubmit();
  };

  return (
    <div className="store-layout">
      <div style={{ display: 'grid', gap: '16px' }}>
        <form
          onSubmit={handleSearchForm}
          style={{ display: 'flex', gap: '10px', alignItems: 'center' }}
        >
          <input
            type="text"
            value={accountSearch}
            onChange={(e) => onSearchChange(e.target.value)}
            placeholder="Search account ID or email..."
            style={{
              flex: 1,
              background: 'var(--ink-700)',
              border: '1px solid var(--rule)',
              color: 'var(--frost-100)',
              padding: '9px 12px',
              fontSize: '12px',
            }}
          />
          <button type="submit" className="cta">
            Search
          </button>
        </form>

        <div className="cp-table-wrap">
          <table className="cp-table">
            <thead>
              <tr>
                <th>Username</th>
                <th>Serial</th>
                <th>Cash Coins</th>
                <th>Status</th>
                <th>Role</th>
              </tr>
            </thead>
            <tbody>
              {accounts.length === 0 ? (
                <tr>
                  <td colSpan={5} style={{ textAlign: 'center', color: 'var(--frost-400)' }}>
                    No matching Synaptix-AuthServer accounts found.
                  </td>
                </tr>
              ) : (
                accounts.map((a) => (
                  <tr
                    key={a.id}
                    tabIndex={0}
                    aria-current={a.id === targetAccountId ? 'true' : undefined}
                    style={{
                      cursor: 'pointer',
                      background:
                        a.id === targetAccountId ? 'rgba(216, 176, 101, 0.08)' : undefined,
                    }}
                    onClick={() => onSelectAccount(a.id)}
                    onKeyDown={(event) => {
                      if (event.key === 'Enter' || event.key === ' ') {
                        event.preventDefault();
                        onSelectAccount(a.id);
                      }
                    }}
                  >
                    <td>
                      {a.username}
                      {a.online ? (
                        <span className="cp-badge is-gold" style={{ marginLeft: '8px' }}>
                          ONLINE
                        </span>
                      ) : null}
                    </td>
                    <td>{a.account_serial}</td>
                    <td>{a.cash_points.toLocaleString()} CC</td>
                    <td>
                      <span
                        className={`cp-badge${a.account_status === 'ACTIVE' ? ' is-gold' : ''}`}
                      >
                        {a.account_status}
                      </span>
                    </td>
                    <td>
                      <span className={`cp-badge${a.staff_role ? ' is-gold' : ''}`}>
                        {a.staff_role ?? (a.username.startsWith('!') ? 'GM/Staff' : 'Player')}
                      </span>
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        </div>
      </div>

      {canModerate ? (
        <aside className="order-panel" aria-label="Account Moderation">
          <span className="eyebrow">Sanctions</span>
          <h3>Account Moderation</h3>
          <div className="login-form" style={{ marginTop: '12px' }}>
            <label htmlFor="mod-acc">Target Account</label>
            <select
              id="mod-acc"
              value={targetAccountId}
              onChange={(e) => onSelectAccount(e.target.value)}
            >
              {accounts.map((a) => (
                <option key={a.id} value={a.id}>
                  {a.username} ({a.account_status})
                </option>
              ))}
            </select>
            <label htmlFor="mod-act">Action</label>
            <select
              id="mod-act"
              value={modAction}
              onChange={(e) => setModAction(e.target.value as typeof modAction)}
            >
              <option value="MUTE">MUTE</option>
              <option value="UNMUTE">UNMUTE</option>
              <option value="SUSPEND">SUSPEND (24h)</option>
              <option value="BAN">BAN</option>
              <option value="UNBAN">UNBAN</option>
            </select>
            <label htmlFor="mod-reason">Reason</label>
            <input
              id="mod-reason"
              type="text"
              value={modReason}
              onChange={(e) => setModReason(e.target.value)}
              placeholder="Moderation reason (min 5 chars)"
            />
            <button
              type="button"
              className="cta"
              disabled={!targetAccountId || modReason.trim().length < 5}
              onClick={() =>
                onRequestConfirm({
                  kind: 'MODERATION',
                  phrase: 'CONFIRM_ACCOUNT_MODERATION',
                  title: `Execute ${modAction}`,
                  message: `Apply ${modAction} to account ${targetAccountId} with reason: "${modReason.trim()}".`,
                  payload: {
                    accountId: targetAccountId,
                    action: modAction,
                    durationHours: modAction === 'SUSPEND' ? 24 : null,
                    reason: modReason.trim(),
                  },
                })
              }
            >
              Apply Moderation
            </button>
          </div>
        </aside>
      ) : null}
    </div>
  );
}
