import React, { useEffect, useRef, useState } from 'react';
import {
  PLAYER_ACCOUNT_ID_REGEX,
  PRINTABLE_ASCII_PASSWORD_REGEX,
} from '@reforged-faith/shared-contracts';
import { ApiClientError } from '../configuration/apiClient.js';
import {
  DEV_SANDBOX_ACCOUNTS,
  isSandboxEnvironment,
  useAuth,
  type AuthModalTab,
  type PasswordRecoveryStep,
} from '../contexts/AuthContext.js';
import { handleTabListKeyDown } from './tabKeyboardNavigation.js';

const AUTH_TAB_IDS = ['login', 'register', 'recovery'] as const;

export function AuthModal(): React.ReactElement {
  const {
    authModalOpen,
    authModalTab,
    setAuthModalTab,
    closeAuthModal,
    login,
    register,
    requestPasswordRecovery,
    confirmPasswordRecovery,
    authNotice,
    clearAuthNotice,
    recoveryPrefill,
    clearRecoveryPrefill,
  } = useAuth();

  const dialogRef = useRef<HTMLDialogElement | null>(null);
  const [usernameOrEmail, setUsernameOrEmail] = useState('');
  const [registerUsername, setRegisterUsername] = useState('');
  const [registerEmail, setRegisterEmail] = useState('');
  const [password, setPassword] = useState('');
  const [totpCode, setTotpCode] = useState('');
  const [totpRequired, setTotpRequired] = useState(false);
  const [confirmPassword, setConfirmPassword] = useState('');
  const [recoveryStep, setRecoveryStep] = useState<PasswordRecoveryStep>('request');
  const [recoveryAccountId, setRecoveryAccountId] = useState('');
  const [recoveryEmail, setRecoveryEmail] = useState('');
  const [recoveryCode, setRecoveryCode] = useState('');
  const [recoveryNewPassword, setRecoveryNewPassword] = useState('');
  const [recoveryConfirmPassword, setRecoveryConfirmPassword] = useState('');
  const [showRecoveryPassword, setShowRecoveryPassword] = useState(false);
  const [recoveryNotice, setRecoveryNotice] = useState<string | null>(null);
  const [recoveryError, setRecoveryError] = useState<string | null>(null);
  const [recoveryCooldownSeconds, setRecoveryCooldownSeconds] = useState(0);
  const [recoveryCompleted, setRecoveryCompleted] = useState(false);
  const [showPassword, setShowPassword] = useState(false);
  const [submitting, setSubmitting] = useState(false);
  const [statusMessage, setStatusMessage] = useState<string | null>(null);

  const showDevQuickFill = isSandboxEnvironment();

  useEffect(() => {
    if (authModalOpen && authNotice) {
      setStatusMessage(authNotice);
      clearAuthNotice();
    }
  }, [authModalOpen, authNotice, clearAuthNotice]);

  useEffect(() => {
    if (!authModalOpen || !recoveryPrefill) return;
    if (recoveryPrefill.step) {
      setRecoveryStep(recoveryPrefill.step);
    }
    if (recoveryPrefill.accountId !== undefined) {
      setRecoveryAccountId(recoveryPrefill.accountId);
    }
    if (recoveryPrefill.recoveryCode !== undefined) {
      setRecoveryCode(recoveryPrefill.recoveryCode);
    }
    setRecoveryCompleted(false);
    setRecoveryError(null);
    setRecoveryNotice(null);
    setStatusMessage(null);
    clearRecoveryPrefill();
  }, [authModalOpen, recoveryPrefill, clearRecoveryPrefill]);

  useEffect(() => {
    if (recoveryCooldownSeconds <= 0) return;
    const timer = window.setInterval(() => {
      setRecoveryCooldownSeconds((prev) => (prev <= 1 ? 0 : prev - 1));
    }, 1000);
    return () => window.clearInterval(timer);
  }, [recoveryCooldownSeconds]);

  useEffect(() => {
    const dialog = dialogRef.current;
    if (!dialog) return;
    if (authModalOpen && !dialog.open) {
      dialog.showModal();
    } else if (!authModalOpen && dialog.open) {
      dialog.close();
    }
    if (!authModalOpen) {
      setTotpCode('');
      setTotpRequired(false);
      setRecoveryStep('request');
      setRecoveryCode('');
      setRecoveryNewPassword('');
      setRecoveryConfirmPassword('');
      setShowRecoveryPassword(false);
      setRecoveryNotice(null);
      setRecoveryError(null);
      setRecoveryCooldownSeconds(0);
      setRecoveryCompleted(false);
    }
  }, [authModalOpen]);

  const handleTabChange = (nextTab: AuthModalTab): void => {
    setAuthModalTab(nextTab);
    setStatusMessage(null);
    setTotpCode('');
    setTotpRequired(false);
    setRecoveryError(null);
    setRecoveryNotice(null);
    setRecoveryCompleted(false);
    if (nextTab !== 'recovery') {
      setRecoveryStep('request');
      setRecoveryCooldownSeconds(0);
    }
  };

  const handleLoginSubmit = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    setStatusMessage(null);
    setSubmitting(true);
    try {
      await login(usernameOrEmail, password, totpRequired ? totpCode.trim() : undefined);
      setTotpCode('');
      setTotpRequired(false);
      closeAuthModal();
    } catch (err) {
      if (
        err instanceof ApiClientError &&
        (err.code === '2FA_REQUIRED' ||
          err.code === 'INVALID_2FA_CODE' ||
          err.code === 'REUSED_2FA_CODE')
      ) {
        setTotpRequired(true);
        setStatusMessage(err.message);
      } else {
        const msg =
          err instanceof ApiClientError ? err.message : 'Unable to sign in right now.';
        setStatusMessage(msg);
      }
    } finally {
      setSubmitting(false);
    }
  };

  const handleRegisterSubmit = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    setStatusMessage(null);
    const trimmedUsername = registerUsername.trim();
    if (!PLAYER_ACCOUNT_ID_REGEX.test(trimmedUsername)) {
      setStatusMessage(
        'Username must be 3-12 ASCII alphanumeric characters (no spaces or symbols).'
      );
      return;
    }
    if (!PRINTABLE_ASCII_PASSWORD_REGEX.test(password)) {
      setStatusMessage('Password must be 8-64 printable ASCII characters with no spaces.');
      return;
    }
    if (password !== confirmPassword) {
      setStatusMessage('Passwords do not match.');
      return;
    }
    setSubmitting(true);
    try {
      await register(trimmedUsername, registerEmail, password);
      closeAuthModal();
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to create account right now.';
      setStatusMessage(msg);
    } finally {
      setSubmitting(false);
    }
  };

  const handleRecoveryRequestSubmit = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    setStatusMessage(null);
    setRecoveryError(null);
    setRecoveryNotice(null);

    const trimmedAccountId = recoveryAccountId.trim();
    const trimmedEmail = recoveryEmail.trim();
    if (!trimmedAccountId && !trimmedEmail) {
      setRecoveryError('Please enter your Account ID or registered email address.');
      return;
    }

    setSubmitting(true);
    try {
      const res = await requestPasswordRecovery({
        accountId: trimmedAccountId || undefined,
        email: trimmedEmail || undefined,
      });
      setRecoveryNotice(
        res?.message || 'If an account matches that identifier, a recovery code has been issued.'
      );
      setRecoveryCompleted(false);
      setRecoveryStep('confirm');
    } catch (err) {
      if (err instanceof ApiClientError && err.status === 429) {
        if (err.retryAfterSeconds) {
          setRecoveryCooldownSeconds(err.retryAfterSeconds);
        }
        setRecoveryError(err.message);
      } else {
        const msg =
          err instanceof ApiClientError ? err.message : 'Unable to process recovery request.';
        setRecoveryError(msg);
      }
    } finally {
      setSubmitting(false);
    }
  };

  const handleRecoveryConfirmSubmit = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    setStatusMessage(null);
    setRecoveryError(null);

    const trimmedAccountId = recoveryAccountId.trim();
    const trimmedCode = recoveryCode.trim();

    if (!trimmedAccountId) {
      setRecoveryError('Account ID is required to confirm password recovery.');
      return;
    }
    if (!trimmedCode) {
      setRecoveryError('Please enter the recovery code you received.');
      return;
    }
    if (!PRINTABLE_ASCII_PASSWORD_REGEX.test(recoveryNewPassword)) {
      setRecoveryError('Password must be 8-64 printable ASCII characters with no spaces.');
      return;
    }
    if (recoveryNewPassword !== recoveryConfirmPassword) {
      setRecoveryError('New passwords do not match.');
      return;
    }

    setSubmitting(true);
    try {
      await confirmPasswordRecovery({
        accountId: trimmedAccountId,
        recoveryCode: trimmedCode,
        newPassword: recoveryNewPassword,
      });
      setRecoveryCode('');
      setRecoveryNewPassword('');
      setRecoveryConfirmPassword('');
      setRecoveryNotice(null);
      setRecoveryError(null);
      setRecoveryCooldownSeconds(0);
      setRecoveryCompleted(true);
    } catch (err) {
      if (err instanceof ApiClientError && err.status === 429) {
        const retrySecs = err.retryAfterSeconds ?? 60;
        setRecoveryCooldownSeconds(retrySecs);
        setRecoveryError(
          err.message || 'Too many recovery attempts for this account. Please wait before trying again.'
        );
      } else {
        const msg =
          err instanceof ApiClientError ? err.message : 'Unable to confirm password recovery.';
        setRecoveryError(msg);
      }
    } finally {
      setSubmitting(false);
    }
  };

  const handleReturnToSignIn = (): void => {
    const prefillAccount = recoveryAccountId.trim();
    if (prefillAccount) {
      setUsernameOrEmail(prefillAccount);
    }
    setPassword('');
    setRecoveryCode('');
    setRecoveryNewPassword('');
    setRecoveryConfirmPassword('');
    setRecoveryCompleted(false);
    setRecoveryError(null);
    setRecoveryNotice(null);
    setRecoveryStep('request');
    setAuthModalTab('login');
    setStatusMessage('Password updated. Sign in with your new password.');
  };

  const dialogTitle =
    authModalTab === 'register'
      ? 'Create Account'
      : authModalTab === 'recovery'
        ? recoveryStep === 'confirm'
          ? 'Confirm New Password'
          : 'Account Recovery'
        : 'Welcome back';

  return (
    <dialog
      ref={dialogRef}
      id="authDialog"
      className="site-panel"
      aria-labelledby="authDialogTitle"
      onCancel={(e) => {
        e.preventDefault();
        closeAuthModal();
      }}
      onClick={(e) => {
        if (e.target === dialogRef.current) {
          closeAuthModal();
        }
      }}
    >
      <button
        type="button"
        id="closeSitePanel"
        className="panel-close"
        aria-label="Close panel"
        onClick={closeAuthModal}
      >
        ×
      </button>
      <p className="eyebrow">Reforged Faith Online</p>
      <h2 id="authDialogTitle">{dialogTitle}</h2>

      <div className="site-panel-body">
        <div
          className="page-filters"
          style={{ marginBottom: '18px', gap: '20px' }}
          role="tablist"
          aria-label="Account actions"
          onKeyDown={(event) =>
            handleTabListKeyDown(event, AUTH_TAB_IDS, authModalTab, handleTabChange, (id) => `auth-tab-${id}`)
          }
        >
          {(
            [
              { id: 'login', label: 'Sign In' },
              { id: 'register', label: 'Create Account' },
              { id: 'recovery', label: 'Recover' },
            ] as const
          ).map((tab) => (
            <button
              key={tab.id}
              type="button"
              role="tab"
              id={`auth-tab-${tab.id}`}
              aria-selected={authModalTab === tab.id}
              tabIndex={authModalTab === tab.id ? 0 : -1}
              onClick={() => handleTabChange(tab.id)}
            >
              {tab.label}
            </button>
          ))}
        </div>

        {authModalTab === 'login' ? (
          <>
            <p className="login-help">
              Sign in with your RF Online account ID or email address.
            </p>
            <form className="login-form" onSubmit={(e) => void handleLoginSubmit(e)}>
              <label htmlFor="loginEmail">Username or Email address</label>
              <input
                id="loginEmail"
                type="text"
                name="email"
                autoComplete="username"
                required
                placeholder="Account ID or email address"
                value={usernameOrEmail}
                onChange={(e) => setUsernameOrEmail(e.target.value)}
              />

              <label htmlFor="loginPassword">Password</label>
              <div className="password-field">
                <input
                  id="loginPassword"
                  type={showPassword ? 'text' : 'password'}
                  name="password"
                  autoComplete="current-password"
                  required
                  minLength={8}
                  value={password}
                  onChange={(e) => setPassword(e.target.value)}
                />
                <button
                  type="button"
                  aria-label={showPassword ? 'Hide password' : 'Show password'}
                  aria-pressed={showPassword}
                  onClick={() => setShowPassword((prev) => !prev)}
                >
                  <svg
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="1.4"
                    aria-hidden="true"
                  >
                    <path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12Z" />
                    <circle cx="12" cy="12" r="3" />
                  </svg>
                </button>
              </div>

              {totpRequired ? (
                <>
                  <label htmlFor="loginTotpCode">Authenticator / Backup Code (2FA)</label>
                  <input
                    id="loginTotpCode"
                    type="text"
                    name="totpCode"
                    inputMode="numeric"
                    autoComplete="one-time-code"
                    required
                    minLength={6}
                    maxLength={32}
                    placeholder="6-digit code or backup code"
                    value={totpCode}
                    onChange={(e) => setTotpCode(e.target.value)}
                    autoFocus
                  />
                </>
              ) : null}

              <button className="cta login-submit" type="submit" disabled={submitting}>
                {submitting ? 'Signing In...' : 'Log In'}
              </button>
            </form>

            {statusMessage ? (
              <p className="login-status" role="status" aria-live="polite">
                {statusMessage}
              </p>
            ) : null}

            <p className="login-divider">More login methods</p>
            <div className="login-methods">
              <button
                type="button"
                aria-label="Continue with Google"
                title="Continue with Google"
                onClick={() =>
                  setStatusMessage('Google sign-in will be available when OAuth is enabled.')
                }
              >
                <svg viewBox="0 0 24 24" aria-hidden="true">
                  <path
                    fill="#4285F4"
                    d="M21.6 12.23c0-.71-.06-1.39-.18-2.05H12v3.88h5.38a4.6 4.6 0 0 1-2 3.02v2.51h3.24c1.9-1.75 2.98-4.33 2.98-7.36Z"
                  />
                  <path
                    fill="#34A853"
                    d="M12 22c2.7 0 4.96-.9 6.62-2.41l-3.24-2.51c-.9.6-2.04.96-3.38.96-2.6 0-4.8-1.76-5.59-4.12H3.07v2.59A10 10 0 0 0 12 22Z"
                  />
                  <path
                    fill="#FBBC05"
                    d="M6.41 13.92a6 6 0 0 1 0-3.84V7.49H3.07a10 10 0 0 0 0 9.02l3.34-2.59Z"
                  />
                  <path
                    fill="#EA4335"
                    d="M12 5.96c1.47 0 2.79.5 3.82 1.49l2.87-2.87A9.6 9.6 0 0 0 12 2a10 10 0 0 0-8.93 5.49l3.34 2.59C7.2 7.72 9.4 5.96 12 5.96Z"
                  />
                </svg>
              </button>
              <button
                type="button"
                aria-label="Continue with Facebook"
                title="Continue with Facebook"
                onClick={() =>
                  setStatusMessage('Facebook sign-in will be available when OAuth is enabled.')
                }
              >
                <svg viewBox="0 0 24 24" aria-hidden="true">
                  <circle cx="12" cy="12" r="11" fill="#1877F2" />
                  <path
                    fill="white"
                    d="M13.7 22.9v-7.7h2.6l.4-3h-3V10.3c0-.9.3-1.5 1.5-1.5h1.6V6.1a21 21 0 0 0-2.3-.1c-2.3 0-3.9 1.4-3.9 4v2.2H8v3h2.6v7.7Z"
                  />
                </svg>
              </button>
              <button
                type="button"
                aria-label="Continue with Discord"
                title="Continue with Discord"
                onClick={() =>
                  setStatusMessage('Discord sign-in will be available when OAuth is enabled.')
                }
              >
                <svg viewBox="0 0 24 24" fill="#9ba5ff" aria-hidden="true">
                  <path d="M19.7 5.1a18 18 0 0 0-4.4-1.4l-.6 1.2a16 16 0 0 0-5.4 0l-.6-1.2a18 18 0 0 0-4.4 1.4C1.5 9.2.8 13.2 1.2 17.2a18 18 0 0 0 5.4 2.7l1.1-1.8-1.7-.8.4-.3a15.6 15.6 0 0 0 11.2 0l.4.3-1.7.8 1.1 1.8a18 18 0 0 0 5.4-2.7c.5-4.7-.8-8.7-3.1-12.1ZM8.4 14.6c-1 0-1.8-.9-1.8-2s.8-2 1.8-2 1.8.9 1.8 2-.8 2-1.8 2Zm7.2 0c-1 0-1.8-.9-1.8-2s.8-2 1.8-2 1.8.9 1.8 2-.8 2-1.8 2Z" />
                </svg>
              </button>
            </div>

            {showDevQuickFill ? (
              <details className="registry-source" style={{ marginTop: '22px' }}>
                <summary>Sandbox test accounts</summary>
                <div
                  style={{
                    display: 'grid',
                    gridTemplateColumns: '1fr 1fr',
                    gap: '8px',
                    marginTop: '10px',
                  }}
                >
                  {DEV_SANDBOX_ACCOUNTS.map((acct) => (
                    <button
                      key={acct.username}
                      type="button"
                      onClick={() => {
                        setUsernameOrEmail(acct.username);
                        setPassword(acct.password);
                        setTotpCode('');
                        setTotpRequired(false);
                        setStatusMessage(null);
                        if (!acct.password) {
                          document.getElementById('loginPassword')?.focus();
                        }
                      }}
                      style={{
                        textAlign: 'left',
                        padding: '8px 10px',
                        border: '1px solid var(--rule)',
                        background: 'rgba(255, 255, 255, 0.03)',
                        color: 'var(--frost-200)',
                        fontSize: '11.5px',
                        cursor: 'pointer',
                      }}
                    >
                      <strong style={{ display: 'block', color: 'var(--cora-gold)' }}>
                        {acct.label}
                      </strong>
                      <span>{acct.roleLabel}</span>
                    </button>
                  ))}
                </div>
              </details>
            ) : null}
          </>
        ) : null}

        {authModalTab === 'register' ? (
          <>
            <p className="login-help">Create your Reforged Faith Online account.</p>
            <form className="login-form" onSubmit={(e) => void handleRegisterSubmit(e)}>
              <label htmlFor="regUsername">Account Username</label>
              <input
                id="regUsername"
                type="text"
                required
                minLength={3}
                maxLength={12}
                pattern="[a-zA-Z0-9]{3,12}"
                title="3-12 ASCII alphanumeric characters"
                placeholder="Enter username"
                value={registerUsername}
                onChange={(e) => setRegisterUsername(e.target.value)}
              />
              <small
                style={{
                  display: 'block',
                  marginTop: '-4px',
                  marginBottom: '10px',
                  color: 'var(--frost-400)',
                  fontSize: '11px',
                }}
              >
                3-12 alphanumeric characters — also your in-game RF Online login ID
              </small>

              <label htmlFor="regEmail">Email address</label>
              <input
                id="regEmail"
                type="email"
                required
                placeholder="you@example.com"
                value={registerEmail}
                onChange={(e) => setRegisterEmail(e.target.value)}
              />

              <label htmlFor="regPassword">Password</label>
              <input
                id="regPassword"
                type="password"
                required
                minLength={8}
                maxLength={64}
                placeholder="8-64 printable ASCII characters"
                value={password}
                onChange={(e) => setPassword(e.target.value)}
              />

              <label htmlFor="regConfirmPassword">Confirm Password</label>
              <input
                id="regConfirmPassword"
                type="password"
                required
                minLength={8}
                maxLength={64}
                value={confirmPassword}
                onChange={(e) => setConfirmPassword(e.target.value)}
              />

              <button className="cta login-submit" type="submit" disabled={submitting}>
                {submitting ? 'Creating Account...' : 'Create Account'}
              </button>
            </form>
            {statusMessage ? (
              <p className="login-status" role="status" aria-live="polite">
                {statusMessage}
              </p>
            ) : null}
          </>
        ) : null}

        {authModalTab === 'recovery' ? (
          recoveryStep === 'request' ? (
            <>
              <p className="login-help">
                Enter your Account ID and/or registered email address to request a password
                recovery code.
              </p>
              <form className="login-form" onSubmit={(e) => void handleRecoveryRequestSubmit(e)}>
                <label htmlFor="recAccountId">Account ID</label>
                <input
                  id="recAccountId"
                  type="text"
                  autoComplete="username"
                  maxLength={64}
                  placeholder="In-game Account ID (e.g. vanguard01)"
                  value={recoveryAccountId}
                  onChange={(e) => setRecoveryAccountId(e.target.value)}
                />

                <label htmlFor="recEmail">Registered Email address</label>
                <input
                  id="recEmail"
                  type="email"
                  autoComplete="email"
                  placeholder="you@example.com"
                  value={recoveryEmail}
                  onChange={(e) => setRecoveryEmail(e.target.value)}
                />

                <button className="cta login-submit" type="submit" disabled={submitting}>
                  {submitting ? 'Dispatching...' : 'Dispatch Recovery Code'}
                </button>
              </form>

              {recoveryError ? (
                <p
                  className="login-status"
                  role="alert"
                  aria-live="assertive"
                  style={{
                    padding: '10px 12px',
                    border: '1px solid rgba(224, 96, 96, 0.45)',
                    background: 'rgba(180, 48, 48, 0.12)',
                    color: '#f5b8b8',
                  }}
                >
                  {recoveryError}
                  {recoveryCooldownSeconds > 0
                    ? ` Retry available in ${recoveryCooldownSeconds}s.`
                    : ''}
                </p>
              ) : null}

              <div
                style={{
                  marginTop: '18px',
                  paddingTop: '14px',
                  borderTop: '1px solid var(--rule)',
                  display: 'flex',
                  justifyContent: 'space-between',
                  alignItems: 'center',
                }}
              >
                <span className="login-help">Already received a code?</span>
                <button
                  type="button"
                  className="back-home"
                  style={{ padding: '4px 0', color: 'var(--cora-gold)' }}
                  onClick={() => {
                    setRecoveryError(null);
                    setRecoveryNotice(null);
                    setRecoveryCompleted(false);
                    setRecoveryStep('confirm');
                  }}
                >
                  Already have a recovery code?
                </button>
              </div>
            </>
          ) : recoveryCompleted ? (
            <>
              <div
                role="status"
                aria-live="polite"
                style={{
                  padding: '16px 18px',
                  border: '1px solid var(--cora-gold-dim)',
                  background: 'rgba(216, 176, 101, 0.08)',
                  marginBottom: '18px',
                }}
              >
                <p
                  style={{
                    margin: '0 0 6px',
                    fontFamily: 'var(--tech)',
                    fontSize: '13px',
                    letterSpacing: '0.08em',
                    textTransform: 'uppercase',
                    color: 'var(--cora-gold)',
                  }}
                >
                  Password Reset Complete
                </p>
                <p className="login-help" style={{ margin: 0, color: 'var(--frost-200)' }}>
                  Your password has been updated and all previous web sessions have been revoked
                  for security.
                </p>
              </div>

              <button
                type="button"
                className="cta login-submit"
                style={{ width: '100%', justifyContent: 'center' }}
                onClick={handleReturnToSignIn}
              >
                Return to Sign In
              </button>
            </>
          ) : (
            <>
              <p className="login-help">
                Enter your Account ID, recovery code, and new password to complete account
                recovery.
              </p>

              {recoveryNotice ? (
                <p className="login-status" role="status" aria-live="polite">
                  {recoveryNotice}
                </p>
              ) : null}

              {recoveryError ? (
                <p
                  className="login-status"
                  role="alert"
                  aria-live="assertive"
                  style={{
                    padding: '10px 12px',
                    border: '1px solid rgba(224, 96, 96, 0.45)',
                    background: 'rgba(180, 48, 48, 0.12)',
                    color: '#f5b8b8',
                  }}
                >
                  {recoveryError}
                  {recoveryCooldownSeconds > 0
                    ? ` Please wait ${recoveryCooldownSeconds}s before retrying.`
                    : ''}
                </p>
              ) : null}

              <form className="login-form" onSubmit={(e) => void handleRecoveryConfirmSubmit(e)}>
                <label htmlFor="recConfirmAccountId">Account ID</label>
                <input
                  id="recConfirmAccountId"
                  type="text"
                  required
                  maxLength={64}
                  autoComplete="username"
                  placeholder="In-game Account ID"
                  value={recoveryAccountId}
                  onChange={(e) => setRecoveryAccountId(e.target.value)}
                />

                <label htmlFor="recConfirmCode">Recovery Code</label>
                <input
                  id="recConfirmCode"
                  type="text"
                  required
                  maxLength={256}
                  autoComplete="one-time-code"
                  placeholder="Paste recovery code"
                  value={recoveryCode}
                  onChange={(e) => setRecoveryCode(e.target.value)}
                />

                <label htmlFor="recNewPassword">New Password</label>
                <div className="password-field">
                  <input
                    id="recNewPassword"
                    type={showRecoveryPassword ? 'text' : 'password'}
                    required
                    minLength={8}
                    maxLength={64}
                    autoComplete="new-password"
                    placeholder="8-64 printable ASCII characters"
                    value={recoveryNewPassword}
                    onChange={(e) => setRecoveryNewPassword(e.target.value)}
                  />
                  <button
                    type="button"
                    aria-label={showRecoveryPassword ? 'Hide password' : 'Show password'}
                    aria-pressed={showRecoveryPassword}
                    onClick={() => setShowRecoveryPassword((prev) => !prev)}
                  >
                    <svg
                      viewBox="0 0 24 24"
                      fill="none"
                      stroke="currentColor"
                      strokeWidth="1.4"
                      aria-hidden="true"
                    >
                      <path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12Z" />
                      <circle cx="12" cy="12" r="3" />
                    </svg>
                  </button>
                </div>

                <label htmlFor="recConfirmNewPassword">Confirm New Password</label>
                <input
                  id="recConfirmNewPassword"
                  type={showRecoveryPassword ? 'text' : 'password'}
                  required
                  minLength={8}
                  maxLength={64}
                  autoComplete="new-password"
                  placeholder="Re-enter new password"
                  value={recoveryConfirmPassword}
                  onChange={(e) => setRecoveryConfirmPassword(e.target.value)}
                />

                <button
                  className="cta login-submit"
                  type="submit"
                  disabled={submitting || recoveryCooldownSeconds > 0}
                >
                  {submitting
                    ? 'Resetting Password...'
                    : recoveryCooldownSeconds > 0
                      ? `Cooldown (${recoveryCooldownSeconds}s)`
                      : 'Confirm New Password'}
                </button>
              </form>

              <div
                style={{
                  marginTop: '18px',
                  paddingTop: '14px',
                  borderTop: '1px solid var(--rule)',
                  display: 'flex',
                  justifyContent: 'space-between',
                  alignItems: 'center',
                }}
              >
                <button
                  type="button"
                  className="back-home"
                  style={{ padding: '4px 0' }}
                  onClick={() => {
                    setRecoveryError(null);
                    setRecoveryNotice(null);
                    setRecoveryStep('request');
                  }}
                >
                  ← Request New Code
                </button>
                <button
                  type="button"
                  className="back-home"
                  style={{ padding: '4px 0', color: 'var(--cora-gold)' }}
                  onClick={() => handleTabChange('login')}
                >
                  Back to Sign In
                </button>
              </div>
            </>
          )
        ) : null}
      </div>
    </dialog>
  );
}
