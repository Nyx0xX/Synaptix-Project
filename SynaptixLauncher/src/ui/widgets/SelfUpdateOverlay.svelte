<script lang="ts">
  import { onMount } from 'svelte';
  import { listen } from '../../core/ipc/events';
  import { t } from '../../core/stores/theme.svelte';

  interface SelfUpdatePayload {
    phase: 'downloading' | 'installing' | 'restarting' | 'failed';
    version: string;
    message?: string;
  }

  let state = $state<SelfUpdatePayload | null>(null);

  const label = $derived(
    state?.phase === 'downloading'
      ? t('updater.downloading', { version: state.version })
      : state?.phase === 'installing'
        ? t('updater.installing', { version: state.version })
        : state?.phase === 'restarting'
          ? t('updater.restarting', { version: state.version })
          : state?.phase === 'failed'
            ? t('updater.failed', { version: state.version })
            : '',
  );

  onMount(() => {
    let active = true;
    let unlisten: (() => void) | undefined;
    void listen<SelfUpdatePayload>('launcher://updating', (payload) => {
      if (active) state = payload;
    }).then((fn) => {
      if (active) unlisten = fn;
      else fn();
    });
    return () => {
      active = false;
      unlisten?.();
    };
  });
</script>

{#if state}
  <div class="backdrop" role="presentation">
    <div class="plate" role="dialog" aria-modal="true" aria-label={t('updater.title')}>
      <header>
        <h2>{t('updater.title')}</h2>
        <span class="ver">v{state.version}</span>
      </header>
      <div class="body">
        {#if state.phase !== 'failed'}
          <div class="spinner" aria-hidden="true"></div>
        {/if}
        <p class:err={state.phase === 'failed'}>{label}</p>
        {#if state.phase === 'failed'}
          {#if state.message}<p class="detail">{state.message}</p>{/if}
          <button class="dismiss" type="button" onclick={() => (state = null)}>{t('settings.close')}</button>
        {/if}
      </div>
    </div>
  </div>
{/if}

<style>
  .backdrop {
    position: absolute; inset: 0; z-index: 40; display: grid; place-items: center;
    background: color-mix(in srgb, var(--ink-900) 78%, transparent);
    backdrop-filter: blur(var(--blur));
    animation: fade var(--dur-base) var(--ease-out);
  }
  .plate {
    width: min(400px, calc(100% - 48px));
    background: var(--glass-deep); border: 1px solid var(--rule-strong);
    clip-path: polygon(var(--chamfer) 0, 100% 0, 100% calc(100% - var(--chamfer)), calc(100% - var(--chamfer)) 100%, 0 100%, 0 var(--chamfer));
  }
  header {
    display: flex; align-items: center; justify-content: space-between;
    padding: 14px 20px; border-bottom: 1px solid var(--rule);
  }
  h2 { margin: 0; font: 600 13px/1 var(--font-display); letter-spacing: 0.22em; text-transform: uppercase; color: var(--gold-high); }
  .ver { font: 500 12px/1 var(--font-tech); color: var(--frost-400); }
  .body { display: flex; flex-direction: column; align-items: center; gap: 14px; padding: 24px 20px; text-align: center; }
  .spinner {
    width: 28px; height: 28px; border-radius: 50%;
    border: 2px solid var(--rule-strong); border-top-color: var(--gold);
    animation: spin 0.9s linear infinite;
  }
  p { margin: 0; font: 400 13px/1.45 var(--font-tech); color: var(--frost-200); }
  p.err { color: var(--status-err); }
  p.detail { font-size: 12px; color: var(--frost-400); word-break: break-word; }
  .dismiss {
    padding: 7px 18px; border: 1px solid var(--rule-strong); border-radius: var(--radius);
    background: transparent; color: var(--frost-100); cursor: pointer;
    font: 600 12px/1 var(--font-tech); letter-spacing: 0.08em; text-transform: uppercase;
  }
  .dismiss:hover { border-color: var(--gold); color: var(--gold-high); }
  @keyframes fade { from { opacity: 0; } }
  @keyframes spin { to { transform: rotate(360deg); } }
</style>
