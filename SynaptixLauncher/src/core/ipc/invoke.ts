// The only module that decides between the real Rust backend and the Phase 0 mock.
export const inTauri = typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;

export async function invoke<T>(cmd: string, args?: Record<string, unknown>): Promise<T> {
  if (inTauri) {
    const { invoke: tauriInvoke } = await import('@tauri-apps/api/core');
    return tauriInvoke<T>(cmd, args);
  }
  const { mockInvoke } = await import('./mock');
  return mockInvoke<T>(cmd, args);
}

/** Pack files are served at this base: by the `theme` protocol in Tauri, by Vite in the browser. */
export function themeBaseUrl(id: string): string {
  if (!inTauri) return `/themes/${id}/`;
  return navigator.userAgent.includes('Windows')
    ? `http://theme.localhost/${id}/`
    : `theme://localhost/${id}/`;
}
