import type { Component } from 'svelte';
import EtherClassic from './ether-classic/Shell.svelte';
import type { ShellSlots } from './types';

const DEFAULT_SHELL = 'ether-classic';

/** id (theme.json "shell") → compiled layout. A new layout is a folder plus one line here. */
export const shells: Record<string, Component<ShellSlots>> = {
  'ether-classic': EtherClassic,
};

export function resolveShell(id: string | undefined): Component<ShellSlots> {
  if (id && shells[id]) return shells[id];
  console.warn(`[Theme] unknown shell '${id}', using ${DEFAULT_SHELL}`);
  return shells[DEFAULT_SHELL];
}
