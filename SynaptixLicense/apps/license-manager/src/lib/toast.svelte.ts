export type ToastTone = 'success' | 'info' | 'warn' | 'error';

export interface ToastItem {
  id: number;
  text: string;
  tone: ToastTone;
  durationMs: number;
}

const MAX_TOASTS = 5;
const DEFAULT_DURATIONS: Record<ToastTone, number> = {
  success: 3600,
  info: 4200,
  warn: 5600,
  error: 9000,
};

let nextId = 1;
const timers = new Map<number, ReturnType<typeof setTimeout>>();

export const toastState = $state<{ items: ToastItem[] }>({
  items: [],
});

function scheduleDismiss(id: number, durationMs: number) {
  clearTimer(id);
  if (durationMs <= 0) return;
  const handle = setTimeout(() => {
    dismiss(id);
  }, durationMs);
  timers.set(id, handle);
}

function clearTimer(id: number) {
  const existing = timers.get(id);
  if (existing) {
    clearTimeout(existing);
    timers.delete(id);
  }
}

function push(text: string, tone: ToastTone = 'info', durationMs?: number): number {
  const trimmed = text.trim();
  if (!trimmed) return -1;

  // Deduplicate identical consecutive message at the top of the stack
  const last = toastState.items[toastState.items.length - 1];
  const ms = durationMs ?? DEFAULT_DURATIONS[tone];
  if (last && last.text === trimmed && last.tone === tone) {
    scheduleDismiss(last.id, ms);
    return last.id;
  }

  const id = nextId++;
  const item: ToastItem = { id, text: trimmed, tone, durationMs: ms };

  if (toastState.items.length >= MAX_TOASTS) {
    const oldest = toastState.items[0];
    if (oldest) clearTimer(oldest.id);
    toastState.items = [...toastState.items.slice(1), item];
  } else {
    toastState.items = [...toastState.items, item];
  }

  scheduleDismiss(id, ms);
  return id;
}

function dismiss(id: number) {
  clearTimer(id);
  toastState.items = toastState.items.filter((t) => t.id !== id);
}

function pause(id: number) {
  clearTimer(id);
}

function resume(id: number) {
  const item = toastState.items.find((t) => t.id === id);
  if (item) {
    scheduleDismiss(id, Math.min(item.durationMs, 2600));
  }
}

function clear() {
  for (const id of timers.keys()) {
    clearTimer(id);
  }
  toastState.items = [];
}

export const toast = {
  success: (text: string, durationMs?: number) => push(text, 'success', durationMs),
  info: (text: string, durationMs?: number) => push(text, 'info', durationMs),
  warn: (text: string, durationMs?: number) => push(text, 'warn', durationMs),
  error: (text: string, durationMs?: number) => push(text, 'error', durationMs),
  push,
  dismiss,
  pause,
  resume,
  clear,
};
