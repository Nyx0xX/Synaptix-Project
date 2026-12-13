<script lang="ts">
  interface Props { label: string; checked?: boolean; disabled?: boolean; onchange?: (e: Event & { currentTarget: HTMLInputElement }) => void }
  let { label, checked = $bindable(false), disabled = false, onchange }: Props = $props();
</script>

<label class="toggle" class:disabled>
  <input type="checkbox" bind:checked {disabled} {onchange} />
  <span class="box" aria-hidden="true"></span>
  <span class="text">{label}</span>
</label>

<style>
  .toggle { display: inline-flex; align-items: center; gap: 9px; cursor: pointer; user-select: none; }
  .toggle.disabled { opacity: 0.5; cursor: not-allowed; }
  input { position: absolute; opacity: 0; pointer-events: none; }
  .box {
    width: 14px; height: 14px; box-sizing: border-box; flex: none; position: relative;
    border: 1px solid var(--rule-strong); border-radius: var(--radius);
    background: color-mix(in srgb, var(--ink-900) 62%, transparent);
    transition: border-color var(--dur-fast) var(--ease-out), background var(--dur-fast) var(--ease-out);
  }
  .box::after {
    content: ''; position: absolute; inset: 3px; background: var(--gold); transform: rotate(45deg) scale(0);
    transition: transform var(--dur-fast) var(--ease-out);
  }
  input:checked + .box { border-color: var(--gold); }
  input:checked + .box::after { transform: rotate(45deg) scale(1); }
  input:focus-visible + .box { outline: 1px solid var(--gold); outline-offset: 2px; }
  .text { font: 400 12.5px/1 var(--font-tech); color: var(--frost-200); }
</style>
