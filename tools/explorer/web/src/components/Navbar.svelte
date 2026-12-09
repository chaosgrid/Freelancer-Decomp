<script lang="ts">
  import { onMount } from 'svelte';
  import Logo from './Logo.svelte';
  import { navigate, fileHref, symbolHref, moduleHref, routeToHash, type Route } from '../lib/router';
  import { isRetailAddressQuery, searchEngine } from '../lib/search';
  import type { RetailMatchResult, SearchItem } from '../lib/types';
  import type { Theme } from '../lib/theme';

  let {
    route,
    theme,
    onToggleTheme,
  }: {
    route: Route;
    theme: Theme;
    onToggleTheme: () => void;
  } = $props();

  let query = $state('');
  let open = $state(false);
  let results = $state<SearchItem[]>([]);
  let retailHits = $state<RetailMatchResult[]>([]);
  let activeIdx = $state(0);
  let inputEl: HTMLInputElement | undefined = $state();

  async function onInput() {
    const q = query.trim();
    if (!q) {
      results = [];
      retailHits = [];
      open = false;
      return;
    }
    await searchEngine.ensureCore();
    if (isRetailAddressQuery(q)) {
      retailHits = searchEngine.searchRetail(q);
    } else {
      retailHits = [];
    }
    results = searchEngine.searchText(q, 10);
    activeIdx = 0;
    open = true;
    // Load member shard in background for richer results
    if (!searchEngine.hasMembers) {
      searchEngine.ensureMembers().then(() => {
        if (query.trim() === q) {
          results = searchEngine.searchText(q, 10);
        }
      });
    }
  }

  function itemHref(item: SearchItem): string {
    if (item.kind === 'module') return moduleHref(item.target);
    if (item.kind === 'file') return fileHref(item.target);
    if (item.kind === 'ini_key' || item.kind === 'ini_section') {
      return routeToHash({ view: 'search', query: item.name, tab: 'ini', ini: item.target });
    }
    return symbolHref(item.target);
  }

  function submitSearch() {
    const q = query.trim();
    if (!q) {
      navigate({ view: 'search', query: '' });
      return;
    }
    if (open && retailHits.length > 0 && retailHits[0].match && activeIdx === 0) {
      open = false;
      navigate({ view: 'symbol', symbolId: retailHits[0].match.symbolId });
      return;
    }
    if (open && results.length > 0) {
      const idx = Math.max(0, Math.min(activeIdx, results.length - 1));
      const chosen = results[idx];
      open = false;
      window.location.hash = itemHref(chosen);
      return;
    }
    open = false;
    navigate({ view: 'search', query: q });
  }

  function onKeydown(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      open = false;
      inputEl?.blur();
      return;
    }
    if (e.key === 'ArrowDown') {
      e.preventDefault();
      if (results.length > 0) activeIdx = (activeIdx + 1) % results.length;
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      if (results.length > 0) activeIdx = (activeIdx - 1 + results.length) % results.length;
    } else if (e.key === 'Enter') {
      e.preventDefault();
      submitSearch();
    }
  }

  onMount(() => {
    const handler = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
      if (e.key === '/') {
        e.preventDefault();
        inputEl?.focus();
        inputEl?.select();
      }
    };
    window.addEventListener('keydown', handler);
    return () => window.removeEventListener('keydown', handler);
  });
</script>

