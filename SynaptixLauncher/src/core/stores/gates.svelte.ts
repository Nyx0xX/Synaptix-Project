import { listen } from '../ipc/events';
import { invoke } from '../ipc/invoke';
import type { Gate } from '../types/ipc';

class GatesStore {
  list = $state<Gate[]>([]);
  selectedId = $state('');

  async load(): Promise<void> {
    this.list = await invoke<Gate[]>('list_gates');
    this.selectedId = this.list.find((g) => g.pingMs !== null)?.id ?? this.list[0]?.id ?? '';
    await listen<Gate[]>('status://gates', (list) => this.update(list));
  }

  /** Live ping refresh; the user's selection survives while that gate still exists. */
  private update(list: Gate[]): void {
    this.list = list;
    if (!list.some((g) => g.id === this.selectedId)) this.selectedId = list[0]?.id ?? '';
  }
}

export const gates = new GatesStore();
