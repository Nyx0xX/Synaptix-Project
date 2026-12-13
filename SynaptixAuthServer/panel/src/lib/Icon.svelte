<script lang="ts">
  const paths = {
    overview: 'M3 3h7v7H3zM14 3h7v7h-7zM3 14h7v7H3zM14 14h7v7h-7z',
    worlds: 'M3 12h18M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18Zm0 0c-5 5-5 13 0 18 5-5 5-13 0-18Z',
    sessions: 'M2 13h4l3-7 4 12 3-6h6',
    accounts: 'M16 21H2v-2a4 4 0 0 1 4-4h6a4 4 0 0 1 4 4zM13 7a4 4 0 1 1-8 0 4 4 0 0 1 8 0ZM17 4a4 4 0 0 1 0 7m5 10v-2a4 4 0 0 0-4-4',
    firewall: 'M12 22s8-4 8-11V5l-8-3-8 3v6c0 7 8 11 8 11Zm-3-10 2 2 4-4',
    launcher: 'm12 2 9 10-9 10-9-10zM12 7v10m-4-5h8',
    history: 'M3 12a9 9 0 1 1 2 6M3 5v7h7m2-4v5l3 2',
    logs: 'm5 7 5 5-5 5m7 0h7M3 3h18v18H3z',
    minimize: 'M6 12h12',
    maximize: 'M6 6h12v12H6z',
    close: 'm6 6 12 12M18 6 6 18',
    compass: 'M12 2v20M2 12h20m-10-7 4 7-4 7-4-7z',
  };
  let { name }: { name: keyof typeof paths } = $props();
</script>

<svg viewBox="0 0 24 24" width="17" height="17" fill="none" stroke="currentColor" stroke-width="1.5"
  stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
  <path d={paths[name]} />
</svg>
