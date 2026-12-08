<script lang="ts">
  import { onMount, onDestroy } from 'svelte';
  import cytoscape, { type Core, type ElementDefinition } from 'cytoscape';
  import elk from 'cytoscape-elk';
  import { loadSymbol } from '../lib/data';
  import type { SymbolRecord } from '../lib/types';
  import type { Theme } from '../lib/theme';

  cytoscape.use(elk);

  let {
    symbol,
    theme,
    onNavigateSymbol,
  }: {
    symbol: SymbolRecord;
    theme: Theme;
    onNavigateSymbol: (id: string) => void;
  } = $props();

  let containerEl: HTMLDivElement | undefined = $state();
  let cy: Core | null = null;
  let loadingAncestors = $state(false);
  let renderSeq = 0;

  async function render() {
    if (!containerEl) return;
    const mySeq = ++renderSeq;
    if (cy) {
      cy.destroy();
      cy = null;
    }

    const elements: ElementDefinition[] = [];
    const seenNodes = new Set<string>();
    const seenEdges = new Set<string>();
    const visited = new Set<string>([symbol.id]);

    const curId = symbol.id;
    seenNodes.add(curId);
    elements.push({
      data: {
        id: curId,
        label: `${symbol.qualifiedName}\n(${symbol.module})`,
        role: 'current',
        clickable: false,
      },
    });

    loadingAncestors = true;
    try {
      let frontier: { sym: SymbolRecord; nodeId: string }[] = [{ sym: symbol, nodeId: curId }];
      for (let depth = 0; depth < 8 && frontier.length > 0; depth++) {
        const toLoad: { symbolId: string; nodeId: string }[] = [];
        for (const item of frontier) {
          for (const b of item.sym.bases) {
            const bid = b.symbolId || `ext:${b.name}`;
            if (!seenNodes.has(bid)) {
              seenNodes.add(bid);
              elements.push({
                data: {
                  id: bid,
                  label: b.module ? `${b.name}\n(${b.module})` : `${b.name}\n(external)`,
                  role: b.external ? 'external' : 'base',
                  clickable: !b.external && Boolean(b.symbolId),
                  symbolId: b.symbolId,
                },
              });
            }
            const edgeId = `${bid}->${item.nodeId}`;
            if (!seenEdges.has(edgeId)) {
              seenEdges.add(edgeId);
              elements.push({
                data: { id: edgeId, source: bid, target: item.nodeId },
              });
            }
            if (depth + 1 < 8 && b.symbolId && !b.external && !visited.has(b.symbolId)) {
              visited.add(b.symbolId);
              toLoad.push({ symbolId: b.symbolId, nodeId: bid });
            }
          }
        }
        if (toLoad.length === 0) break;
        const loaded = await Promise.all(
          toLoad.map((entry) =>
            loadSymbol(entry.symbolId)
              .then((s) => (s ? { sym: s, nodeId: entry.nodeId } : null))
              .catch(() => null)
          )
        );
        if (mySeq !== renderSeq || !containerEl) return;
        const nextFrontier: { sym: SymbolRecord; nodeId: string }[] = [];
        for (const entry of loaded) {
          if (!entry) continue;
          visited.add(entry.sym.id);
          nextFrontier.push(entry);
        }
        frontier = nextFrontier;
      }
    } finally {
      if (mySeq === renderSeq) {
        loadingAncestors = false;
      }
    }

    if (mySeq !== renderSeq || !containerEl) return;

    const maxDerived = 24;
    const shownDerived = symbol.derived.slice(0, maxDerived);
    for (const d of shownDerived) {
      if (!seenNodes.has(d.symbolId)) {
        seenNodes.add(d.symbolId);
        elements.push({
          data: {
            id: d.symbolId,
            label: `${d.name}\n(${d.module})`,
            role: 'derived',
            clickable: true,
            symbolId: d.symbolId,
          },
        });
      }
      const edgeId = `${curId}->${d.symbolId}`;
      if (!seenEdges.has(edgeId)) {
        seenEdges.add(edgeId);
        elements.push({
          data: { id: edgeId, source: curId, target: d.symbolId },
        });
      }
    }
    if (symbol.derived.length > maxDerived) {
      const moreId = '__more_derived__';
      elements.push({
        data: {
          id: moreId,
          label: `+${symbol.derived.length - maxDerived} more derived`,
          role: 'external',
          clickable: false,
        },
      });
      elements.push({
        data: { id: `${curId}->${moreId}`, source: curId, target: moreId },
      });
    }

    const dark = theme === 'dark';
    cy = cytoscape({
      container: containerEl,
      elements,
      style: [
        {
          selector: 'node',
          style: {
            label: 'data(label)',
            'text-wrap': 'wrap',
            'font-size': 11,
            'font-family': 'ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
            'text-valign': 'center',
            'text-halign': 'center',
            width: 'label',
            height: 'label',
            padding: '10px',
            shape: 'round-rectangle',
            'background-color': dark ? '#1e293b' : '#f8fafc',
            'border-width': 1.5,
            'border-color': dark ? '#64748b' : '#94a3b8',
            color: dark ? '#f1f5f9' : '#0f172a',
          },
        },
        {
          selector: 'node[role = "current"]',
          style: {
            'background-color': dark ? '#1d4ed8' : '#dbeafe',
            'border-color': dark ? '#60a5fa' : '#2563eb',
            'border-width': 2.5,
            'font-weight': 'bold',
          },
        },
        {
          selector: 'node[role = "base"]',
          style: {
            'background-color': dark ? '#064e3b' : '#dcfce7',
            'border-color': dark ? '#34d399' : '#16a34a',
          },
        },
        {
          selector: 'node[role = "derived"]',
          style: {
            'background-color': dark ? '#312e81' : '#ede9fe',
            'border-color': dark ? '#a78bfa' : '#7c3aed',
          },
        },
        {
          selector: 'node[role = "external"]',
          style: {
            'border-style': 'dashed',
            opacity: 0.75,
          },
        },
        {
          selector: 'edge',
          style: {
            width: 1.5,
            'line-color': dark ? '#64748b' : '#94a3b8',
            'source-arrow-shape': 'triangle-backcurve',
            'source-arrow-color': dark ? '#64748b' : '#94a3b8',
            'curve-style': 'bezier',
          },
        },
      ],
      userZoomingEnabled: false,
      minZoom: 0.15,
      maxZoom: 3.5,
    });

    cy.on('tap', 'node', (evt) => {
      const data = evt.target.data();
      if (data.clickable && data.symbolId) {
        onNavigateSymbol(data.symbolId);
      }
    });

    cy.on('mouseover', 'node', (evt) => {
      if (containerEl && evt.target.data('clickable')) {
        containerEl.style.cursor = 'pointer';
      }
    });

    cy.on('mouseout', 'node', () => {
      if (containerEl) containerEl.style.cursor = '';
    });

    cy.layout({
      name: 'elk',
      fit: true,
      padding: 20,
      elk: {
        algorithm: 'layered',
        'elk.direction': 'DOWN',
        'elk.spacing.nodeNode': 22,
        'elk.layered.spacing.nodeNodeBetweenLayers': 38,
      },
    } as cytoscape.LayoutOptions).run();
  }

  function handleWheel(e: WheelEvent) {
    if (!cy || !containerEl) return;
    e.preventDefault();
    let dy = e.deltaY;
    if (e.deltaMode === 1) dy *= 33;
    else if (e.deltaMode === 2) dy *= 300;
    dy = Math.max(-350, Math.min(350, dy));
    if (dy === 0) return;
    const factor = Math.pow(1.35, -dy / 100);
    const newZoom = Math.max(cy.minZoom(), Math.min(cy.maxZoom(), cy.zoom() * factor));
    const rect = containerEl.getBoundingClientRect();
    cy.zoom({
      level: newZoom,
      renderedPosition: { x: e.clientX - rect.left, y: e.clientY - rect.top },
    });
  }

  function fitView() {
    cy?.fit(undefined, 20);
  }

  function zoomBy(factor: number) {
    if (!cy) return;
    const z = cy.zoom() * factor;
    cy.zoom({
      level: Math.max(cy.minZoom(), Math.min(cy.maxZoom(), z)),
      renderedPosition: { x: cy.width() / 2, y: cy.height() / 2 },
    });
  }

  $effect(() => {
    void symbol;
    void theme;
    void render();
  });

  let wheelTarget: HTMLDivElement | null = null;

  onMount(() => {
    if (containerEl) {
      wheelTarget = containerEl;
      wheelTarget.addEventListener('wheel', handleWheel, { passive: false });
    }
  });

  onDestroy(() => {
    renderSeq += 1;
    wheelTarget?.removeEventListener('wheel', handleWheel);
    wheelTarget = null;
    cy?.destroy();
    cy = null;
  });
