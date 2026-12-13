<script lang="ts">
  import { onMount } from 'svelte';
  import { invoke } from '../../core/ipc/invoke';
  import Button from '../primitives/Button.svelte';
  import Input from '../primitives/Input.svelte';
  import Toggle from '../primitives/Toggle.svelte';
  import AccountRecoveryModal from './AccountRecoveryModal.svelte';
  import AccountSecurityModal from './AccountSecurityModal.svelte';
  import AccountSelfServiceModal from './AccountSelfServiceModal.svelte';
  import AccountStatusStrip from './AccountStatusStrip.svelte';
  import AccountSwitcher from './AccountSwitcher.svelte';
  import { links } from '../../core/stores/links.svelte';
  import { servers } from '../../core/stores/servers.svelte';
  import { session } from '../../core/stores/session.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';
  import type { SavedAccountsDto } from '../../core/types/ipc';

  let account = $state('');
  let password = $state('');
  let totpCode = $state('');
  let needs2fa = $state(false);
  let remember = $state(false);
  let savedAccounts = $state<string[]>([]);
  let modalOpen = $state(false);
  let modalMode = $state<'register' | 'password' | 'resetPin'>('register');
  let recoveryOpen = $state(false);
  let securityOpen = $state(false);

  const busy = $derived(session.state === 'signingIn');
  const isSynaptix = $derived(settings.authSaved.mode === 'synaptixAuth');
  const pwMaxLen = $derived(isSynaptix ? 64 : 13);
  const isVaultAccount = $derived(savedAccounts.some((a) => a.toLowerCase() === account.trim().toLowerCase()));
  const useSaved = $derived(!!account && isVaultAccount && !password);
  const canSubmit = $derived(!!account && (!!password || useSaved) && (!needs2fa || !!totpCode.trim()));

  async function refreshVault() {
    const idx = await invoke<SavedAccountsDto>('list_saved_accounts');
    savedAccounts = idx.accounts;
    if (!account && idx.active) {
      account = idx.active;
      remember = true;
    }
  }

  onMount(async () => {
    await settings.initAuthMode();
    await refreshVault();
  });

  function selectSaved(acc: string) {
    account = acc;
    password = '';
    remember = true;
    needs2fa = false;
    totpCode = '';
  }

  async function removeSaved(acc: string) {
    const idx = await invoke<SavedAccountsDto>('remove_saved_account', { account: acc });
    savedAccounts = idx.accounts;
    if (account.toLowerCase() === acc.toLowerCase()) {
      account = idx.active ?? '';
      remember = !!idx.active;
      password = '';
    }
  }

  async function submit(e: SubmitEvent) {
    e.preventDefault();
    if (!canSubmit) return;
    const ok = await session.signIn(account, password, remember, isSynaptix && needs2fa ? totpCode : undefined);
    if (ok) {
      password = '';
      totpCode = '';
      needs2fa = false;
      await refreshVault();
      await servers.load();
    } else if (isSynaptix && session.errorCode === 'login.2fa_required') {
      needs2fa = true;
    } else {
      password = '';
    }
  }

  function signOut() {
    session.signOut();
    servers.clear();
  }

  function openModal(mode: 'register' | 'password' | 'resetPin') {
    modalMode = mode;
    modalOpen = true;
  }
</script>

{#if session.state === 'signedIn'}
  <div class="signed">
    <span class="who">{t('login.signedIn', { name: session.name })}</span>
    <button type="button" class="link" onclick={signOut}>{t('login.signOut')}</button>
  </div>
  <AccountStatusStrip
    onChangePassword={() => openModal('password')}
    onResetPin={() => openModal('resetPin')}
    onSecurity={() => (securityOpen = true)}
  />
{:else}
  <form onsubmit={submit}>
    <AccountSwitcher accounts={savedAccounts} selected={account} disabled={busy} onSelect={selectSaved} onRemove={removeSaved} />
    <Input label={t('login.account')} bind:value={account} autocomplete="username" maxlength={13} disabled={busy} />
    <Input label={t('login.password')} bind:value={password} type="password" autocomplete="current-password" maxlength={pwMaxLen} disabled={busy} />
    {#if isSynaptix && needs2fa}
      <Input label={t('login.totpCode')} bind:value={totpCode} maxlength={16} disabled={busy} />
    {/if}
    {#if useSaved}<p class="hint">{t('login.savedHint')}</p>{/if}
    <div class="row"><Toggle label={t('login.remember')} bind:checked={remember} disabled={busy} /></div>
    {#if session.errorCode}<p class="error" role="alert">{t(session.errorCode)}</p>{/if}
    <Button type="submit" disabled={busy || !canSubmit}>{busy ? t('login.busy') : t('login.submit')}</Button>
    <div class="aux">
      <button type="button" class="link" onclick={() => (isSynaptix ? openModal('register') : links.open(links.urls.register))}>{t('login.register')}</button>
      <button type="button" class="link" onclick={() => (isSynaptix ? (recoveryOpen = true) : links.open(links.urls.forgot))}>{isSynaptix ? t('login.forgotOrVerify') : t('login.forgot')}</button>
    </div>
  </form>
{/if}

<AccountSelfServiceModal open={modalOpen} mode={modalMode} initialAccount={modalMode === 'register' ? '' : session.name} onclose={() => (modalOpen = false)} />
<AccountRecoveryModal open={recoveryOpen} initialAccount={account} onclose={() => (recoveryOpen = false)} />
<AccountSecurityModal open={securityOpen} account={session.name} onclose={() => (securityOpen = false)} />

<style>
  form { display: grid; gap: clamp(8px, 1.4vh, 12px); }
  .row { display: flex; }
  .aux { display: flex; justify-content: space-between; }
  .link { padding: 0; background: none; border: 0; cursor: pointer; font: 400 11.5px/1 var(--font-tech); color: var(--frost-400); transition: color var(--dur-fast) var(--ease-out); }
  .link:hover { color: var(--gold-high); }
  .hint { margin: 0; font: 400 11.5px/1.3 var(--font-tech); color: var(--frost-400); }
  .error { margin: 0; font: 400 12px/1.3 var(--font-tech); color: var(--status-err); }
  .signed { display: flex; align-items: center; justify-content: space-between; gap: 12px; }
  .who { font: italic 400 18px/1.2 var(--font-lore); color: var(--frost-100); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
</style>
