import type { Snippet } from 'svelte';

/** Named regions every shell must place. Shells decide position only; content comes from App. */
export const SLOT_NAMES = [
  'titlebar', 'hero', 'brand', 'news', 'patcher', 'account', 'servers', 'launch', 'links', 'overlay',
] as const;

export type SlotName = (typeof SLOT_NAMES)[number];
export type ShellSlots = Record<SlotName, Snippet>;
