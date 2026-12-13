<script lang="ts">
  import type { WorldStatus } from '../../core/types/ipc';
  import { t } from '../../core/stores/theme.svelte';

  let { status }: { status: WorldStatus } = $props();
</script>

<span class="badge {status}"><i></i>{t(`servers.${status}`)}</span>

<style>
  .badge { display: inline-flex; align-items: center; gap: 6px; font: 500 10px/1 var(--font-tech); letter-spacing: 0.16em; text-transform: uppercase; }
  i { width: 6px; height: 6px; transform: rotate(45deg); background: currentColor; box-shadow: 0 0 8px currentColor; }
  .online { color: var(--status-ok); }
  .maintenance { color: var(--status-warn); }
  .offline { color: var(--status-err); }
</style>
