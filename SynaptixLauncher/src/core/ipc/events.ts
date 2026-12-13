import { inTauri } from './invoke';

export type Unlisten = () => void;

/** Subscribe to a backend event (`patch://progress`, …). Resolves to an unsubscribe function. */
export async function listen<T>(event: string, handler: (payload: T) => void): Promise<Unlisten> {
  if (inTauri) {
    const { listen: tauriListen } = await import('@tauri-apps/api/event');
    return tauriListen<T>(event, (e) => handler(e.payload));
  }
  const { mockListen } = await import('./mock');
  return mockListen<T>(event, handler);
}
