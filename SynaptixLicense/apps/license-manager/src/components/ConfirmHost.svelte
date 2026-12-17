<script lang="ts">
  import Icon from './Icon.svelte';
  import { confirmState, settleConfirm } from '../lib/confirm.svelte';

  let typed = $state('');
  let pending = $derived(confirmState.pending);
  let canConfirm = $derived(!pending?.typeToConfirm || typed.trim() === pending.typeToConfirm);
  let dialog = $state<HTMLDialogElement>();
  let pressedOutside = false;

  $effect(() => {
    if (pending) typed = '';
  });

  $effect(() => {
    if (dialog && !dialog.open) dialog.showModal();
  });

  function isOutsideDialog(e: PointerEvent, el: HTMLDialogElement): boolean {
    const r = el.getBoundingClientRect();
    return e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom;
  }

  function finish(ok: boolean) {
    const returnFocus = pending?.returnFocus;
    if (dialog?.open) dialog.close();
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
    role={pending.danger ? 'alertdialog' : undefined}
    aria-labelledby="confirm-title"
    aria-describedby="confirm-message"
    {...({ closedby: 'any' } as Record<string, unknown>)}
    oncancel={(e) => {
      e.preventDefault();
      finish(false);
    }}
    onpointerdown={(e) => {
      if (dialog) pressedOutside = isOutsideDialog(e, dialog);
    }}
    onpointerup={(e) => {
      if (dialog && pressedOutside && isOutsideDialog(e, dialog)) {
        pressedOutside = false;
        finish(false);
      } else {
        pressedOutside = false;
      }
    }}
  >
    <div class="modal-inner">
      <header class="modal-header">
        <div>
          <p class="eyebrow">
            {pending.danger ? 'Restricted Operation' : 'Operator Confirmation'}
          </p>
          <h2 id="confirm-title" class="modal-heading">{pending.title}</h2>
        </div>
        <button
          type="button"
          class="btn-icon"
          aria-label="Close confirmation dialog"
          onclick={() => finish(false)}
        >
          <Icon name="close" size={14} />
        </button>
      </header>

      <div id="confirm-message" class="modal-message selectable">
        {pending.message}
      </div>

      {#if pending.typeToConfirm}
        <div class="field">
          <label for="confirm-input">
            Type <strong class="mono text-primary">{pending.typeToConfirm}</strong> to continue
          </label>
          <input
            id="confirm-input"
            class="input mono"
            bind:value={typed}
            autocomplete="off"
            spellcheck={false}
            onkeydown={(e) => {
              if (e.key === 'Enter' && canConfirm) {
                e.preventDefault();
                finish(true);
              }
            }}
          />
        </div>
      {/if}

      <div class="modal-actions">
        <!-- svelte-ignore a11y_autofocus -->
        <button
          class="btn"
          type="button"
          autofocus={Boolean(pending.danger && !pending.typeToConfirm)}
          onclick={() => finish(false)}
        >
          Cancel
        </button>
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
