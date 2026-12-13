<script lang="ts">
  interface Props {
    label: string;
    value?: string;
    type?: 'text' | 'password';
    autocomplete?: AutoFill;
    maxlength?: number;
    disabled?: boolean;
  }
  let { label, value = $bindable(''), type = 'text', autocomplete = 'off', maxlength, disabled = false }: Props = $props();
</script>

<label class="field">
  <span class="cap">{label}</span>
  <input {type} {autocomplete} {maxlength} {disabled} bind:value spellcheck="false" />
</label>

<style>
  .field { display: block; }
  .cap {
    display: block; margin-bottom: clamp(4px, 0.9vh, 6px);
    font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400);
  }
  input {
    width: 100%; box-sizing: border-box; padding: clamp(7px, 1.5vh, 11px) 12px;
    font: 400 15px/1.2 var(--font-tech); color: var(--frost-100);
    background: color-mix(in srgb, var(--ink-900) 62%, transparent);
    border: 0; border-bottom: 1px solid var(--rule-strong); border-radius: var(--radius);
    transition: border-color var(--dur-fast) var(--ease-out), background var(--dur-fast) var(--ease-out);
  }
  input:hover:not(:disabled) { border-bottom-color: var(--frost-400); }
  input:focus { outline: none; border-bottom-color: var(--gold); background: color-mix(in srgb, var(--ink-800) 80%, transparent); }
  input:disabled { opacity: 0.5; }
</style>
