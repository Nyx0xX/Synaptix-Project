export interface MidtransSnapResult {
  order_id?: string;
  transaction_id?: string;
  transaction_status?: string;
  payment_type?: string;
  status_code?: string;
  gross_amount?: string;
}

export interface MidtransSnapPayCallbacks {
  onSuccess?: (result: MidtransSnapResult) => void;
  onPending?: (result: MidtransSnapResult) => void;
  onError?: (result: MidtransSnapResult) => void;
  onClose?: () => void;
}

export interface MidtransSnapApi {
  pay: (snapToken: string, callbacks?: MidtransSnapPayCallbacks) => void;
}

declare global {
  interface Window {
    snap?: MidtransSnapApi;
  }
}

const SNAP_SCRIPT_ID = 'rfo-midtrans-snap-js';

let pendingLoad: { key: string; promise: Promise<MidtransSnapApi> } | null = null;

/**
 * Dynamically injects Midtrans Snap.js with `data-client-key` once per (snapJsUrl, clientKey).
 * Allows zero-rebuild key rotation by reading config from `/api/v1/payments/midtrans/config`.
 */
export function loadMidtransSnap(
  snapJsUrl: string,
  clientKey: string,
): Promise<MidtransSnapApi> {
  if (typeof window === 'undefined' || typeof document === 'undefined') {
    return Promise.reject(new Error('Payment checkout is only available in a browser.'));
  }

  const normalizedUrl = snapJsUrl.trim();
  const normalizedKey = clientKey.trim();
  if (!normalizedUrl || !normalizedKey) {
    return Promise.reject(new Error('Payment gateway configuration is incomplete.'));
  }

  const loadKey = `${normalizedUrl}::${normalizedKey}`;
  const existingScript = document.getElementById(SNAP_SCRIPT_ID) as HTMLScriptElement | null;
  if (
    existingScript &&
    existingScript.dataset.loadKey === loadKey &&
    window.snap &&
    typeof window.snap.pay === 'function'
  ) {
    return Promise.resolve(window.snap);
  }

  if (pendingLoad && pendingLoad.key === loadKey) {
    return pendingLoad.promise;
  }

  if (existingScript && existingScript.dataset.loadKey !== loadKey) {
    existingScript.remove();
  }

  const promise = new Promise<MidtransSnapApi>((resolve, reject) => {
    const script = document.createElement('script');
    script.id = SNAP_SCRIPT_ID;
    script.src = normalizedUrl;
    script.async = true;
    script.setAttribute('data-client-key', normalizedKey);
    script.dataset.loadKey = loadKey;

    script.onload = () => {
      if (window.snap && typeof window.snap.pay === 'function') {
        resolve(window.snap);
      } else {
        pendingLoad = null;
        reject(new Error('Payment popup library failed to initialize.'));
      }
    };

    script.onerror = () => {
      pendingLoad = null;
      script.remove();
      reject(new Error('Failed to load payment checkout script.'));
    };

    document.head.appendChild(script);
  });

  pendingLoad = { key: loadKey, promise };
  return promise;
}
