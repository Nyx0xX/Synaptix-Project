<script lang="ts">
  import { confirmState, settleConfirm } from '../lib/confirm.svelte';

  let typed = $state('');
  let pending = $derived(confirmState.pending);
  let canConfirm = $derived(!pending?.typeToConfirm || typed.trim() === pending.typeToConfirm);
  let dialog = $state<HTMLDialogElement>();

  $effect(() => {
    if (pending) typed = '';
  });

  $effect(() => {
    if (dialog && !dialog.open) dialog.showModal();
  });

  function finish(ok: boolean) {
    const returnFocus = pending?.returnFocus;
    dialog?.close();
    settleConfirm(ok);
    requestAnimationFrame(() => {
      if (!confirmState.pending && returnFocus?.isConnected) {
        returnFocus.focus({ preventScroll: true });
      }
    });
  }
</script>

{#if pending}
  <dialog
    bind:this={dialog}
    class="modal"
    class:modal-danger={pending.danger}
    role="alertdialog"
    aria-labelledby="confirm-title"
    aria-describedby="confirm-message"
    oncancel={(e) => {
      e.preventDefault();
      finish(false);
    }}
    onclick={(e) => {
      if (e.target === e.currentTarget) finish(false);
    }}
  >
    <div class="modal-inner">
      <header>
        <p class="eyebrow">{pending.danger ? 'Restricted Operation' : 'Operator Confirmation'}</p>
        <h2 id="confirm-title" class="modal-heading">{pending.title}</h2>
      </header>
      <div id="confirm-message" class="modal-message selectable">
        {pending.message}
      </div>
      {#if pending.typeToConfirm}
        <div class="field">
          <label for="confirm-input">
            Type <strong class="mono">{pending.typeToConfirm}</strong> to continue
          </label>
          <input
            id="confirm-input"
            class="input mono"
            bind:value={typed}
            autocomplete="off"
            spellcheck={false}
          />
        </div>
      {/if}
      <div class="modal-actions">
        <button class="btn" type="button" onclick={() => finish(false)}>Cancel</button>
        <button
          class={`btn ${pending.danger ? 'btn-danger' : 'btn-accent'}`}
          type="button"
          disabled={!canConfirm}
          onclick={() => {
            if (canConfirm) finish(true);
          }}
        >
          {pending.confirmLabel ?? 'Confirm'}
        </button>
      </div>
    </div>
  </dialog>
{/if}
