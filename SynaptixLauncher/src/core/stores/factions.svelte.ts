import { listen } from '../ipc/events';
import { invoke } from '../ipc/invoke';
import type { FactionCounts } from '../types/ipc';

class FactionsStore {
  counts = $state<FactionCounts>({ bellato: 0, cora: 0, accretia: 0 });

  #subscribed = false;

  async load(): Promise<void> {
    this.counts = await invoke<FactionCounts>('get_factions');
    if (this.#subscribed) return;
    this.#subscribed = true;
    await listen<FactionCounts>('status://factions', (c) => (this.counts = c));
  }

  get total(): number {
    return this.counts.bellato + this.counts.cora + this.counts.accretia;
  }
}

export const factions = new FactionsStore();
