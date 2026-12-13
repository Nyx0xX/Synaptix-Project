import { listen } from '../ipc/events';
import { invoke } from '../ipc/invoke';

export interface LinkSet {
  website: string;
  discord: string;
  support: string;
  register: string;
  forgot: string;
}

const EMPTY: LinkSet = { website: '', discord: '', support: '', register: '', forgot: '' };

class LinksStore {
  urls = $state<LinkSet>(EMPTY);

  #subscribed = false;

  async load(): Promise<void> {
    this.urls = await invoke<LinkSet>('get_links');
    if (this.#subscribed) return;
    this.#subscribed = true;
    await listen('remote://updated', () => void this.load());
  }

  /** Only http(s) ever reaches the shell open call (R-A9). */
  open(url: string): void {
    if (/^https?:\/\//i.test(url)) void invoke('open_url', { url });
  }
}

export const links = new LinksStore();
