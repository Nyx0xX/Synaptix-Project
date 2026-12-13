<script lang="ts">
  import Select from '../primitives/Select.svelte';
  import Slider from '../primitives/Slider.svelte';
  import Toggle from '../primitives/Toggle.svelte';
  import { settings } from '../../core/stores/settings.svelte';
  import { t } from '../../core/stores/theme.svelte';

  const d = $derived(settings.draft);
  const sizes = $derived((settings.data?.resolutions ?? []).map((r) => ({ value: `${r.width}x${r.height}`, label: r.label ? `${r.width} × ${r.height} · ${r.label}` : `${r.width} × ${r.height}` })));
  const current = $derived(d ? `${d.width}x${d.height}` : '');
  const resolutions = $derived(sizes.some((s) => s.value === current) ? sizes : [{ value: current, label: current.replace('x', ' × ') }, ...sizes]);
  const adapters = $derived(settings.data?.adapters ?? []);
  const adapterOptions = $derived(adapters.some((a) => a.value === d?.adapter) || !d?.adapter ? adapters : [{ value: d.adapter, label: d.adapter.replaceAll('%', ' ') }, ...adapters]);
  const presetOptions = $derived([...(settings.data?.presets ?? []).map((p) => ({ value: p.id, label: t(`gfx.preset.${p.id}`) })), ...(settings.preset === 'custom' ? [{ value: 'custom', label: t('gfx.preset.custom') }] : [])]);
  const levels = (max: number) => Array.from({ length: max + 1 }, (_, i) => ({ value: String(i), label: t(`gfx.level.${i}`) }));
  const setSize = (v: string) => { if (d) [d.width, d.height] = v.split('x').map(Number); };
</script>

{#if d}
  <div class="grid">
    <Select label={t('gfx.resolution')} options={resolutions} value={current} onchange={setSize} disabled={d.displayMode === 'borderless'} />
    <Select label={t('gfx.displayMode')} options={[{value:'windowed',label:t('gfx.windowed')},{value:'borderless',label:t('gfx.borderless')},{value:'fullscreen',label:t('gfx.fullscreen')}]} value={d.displayMode} onchange={(v) => { if (v === 'windowed' || v === 'borderless' || v === 'fullscreen') d.displayMode = v; }} />
    {#if adapterOptions.length}<Select label={t('gfx.adapter')} options={adapterOptions} bind:value={d.adapter} />{/if}
    <Select label={t('gfx.preset')} options={presetOptions} value={settings.preset} onchange={(v) => settings.applyPreset(v)} />
    <Select label={t('gfx.texture')} options={levels(3)} value={String(d.detail.texture)} onchange={(v) => (d.detail.texture = Number(v))} />
    <Select label={t('gfx.light')} options={levels(3)} value={String(d.detail.light)} onchange={(v) => (d.detail.light = Number(v))} />
    <Select label={t('gfx.shadow')} options={levels(3)} value={String(d.detail.shadow)} onchange={(v) => (d.detail.shadow = Number(v))} />
    <Select label={t('gfx.glow')} options={levels(2)} value={String(d.detail.glow)} onchange={(v) => (d.detail.glow = Number(v))} />
    <Toggle label={t('gfx.detailTexture')} bind:checked={d.detail.detailTexture} />
    <Toggle label={t('gfx.vsync')} bind:checked={d.vsync} />
    <Slider label={t('gfx.renderScale')} bind:value={d.renderScale} min={0.5} max={2.0} step={0.05} />
    <Slider label={t('gfx.uiScale')} bind:value={d.uiScale} min={0.75} max={2.0} step={0.05} />
    <Slider label={t('gfx.gamma')} bind:value={d.gammaStep} min={8} max={18} />
  </div>
{/if}

<style>
  .grid { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 14px 22px; align-items: end; }
</style>
