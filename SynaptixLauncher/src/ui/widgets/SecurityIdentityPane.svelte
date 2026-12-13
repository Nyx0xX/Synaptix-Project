<script lang="ts">
  import { invoke } from '../../core/ipc/invoke';
  import { t } from '../../core/stores/theme.svelte';
  import type { ClientProfile, IpcError } from '../../core/types/ipc';
  import Button from '../primitives/Button.svelte';
  import Input from '../primitives/Input.svelte';

  interface Props { account: string; profile: ClientProfile; onUpdated: () => Promise<void> }
  let { account, profile, onUpdated }: Props = $props();

  let password = $state('');
  let newEmail = $state('');
  let totpCode = $state('');
  let emailOtp = $state('');
  let awaitingConfirm = $state(false);
  let birthDate = $state('');
  let busy = $state(false);
  let err = $state<string | null>(null);
  let info = $state<string | null>(null);

  async function resendVerify() {
    if (!password || busy) return;
    busy = true; err = null; info = null;
    try {
      await invoke('send_synaptix_email_verify', { account, password, totpCode: profile.totpEnabled ? (totpCode.trim() || null) : null });
      info = t('security.verifySent');
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function requestEmailChange() {
    if (!password || !newEmail.trim() || busy) return;
    busy = true; err = null; info = null;
    try {
      await invoke('request_synaptix_email_change', {
        account,
        password,
        newEmail: newEmail.trim(),
        totpCode: profile.totpEnabled ? totpCode.trim() : null,
      });
      awaitingConfirm = true;
      info = t('security.emailOtpSent');
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function confirmEmailChange() {
    if (!emailOtp.trim() || busy) return;
    busy = true; err = null; info = null;
    try {
      await invoke('confirm_synaptix_email_change', { account, code: emailOtp.trim() });
      awaitingConfirm = false; emailOtp = ''; newEmail = '';
      info = t('security.emailChanged');
      await onUpdated();
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function saveBirthday() {
    if (!password || !birthDate.trim() || busy) return;
    busy = true; err = null; info = null;
    try {
      await invoke('set_synaptix_birthday', { account, password, birthDate: birthDate.trim(), totpCode: profile.totpEnabled ? (totpCode.trim() || null) : null });
      info = t('security.birthdaySaved');
      await onUpdated();
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }
</script>

<div class="pane">
  <Input label={t('accountModal.password')} type="password" bind:value={password} maxlength={64} disabled={busy} />
  {#if profile.totpEnabled}
    <Input label={t('login.totpCode')} bind:value={totpCode} maxlength={16} disabled={busy} />
  {/if}
  {#if profile.email && !profile.emailVerified}
    <Button disabled={busy || !password} onclick={resendVerify}>{t('security.resendVerify')}</Button>
  {/if}
  {#if !awaitingConfirm}
    <Input label={t('security.newEmail')} bind:value={newEmail} maxlength={120} disabled={busy} />
    <Button disabled={busy || !password || !newEmail.trim()} onclick={requestEmailChange}>{t('security.changeEmail')}</Button>
  {:else}
    <Input label={t('recoveryModal.code')} bind:value={emailOtp} maxlength={12} disabled={busy} />
    <Button disabled={busy || !emailOtp.trim()} onclick={confirmEmailChange}>{t('security.confirmEmail')}</Button>
  {/if}
  {#if !profile.birthDate}
    <div class="bday">
      <Input label={t('accountModal.birthDate')} bind:value={birthDate} maxlength={10} disabled={busy} />
      <Button disabled={busy || !password || !birthDate.trim()} onclick={saveBirthday}>{t('security.setBirthday')}</Button>
    </div>
  {/if}
  {#if err}<p class="msg err">{err}</p>{/if}
  {#if info}<p class="msg ok">{info}</p>{/if}
</div>

<style>
  .pane { display: grid; gap: 10px; }
  .bday { display: grid; gap: 8px; padding-top: 8px; border-top: 1px solid var(--rule); }
  .msg { margin: 0; font: 400 12px/1.3 var(--font-tech); }
  .err { color: var(--status-err); }
  .ok { color: var(--status-ok, #6ee7b7); }
</style>
