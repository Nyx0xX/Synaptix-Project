import { listen } from '../ipc/events';
import { invoke } from '../ipc/invoke';
import type { PatchProgress } from '../types/ipc';

const IDLE: PatchProgress = { phase: 'idle', percent: 100, file: '', done: 0, total: 0, speedBps: 0, etaSec: 0 };

class PatcherStore {
  progress = $state<PatchProgress>(IDLE);

  async start(): Promise<void> {
    await listen<PatchProgress>('patch://progress', (p) => (this.progress = p));
    await listen('remote://updated', () => {
      if (this.progress.phase === 'offline' || this.progress.phase === 'failed') void invoke('start_patch');
    });
    await invoke('start_patch');
  }

  cancel(): void {
    void invoke('cancel_patch');
  }

  retry(): void {
    void invoke('start_patch');
  }

  repair(): void {
    void invoke('repair_client');
  }

  closeGameAndRetry(): void {
    void invoke('close_game_and_retry_patch');
  }

  /** True while files are changing or the update was refused: starting the game is unsafe. */
  get blocking(): boolean {
    const p = this.progress;
    return p.phase === 'checking' || p.phase === 'downloading' || p.blocking === true;
  }
}

export const patcher = new PatcherStore();
