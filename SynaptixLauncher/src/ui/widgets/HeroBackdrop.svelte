<script lang="ts">
  import ParticleCanvas from '../../fx/ParticleCanvas.svelte';
  import { theme } from '../../core/stores/theme.svelte';

  const image = $derived(theme.asset('panorama'));
</script>

<div class="backdrop">
  {#if image}<div class="art" style:background-image="url({image})"></div>{/if}
  <div class="veil"></div>
  <ParticleCanvas />
</div>

<style>
  .backdrop { position: absolute; inset: 0; overflow: hidden; background: var(--ink-900); }
  .art {
    position: absolute; inset: -2%; background-size: cover; background-position: center 35%;
    animation: drift 40s var(--ease-io) infinite alternate;
  }
  .veil {
    position: absolute; inset: 0;
    background: var(--hero-veil, linear-gradient(180deg, color-mix(in srgb, var(--ink-900) 45%, transparent), var(--ink-900)));
  }
  @keyframes drift { to { transform: scale(1.05) translateX(-1.2%); } }
  @media (prefers-reduced-motion: reduce) { .art { animation: none; } }
</style>
