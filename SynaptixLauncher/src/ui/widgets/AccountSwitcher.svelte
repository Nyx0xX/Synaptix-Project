<script lang="ts">
  import { t } from '../../core/stores/theme.svelte';

  interface Props {
    accounts: string[];
    selected: string;
    disabled?: boolean;
    onSelect: (account: string) => void;
    onRemove: (account: string) => void;
  }
  let { accounts, selected, disabled = false, onSelect, onRemove }: Props = $props();
</script>

{#if accounts.length > 0}
  <div class="vault">
    <span class="lbl">{t('login.savedAccounts')}</span>
    <div class="chips">
      {#each accounts as acc (acc)}
        <div class="chip" class:on={selected.toLowerCase() === acc.toLowerCase()}>
          <button type="button" class="pick" {disabled} onclick={() => onSelect(acc)}>{acc}</button>
          <button type="button" class="del" {disabled} aria-label={t('login.forgetAccount')} onclick={() => onRemove(acc)}>×</button>
        </div>
      {/each}
    </div>
  </div>
{/if}

<style>
  .vault { display: grid; gap: 5px; }
  .lbl { font: 500 9.5px/1 var(--font-tech); letter-spacing: 0.18em; text-transform: uppercase; color: var(--frost-400); }
  .chips { display: flex; flex-wrap: wrap; gap: 5px; }
  .chip {
    display: inline-flex; align-items: center; border: 1px solid var(--rule); border-radius: 2px;
    background: color-mix(in srgb, var(--ink-900) 60%, transparent);
    transition: border-color var(--dur-fast) var(--ease-out);
  }
  .chip.on { border-color: var(--gold-dim); background: color-mix(in srgb, var(--ink-600) 80%, transparent); }
  .pick, .del {
    background: none; border: 0; cursor: pointer; color: var(--frost-200);
    font: 500 10.5px/1 var(--font-tech); padding: 4px 7px;
  }
  .pick:hover:not(:disabled) { color: var(--gold-high); }
  .del { padding: 4px 6px 4px 2px; color: var(--frost-400); font-size: 12px; }
  .del:hover:not(:disabled) { color: var(--status-err); }
  button:disabled { opacity: 0.5; cursor: not-allowed; }
</style>
