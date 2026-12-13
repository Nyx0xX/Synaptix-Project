<script lang="ts">
  import { invoke } from '../../core/ipc/invoke';
  import type { IpcError } from '../../core/types/ipc';
  import { t } from '../../core/stores/theme.svelte';
  import Button from '../primitives/Button.svelte';
  import Input from '../primitives/Input.svelte';
  import Modal from '../primitives/Modal.svelte';

  interface Props { open: boolean; initialAccount?: string; onclose: () => void }
  let { open, initialAccount = '', onclose }: Props = $props();

  let tab = $state<'forgot' | 'verify'>('forgot');
  let forgotStep = $state<'request' | 'confirm'>('request');
  let identifier = $state('');
  let birthDate = $state('');
  let account = $state('');
  let code = $state('');
  let newPassword = $state('');
  let busy = $state(false);
  let errorCode = $state<string | null>(null);
  let successKey = $state<string | null>(null);

  $effect(() => {
    if (open) {
      tab = 'forgot';
      forgotStep = 'request';
      identifier = initialAccount;
      birthDate = '';
      account = initialAccount;
      code = '';
      newPassword = '';
      errorCode = null;
      successKey = null;
    }
  });

  function switchTab(next: 'forgot' | 'verify') {
    tab = next;
    errorCode = null;
    successKey = null;
  }

  const canSubmit = $derived(
    tab === 'verify'
      ? !!account.trim() && !!code.trim()
      : forgotStep === 'request'
        ? !!identifier.trim()
        : !!account.trim() && !!code.trim() && newPassword.length >= 8 && newPassword.length <= 64,
  );

  async function submit(e: SubmitEvent) {
    e.preventDefault();
    if (busy || !canSubmit) return;
    errorCode = null;
    successKey = null;
    busy = true;
    try {
      if (tab === 'verify') {
        await invoke('verify_synaptix_email', { account: account.trim(), code: code.trim() });
        code = '';
        successKey = 'recoveryModal.verifySuccess';
      } else if (forgotStep === 'request') {
        await invoke('forgot_synaptix_password', { identifier: identifier.trim(), birthDate: birthDate.trim() || null });
        if (!account.trim() && !identifier.includes('@')) account = identifier.trim();
        forgotStep = 'confirm';
        successKey = 'recoveryModal.requestSuccess';
      } else {
        await invoke('reset_synaptix_password', { account: account.trim(), code: code.trim(), newPassword });
        code = '';
        newPassword = '';
        successKey = 'recoveryModal.resetSuccess';
      }
    } catch (err) {
      errorCode = (err as IpcError).code ?? 'error.generic';
    } finally {
      busy = false;
    }
  }
</script>

<Modal {open} title={t('recoveryModal.title')} closeLabel={t('recoveryModal.close')} {onclose}>
  <div class="tabs" role="tablist">
    <button type="button" role="tab" aria-selected={tab === 'forgot'} class:active={tab === 'forgot'} onclick={() => switchTab('forgot')}>
      {t('recoveryModal.tabForgot')}
    </button>
    <button type="button" role="tab" aria-selected={tab === 'verify'} class:active={tab === 'verify'} onclick={() => switchTab('verify')}>
      {t('recoveryModal.tabVerify')}
    </button>
  </div>

  <form onsubmit={submit}>
    {#if tab === 'forgot' && forgotStep === 'request'}
      <Input label={t('recoveryModal.identifier')} bind:value={identifier} maxlength={120} disabled={busy} />
      <Input label={t('recoveryModal.birthDate')} bind:value={birthDate} maxlength={10} disabled={busy} />
    {:else if tab === 'forgot'}
      <Input label={t('recoveryModal.account')} bind:value={account} maxlength={12} disabled={busy} />
      <Input label={t('recoveryModal.code')} bind:value={code} maxlength={16} disabled={busy} />
      <Input label={t('recoveryModal.newPassword')} bind:value={newPassword} type="password" maxlength={64} disabled={busy} />
    {:else}
      <Input label={t('recoveryModal.account')} bind:value={account} maxlength={12} disabled={busy} />
      <Input label={t('recoveryModal.code')} bind:value={code} maxlength={16} disabled={busy} />
    {/if}

    {#if errorCode}<p class="error" role="alert">{t(errorCode)}</p>{/if}
    {#if successKey}<p class="ok" role="status">{t(successKey)}</p>{/if}

    <div class="actions">
      <Button type="submit" disabled={busy || !canSubmit}>
        {#if busy}
          {t('recoveryModal.busy')}
        {:else if tab === 'verify'}
          {t('recoveryModal.verifySubmit')}
        {:else if forgotStep === 'request'}
          {t('recoveryModal.requestSubmit')}
        {:else}
          {t('recoveryModal.resetSubmit')}
        {/if}
      </Button>
      {#if tab === 'forgot'}
        <button type="button" class="link" onclick={() => { forgotStep = forgotStep === 'request' ? 'confirm' : 'request'; errorCode = null; successKey = null; }}>
          {forgotStep === 'request' ? t('recoveryModal.haveCode') : t('recoveryModal.needCode')}
        </button>
      {/if}
    </div>
  </form>
</Modal>

<style>
  .tabs { display: flex; gap: 6px; margin-bottom: 14px; border-bottom: 1px solid var(--rule); padding-bottom: 8px; }
  .tabs button {
    flex: 1; padding: 7px 10px; background: none; border: 1px solid transparent; border-radius: var(--radius);
    cursor: pointer; font: 500 11px/1 var(--font-tech); letter-spacing: 0.14em; text-transform: uppercase; color: var(--frost-400);
  }
  .tabs button.active { color: var(--gold-high); border-color: var(--rule-strong); background: color-mix(in srgb, var(--ink-800) 70%, transparent); }
  form { display: grid; gap: 10px; }
  .error { margin: 0; font: 400 12px/1.3 var(--font-tech); color: var(--status-err); }
  .ok { margin: 0; font: 400 12px/1.3 var(--font-tech); color: var(--status-ok, #6ee7b7); }
  .actions { display: grid; gap: 8px; margin-top: 6px; }
  .link { padding: 0; background: none; border: 0; cursor: pointer; text-align: center; font: 400 11.5px/1 var(--font-tech); color: var(--frost-400); }
  .link:hover { color: var(--gold-high); }
</style>
