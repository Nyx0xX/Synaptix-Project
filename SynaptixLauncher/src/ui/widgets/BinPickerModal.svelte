<script lang="ts">
  import { t } from '../../core/stores/theme.svelte';
  import type { ClientBin } from '../../core/types/ipc';
  import Button from '../primitives/Button.svelte';
  import Modal from '../primitives/Modal.svelte';
  import Toggle from '../primitives/Toggle.svelte';

  interface Props {
    open: boolean;
    bins: ClientBin[];
    onPick: (binName: string, remember: boolean) => void;
    onclose: () => void;
  }
  let { open, bins, onPick, onclose }: Props = $props();

  let selected = $state('');
  let remember = $state(false);

  $effect(() => {
    if (open && bins.length > 0 && !bins.some((b) => b.name === selected)) {
      selected = bins[0].name;
      remember = false;
    }
  });
</script>

<Modal {open} title={t('binPicker.title')} closeLabel={t('settings.close')} {onclose}>
  <p class="sub">{t('binPicker.subtitle')}</p>
  <ul role="radiogroup" aria-label={t('binPicker.title')}>
    {#each bins as b (b.name)}
      <li>
        <button type="button" role="radio" aria-checked={selected === b.name} class:on={selected === b.name} onclick={() => (selected = b.name)}>
          <span class="name">{b.name}</span>
          <span class="arch">{b.arch}</span>
        </button>
      </li>
    {/each}
  </ul>
  <div class="rem"><Toggle label={t('binPicker.remember')} bind:checked={remember} /></div>
  <Button variant="gold" disabled={!selected} onclick={() => onPick(selected, remember)}>{t('binPicker.confirm')}</Button>
</Modal>

<style>
  .sub { margin: 0 0 12px; font: 400 12.5px/1.4 var(--font-tech); color: var(--frost-200); }
  ul { list-style: none; margin: 0 0 12px; padding: 0; display: grid; gap: 6px; }
  ul button {
    display: flex; width: 100%; align-items: center; justify-content: space-between; gap: 10px; padding: 11px 13px;
    background: color-mix(in srgb, var(--ink-900) 55%, transparent); color: var(--frost-200);
    border: 0; border-left: 2px solid transparent; border-radius: var(--radius); cursor: pointer;
  }
  ul button:hover { background: color-mix(in srgb, var(--ink-600) 75%, transparent); }
  ul button.on { border-left-color: var(--gold); background: color-mix(in srgb, var(--ink-600) 90%, transparent); color: var(--gold-high); }
  .name { font: 600 13px/1.2 var(--font-display); letter-spacing: 0.05em; }
  .arch { font: 600 10px/1 var(--font-tech); text-transform: uppercase; letter-spacing: 0.14em; color: var(--frost-400); }
  .rem { margin-bottom: 14px; }
</style>
