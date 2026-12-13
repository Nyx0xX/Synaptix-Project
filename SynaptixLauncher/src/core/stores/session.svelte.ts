import { invoke } from '../ipc/invoke';
import type { AuthMode, IpcError, LoginReply } from '../types/ipc';

type SessionState = 'signedOut' | 'signingIn' | 'signedIn';

class SessionStore {
  state = $state<SessionState>('signedOut');
  name = $state('');
  authMode = $state<AuthMode>('native');
  cashBalance = $state(0);
  billingType = $state(0);
  isStaff = $state(false);
  errorCode = $state<string | null>(null);

  /** The password is passed straight to the backend and never kept here (R-S2). */
  async signIn(account: string, password: string, remember: boolean, totpCode?: string): Promise<boolean> {
    this.state = 'signingIn';
    this.errorCode = null;
    try {
      const res = await invoke<LoginReply>('login', {
        account,
        password,
        remember,
        totpCode: totpCode?.trim() || null,
      });
      this.name = res.name;
      this.authMode = res.authMode;
      this.cashBalance = res.cashBalance;
      this.billingType = res.billingType;
      this.isStaff = res.isStaff;
      this.state = 'signedIn';
      return true;
    } catch (e) {
      this.errorCode = (e as IpcError).code ?? 'error.generic';
      this.state = 'signedOut';
      return false;
    }
  }

  signOut(): void {
    void invoke('logout');
    this.state = 'signedOut';
    this.name = '';
    this.authMode = 'native';
    this.cashBalance = 0;
    this.billingType = 0;
    this.isStaff = false;
  }
}

export const session = new SessionStore();
