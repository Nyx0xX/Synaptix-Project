import { invoke } from '../ipc/invoke';
import type { World } from '../types/ipc';

class ServersStore {
  worlds = $state<World[]>([]);
  selectedId = $state<number | null>(null);

  async load(): Promise<void> {
    this.worlds = await invoke<World[]>('list_worlds');
    const firstOpen = this.worlds.find((w) => w.status === 'online');
    this.selectedId = firstOpen?.id ?? null;
  }

  clear(): void {
    this.worlds = [];
    this.selectedId = null;
  }

  get selected(): World | undefined {
    return this.worlds.find((w) => w.id === this.selectedId);
  }
}

export const servers = new ServersStore();
