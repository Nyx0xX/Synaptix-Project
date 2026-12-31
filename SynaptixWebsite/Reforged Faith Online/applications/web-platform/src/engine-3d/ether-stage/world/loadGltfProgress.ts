import type { GLTF, GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';

export interface GltfProgressEntry {
  url: string;
  /** Approximate byte weight used when Content-Length is unavailable (e.g. gzipped / chunked). */
  estimatedBytes: number;
}

/**
 * Loads multiple GLTF/GLB assets in parallel while reporting weighted byte-level
 * download progress (0..1) via `onProgress`. Throttled internally to avoid flooding
 * React state on fast local connections.
 */
export function loadGltfBatchWithProgress<
  const T extends readonly GltfProgressEntry[],
>(
  loader: GLTFLoader,
  entries: T,
  onProgress?: (fraction: number) => void,
): Promise<{ [K in keyof T]: GLTF }> {
  if (entries.length === 0) {
    onProgress?.(1);
    return Promise.resolve([] as unknown as { [K in keyof T]: GLTF });
  }

  const totalEstimated = entries.reduce((sum, item) => sum + Math.max(1, item.estimatedBytes), 0);
  const itemFractions = new Float64Array(entries.length);
  let lastReportTs = 0;
  let lastReported = -1;

  const emit = (force = false): void => {
    if (!onProgress) return;
    let weighted = 0;
    for (let i = 0; i < entries.length; i++) {
      weighted += itemFractions[i]! * Math.max(1, entries[i]!.estimatedBytes);
    }
    const fraction = Math.max(0, Math.min(1, weighted / totalEstimated));
    const now = typeof performance !== 'undefined' ? performance.now() : Date.now();
    if (
      !force &&
      fraction < 1 &&
      (now - lastReportTs < 40 || Math.abs(fraction - lastReported) < 0.008)
    ) {
      return;
    }
    if (fraction <= lastReported && !force) return;
    lastReportTs = now;
    lastReported = fraction;
    onProgress(fraction);
  };

  return Promise.all(
    entries.map(
      (entry, index) =>
        new Promise<GLTF>((resolve, reject) => {
          loader.load(
            entry.url,
            (gltf) => {
              itemFractions[index] = 1;
              emit(true);
              resolve(gltf);
            },
            (event) => {
              const total = event.lengthComputable && event.total > 0
                ? event.total
                : Math.max(entry.estimatedBytes, event.loaded);
              if (total > 0) {
                const next = Math.min(0.99, event.loaded / total);
                if (next > itemFractions[index]!) {
                  itemFractions[index] = next;
                  emit(false);
                }
              }
            },
            (err) => {
              reject(err);
            },
          );
        }),
    ),
  ) as Promise<{ [K in keyof T]: GLTF }>;
}
