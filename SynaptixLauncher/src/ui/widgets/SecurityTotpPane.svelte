<script lang="ts">
  import { invoke } from '../../core/ipc/invoke';
  import { t } from '../../core/stores/theme.svelte';
  import type { ClientProfile, IpcError, TotpSetupReply } from '../../core/types/ipc';
  import Button from '../primitives/Button.svelte';
  import Input from '../primitives/Input.svelte';

  interface Props { account: string; profile: ClientProfile; onUpdated: () => Promise<void> }
  let { account, profile, onUpdated }: Props = $props();

  let password = $state('');
  let code = $state('');
  let setupData = $state<TotpSetupReply | null>(null);
  let backupCodes = $state<string[]>([]);
  let busy = $state(false);
  let copied = $state(false);
  let err = $state<string | null>(null);
  let info = $state<string | null>(null);

  async function startSetup() {
    if (!password || busy) return;
    busy = true; err = null; info = null;
    try {
      setupData = await invoke<TotpSetupReply>('setup_synaptix_2fa', { account, password, totpCode: code.trim() || null });
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function confirmEnable() {
    if (!password || !code.trim() || busy) return;
    busy = true; err = null;
    try {
      backupCodes = await invoke<string[]>('confirm_synaptix_2fa', { account, password, code: code.trim() });
      setupData = null; code = ''; info = t('security.2faEnabledMsg');
      await onUpdated();
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function disable2fa() {
    if (!password || !code.trim() || busy) return;
    busy = true; err = null; info = null;
    try {
      await invoke('disable_synaptix_2fa', { account, password, code: code.trim() });
      code = ''; password = ''; backupCodes = []; info = t('security.2faDisabledMsg');
      await onUpdated();
    } catch (e) { err = t((e as IpcError).code ?? 'error.generic'); }
    finally { busy = false; }
  }

  async function copyCodes() {
    if (!backupCodes.length) return;
    await navigator.clipboard?.writeText(backupCodes.join('\n'));
    copied = true;
    setTimeout(() => (copied = false), 2000);
  }
</script>

<div class="pane">
  <Input label={t('accountModal.password')} type="password" bind:value={password} maxlength={64} disabled={busy} />
  {#if profile.totpEnabled}
    <Input label={t('login.totpCode')} bind:value={code} maxlength={16} disabled={busy} />
    <Button disabled={busy || !password || !code.trim()} onclick={disable2fa}>{t('security.disable2fa')}</Button>
  {:else if setupData}
    <div class="qr-box">
      <img src={'data:image/svg+xml;utf8,' + encodeURIComponent(setupData.qrSvg)} alt="2FA QR Code" />
      <code>{setupData.secret}</code>
    </div>
    <Input label={t('security.enterTotp')} bind:value={code} maxlength={8} disabled={busy} />
    <Button disabled={busy || !code.trim()} onclick={confirmEnable}>{t('security.confirm2fa')}</Button>
  {:else}
    <Button disabled={busy || !password} onclick={startSetup}>{t('security.setup2fa')}</Button>
  {/if}
  {#if backupCodes.length > 0}
    <div class="codes">
      <div class="codes-head">
        <span>{t('security.backupCodes')}</span>
        <button type="button" class="copy" onclick={copyCodes}>{copied ? t('security.copied') : t('security.copy')}</button>
      </div>
      <div class="grid">{#each backupCodes as c (c)}<code>{c}</code>{/each}</div>
    </div>
  {/if}
  {#if err}<p class="msg err">{err}</p>{/if}
  {#if info}<p class="msg ok">{info}</p>{/if}
</div>

<style>
  .pane { display: grid; gap: 10px; }
  .qr-box { display: grid; justify-items: center; gap: 6px; padding: 8px; background: color-mix(in srgb, var(--ink-900) 55%, transparent); border: 1px solid var(--rule); }
  img { width: 132px; height: 132px; border-radius: 2px; }
  code { font: 500 11px/1.2 var(--font-tech); color: var(--gold-high); word-break: break-all; text-align: center; }
  .codes { padding: 8px; border: 1px solid var(--gold-dim); background: color-mix(in srgb, var(--ink-900) 65%, transparent); display: grid; gap: 6px; }
  .codes-head { display: flex; justify-content: space-between; align-items: center; font: 600 10.5px/1 var(--font-tech); color: var(--gold-high); text-transform: uppercase; }
  .copy { background: none; border: 1px solid var(--rule); color: var(--frost-200); padding: 2px 8px; cursor: pointer; font: 500 10px/1.2 var(--font-tech); }
  .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 4px; }
  .msg { margin: 0; font: 400 12px/1.3 var(--font-tech); }
  .err { color: var(--status-err); }
  .ok { color: var(--status-ok, #6ee7b7); }
</style>
