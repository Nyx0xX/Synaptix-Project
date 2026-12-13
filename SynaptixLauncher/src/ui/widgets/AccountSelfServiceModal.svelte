<script lang="ts">
  import { invoke } from '../../core/ipc/invoke';
  import type { IpcError } from '../../core/types/ipc';
  import { t } from '../../core/stores/theme.svelte';
  import Button from '../primitives/Button.svelte';
  import Input from '../primitives/Input.svelte';
  import Modal from '../primitives/Modal.svelte';

  interface Props {
    open: boolean;
    mode: 'register' | 'password' | 'resetPin';
    initialAccount?: string;
    onclose: () => void;
  }
  let { open, mode, initialAccount = '', onclose }: Props = $props();

  let account = $state('');
  let email = $state('');
  let birthDate = $state('');
  let password = $state('');
  let oldPassword = $state('');
  let newPassword = $state('');
  let totpCode = $state('');
  let busy = $state(false);
  let errorCode = $state<string | null>(null);
  let successKey = $state<string | null>(null);

  $effect(() => {
    if (open) {
      account = initialAccount;
      email = '';
      birthDate = '';
      password = '';
      oldPassword = '';
      newPassword = '';
      totpCode = '';
      errorCode = null;
      successKey = null;
    }
  });

  const validId = (s: string) => /^[a-zA-Z0-9]{3,12}$/.test(s);
  const validPw = (s: string) => s.length >= 8 && s.length <= 64;

  const canSubmit = $derived(
    mode === 'password'
      ? !!account.trim() && !!oldPassword && !!newPassword
      : !!account.trim() && !!password,
  );

  async function submit(e: SubmitEvent) {
    e.preventDefault();
    if (busy || !canSubmit) return;
    const id = account.trim();
    errorCode = null;
    successKey = null;

    if (mode === 'register') {
      if (!validId(id) || !validPw(password)) {
        errorCode = 'account.invalid_format';
        return;
      }
    } else if (mode === 'resetPin') {
      if (!validPw(password)) {
        errorCode = 'account.invalid_format';
        return;
      }
    } else if (!validPw(newPassword)) {
      errorCode = 'account.invalid_format';
      return;
    }

    busy = true;
    try {
      if (mode === 'register') {
        await invoke('register_synaptix_account', {
          account: id,
          password,
          email: email.trim() || null,
          birthDate: birthDate.trim() || null,
        });
        password = '';
        successKey = 'accountModal.registerSuccess';
      } else if (mode === 'resetPin') {
        await invoke('reset_synaptix_pin', { account: id, password, totpCode: totpCode.trim() || null });
        password = '';
        totpCode = '';
        successKey = 'accountModal.resetPinSuccess';
      } else {
        await invoke('change_synaptix_password', { account: id, oldPassword, newPassword, totpCode: totpCode.trim() || null });
        oldPassword = '';
        newPassword = '';
        totpCode = '';
        successKey = 'accountModal.passwordSuccess';
      }
    } catch (err) {
      errorCode = (err as IpcError).code ?? 'error.generic';
    } finally {
      busy = false;
    }
  }
</script>

<Modal
  {open}
  title={mode === 'register' ? t('accountModal.registerTitle') : mode === 'resetPin' ? t('accountModal.resetPinTitle') : t('accountModal.passwordTitle')}
  closeLabel={t('accountModal.close')}
  {onclose}
>
  <form onsubmit={submit}>
    <Input
      label={t('accountModal.account')}
      bind:value={account}
      maxlength={12}
      disabled={busy || mode !== 'register'}
    />
    {#if mode === 'register'}
      <p class="hint">{t('accountModal.accountHint')}</p>
      <Input label={t('accountModal.email')} bind:value={email} maxlength={120} disabled={busy} />
      <Input label={t('accountModal.birthDate')} bind:value={birthDate} maxlength={10} disabled={busy} />
      <Input label={t('accountModal.password')} bind:value={password} type="password" maxlength={64} disabled={busy} />
    {:else if mode === 'resetPin'}
      <Input label={t('accountModal.password')} bind:value={password} type="password" maxlength={64} disabled={busy} />
      <Input label={t('login.totpCode')} bind:value={totpCode} maxlength={16} disabled={busy} />
    {:else}
      <Input label={t('accountModal.oldPassword')} bind:value={oldPassword} type="password" maxlength={64} disabled={busy} />
      <Input label={t('accountModal.newPassword')} bind:value={newPassword} type="password" maxlength={64} disabled={busy} />
      <Input label={t('login.totpCode')} bind:value={totpCode} maxlength={16} disabled={busy} />
    {/if}
    <p class="hint">{t('accountModal.passwordHint')}</p>

    {#if errorCode}<p class="error" role="alert">{t(errorCode)}</p>{/if}
    {#if successKey}<p class="ok" role="status">{t(successKey)}</p>{/if}

    <div class="actions">
      <Button type="submit" disabled={busy || !canSubmit}>
        {#if busy}
          {t('accountModal.busy')}
        {:else if mode === 'register'}
          {t('accountModal.registerSubmit')}
        {:else if mode === 'resetPin'}
          {t('accountModal.resetPinSubmit')}
        {:else}
          {t('accountModal.passwordSubmit')}
        {/if}
      </Button>
    </div>
  </form>
</Modal>

<style>
  form { display: grid; gap: 10px; }
  .hint { margin: -4px 0 2px; font: 400 11px/1.3 var(--font-tech); color: var(--frost-400); }
  .error { margin: 0; font: 400 12px/1.3 var(--font-tech); color: var(--status-err); }
  .ok { margin: 0; font: 400 12px/1.3 var(--font-tech); color: var(--status-ok, #6ee7b7); }
  .actions { margin-top: 6px; }
</style>
