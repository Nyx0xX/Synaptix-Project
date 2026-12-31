<script lang="ts">
  import { onMount } from 'svelte';
  import { resolveShell } from './shells/registry';
  import BrandMark from './ui/widgets/BrandMark.svelte';
  import ChipWarBanner from './ui/widgets/ChipWarBanner.svelte';
  import FactionOnline from './ui/widgets/FactionOnline.svelte';
  import GateSelector from './ui/widgets/GateSelector.svelte';
  import BgmPlayer from './fx/BgmPlayer.svelte';
  import HeroBackdrop from './ui/widgets/HeroBackdrop.svelte';
  import LinksBar from './ui/widgets/LinksBar.svelte';
  import LoginForm from './ui/widgets/LoginForm.svelte';
  import NewsFeed from './ui/widgets/NewsFeed.svelte';
  import PatcherProgress from './ui/widgets/PatcherProgress.svelte';
  import SelfUpdateOverlay from './ui/widgets/SelfUpdateOverlay.svelte';
  import ServerList from './ui/widgets/ServerList.svelte';
  import SettingsPanel from './ui/widgets/SettingsPanel.svelte';
  import StartButton from './ui/widgets/StartButton.svelte';
  import Titlebar from './ui/widgets/Titlebar.svelte';
  import { factions } from './core/stores/factions.svelte';
  import { gates } from './core/stores/gates.svelte';
  import { license } from './core/stores/license.svelte';
  import { links as linkStore } from './core/stores/links.svelte';
  import { news as newsStore } from './core/stores/news.svelte';
  import { patcher as patchStore } from './core/stores/patcher.svelte';
  import { theme } from './core/stores/theme.svelte';

  let failed = $state(false);
  const Shell = $derived(resolveShell(theme.current?.manifest.shell));

  onMount(async () => {
    try {
      await theme.init(); // before first paint: tokens, fonts, strings
    } catch (e) {
      console.error('[Theme] init failed', e);
      failed = true;
      return;
    }
    void Promise.all([license.check(), gates.load(), factions.load(), newsStore.load(), linkStore.load()]);
    void patchStore.start();
  });
</script>

{#if failed}
  <p style="color:#fff;font:14px system-ui;padding:24px">The launcher could not load its theme.</p>
{:else if theme.current}
  <Shell>
    {#snippet titlebar()}<Titlebar />{/snippet}
    {#snippet hero()}<HeroBackdrop /><BgmPlayer />{/snippet}
    {#snippet brand()}<BrandMark />{/snippet}
    {#snippet news()}<NewsFeed />{/snippet}
    {#snippet patcher()}<PatcherProgress />{/snippet}
    {#snippet account()}<LoginForm />{/snippet}
    {#snippet servers()}<ChipWarBanner /><ServerList /><GateSelector /><FactionOnline />{/snippet}
    {#snippet launch()}<StartButton />{/snippet}
    {#snippet links()}<LinksBar />{/snippet}
    {#snippet overlay()}<SettingsPanel /><SelfUpdateOverlay />{/snippet}
  </Shell>
{/if}
