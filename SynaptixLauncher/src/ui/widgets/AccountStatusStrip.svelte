<script lang="ts">
  import { session } from '../../core/stores/session.svelte';
  import { t } from '../../core/stores/theme.svelte';

  interface Props {
    onChangePassword: () => void;
    onResetPin: () => void;
    onSecurity: () => void;
  }
  let { onChangePassword, onResetPin, onSecurity }: Props = $props();

  const isPremium = $derived(session.billingType > 0);
  const formattedCash = $derived(session.cashBalance.toLocaleString());
</script>

{#if session.authMode === 'synaptixAuth'}
  <div class="strip">
    <div class="meta">
      <span class="cash">{t('login.cashLabel')}: <strong>{formattedCash}</strong></span>
      <span class="badge" class:premium={isPremium}>
        {isPremium ? t('login.tierPremium') : t('login.tierStandard')}
      </span>
      {#if session.isStaff}
        <span class="badge staff">{t('login.tierStaff')}</span>
      {/if}
    </div>
    <div class="btns">
      <button type="button" class="pw-btn" onclick={onSecurity}>{t('login.security')}</button>
      <button type="button" class="pw-btn" onclick={onChangePassword}>{t('login.changePassword')}</button>
      <button type="button" class="pw-btn" onclick={onResetPin}>{t('login.resetPin')}</button>
    </div>
  </div>
{/if}

<style>
  .strip {
    display: flex; align-items: center; justify-content: space-between; gap: 8px; flex-wrap: wrap;
    margin-top: 8px; padding: 6px 10px;
    background: color-mix(in srgb, var(--ink-900) 55%, transparent);
    border: 1px solid var(--rule); border-radius: var(--radius);
  }
  .btns { display: flex; align-items: center; gap: 5px; flex-wrap: wrap; }
  .meta { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .cash { font: 400 11.5px/1 var(--font-tech); color: var(--frost-200); }
  .cash strong { color: var(--gold-high); font-weight: 600; }
  .badge {
    padding: 2px 6px; border-radius: 2px;
    font: 600 9.5px/1.1 var(--font-tech); letter-spacing: 0.14em; text-transform: uppercase;
    color: var(--frost-400); border: 1px solid var(--rule);
  }
  .badge.premium { color: var(--gold-high); border-color: var(--gold-dim); }
  .badge.staff { color: var(--status-ok, #6ee7b7); border-color: color-mix(in srgb, var(--status-ok, #6ee7b7) 50%, transparent); }
  .pw-btn {
    padding: 3px 7px; background: none; border: 1px solid var(--rule); border-radius: 2px;
    cursor: pointer; font: 500 10px/1 var(--font-tech); letter-spacing: 0.1em;
    text-transform: uppercase; color: var(--frost-400);
    transition: color var(--dur-fast) var(--ease-out), border-color var(--dur-fast) var(--ease-out);
  }
  .pw-btn:hover { color: var(--gold-high); border-color: var(--gold-dim); }
</style>
