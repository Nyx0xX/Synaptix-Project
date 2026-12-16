export interface ConfirmOptions {
  title: string;
  message: string;
  confirmLabel?: string;
  danger?: boolean;
  typeToConfirm?: string;
}

interface PendingConfirm extends ConfirmOptions {
  resolve: (value: boolean) => void;
  returnFocus: HTMLElement | null;
}

export const confirmState = $state<{ pending: PendingConfirm | null }>({
  pending: null,
});

export function confirmAction(options: ConfirmOptions): Promise<boolean> {
  return new Promise<boolean>((resolve) => {
    const active = document.activeElement;
    confirmState.pending = {
      ...options,
      resolve,
      returnFocus: active instanceof HTMLElement ? active : null,
    };
  });
}

export function settleConfirm(ok: boolean) {
  const current = confirmState.pending;
  confirmState.pending = null;
  current?.resolve(ok);
}
