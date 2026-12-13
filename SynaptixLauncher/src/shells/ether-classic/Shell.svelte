<script lang="ts">
  import type { ShellSlots } from '../types';
  import './slots.css';

  let { titlebar, hero, brand, news, patcher, account, servers, launch, links, overlay }: ShellSlots = $props();
</script>

<div class="ec-root">
  <div class="ec-hero">{@render hero()}</div>
  <header class="ec-titlebar">{@render titlebar()}</header>
  <main class="ec-stage">
    <section class="ec-left">
      <div class="ec-brand">{@render brand()}</div>
      <div class="ec-news">{@render news()}</div>
      <div class="ec-patcher">{@render patcher()}</div>
    </section>
    <aside class="ec-right">
      <div class="ec-plate">
        <div class="ec-account">{@render account()}</div>
        <div class="ec-servers">{@render servers()}</div>
        <div class="ec-launch">{@render launch()}</div>
      </div>
      <div class="ec-links">{@render links()}</div>
    </aside>
  </main>
  {@render overlay()}
</div>
