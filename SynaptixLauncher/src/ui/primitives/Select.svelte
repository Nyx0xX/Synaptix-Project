<script lang="ts">
  interface Option { value: string; label: string }
  interface Props { label: string; options: Option[]; value?: string; disabled?: boolean; onchange?: (value: string) => void }
  let { label, options, value = $bindable(''), disabled = false, onchange }: Props = $props();
</script>

<label class="field">
  <span class="cap">{label}</span>
  <select bind:value {disabled} onchange={() => onchange?.(value)}>
    {#each options as o, i (`${i}:${o.value}`)}<option value={o.value}>{o.label}</option>{/each}
  </select>
</label>

<style>
  .field { display: block; }
  .cap {
    display: block; margin-bottom: 6px;
    font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400);
  }
  select {
    width: 100%; box-sizing: border-box; padding: 10px 12px; cursor: pointer;
    font: 400 14px/1.2 var(--font-tech); color: var(--frost-100); color-scheme: dark;
    background: color-mix(in srgb, var(--ink-900) 62%, transparent);
    border: 0; border-bottom: 1px solid var(--rule-strong); border-radius: var(--radius);
  }
  select:focus { outline: none; border-bottom-color: var(--gold); }
  option { background: var(--ink-800); color: var(--frost-100); }
</style>