</script>

<div class="hier-wrap">
  <div class="hier-stage">
    <div class="hier-cy" bind:this={containerEl}></div>
    {#if loadingAncestors}
      <div class="hier-status faint">Loading ancestor chain…</div>
    {/if}
    <div class="graph-controls">
      <button class="btn" onclick={() => zoomBy(1.35)} title="Zoom in">+</button>
      <button class="btn" onclick={() => zoomBy(1 / 1.35)} title="Zoom out">−</button>
      <button class="btn" onclick={fitView} title="Fit graph to view">Fit</button>
    </div>
  </div>
  <div class="hier-legend faint">Base (top) → Current → Derived (bottom). Scroll to zoom · Click any class to inspect it.</div>
</div>

<style>
  .hier-wrap {
    background: var(--graph-bg);
    border: 1px solid var(--border);
    border-radius: 6px;
    overflow: hidden;
  }
  .hier-stage {
    position: relative;
  }
  .hier-cy {
    width: 100%;
    height: 320px;
  }
  .hier-status {
    position: absolute;
    top: 0.6rem;
    left: 0.75rem;
    font-size: 0.78rem;
  }
  .graph-controls {
    position: absolute;
    left: 0.6rem;
    bottom: 0.6rem;
    display: flex;
    align-items: center;
    gap: 0.4rem;
    background: var(--bg-elev);
    border: 1px solid var(--border);
    padding: 0.25rem 0.45rem;
    border-radius: 6px;
    font-size: 0.78rem;
  }
  .graph-controls .btn {
    padding: 0.2rem 0.5rem;
    font-size: 0.78rem;
  }
  .hier-legend {
    padding: 0.35rem 0.7rem;
    font-size: 0.76rem;
    border-top: 1px solid var(--border);
    background: var(--bg-muted);
  }
</style>
