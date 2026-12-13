<script lang="ts">
  import type { Snippet } from 'svelte';

  interface Props { open: boolean; title: string; closeLabel: string; wide?: boolean; onclose: () => void; children: Snippet }
  let { open, title, closeLabel, wide = false, onclose, children }: Props = $props();
</script>

<svelte:window onkeydown={(e) => open && e.key === 'Escape' && onclose()} />

{#if open}
  <div class="backdrop" role="presentation" onclick={onclose}>
    <div class="plate" class:wide role="dialog" aria-modal="true" aria-label={title} tabindex="-1"
         onclick={(e) => e.stopPropagation()} onkeydown={() => {}}>
      <header>
        <h2>{title}</h2>
        <button class="x" type="button" aria-label={closeLabel} onclick={onclose}>×</button>
      </header>
      <div class="body">{@render children()}</div>
    </div>
  </div>
{/if}

<style>
  .backdrop {
    position: absolute; inset: 0; z-index: 20; display: grid; place-items: center;
    background: color-mix(in srgb, var(--ink-900) 66%, transparent); backdrop-filter: blur(var(--blur));
    animation: fade var(--dur-base) var(--ease-out);
  }
  .plate {
    width: min(460px, calc(100% - 48px)); max-height: calc(100% - 48px);
    display: flex; flex-direction: column; overflow: hidden;
    background: var(--glass-deep); border: 1px solid var(--rule-strong);
    clip-path: polygon(var(--chamfer) 0, 100% 0, 100% calc(100% - var(--chamfer)), calc(100% - var(--chamfer)) 100%, 0 100%, 0 var(--chamfer));
    animation: rise var(--dur-base) var(--ease-out);
  }
  .plate.wide { width: min(560px, calc(100% - 48px)); }
  header { flex-shrink: 0; display: flex; align-items: center; justify-content: space-between; padding: 16px 20px 12px; border-bottom: 1px solid var(--rule); }
  h2 { margin: 0; font: 600 14px/1 var(--font-display); letter-spacing: 0.26em; text-transform: uppercase; color: var(--gold-high); }
  .x { background: none; border: 0; cursor: pointer; font-size: 22px; line-height: 1; color: var(--frost-400); }
  .x:hover { color: var(--gold-high); }
  .body { flex: 1; min-height: 0; overflow-y: auto; scrollbar-gutter: stable; padding: 18px 20px 22px; }
  @keyframes fade { from { opacity: 0; } }
  @keyframes rise { from { opacity: 0; transform: translateY(10px); } }
</style>
