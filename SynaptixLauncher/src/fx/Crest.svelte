<script lang="ts">
  import { theme } from '../core/stores/theme.svelte';

  let { size = 84 }: { size?: number } = $props();
  const src = $derived(theme.asset('crest'));
  const isEther = $derived(!theme.current || theme.current.manifest.id === 'ether-of-heaven');
</script>

{#if isEther}
  <svg class="crest-sigil" viewBox="0 0 120 120" width={size} height={size} fill="none" aria-hidden="true">
    <defs>
      <radialGradient id="sigil-glow" cx="50%" cy="50%" r="50%">
        <stop offset="0%" stop-color="var(--gold-high)" stop-opacity="0.34" />
        <stop offset="55%" stop-color="var(--gold)" stop-opacity="0.12" />
        <stop offset="100%" stop-color="var(--gold)" stop-opacity="0" />
      </radialGradient>
    </defs>
    <circle class="glow" cx="60" cy="60" r="56" fill="url(#sigil-glow)" />
    <circle cx="60" cy="60" r="48" stroke="var(--gold)" stroke-opacity="0.18" stroke-width="1.8" />
    <circle class="outer-dashes" cx="60" cy="60" r="48" stroke="var(--gold)" stroke-opacity="0.48" stroke-width="2"
            stroke-dasharray="6.7 1.68 6.7 10.05" />
    <g stroke="var(--gold)" stroke-opacity="0.62" stroke-width="2" stroke-linecap="round">
      <line x1="60" y1="12" x2="60" y2="23" />
      <line x1="60" y1="97" x2="60" y2="108" />
      <line x1="12" y1="60" x2="23" y2="60" />
      <line x1="97" y1="60" x2="108" y2="60" />
    </g>
    <path class="star" d="M60 19 L72 48 L101 60 L72 72 L60 101 L48 72 L19 60 L48 48 Z"
          fill="var(--gold)" fill-opacity="0.18" stroke="var(--gold)" stroke-opacity="0.95" stroke-width="2.1" stroke-linejoin="round" />
    <circle cx="60" cy="60" r="16" stroke="var(--gold)" stroke-opacity="0.52" stroke-width="1.8" />
    <circle cx="60" cy="60" r="7.8" fill="var(--gold)" fill-opacity="0.92" />
    <circle cx="60" cy="60" r="3.2" fill="var(--gold-high)" fill-opacity="0.95" />
  </svg>
{:else if src}
  <img class="crest-img" {src} alt="" width={size} height={size} draggable="false" />
{/if}

<style>
  .crest-sigil, .crest-img {
    display: block;
    filter: drop-shadow(0 0 14px color-mix(in srgb, var(--gold) 38%, transparent));
  }
  .outer-dashes, .star, .glow { transform-box: view-box; transform-origin: 60px 60px; }
  :global(:root[data-shimmer='1']) .outer-dashes { animation: sigil-spin 44s linear infinite; }
  :global(:root[data-shimmer='1']) .star { animation: sigil-star 9s ease-in-out infinite; }
  :global(:root[data-shimmer='1']) .glow { animation: sigil-breathe 9s ease-in-out infinite; }
  :global(:root[data-shimmer='1']) .crest-img { animation: sigil-spin 44s linear infinite; }

  @keyframes sigil-spin { to { transform: rotate(360deg); } }
  @keyframes sigil-star {
    0%, 100% { transform: rotate(0deg) scale(1); opacity: 0.88; }
    50% { transform: rotate(180deg) scale(1.03); opacity: 1; }
  }
  @keyframes sigil-breathe {
    0%, 100% { transform: scale(0.96); opacity: 0.78; }
    50% { transform: scale(1.04); opacity: 1; }
  }
  @media (prefers-reduced-motion: reduce) {
    .outer-dashes, .star, .glow, .crest-img { animation: none !important; }
  }
</style>
