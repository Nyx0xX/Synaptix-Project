import { invoke } from '../ipc/invoke';
import type { IpcError, LicenseGateStatus } from '../types/ipc';

class LicenseStore {
  checking = $state(true);
  status = $state<LicenseGateStatus | null>(null);

  get allowed(): boolean {
    return !this.checking && (this.status?.allowed ?? false);
  }

  get blocked(): boolean {
    return !this.checking && !(this.status?.allowed ?? false);
  }

  get message(): string {
    return this.status?.message?.trim() ?? '';
  }

  async check(forceRefresh = false): Promise<void> {
    this.checking = true;
    try {
      this.status = await invoke<LicenseGateStatus>('check_license', { forceRefresh });
    } catch (e) {
      const err = e as IpcError | undefined;
      this.status = {
        allowed: false,
        outcome: 'ipc_error',
        customer_id: null,
        display_name: null,
        message: err?.message?.trim() || 'Unable to verify launcher license.',
        cached: false,
        expires_at: null,
        revision: null,
      };
    } finally {
      this.checking = false;
    }
  }
}

export const license = new LicenseStore();
