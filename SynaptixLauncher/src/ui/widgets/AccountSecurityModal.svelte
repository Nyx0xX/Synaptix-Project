<script lang="ts">
  import { invoke } from '../../core/ipc/invoke';
  import { t } from '../../core/stores/theme.svelte';
  import type { ClientProfile, IpcError } from '../../core/types/ipc';
  import Modal from '../primitives/Modal.svelte';
  import SecurityIdentityPane from './SecurityIdentityPane.svelte';
  import SecurityTotpPane from './SecurityTotpPane.svelte';

  interface Props { open: boolean; account: string; onclose: () => void }
  let { open, account, onclose }: Props = $props();

  let tab = $state<'2fa' | 'email'>('2fa');
  let profile = $state<ClientProfile | null>(null);
  let err = $state<string | null>(null);

  async function loadProfile() {
    err = null;
    try {
      profile = await invoke<ClientProfile>('get_synaptix_profile');
    } catch (e) {
      err = t((e as IpcError).code ?? 'error.generic');
    }
  }

  $effect(() => {
    if (open) void loadProfile();
  });
</script>

<Modal {open} title={t('security.title')} closeLabel={t('settings.close')} {onclose}>
  {#if err}
    <p class="err">{err}</p>
  {:else if !profile}
    <p class="loading">{t('accountModal.busy')}</p>
  {:else}
    <div class="badges">
      <span class="pill" class:ok={profile.totpEnabled}>
        {profile.totpEnabled ? t('security.2faOn') : t('security.2faOff')}
      </span>
      <span class="pill" class:ok={profile.emailVerified}>
        {profile.email ? `${profile.email} (${profile.emailVerified ? t('security.verified') : t('security.unverified')})` : t('security.noEmail')}
      </span>
      {#if profile.birthDate}
        <span class="pill ok">{t('security.bdaySet', { date: profile.birthDate })}</span>
      {/if}
    </div>
    <div class="tabs" role="tablist">
      <button type="button" role="tab" aria-selected={tab === '2fa'} class:on={tab === '2fa'} onclick={() => (tab = '2fa')}>{t('security.tab2fa')}</button>
      <button type="button" role="tab" aria-selected={tab === 'email'} class:on={tab === 'email'} onclick={() => (tab = 'email')}>{t('security.tabEmail')}</button>
    </div>
    {#if tab === '2fa'}
      <SecurityTotpPane {account} {profile} onUpdated={loadProfile} />
    {:else}
      <SecurityIdentityPane {account} {profile} onUpdated={loadProfile} />
    {/if}
  {/if}
</Modal>

<style>
  .badges { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 12px; }
  .pill { padding: 3px 8px; border: 1px solid var(--rule); border-radius: 2px; font: 500 10px/1.2 var(--font-tech); color: var(--frost-400); }
  .pill.ok { color: var(--status-ok, #6ee7b7); border-color: color-mix(in srgb, var(--status-ok, #6ee7b7) 45%, transparent); }
  .tabs { display: flex; gap: 4px; margin-bottom: 14px; border-bottom: 1px solid var(--rule); }
  .tabs button { padding: 8px 14px; cursor: pointer; background: none; border: 0; border-bottom: 2px solid transparent; font: 600 11px/1 var(--font-display); letter-spacing: 0.18em; text-transform: uppercase; color: var(--frost-400); }
  .tabs button.on { color: var(--gold-high); border-bottom-color: var(--gold); }
  .loading, .err { margin: 0; font: 400 13px/1.4 var(--font-tech); color: var(--frost-200); }
  .err { color: var(--status-err); }
</style>
