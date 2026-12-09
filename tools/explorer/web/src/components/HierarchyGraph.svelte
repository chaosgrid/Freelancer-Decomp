<script lang="ts">
  import { onMount, onDestroy } from 'svelte';
  import cytoscape, { type Core, type ElementDefinition } from 'cytoscape';
  import elk from 'cytoscape-elk';
  import { loadSymbol } from '../lib/data';
  import type { SymbolRecord } from '../lib/types';
  import { attachMiddleButtonPan } from '../lib/graph-pan';
  import { themeSize, themeVar, type Theme } from '../lib/theme';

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

    // Colours come from the --graph-* theme variables; `theme` re-runs this render on a switch.
    const c = (name: string, fallback: string) => themeVar(`--graph-${name}`, fallback);
    cy = cytoscape({
      container: containerEl,
      elements,
      style: [
        {
          selector: 'node',
          style: {
            label: 'data(label)',
            'text-wrap': 'wrap',
            'font-size': themeSize('--fs-2xs', 11),
            'font-family': themeVar('--font-mono', 'monospace'),
            'text-valign': 'center',
            'text-halign': 'center',
            width: 'label',
            height: 'label',
            padding: '10px',
            shape: 'rectangle',
            'background-color': c('node', '#0d1626'),
            'border-width': 1.5,
            'border-color': c('edge', '#3a5577'),
            color: c('node-text', '#dbe7f5'),
          },
        },
        {
          selector: 'node[role = "current"]',
          style: {
            'background-color': c('current-bg', '#123a55'),
            'border-color': c('dll', '#5cc8ff'),
            'border-width': 2.5,
            'font-weight': 'bold',
          },
        },
        {
          selector: 'node[role = "base"]',
          style: {
            'background-color': c('exe-bg', '#2a2214'),
            'border-color': c('exe', '#ffb347'),
          },
        },
        {
          selector: 'node[role = "derived"]',
          style: {
            'background-color': c('lib-bg', '#1c1a33'),
            'border-color': c('lib', '#b69cff'),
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
            'line-color': c('edge', '#3a5577'),
            'source-arrow-shape': 'triangle-backcurve',
            'source-arrow-color': c('edge', '#3a5577'),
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
  let detachMiddleButtonPan: (() => void) | null = null;

  onMount(() => {
    if (containerEl) {
      wheelTarget = containerEl;
      wheelTarget.addEventListener('wheel', handleWheel, { passive: false });
      detachMiddleButtonPan = attachMiddleButtonPan(containerEl, (dx, dy) => cy?.panBy({ x: dx, y: dy }));
    }
  });

  onDestroy(() => {
    renderSeq += 1;
    wheelTarget?.removeEventListener('wheel', handleWheel);
    wheelTarget = null;
    detachMiddleButtonPan?.();
    detachMiddleButtonPan = null;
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
    border: 1px solid var(--border-soft);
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
    font-size: var(--fs-sm);
  }
  .graph-controls {
    position: absolute;
    left: 0.6rem;
    bottom: 0.6rem;
    display: flex;
    align-items: center;
    gap: 0.4rem;
  }
  .graph-controls .btn {
    min-width: 34px;
  }
  .hier-legend {
    padding: 0.45rem 0.8rem;
    font-size: var(--fs-sm);
    border-top: 1px solid var(--border-soft);
    background: var(--bg-muted);
  }
</style>
