import React, {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import {
  hasPermission,
  type AuthSession,
  type Permission,
  type StaffRole,
} from '@reforged-faith/shared-contracts';
import {
  apiClient,
  clearStoredAuthToken,
  setStoredAuthToken,
  setUnauthorizedHandler,
} from '../configuration/apiClient.js';
import { clearQueryCache } from '../configuration/queryCache.js';

export type AuthModalTab = 'login' | 'register' | 'recovery';
export type PasswordRecoveryStep = 'request' | 'confirm';

export interface PasswordRecoveryPrefill {
  step?: PasswordRecoveryStep;
  accountId?: string;
  recoveryCode?: string;
}

export type RequestPasswordRecoveryPayload =
  | string
  | {
      accountId?: string;
      email?: string;
      identifier?: string;
    };

export interface ConfirmPasswordRecoveryPayload {
  accountId: string;
  recoveryCode: string;
  newPassword: string;
}

export interface DevSandboxAccount {
  label: string;
  username: string;
  password: string;
  roleLabel: string;
  staffRole: StaffRole | null;
}

const devEnv = (
  import.meta as unknown as {
    env?: { DEV?: boolean; VITE_DEV_STAFF_PASSWORD?: string; VITE_DEV_PLAYER_PASSWORD?: string };
  }
).env;
const DEV_STAFF_PASSWORD = devEnv?.VITE_DEV_STAFF_PASSWORD ?? '';
const DEV_PLAYER_PASSWORD = devEnv?.VITE_DEV_PLAYER_PASSWORD ?? '';

export const DEV_SANDBOX_ACCOUNTS: readonly DevSandboxAccount[] = devEnv?.DEV
  ? [
      {
        label: 'vanguard01 (Player)',
        username: 'vanguard01',
        password: DEV_PLAYER_PASSWORD,
        roleLabel: 'Player · 5 Archetypes',
        staffRole: null,
      },
      {
        label: 'admin_synaptix',
        username: 'admin_synaptix',
        password: DEV_STAFF_PASSWORD,
        roleLabel: 'Administrator',
        staffRole: 'administrator',
      },
      {
        label: 'dev_synaptix',
        username: 'dev_synaptix',
        password: DEV_STAFF_PASSWORD,
        roleLabel: 'Developer',
        staffRole: 'developer',
      },
      {
        label: 'gm_novus',
        username: 'gm_novus',
        password: DEV_STAFF_PASSWORD,
        roleLabel: 'Game Master',
        staffRole: 'game_master',
      },
      {
        label: 'support_desk',
        username: 'support_desk',
        password: DEV_STAFF_PASSWORD,
        roleLabel: 'Customer Support',
        staffRole: 'customer_support',
      },
      {
        label: 'editor_ether',
        username: 'editor_ether',
        password: DEV_STAFF_PASSWORD,
        roleLabel: 'Content Manager',
        staffRole: 'content_manager',
      },
    ]
  : [];

export function isSandboxEnvironment(): boolean {
  const meta = import.meta as unknown as { env?: { DEV?: boolean } };
  return Boolean(meta.env?.DEV);
}

export interface AuthContextValue {
  session: AuthSession | null;
  isAuthenticated: boolean;
  isStaff: boolean;
  isLoading: boolean;
  error: string | null;
  authModalOpen: boolean;
  authModalTab: AuthModalTab;
  authNotice: string | null;
  recoveryPrefill: PasswordRecoveryPrefill | null;
  clearAuthNotice: () => void;
  clearRecoveryPrefill: () => void;
  openAuthModal: (tab?: AuthModalTab, recoveryOptions?: PasswordRecoveryPrefill) => void;
  closeAuthModal: () => void;
  setAuthModalTab: (tab: AuthModalTab) => void;
  login: (usernameOrEmail: string, password: string, totpCode?: string) => Promise<AuthSession>;
  register: (username: string, email: string, password: string) => Promise<AuthSession>;
  logout: () => Promise<void>;
  refresh: () => Promise<AuthSession | null>;
  requestPasswordRecovery: (payload: RequestPasswordRecoveryPayload) => Promise<{ message: string }>;
  confirmPasswordRecovery: (payload: ConfirmPasswordRecoveryPayload) => Promise<{ reset: boolean }>;
  changePassword: (
    currentPassword: string,
    newPassword: string,
    totpCode?: string
  ) => Promise<{ message?: string }>;
  hasStaffPermission: (permission: Permission) => boolean;
}

const AuthContext = createContext<AuthContextValue | null>(null);

export function AuthProvider({ children }: { children: React.ReactNode }): React.ReactElement {
  const [session, setSession] = useState<AuthSession | null>(null);
  const [isLoading, setIsLoading] = useState<boolean>(true);
  const [error, setError] = useState<string | null>(null);
  const [authModalOpen, setAuthModalOpen] = useState<boolean>(false);
  const [authModalTab, setAuthModalTab] = useState<AuthModalTab>('login');
  const [authNotice, setAuthNotice] = useState<string | null>(null);
  const [recoveryPrefill, setRecoveryPrefill] = useState<PasswordRecoveryPrefill | null>(null);
  const sessionRef = useRef<AuthSession | null>(null);
  const wasAuthenticatedRef = useRef(false);

  useEffect(() => {
    sessionRef.current = session;
    const authenticated = Boolean(session);
    if (wasAuthenticatedRef.current && !authenticated) {
      clearQueryCache();
    }
    wasAuthenticatedRef.current = authenticated;
  }, [session]);

  useEffect(() => {
    setUnauthorizedHandler(() => {
      if (!sessionRef.current) return;
      sessionRef.current = null;
      clearStoredAuthToken();
      clearQueryCache();
      setSession(null);
      setAuthNotice('Your session expired. Please sign in again.');
      setAuthModalTab('login');
      setAuthModalOpen(true);
    });
    return () => setUnauthorizedHandler(null);
  }, []);

  const clearAuthNotice = useCallback(() => setAuthNotice(null), []);
  const clearRecoveryPrefill = useCallback(() => setRecoveryPrefill(null), []);

  const refresh = useCallback(async (): Promise<AuthSession | null> => {
    try {
      const payload = await apiClient.get<{
        authenticated?: boolean;
        session: AuthSession | null;
      }>('/auth/session');
      const me = payload?.session ?? null;
      if (me?.token) {
        setStoredAuthToken(me.token);
      } else if (!me) {
        clearStoredAuthToken();
      }
      setSession(me);
      setError(null);
      return me;
    } catch {
      clearStoredAuthToken();
      setSession(null);
      return null;
    } finally {
      setIsLoading(false);
    }
  }, []);

  useEffect(() => {
    void refresh();
  }, [refresh]);

  const login = useCallback(
    async (usernameOrEmail: string, password: string, totpCode?: string): Promise<AuthSession> => {
      setError(null);
      const trimmedTotp = totpCode?.trim();
      const result = await apiClient.post<AuthSession>('/auth/login', {
        username: usernameOrEmail.trim(),
        usernameOrEmail: usernameOrEmail.trim(),
        password,
        ...(trimmedTotp ? { totpCode: trimmedTotp } : {}),
      });
      if (result?.token) {
        setStoredAuthToken(result.token);
      }
      clearQueryCache();
      setSession(result);
      return result;
    },
    []
  );

  const register = useCallback(
    async (username: string, email: string, password: string): Promise<AuthSession> => {
      setError(null);
      const result = await apiClient.post<AuthSession>('/auth/register', {
        username: username.trim(),
        email: email.trim(),
        password,
      });
      if (result?.token) {
        setStoredAuthToken(result.token);
      }
      clearQueryCache();
      setSession(result);
      return result;
    },
    []
  );

  const logout = useCallback(async (): Promise<void> => {
    try {
      await apiClient.post('/auth/logout', {});
    } catch {
      // Clear local session even if server session already expired.
    } finally {
      clearStoredAuthToken();
      clearQueryCache();
      setSession(null);
    }
  }, []);

  const requestPasswordRecovery = useCallback(
    async (payload: RequestPasswordRecoveryPayload): Promise<{ message: string }> => {
      if (typeof payload === 'string') {
        const trimmed = payload.trim();
        const isEmail = trimmed.includes('@');
        return apiClient.post<{ message: string }>('/auth/password-recovery/request', {
          ...(isEmail ? { email: trimmed } : {}),
          identifier: trimmed,
        });
      }
      const trimmedEmail = payload.email?.trim() || undefined;
      const trimmedAccountId = payload.accountId?.trim() || undefined;
      const trimmedIdentifier = payload.identifier?.trim() || trimmedAccountId || trimmedEmail;
      return apiClient.post<{ message: string }>('/auth/password-recovery/request', {
        ...(trimmedEmail ? { email: trimmedEmail } : {}),
        ...(trimmedIdentifier ? { identifier: trimmedIdentifier } : {}),
      });
    },
    []
  );

  const confirmPasswordRecovery = useCallback(
    async (payload: ConfirmPasswordRecoveryPayload): Promise<{ reset: boolean }> => {
      const trimmedAccountId = payload.accountId.trim();
      const trimmedCode = payload.recoveryCode.trim();
      const result = await apiClient.post<{ reset: boolean }>('/auth/password-recovery/confirm', {
        ...(trimmedAccountId ? { accountId: trimmedAccountId } : {}),
        code: trimmedCode,
        newPassword: payload.newPassword,
      });
      sessionRef.current = null;
      clearStoredAuthToken();
      clearQueryCache();
      setSession(null);
      return result;
    },
    []
  );

  const changePassword = useCallback(
    async (
      currentPassword: string,
      newPassword: string,
      totpCode?: string
    ): Promise<{ message?: string }> => {
      const trimmedTotp = totpCode?.trim();
      return apiClient.post<{ message?: string }>('/account/password', {
        currentPassword,
        newPassword,
        ...(trimmedTotp ? { totpCode: trimmedTotp } : {}),
      });
    },
    []
  );

  const openAuthModal = useCallback(
    (tab: AuthModalTab = 'login', recoveryOptions?: PasswordRecoveryPrefill) => {
      setAuthModalTab(tab);
      if (tab === 'recovery' && recoveryOptions) {
        setRecoveryPrefill(recoveryOptions);
      } else {
        setRecoveryPrefill(null);
      }
      setAuthModalOpen(true);
    },
    []
  );

  const closeAuthModal = useCallback(() => {
    setAuthModalOpen(false);
  }, []);

  const hasStaffPermission = useCallback(
    (permission: Permission) => hasPermission(session?.staffRole, permission),
    [session?.staffRole]
  );

  const value = useMemo<AuthContextValue>(
    () => ({
      session,
      isAuthenticated: Boolean(session),
      isStaff: Boolean(session?.staffRole),
      isLoading,
      error,
      authModalOpen,
      authModalTab,
      authNotice,
      recoveryPrefill,
      clearAuthNotice,
      clearRecoveryPrefill,
      openAuthModal,
      closeAuthModal,
      setAuthModalTab,
      login,
      register,
      logout,
      refresh,
      requestPasswordRecovery,
      confirmPasswordRecovery,
      changePassword,
      hasStaffPermission,
    }),
    [
      session,
      isLoading,
      error,
      authModalOpen,
      authModalTab,
      authNotice,
      recoveryPrefill,
      clearAuthNotice,
      clearRecoveryPrefill,
      openAuthModal,
      closeAuthModal,
      login,
      register,
      logout,
      refresh,
      requestPasswordRecovery,
      confirmPasswordRecovery,
      changePassword,
      hasStaffPermission,
    ]
  );

  return <AuthContext.Provider value={value}>{children}</AuthContext.Provider>;
}

export function useAuth(): AuthContextValue {
  const ctx = useContext(AuthContext);
  if (!ctx) {
    throw new Error('useAuth must be used within an AuthProvider.');
  }
  return ctx;
}
