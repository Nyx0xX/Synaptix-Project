import { useCallback, useRef } from 'react';
import { createIdempotencyKey } from './apiClient.js';

export function useIdempotencyIntent(): {
  keyFor: (signature: string) => string;
  release: () => void;
} {
  const intentRef = useRef<{ signature: string; key: string } | null>(null);

  const keyFor = useCallback((signature: string): string => {
    if (!intentRef.current || intentRef.current.signature !== signature) {
      intentRef.current = { signature, key: createIdempotencyKey() };
    }
    return intentRef.current.key;
  }, []);

  const release = useCallback((): void => {
    intentRef.current = null;
  }, []);

  return { keyFor, release };
}