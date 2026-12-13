export interface ConfirmOptions {
  title: string;
  message: string;
  confirmLabel?: string;
  danger?: boolean;
  /** When set, the operator must type this exact word to enable the confirm button. */
  typeToConfirm?: string;
}

interface PendingConfirm extends ConfirmOptions {
  resolve: (ok: boolean) => void;
  returnFocus: HTMLElement | null;
}

export const confirmState = $state<{ pending: PendingConfirm | null }>({ pending: null });

/** Asks the operator to confirm an action. Resolves `false` if dismissed. */
export function confirmAction(opts: ConfirmOptions): Promise<boolean> {
  const active = document.activeElement;
  const returnFocus = confirmState.pending?.returnFocus ?? (active instanceof HTMLElement ? active : null);
  confirmState.pending?.resolve(false);
  return new Promise((resolve) => {
    confirmState.pending = { ...opts, resolve, returnFocus };
  });
}

export function settleConfirm(ok: boolean) {
  const p = confirmState.pending;
  confirmState.pending = null;
  p?.resolve(ok);
}
