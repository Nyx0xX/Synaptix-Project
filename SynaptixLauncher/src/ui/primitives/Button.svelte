<script lang="ts">
  import type { Snippet } from 'svelte';

  interface Props {
    variant?: 'plain' | 'gold' | 'ghost';
    disabled?: boolean;
    type?: 'button' | 'submit';
    onclick?: (e: MouseEvent) => void;
    children: Snippet;
  }
  let { variant = 'plain', disabled = false, type = 'button', onclick, children }: Props = $props();
</script>

<span class="wrap {variant}">
  <button class="btn {variant}" {type} {disabled} {onclick}>
    <span class="label">{@render children()}</span>
  </button>
</span>

<style>
  .wrap { display: block; }
  .wrap.gold { filter: drop-shadow(var(--start-glow, 0 0 0 transparent)); }

  .btn {
    position: relative; display: block; width: 100%; overflow: hidden; isolation: isolate;
    padding: clamp(9px, 1.7vh, 12px) 22px; border: 0; cursor: pointer;
    font: 600 12px/1 var(--font-tech); letter-spacing: 0.18em; text-transform: uppercase;
    color: var(--frost-100); background: var(--ink-600);
    box-shadow: inset 0 0 0 1px var(--rule-strong);
    clip-path: polygon(var(--chamfer) 0, 100% 0, 100% calc(100% - var(--chamfer)), calc(100% - var(--chamfer)) 100%, 0 100%, 0 var(--chamfer));
    transition: background var(--dur-fast) var(--ease-out), box-shadow var(--dur-fast) var(--ease-out), color var(--dur-fast) var(--ease-out), transform var(--dur-fast) var(--ease-out);
  }
  .btn:hover:not(:disabled) { box-shadow: inset 0 0 0 1px var(--gold-dim); color: var(--gold-high); }
  .btn:active:not(:disabled) { transform: translateY(1px); }
  .btn:focus-visible { outline: 1px solid var(--gold); outline-offset: 2px; }
  .btn:disabled { cursor: not-allowed; color: var(--frost-600); background: var(--ink-700); box-shadow: inset 0 0 0 1px var(--rule); }

  .btn.ghost { background: transparent; box-shadow: inset 0 0 0 1px var(--rule); color: var(--frost-200); }

  .btn.gold {
    font-family: var(--font-display); font-weight: 700; font-size: 20px; letter-spacing: 0.34em;
    padding: clamp(13px, 2.6vh, 18px) 22px; color: var(--ink-900);
    background: linear-gradient(180deg, var(--gold-high), var(--gold) 62%, var(--gold-dim));
    box-shadow: inset 0 0 0 1px var(--gold-high);
  }
  .btn.gold:hover:not(:disabled) { color: var(--ink-900); box-shadow: inset 0 0 0 1px var(--frost-100); filter: brightness(1.08); }
  .btn.gold:disabled {
    background: var(--ink-700); color: var(--frost-600); box-shadow: inset 0 0 0 1px var(--rule); filter: none;
  }
  .wrap.gold:has(:disabled) { filter: none; }

  :global(:root[data-shimmer='1']) .btn.gold:not(:disabled)::after {
    content: ''; position: absolute; inset: 0; z-index: 1; pointer-events: none;
    background: linear-gradient(100deg, transparent 32%, color-mix(in srgb, var(--frost-100) 55%, transparent) 50%, transparent 68%);
    transform: translateX(-130%);
    animation: sheen 4.2s var(--ease-io) infinite;
  }
  @keyframes sheen { 0%, 55% { transform: translateX(-130%); } 100% { transform: translateX(130%); } }
  @media (prefers-reduced-motion: reduce) { .btn::after { display: none; } }
</style>
