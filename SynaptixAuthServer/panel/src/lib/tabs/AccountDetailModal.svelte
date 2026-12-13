<script lang="ts">
  import { tick } from 'svelte';
  import type {
    AccountRecordSummary,
    BillingProfile,
    CashTransactionSummary,
  } from '../types';
  import { errorText, type AuthApiClient } from '../api';
  import { confirmAction } from '../confirm.svelte';

  interface Props {
    account: AccountRecordSummary;
    api: AuthApiClient;
    onClose: () => void;
    onNotify: (msg: string, isError?: boolean) => void;
    onUpdated?: () => void;
  }

  let { account, api, onClose, onNotify, onUpdated }: Props = $props();

  const returnFocus = document.activeElement;
  let dialog = $state<HTMLDialogElement>();
  $effect(() => {
    if (dialog && !dialog.open) dialog.showModal();
  });

  function closeDetail() {
    dialog?.close();
    onClose();
    void tick().then(() => {
      if (returnFocus instanceof HTMLElement && returnFocus.isConnected) returnFocus.focus({ preventScroll: true });
    });
  }

  let profile = $state<BillingProfile | null>(null);
  let transactions = $state<CashTransactionSummary[]>([]);
  let loading = $state(false);
  let busy = $state(false);

  // Local mirror of account profile / 2FA fields for immediate feedback
  let currentEmail = $state<string | null>(null);
  let currentEmailVerified = $state(false);
  let currentBirthDate = $state<string | null>(null);
  let currentTotpEnabled = $state(false);

  // Admin profile edit form
  let editEmail = $state('');
  let editEmailVerified = $state(false);
  let editBirthDate = $state('');

  // Wallet form
  let txType = $state('TOPUP');
  let delta = $state(1000);
  let referenceId = $state('');

  // Premium form
  let customDays = $state(7);

  // Password reset form
  let newPassword = $state('');

  async function loadBilling() {
    loading = true;
    try {
      const res = await api.request<{
        profile: BillingProfile;
        transactions: CashTransactionSummary[];
      }>(`/api/v1/billing/${account.serial}`);
      profile = res.profile;
      transactions = res.transactions;
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      loading = false;
    }
  }

  $effect(() => {
    account.serial;
    currentEmail = account.email ?? null;
    currentEmailVerified = Boolean(account.email_verified);
    currentBirthDate = account.birth_date ?? null;
    currentTotpEnabled = Boolean(account.totp_enabled);
    editEmail = account.email ?? '';
    editEmailVerified = Boolean(account.email_verified);
    editBirthDate = account.birth_date ?? '';
    loadBilling();
  });

  async function submitWallet() {
    const amount = Number(delta);
    if (!Number.isFinite(amount) || amount === 0) {
      onNotify('Delta must be a non-zero integer', true);
      return;
    }
    const whole = Math.trunc(amount);
    if (!(await confirmAction({
      title: `Adjust wallet of ${account.account_id}?`,
      message: `Applies ${whole > 0 ? '+' : ''}${whole} cash (${txType.trim() || 'ADJUST'}) to account '${account.account_id}' (serial ${account.serial}).`,
      confirmLabel: 'Apply',
      danger: whole < 0,
    }))) return;
    busy = true;
    try {
      const res = await api.request<{ account_serial: number; cash_balance: number }>(
        `/api/v1/billing/${account.serial}/wallet`,
        {
          method: 'POST',
          body: JSON.stringify({
            tx_type: txType.trim() || 'ADJUST',
            delta: Math.trunc(amount),
            reference_id: referenceId.trim() ? referenceId.trim() : undefined,
          }),
        }
      );
      onNotify(`Wallet updated: balance=${res.cash_balance}`);
      referenceId = '';
      await loadBilling();
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  async function grantPremium(days: number) {
    const d = Math.trunc(Number(days));
    if (!Number.isFinite(d) || d <= 0) {
      onNotify('Days must be > 0', true);
      return;
    }
    busy = true;
    try {
      profile = await api.request<BillingProfile>(
        `/api/v1/billing/${account.serial}/premium`,
        {
          method: 'POST',
          body: JSON.stringify({ days: d }),
        }
      );
      onNotify(`Granted +${d} day(s) premium to ${account.account_id}`);
      await loadBilling();
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  async function resetPassword() {
    if (newPassword.length < 6 || newPassword.length > 64) {
      onNotify('Password must be 6-64 characters', true);
      return;
    }
    if (!(await confirmAction({
      title: `Reset password of ${account.account_id}?`,
      message: `Replaces the password of '${account.account_id}' and signs out its launcher sessions. The player must be told the new password.`,
      confirmLabel: 'Reset password',
      danger: true,
    }))) return;
    busy = true;
    try {
      await api.request<{ ok: boolean }>(
        `/api/v1/accounts/${account.serial}/password`,
        {
          method: 'POST',
          body: JSON.stringify({ new_password: newPassword }),
        }
      );
      onNotify(`Password reset for '${account.account_id}'`);
      newPassword = '';
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  async function disable2fa() {
    if (!(await confirmAction({
      title: `Disable 2FA for ${account.account_id}?`,
      message: `Removes two-factor authentication and all backup codes from '${account.account_id}'. Only do this after verifying the owner's identity.`,
      confirmLabel: 'Disable 2FA',
      danger: true,
    }))) return;
    busy = true;
    try {
      await api.request<{ ok: boolean }>(
        `/api/v1/accounts/${account.serial}/2fa/disable`,
        { method: 'POST' }
      );
      currentTotpEnabled = false;
      onNotify(`2FA disabled for '${account.account_id}'`);
      onUpdated?.();
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }

  async function saveProfile() {
    const trimmedBirth = editBirthDate.trim();
    if (trimmedBirth && !/^\d{4}-\d{2}-\d{2}$/.test(trimmedBirth)) {
      onNotify('Birthday must be YYYY-MM-DD', true);
      return;
    }
    busy = true;
    try {
      const trimmedEmail = editEmail.trim();
      await api.request<{ ok: boolean }>(
        `/api/v1/accounts/${account.serial}/profile`,
        {
          method: 'POST',
          body: JSON.stringify({
            email: trimmedEmail || null,
            email_verified: editEmailVerified,
            birth_date: trimmedBirth || null,
          }),
        }
      );
      currentEmail = trimmedEmail || null;
      currentEmailVerified = editEmailVerified;
      currentBirthDate = trimmedBirth || null;
      onNotify(`Profile updated for '${account.account_id}'`);
      onUpdated?.();
    } catch (e) {
      onNotify(errorText(e), true);
    } finally {
      busy = false;
    }
  }
</script>

<dialog
  class="modal modal-wide"
  bind:this={dialog}
  aria-labelledby="account-detail-title"
  oncancel={(e) => { e.preventDefault(); closeDetail(); }}
  onclick={(e) => {
    if (e.target === e.currentTarget) closeDetail();
  }}
>
  <div class="modal-inner">
    <!-- Header -->
    <div class="section-bar section-divider">
      <div class="actions">
        <h2 id="account-detail-title" class="modal-heading">Account Detail</h2>
        <span class="mono text-accent emphasis">{account.account_id}</span>
        <span class="mono text-caption text-muted">Serial #{account.serial}</span>
        <span class={`badge ${account.is_staff ? 'badge-info' : 'badge-muted'}`}>
          {account.is_staff ? `Staff (G${account.grade})` : 'Player'}
        </span>
        <span class={`badge ${account.is_banned ? 'badge-danger' : 'badge-ok'}`}>
          {account.is_banned ? 'BANNED' : 'ACTIVE'}
        </span>
      </div>
      <div class="actions">
        <button class="btn" disabled={loading} onclick={loadBilling}>Refresh</button>
        <button class="btn" onclick={closeDetail}>Close</button>
      </div>
    </div>

    <!-- Account Info + Billing Profile -->
    <div class="split-detail">
      <div class="card stack-tight surface-inset">
        <div class="label-caps">Account Summary</div>
        <div class="detail-row">
          <span class="text-muted">Last Login IP</span>
          <span class="mono">{account.last_login_ip || '—'}</span>
        </div>
        <div class="detail-row">
          <span class="text-muted">Last Login</span>
          <span class="mono">{account.last_login_time || '—'}</span>
        </div>
        <div class="detail-row">
          <span class="text-muted">Total Playtime</span>
          <span class="mono">{account.total_log_min} min</span>
        </div>
        <div class="detail-row">
          <span class="text-muted">Email</span>
          <span class="actions">
            <span class="mono">{currentEmail || '—'}</span>
            <span class={`badge ${currentEmailVerified ? 'badge-ok' : 'badge-warn'}`}>
              {currentEmailVerified ? 'VERIFIED' : 'UNVERIFIED'}
            </span>
          </span>
        </div>
        <div class="detail-row">
          <span class="text-muted">Birthday</span>
          <span class="mono">{currentBirthDate || '—'}</span>
        </div>
        <div class="detail-row">
          <span class="text-muted">2FA</span>
          <span class="actions">
            <span class={`badge ${currentTotpEnabled ? 'badge-ok' : 'badge-muted'}`}>
              {currentTotpEnabled ? 'ENABLED' : 'OFF'}
            </span>
            {#if currentTotpEnabled}
              <button class="btn btn-danger btn-compact" disabled={busy} onclick={disable2fa}>
                Emergency Disable 2FA
              </button>
            {/if}
          </span>
        </div>
      </div>

      <div class="card stack-tight surface-inset">
        <div class="label-caps">Billing Profile</div>
        {#if profile}
          <div class="detail-grid">
            <div class="section-bar">
              <span class="text-muted">Cash Balance</span>
              <span class="mono text-accent emphasis">{profile.cash_balance}</span>
            </div>
            <div class="section-bar">
              <span class="text-muted">Free Cash</span>
              <span class="mono">{profile.free_cash}</span>
            </div>
            <div class="section-bar">
              <span class="text-muted">Billing Type</span>
              <span class="mono">{profile.billing_type}</span>
            </div>
            <div class="section-bar">
              <span class="text-muted">Free Premium</span>
              <span class="mono">{profile.free_premium ? 'YES' : 'NO'}</span>
            </div>
            <div class="section-bar span-two">
              <span class="text-muted">Premium End At</span>
              <span class="mono">{profile.premium_end_at ?? 'None'}</span>
            </div>
          </div>
        {:else}
          <div class="text-small text-muted">
            {loading ? 'Loading billing profile...' : 'No billing profile loaded'}
          </div>
        {/if}
      </div>
    </div>

    <!-- Actions: Wallet, Premium, Password Reset -->
    <div class="split-three">
      <div class="card stack surface-alt">
        <div class="emphasis">Cash Topup / Deduct</div>
        <div class="actions">
          <select class="select" bind:value={txType}>
            <option value="TOPUP">TOPUP</option>
            <option value="DEDUCT">DEDUCT</option>
            <option value="ADJUST">ADJUST</option>
            <option value="REFUND">REFUND</option>
          </select>
          <input class="input grow" type="number" aria-label="Cash delta" placeholder="Delta (+/-)" bind:value={delta} />
        </div>
        <input class="input" aria-label="Reference ID" placeholder="Reference ID (optional)" bind:value={referenceId} />
        <button class="btn btn-accent" disabled={busy} onclick={submitWallet}>Apply Wallet Tx</button>
      </div>

      <div class="card stack surface-alt">
        <div class="emphasis">Grant Premium</div>
        <div class="actions">
          <button class="btn btn-ok grow" disabled={busy} onclick={() => grantPremium(7)}>+7 Days</button>
          <button class="btn btn-ok grow" disabled={busy} onclick={() => grantPremium(30)}>+30 Days</button>
        </div>
        <div class="actions">
          <input class="input grow" type="number" min="1" placeholder="Days" bind:value={customDays} />
          <button class="btn btn-accent" disabled={busy} onclick={() => grantPremium(customDays)}>Grant</button>
        </div>
      </div>

      <div class="card stack surface-alt">
        <div class="emphasis">Reset Password</div>
        <input
          class="input"
          type="password"
          aria-label="New password" placeholder="New Password (6-64 chars)"
          bind:value={newPassword}
          onkeydown={(e) => e.key === 'Enter' && resetPassword()}
        />
        <button class="btn btn-danger" disabled={busy || !newPassword} onclick={resetPassword}>
          Reset Password
        </button>
      </div>
    </div>

    <!-- Admin Profile Edit -->
    <div class="card stack surface-alt">
      <div class="emphasis">Admin Profile Edit</div>
      <div class="rule-form">
        <input class="input" type="email" aria-label="Email" placeholder="Email" bind:value={editEmail} />
        <input class="input" type="text" aria-label="Birthday" placeholder="Birthday (YYYY-MM-DD)" bind:value={editBirthDate} />
        <label class="actions text-small clickable nowrap">
          <input type="checkbox" bind:checked={editEmailVerified} />
          Email Verified
        </label>
        <button class="btn btn-accent" disabled={busy} onclick={saveProfile}>Save Profile</button>
      </div>
    </div>

    <!-- Cash Transactions Ledger -->
    <div class="card stack surface-inset">
      <div class="emphasis">Cash Transactions Ledger ({transactions.length})</div>
      <div class="table-scroll">
        <table>
          <thead>
            <tr>
              <th>ID</th>
              <th>Type</th>
              <th>Delta</th>
              <th>Balance After</th>
              <th>Reference</th>
              <th>Created At</th>
            </tr>
          </thead>
          <tbody>
            {#if transactions.length === 0}
              <tr>
                <td colspan="6" class="text-center text-muted">No transactions recorded</td>
              </tr>
            {:else}
              {#each transactions as tx (tx.id)}
                <tr>
                  <td class="mono">{tx.id}</td>
                  <td><span class="badge badge-muted">{tx.tx_type}</span></td>
                  <td class="mono emphasis" class:text-ok={tx.delta >= 0} class:text-danger={tx.delta < 0}>
                    {tx.delta >= 0 ? `+${tx.delta}` : tx.delta}
                  </td>
                  <td class="mono">{tx.balance_after}</td>
                  <td class="mono">{tx.reference_id ?? '—'}</td>
                  <td class="mono text-caption text-secondary">{tx.created_at}</td>
                </tr>
              {/each}
            {/if}
          </tbody>
        </table>
      </div>
    </div>
  </div>
</dialog>
