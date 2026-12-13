<script lang="ts">
  import { news } from '../../core/stores/news.svelte';
  import { t } from '../../core/stores/theme.svelte';
  import type { NewsItem } from '../../core/types/ipc';
  import NewsModal from './NewsModal.svelte';

  const CATS = ['ALL', 'SYSTEM', 'UPDATE', 'EVENT'] as const;
  let filter = $state<(typeof CATS)[number]>('ALL');
  let selected = $state<NewsItem | null>(null);

  const fmt = new Intl.DateTimeFormat(undefined, { day: '2-digit', month: 'short', year: 'numeric' });
  const when = (iso: string) => fmt.format(new Date(iso));
  const filtered = $derived(
    filter === 'ALL'
      ? news.items
      : news.items.filter((n) => (n.tag ?? '').toUpperCase().includes(filter)),
  );
</script>

<section>
  <div class="head">
    <h3>{t('news.title')}</h3>
    <div class="pills">
      {#each CATS as cat (cat)}
        <button type="button" class:on={filter === cat} onclick={() => (filter = cat)}>{cat}</button>
      {/each}
    </div>
  </div>
  {#if filtered.length === 0}
    <p class="empty">{t('news.empty')}</p>
  {:else}
    <ul>
      {#each filtered as n (n.id)}
        <li>
          <button type="button" class="item" onclick={() => (selected = n)}>
            <span class="meta">
              <time datetime={n.date}>{when(n.date)}</time>
              {#if n.tag}<span class="tag">{n.tag}</span>{/if}
            </span>
            <h4>{n.title}</h4>
            <p>{n.body}</p>
          </button>
        </li>
      {/each}
    </ul>
  {/if}
</section>

<NewsModal item={selected} onclose={() => (selected = null)} />

<style>
  section { display: flex; flex-direction: column; min-height: 0; max-height: 100%; }
  .head { display: flex; align-items: center; justify-content: space-between; gap: 8px; margin-bottom: 10px; }
  h3 { flex: none; margin: 0; font: 600 12px/1 var(--font-display); letter-spacing: 0.3em; text-transform: uppercase; color: var(--gold-high); }
  .pills { display: flex; gap: 4px; }
  .pills button {
    padding: 2px 6px; background: transparent; border: 1px solid var(--rule); border-radius: 2px;
    font: 500 9px/1.1 var(--font-tech); letter-spacing: 0.12em; color: var(--frost-400); cursor: pointer;
  }
  .pills button.on, .pills button:hover { color: var(--gold-high); border-color: var(--gold-dim); }
  ul { list-style: none; margin: 0; padding: 0 6px 0 0; overflow-y: auto; display: grid; gap: 12px; }
  li { padding-left: 12px; border-left: 1px solid var(--rule-strong); }
  .item { display: block; width: 100%; text-align: left; background: none; border: 0; padding: 0; cursor: pointer; }
  .item:hover h4 { color: var(--gold-high); }
  .meta { display: flex; align-items: center; gap: 8px; }
  time { font: 500 10px/1 var(--font-tech); letter-spacing: 0.16em; text-transform: uppercase; color: var(--frost-400); }
  .tag { font: 600 9px/1 var(--font-tech); letter-spacing: 0.14em; color: var(--gold); }
  h4 { margin: 5px 0 3px; font: 600 clamp(17px, 1.7vw, 21px)/1.15 var(--font-lore); color: var(--frost-100); transition: color var(--dur-fast) var(--ease-out); }
  p { margin: 0; font: 400 12.5px/1.45 var(--font-tech); color: var(--frost-200); display: -webkit-box; line-clamp: 2; -webkit-line-clamp: 2; -webkit-box-orient: vertical; overflow: hidden; }
  .empty { font: italic 400 15px/1.3 var(--font-lore); color: var(--frost-400); }
  ul::-webkit-scrollbar { width: 4px; }
  ul::-webkit-scrollbar-thumb { background: var(--rule-strong); }
</style>
