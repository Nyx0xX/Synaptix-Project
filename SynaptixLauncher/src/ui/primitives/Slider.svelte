<script lang="ts">
  interface Props { label: string; value?: number; min?: number; max?: number; step?: number; disabled?: boolean }
  let { label, value = $bindable(0), min = 0, max = 100, step = 1, disabled = false }: Props = $props();
  const fill = $derived(((value - min) / (max - min)) * 100);
</script>

<label class="field">
  <span class="cap">{label}<b>{value}</b></span>
  <input type="range" bind:value {min} {max} {step} {disabled} style:--fill="{fill}%" />
</label>

<style>
  .field { display: block; }
  .cap {
    display: flex; justify-content: space-between; margin-bottom: 8px;
    font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.22em; text-transform: uppercase; color: var(--frost-400);
  }
  b { font-weight: 500; color: var(--gold-high); letter-spacing: 0.06em; }
  input { width: 100%; height: 14px; margin: 0; background: transparent; appearance: none; cursor: pointer; }
  input::-webkit-slider-runnable-track {
    height: 2px;
    background: linear-gradient(90deg, var(--gold) var(--fill), var(--rule-strong) var(--fill));
  }
  input::-webkit-slider-thumb {
    appearance: none; width: 10px; height: 10px; margin-top: -4px; background: var(--gold-high);
    transform: rotate(45deg); border: 0;
  }
  input:focus-visible { outline: 1px solid var(--gold); outline-offset: 3px; }
</style>
