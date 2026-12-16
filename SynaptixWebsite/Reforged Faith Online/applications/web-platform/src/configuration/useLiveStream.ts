import { useEffect, useRef, useState } from 'react';

export type LiveStreamMode = 'connecting' | 'live' | 'rest';

const POLL_INTERVAL_MS = 15_000;
const BASE_RETRY_MS = 5_000;
const MAX_RETRY_MS = 60_000;

export function useLiveStream(options: {
  url: string;
  eventNames: readonly string[];
  onEvent: (eventName: string, event: MessageEvent<string>) => void;
  onPoll: () => void | Promise<void>;
}): LiveStreamMode {
  const [mode, setMode] = useState<LiveStreamMode>('connecting');
  const onEventRef = useRef(options.onEvent);
  const onPollRef = useRef(options.onPoll);
  onEventRef.current = options.onEvent;
  onPollRef.current = options.onPoll;
  const { url } = options;
  const eventNamesKey = options.eventNames.join('|');

  useEffect(() => {
    let disposed = false;
    let source: EventSource | null = null;
    let retryTimer: number | null = null;
    let pollTimer: number | null = null;
    let attempt = 0;

    const stopPolling = (): void => {
      if (pollTimer !== null) {
        window.clearInterval(pollTimer);
        pollTimer = null;
      }
    };

    const startPolling = (): void => {
      if (disposed || pollTimer !== null) return;
      pollTimer = window.setInterval(() => {
        if (!disposed && !document.hidden) {
          void Promise.resolve(onPollRef.current()).catch(() => undefined);
        }
      }, POLL_INTERVAL_MS);
    };

    if (typeof EventSource === 'undefined') {
      setMode('rest');
      startPolling();
      return () => {
        disposed = true;
        stopPolling();
      };
    }

    const open = (): void => {
      if (disposed) return;
      const stream = new EventSource(url);
      source = stream;

      stream.onopen = () => {
        if (disposed) {
          stream.close();
          return;
        }
        attempt = 0;
        stopPolling();
        setMode('live');
      };
      stream.onmessage = (event) => {
        if (disposed) return;
        setMode('live');
        onEventRef.current('message', event);
      };
      for (const name of eventNamesKey.split('|').filter(Boolean)) {
        stream.addEventListener(name, ((event: MessageEvent<string>) => {
          if (disposed) return;
          setMode('live');
          onEventRef.current(name, event);
        }) as EventListener);
      }
      stream.onerror = () => {
        stream.close();
        if (source === stream) source = null;
        if (disposed) return;
        setMode('rest');
        startPolling();
        if (retryTimer !== null) return;
        const delay = Math.min(MAX_RETRY_MS, BASE_RETRY_MS * 2 ** attempt);
        attempt += 1;
        retryTimer = window.setTimeout(() => {
          retryTimer = null;
          if (!disposed) {
            open();
          }
        }, delay);
      };
    };

    open();

    return () => {
      disposed = true;
      source?.close();
      source = null;
      if (retryTimer !== null) window.clearTimeout(retryTimer);
      stopPolling();
    };
  }, [url, eventNamesKey]);

  return mode;
}