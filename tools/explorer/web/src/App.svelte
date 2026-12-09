<script lang="ts">
  import { onMount } from 'svelte';
  import Navbar from './components/Navbar.svelte';
  import OverviewView from './views/OverviewView.svelte';
  import ModuleView from './views/ModuleView.svelte';
  import SubsystemView from './views/SubsystemView.svelte';
  import FileView from './views/FileView.svelte';
  import SymbolView from './views/SymbolView.svelte';
  import SearchView from './views/SearchView.svelte';
  import GuidesIndexView from './views/GuidesIndexView.svelte';
  import GuideView from './views/GuideView.svelte';
  import { loadOverview } from './lib/data';
  import { parseHash, type Route } from './lib/router';
  import { applyTheme, getInitialTheme, type Theme } from './lib/theme';
  import type { OverviewData } from './lib/types';

  // Applied before any child renders, so graphs that read the theme variables see the right values.
  const initialTheme = getInitialTheme();
  applyTheme(initialTheme);

  let theme = $state<Theme>(initialTheme);
  let route = $state<Route>(parseHash(window.location.hash));
  let overview = $state<OverviewData | null>(null);
  let overviewError = $state<string | null>(null);

  function toggleTheme() {
    const next: Theme = theme === 'dark' ? 'light' : 'dark';
    applyTheme(next);
    theme = next;
  }

  onMount(() => {
    if (!window.location.hash) {
      window.location.hash = '#/overview';
    }
    const onHash = () => {
      const next = parseHash(window.location.hash);
      const sameFile = route.view === 'file' && next.view === 'file' && route.path === next.path;
      route = next;
      if (!sameFile) {
        window.scrollTo({ top: 0 });
      }
    };
    window.addEventListener('hashchange', onHash);

    loadOverview()
      .then((d) => { overview = d; })
      .catch((e) => { overviewError = e instanceof Error ? e.message : String(e); });

    return () => window.removeEventListener('hashchange', onHash);
  });
</script>

<Navbar {route} {theme} onToggleTheme={toggleTheme} />

<main class="container" class:wide={route.view === 'file'}>
  {#if route.view === 'overview'}
    {#if overviewError}
      <div class="notice-banner">
        Could not load explorer model: {overviewError}. Run <code>python -m tools.explorer.generator extract</code> first.
      </div>
    {:else if !overview}
      <p class="muted">Loading architecture overview…</p>
    {:else}
      <OverviewView {overview} initialProcess={route.process} {theme} />
    {/if}
  {:else if route.view === 'module'}
    <ModuleView moduleName={route.module} />
  {:else if route.view === 'subsystem'}
    <SubsystemView moduleName={route.module} subPath={route.path} />
  {:else if route.view === 'file'}
    <FileView filePath={route.path} highlightLine={route.line} highlightEndLine={route.endLine} {theme} />
  {:else if route.view === 'symbol'}
    <SymbolView symbolId={route.symbolId} {theme} />
  {:else if route.view === 'search'}
    <SearchView initialQuery={route.query} initialTab={route.tab} initialIniId={route.ini} />
  {:else if route.view === 'guides'}
    <GuidesIndexView />
  {:else if route.view === 'guide'}
    <GuideView slug={route.slug} {theme} />
  {/if}
</main>
