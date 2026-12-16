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
    authNotice,
    clearAuthNotice,
  } = useAuth();

  const dialogRef = useRef<HTMLDialogElement | null>(null);
  const [usernameOrEmail, setUsernameOrEmail] = useState('');
  const [registerUsername, setRegisterUsername] = useState('');
  const [registerEmail, setRegisterEmail] = useState('');
  const [password, setPassword] = useState('');
  const [totpCode, setTotpCode] = useState('');
  const [totpRequired, setTotpRequired] = useState(false);
  const [confirmPassword, setConfirmPassword] = useState('');
  const [recoveryEmail, setRecoveryEmail] = useState('');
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
    }
  }, [authModalOpen]);

  const handleTabChange = (nextTab: AuthModalTab): void => {
    setAuthModalTab(nextTab);
    setStatusMessage(null);
    setTotpCode('');
    setTotpRequired(false);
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

  const handleRecoverySubmit = async (event: React.FormEvent): Promise<void> => {
    event.preventDefault();
    setStatusMessage(null);
    setSubmitting(true);
    try {
      const res = await requestPasswordRecovery(recoveryEmail);
      setStatusMessage(res?.message || 'If that email exists, a recovery dispatch was issued.');
    } catch (err) {
      const msg =
        err instanceof ApiClientError ? err.message : 'Unable to process recovery request.';
      setStatusMessage(msg);
    } finally {
      setSubmitting(false);
    }
  };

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
      <h2 id="authDialogTitle">Welcome back</h2>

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
          <>
            <p className="login-help">
              Enter your registered email address to request a password recovery token.
            </p>
            <form className="login-form" onSubmit={(e) => void handleRecoverySubmit(e)}>
              <label htmlFor="recEmail">Registered Email address</label>
              <input
                id="recEmail"
                type="email"
                required
                placeholder="you@example.com"
                value={recoveryEmail}
                onChange={(e) => setRecoveryEmail(e.target.value)}
              />
              <button className="cta login-submit" type="submit" disabled={submitting}>
                {submitting ? 'Dispatching...' : 'Dispatch Recovery Token'}
              </button>
            </form>
            {statusMessage ? (
              <p className="login-status" role="status" aria-live="polite">
                {statusMessage}
              </p>
            ) : null}
          </>
        ) : null}
      </div>
    </dialog>
  );
}
