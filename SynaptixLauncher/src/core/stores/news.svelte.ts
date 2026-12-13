import { listen } from '../ipc/events';
import { invoke } from '../ipc/invoke';
import type { NewsItem } from '../types/ipc';

class NewsStore {
  items = $state<NewsItem[]>([]);

  #subscribed = false;

  async load(): Promise<void> {
    this.items = await invoke<NewsItem[]>('get_news');
    if (this.#subscribed) return;
    this.#subscribed = true;
    await listen('remote://updated', () => void this.load());
  }
}

export const news = new NewsStore();