<header class="navbar">
  <div class="navbar-inner" class:wide={route.view === 'file'}>
    <a href="#/overview" class="brand" aria-label="Freelancer Code Explorer: architecture overview">
      <Logo size={36} />
    </a>
    <nav class="nav-links" aria-label="Main navigation">
      <a href="#/overview" class:active={route.view === 'overview' || route.view === 'module' || route.view === 'subsystem'}>
        Architecture
      </a>
      <a href="#/search" class:active={route.view === 'search'}>
        Search / INI / Retail
      </a>
      <a href="#/guides" class:active={route.view === 'guides' || route.view === 'guide'}>
        Guides
      </a>
    </nav>

    <div class="right-group">
      <div class="search-wrap">
        <input
          bind:this={inputEl}
          bind:value={query}
          oninput={onInput}
          onkeydown={onKeydown}
          onfocus={() => { if (query.trim()) open = true; }}
          onblur={() => setTimeout(() => { open = false; }, 180)}
          type="search"
          class="input nav-search"
          placeholder="Search symbols, files, INI keys, or 0x06295c40 / Common+35c40  (/)"
          aria-label="Global search"
        />
        {#if open && (retailHits.length > 0 || results.length > 0)}
          <div class="dropdown card" role="listbox">
            {#if retailHits.length > 0}
              <div class="dd-section">Retail address match (by function start)</div>
              {#each retailHits.slice(0, 3) as hit}
                {#if hit.match}
                  <a
                    class="dd-item"
                    href={symbolHref(hit.match.symbolId)}
                    onmousedown={(e) => { e.preventDefault(); open = false; navigate({ view: 'symbol', symbolId: hit.match!.symbolId }); }}
                  >
                    <span class="badge badge-exe">retail</span>
                    <span class="dd-name mono">{hit.match.name}</span>
                    <span class="dd-sub mono">{hit.module}+{hit.offset} (start {hit.match.hex}, +0x{(hit.delta ?? 0).toString(16)})</span>
                  </a>
                {:else}
                  <div class="dd-item muted">
                    <span class="badge badge-neutral">retail</span>
                    <span>{hit.module}+{hit.offset} ({hit.queryAddress}) — no tagged function at or below this address</span>
                  </div>
                {/if}
              {/each}
            {/if}

            {#if results.length > 0}
              <div class="dd-section">Matches</div>
              {#each results as item, i}
                <a
                  class="dd-item"
                  class:selected={i === activeIdx}
                  href={itemHref(item)}
                  onmousedown={(e) => { e.preventDefault(); open = false; window.location.hash = itemHref(item); }}
                >
                  <span class="badge badge-neutral">{item.kind}</span>
                  <span class="dd-name mono">{item.name}</span>
                  <span class="dd-sub">{item.module} · {item.sub}</span>
                </a>
              {/each}
            {/if}
            <a
              class="dd-footer"
              href={routeToHash({ view: 'search', query: query.trim() })}
              onmousedown={(e) => { e.preventDefault(); open = false; navigate({ view: 'search', query: query.trim() }); }}
            >
              Show all results for "{query.trim()}" →
            </a>
          </div>
        {/if}
      </div>

      <button class="btn theme-btn" onclick={onToggleTheme} title="Toggle light/dark theme" aria-label="Toggle theme">
        {theme === 'dark' ? '☀ Light' : '☾ Dark'}
      </button>
    </div>
  </div>
</header>

<style>
  .navbar {
    position: sticky;
    top: 0;
    z-index: 40;
    background: var(--nav-bg);
    border-bottom: 1px solid var(--border);
  }
  .navbar-inner {
    max-width: var(--page-max);
    margin: 0 auto;
    padding: 8px 24px;
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 8px 28px;
  }
  .navbar-inner.wide {
    max-width: var(--page-max-wide);
  }
  .brand {
    display: flex;
    align-items: center;
    min-height: 44px;
    color: inherit;
  }
  .brand:hover {
    text-decoration: none;
  }
  .nav-links {
    display: flex;
    flex-wrap: wrap;
    gap: 4px 22px;
    font-family: var(--font-display);
    font-weight: 600;
    font-size: var(--fs-nav);
    letter-spacing: var(--ls-display);
    text-transform: uppercase;
  }
  .nav-links a {
    min-height: 44px;
    display: inline-flex;
    align-items: center;
    color: var(--text-lead);
    border-bottom: 2px solid transparent;
    padding-top: 2px;
  }
  .nav-links a:hover {
    color: var(--text-heading);
    text-decoration: none;
  }
  .nav-links a.active {
    color: var(--text-heading);
    border-bottom-color: var(--accent);
  }
  .right-group {
    display: flex;
    align-items: center;
    gap: 10px;
    flex: 1 1 260px;
    justify-content: flex-end;
    min-width: 0;
  }
  .search-wrap {
    position: relative;
    flex: 1 1 auto;
    max-width: 440px;
    min-width: 0;
  }
  .nav-search {
    width: 100%;
    min-height: 44px;
    padding: 0 14px;
  }
  .theme-btn {
    min-height: 44px;
    flex-shrink: 0;
  }
  .dropdown {
    position: absolute;
    top: calc(100% + 6px);
    left: 0;
    right: 0;
    z-index: 60;
    max-height: 440px;
    overflow-y: auto;
    padding: 0.35rem 0;
    box-shadow: var(--shadow-pop);
  }
  .dd-section {
    padding: 0.4rem 0.85rem 0.25rem;
    font-family: var(--font-display);
    font-size: var(--fs-label);
    font-weight: 600;
    text-transform: uppercase;
    color: var(--text-muted);
    letter-spacing: var(--ls-label);
  }
  .dd-item {
    display: flex;
    align-items: center;
    gap: 0.55rem;
    padding: 0.45rem 0.85rem;
    color: var(--text);
    font-size: var(--fs-body);
  }
  .dd-item:hover,
  .dd-item.selected {
    background: var(--accent-soft);
    color: var(--text-heading);
    text-decoration: none;
  }
  .dd-name {
    font-weight: 600;
    font-size: var(--fs-sm);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .dd-sub {
    margin-left: auto;
    color: var(--text-faint);
    font-size: var(--fs-xs);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    max-width: 200px;
  }
  .dd-footer {
    display: block;
    padding: 0.6rem 0.85rem;
    border-top: 1px solid var(--border-soft);
    font-family: var(--font-display);
    font-size: var(--fs-btn);
    font-weight: 600;
    letter-spacing: var(--ls-display);
  }
</style>
