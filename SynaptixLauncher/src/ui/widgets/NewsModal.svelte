<script lang="ts">
  import { links } from '../../core/stores/links.svelte';
  import { t } from '../../core/stores/theme.svelte';
  import type { NewsItem } from '../../core/types/ipc';
  import Button from '../primitives/Button.svelte';
  import Modal from '../primitives/Modal.svelte';

  interface Props { item: NewsItem | null; onclose: () => void }
  let { item, onclose }: Props = $props();

  const fmt = new Intl.DateTimeFormat(undefined, { day: '2-digit', month: 'short', year: 'numeric' });
</script>

<Modal open={!!item} title={item?.tag ? `${item.tag}` : t('news.title')} closeLabel={t('settings.close')} {onclose}>
  {#if item}
    <div class="article">
      <time datetime={item.date}>{fmt.format(new Date(item.date))}</time>
      <h3>{item.title}</h3>
      <p>{item.body}</p>
      {#if item.url}
        <div class="foot">
          <Button onclick={() => links.open(item.url!)}>{t('news.readMore')}</Button>
        </div>
      {/if}
    </div>
  {/if}
</Modal>

<style>
  .article { display: grid; gap: 10px; }
  time { font: 500 10.5px/1 var(--font-tech); letter-spacing: 0.16em; text-transform: uppercase; color: var(--frost-400); }
  h3 { margin: 0; font: 600 22px/1.2 var(--font-lore); color: var(--gold-high); }
  p { margin: 0; font: 400 13.5px/1.6 var(--font-tech); color: var(--frost-200); white-space: pre-line; }
  .foot { margin-top: 6px; }
</style>
